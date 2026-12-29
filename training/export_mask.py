"""Export a selected checkpoint as one static model and verify its 961 probabilities."""
from argparse import ArgumentParser
from pathlib import Path
from hashlib import sha256
import onnx
import numpy as np
import torch

from blood import Blood
from blood_data import H, W, dataset
from exposure import session


def export(source, best, output):
    torch.set_num_threads(3)
    chosen = torch.load(best, weights_only=True, map_location='cpu')
    net = Blood(source/'initial.pth')
    net.load_state_dict(chosen['weights'])
    detector = torch.nn.Sequential(net, torch.nn.Sigmoid()).eval()
    x = dataset(source, 'val')[0][:8]
    batch = torch.from_numpy(x).permute(0, 3, 1, 2).float().div_(255).contiguous()
    torch.onnx.export(detector, torch.zeros(1,3,H,W), output, input_names=['frame'],
                      output_names=['blood'], opset_version=17, dynamo=False)
    onnx.checker.check_model(str(output))
    runtime = session(output)
    with torch.inference_mode():
        wanted = detector(batch).numpy()
        actual = np.concatenate([runtime.run(None, {'frame':item[None].numpy()})[0] for item in batch])
    if actual.shape != (8,961) or not np.allclose(wanted, actual, atol=.0005, rtol=.0005):
        raise ValueError('DirectML output mismatch')
    print('Epoch', chosen['epoch'], 'cutoff', chosen['threshold'], 'max error', np.max(np.abs(wanted-actual)))
    print('Model', output.name, sha256(output.read_bytes()).hexdigest())


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('checkpoint', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    export(args.corpus, args.checkpoint, args.output)
