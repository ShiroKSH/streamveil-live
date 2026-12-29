"""Use the pinned MobileNetV3 graph for batches on CUDA. Keep all its weights frozen."""
from hashlib import sha256
import torch
from torch.nn import functional as F
import onnx
from onnx import helper, numpy_helper


class Features:
    def __init__(self, path, dtype=torch.float16):
        if sha256(path.read_bytes()).hexdigest() != 'a88a7545cb3fbafffeb6f09140d56c88f73cebf6a892cd80cf8c5ce4f2a0293d':
            raise ValueError('Unexpected MobileNet weights')
        model = onnx.load(path, load_external_data=False)
        self.dtype = dtype
        self.nodes = []
        self.params = {}
        for data in model.graph.initializer:
            weight = torch.from_numpy(numpy_helper.to_array(data).copy()).to(device='cuda', dtype=dtype)
            if weight.ndim == 4:
                weight = weight.contiguous(memory_format=torch.channels_last)
            self.params[data.name] = weight
        self.input, self.output = model.graph.input[0].name, model.graph.output[0].name
        # These operators match this single graph. No execution of downloaded Python.
        for node in model.graph.node:
            attr = {a.name: helper.get_attribute_value(a) for a in node.attribute}
            op = node.op_type
            if op == 'Conv':
                assert attr['pads'][:2] == attr['pads'][2:]
                fn = lambda x, w, b, p=attr: F.conv2d(x, w, b, p['strides'], p['pads'][:2],
                                                       p['dilations'], p['group'])
            elif op == 'Add':
                fn = torch.add
            elif op == 'Mul':
                fn = torch.mul
            elif op == 'Relu':
                fn = F.relu
            elif op == 'HardSigmoid':
                assert abs(attr['alpha'] - 1/6) < 1e-6 and attr.get('beta', .5) == .5
                fn = F.hardsigmoid
            elif op in ('ReduceMean', 'GlobalAveragePool'):
                assert not attr or attr == {'axes': [2, 3], 'keepdims': 1}
                fn = lambda x: x.mean((2, 3), keepdim=True)
            elif op == 'Flatten':
                assert attr['axis'] == 1
                fn = lambda x: x.flatten(1)
            elif op == 'Gemm':
                assert attr == {'alpha': 1., 'beta': 1., 'transB': 1}
                fn = F.linear
            else:
                raise ValueError(f'Unsupported operator {op}')
            self.nodes.append((fn, tuple(node.input), node.output[0], []))
        last = {}
        for i, (_, args, _, _) in enumerate(self.nodes):
            for arg in args:
                if arg not in self.params:
                    last[arg] = i
        for arg, i in last.items():
            self.nodes[i][3].append(arg)

    @torch.no_grad()
    def __call__(self, x):
        values = self.params.copy()
        values[self.input] = x.to(dtype=self.dtype, memory_format=torch.channels_last)
        for fn, args, output, done in self.nodes:
            values[output] = fn(*(values[name] for name in args))
            for name in done:
                del values[name]
        return values[self.output].float()


def check(path):
    import numpy as np
    from exposure import session
    torch.backends.cudnn.allow_tf32 = False
    rng = np.random.default_rng(625)
    sample = rng.uniform(-2, 2, (6, 3, 224, 224)).astype('f')
    net = session(path)
    y = net.run(None, {'pixel_values':sample})[0]
    for dtype in (torch.float32, torch.float16):
        mobile = Features(path, dtype)
        z = mobile(torch.from_numpy(sample).cuda()).cpu().numpy()
        print(dtype, 'max diff', np.max(np.abs(y-z)), 'mean diff', np.abs(y-z).mean(), flush=True)
        if not np.allclose(y, z, atol=.001 if dtype==torch.float32 else .03):
            raise ValueError('Backbone outputs diverged')
    return mobile


if __name__ == '__main__':
    from pathlib import Path
    import sys
    check(Path(sys.argv[1]))
