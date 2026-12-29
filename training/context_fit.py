"""Learn a small corroborating context score for uncertain overlapping proposals."""
from argparse import ArgumentParser
from pathlib import Path
import json
import time

import numpy as np
from sklearn.metrics import roc_auc_score
import torch
from torch import nn
from torch.nn import functional as F

from frozen import check


def works(cache, split):
    records = json.loads((cache / ('works-'+split+'.json')).read_text(encoding='ascii'))
    y = torch.tensor([row[1] for row in records], device='cuda')
    x = torch.from_numpy(np.load(cache / ('works-'+split+'.npy'), allow_pickle=False)).cuda()
    return x, y


def layers(cache):
    counts = json.loads((cache/'sources.json').read_text(encoding='ascii'))
    x, y = works(cache, 'train')
    pools = [x[y==1], x[y==0]]
    for key in ('farm', 'icons', 'ordinary'):
        raw = np.load(cache/(key+'.npy'), mmap_mode='c', allow_pickle=False)[:counts[key]]
        pools.append(torch.from_numpy(raw).cuda())
    print('Training groups', [len(x) for x in pools], flush=True)
    return pools


def samples(pools, batch, steps):
    chunks = []
    for data, n in zip(pools, (1, 1, 1, 1, 4), strict=True):
        count = batch//8*n
        order = torch.cat([torch.randperm(len(data), device='cuda')
                           for _ in range((count*steps+len(data)-1)//len(data))])
        chunks.append(order[:steps*count].reshape(steps, count))
    for k in range(steps):
        parts = [group.index_select(0, order[k]) for group, order in zip(pools, chunks)]
        # Resample both the works and the controls once to the same resolution before jitter.
        result = []
        for batch_data in (torch.cat(parts[:2]), torch.cat(parts[2:])):
            raw = batch_data.permute(0, 3, 1, 2).float()
            result.append(F.interpolate(raw, size=(192, 192), mode='bilinear', align_corners=False))
        yield torch.cat(result).div_(255)


def vary(x, rng):
    n = len(x)
    z = torch.rand(n, 19, generator=rng, device='cuda')
    def column(a):
        return a[:, None, None, None]
    # Include framing, video player margins and square detail crops.
    s = .60 + .94*z[:, 0]
    sx, sy = s*(.88+.24*z[:, 1]), s*(.85+.30*z[:, 2])
    dx = (z[:, 3]*2-1)*((sx-1).abs() + .04)
    dy = (z[:, 4]*2-1)*((sy-1).abs() + .04)
    angle = (z[:, 5]-.5)*.24*(z[:, 6] < .3)
    sx = sx*torch.where(z[:, 7] < .5, -1., 1.)
    affine = torch.stack((sx, -angle, dx, angle, sy, dy), 1).view(-1, 2, 3)
    grid = F.affine_grid(affine, (n, 3, 224, 224), align_corners=False)
    bg = column(torch.where(z[:, 8] < .28, .77+.23*z[:, 9], .37*z[:, 9]))
    x = F.grid_sample(x-bg, grid, align_corners=False).add_(bg)
    gray = x.mean(1, keepdim=True)
    x.lerp_(gray.expand_as(x), column(torch.where(z[:, 10]<.16, 1., z[:, 11]*.58-.22)))
    x.mul_((.89 + .22*z[:, 12:15, None, None]) * column(.76 + z[:, 15]*.5))
    x.add_(column((z[:, 16] - .5)*.12))
    x.lerp_(F.avg_pool2d(x, 3, 1, 1), column(z[:, 17].square()*.78))
    x.clamp_(0, 1)
    return x


def pixels(x):
    means = x.new_tensor([.485, .456, .406]).reshape(1, 3, 1, 1)
    std = x.new_tensor([.229, .224, .225]).reshape(1, 3, 1, 1)
    return (x - means) / std


@torch.no_grad()
def evaluation_inputs(encoder, cache, split, batch):
    x, y = works(cache, split)
    rng = torch.Generator(device='cuda').manual_seed(778)
    features = []
    for view in range(6):
        for chunk in x.split(batch):
            raw = chunk.permute(0, 3, 1, 2).float().div_(255)
            features.append(encoder(pixels(vary(raw, rng) if view else raw)))
    return torch.cat(features).cpu().numpy(), y.repeat(6).cpu().numpy().astype(bool)


def selection(features, weights, threshold=None):
    x, y = features
    z = x @ weights[:-1] + weights[-1]
    if threshold is None:
        threshold = float(np.quantile(z[~y], .975))
    pred = z >= threshold
    auc = float(roc_auc_score(y, z))
    tpr = float(pred[y].mean())
    stats = {'auc': auc, 'threshold': threshold, 'tp': int(pred[y].sum()), 'positive': int(y.sum()),
             'fp': int(pred[~y].sum()), 'negative': int((~y).sum())}
    return tpr + .45*auc, stats


@torch.no_grad()
def merged(layer):
    # Fold normalization and the bias into one dot product over the existing GPU result.
    norm, _, dense = layer
    coef = dense.weight.flatten() / (norm.running_var + norm.eps).sqrt()
    bias = dense.bias - (coef*norm.running_mean).sum()
    return torch.cat((coef, bias)).cpu().numpy()


def quantize(weights):
    unit = np.max(np.abs(weights)) / 32760
    return np.rint(weights/unit).astype(np.int16), unit


def save_header(path, weights, threshold, name='support'):
    comments = {'support': 'Weak support for a proposal with two matching locations.',
                'fauna': 'Evidence for an animal in this region only.'}
    raw = weights.copy()
    raw[-1] -= threshold
    values, unit = quantize(raw)
    with path.open('w', encoding='ascii', newline='\n') as out:
        out.write('#pragma once\n\n// ' + comments[name] + ' Bias last.\n')
        out.write(f'static const float sv_{name}_unit = {unit:.9e}f;\n')
        if name == 'fauna':
            out.write(f'static const float sv_fauna_confirm = {2.-threshold:.9e}f;\n')
        out.write('static const short sv_' + name + '[1001] = {\n')
        for i in range(0, len(values), 16):
            out.write('    ' + ', '.join(map(str, values[i:i+16])) + ',\n')
        out.write('};\n')
    return values.astype(np.float32)*unit


def fit(encoder, cache, epochs, batch, inputs, val, batches, metric, name, positive, gain):
    steps = 32768//batch
    assert batch % 8 == 0 and batch*steps == 32768
    layer = nn.Sequential(nn.BatchNorm1d(1000, affine=False), nn.Dropout(.35), nn.Linear(1000, 1)).cuda()
    opt = torch.optim.AdamW(layer.parameters(), lr=.0012, weight_decay=.2, fused=True)
    schedule = torch.optim.lr_scheduler.CosineAnnealingLR(opt, epochs*steps, eta_min=.000025)
    weight = torch.tensor(gain, device='cuda')
    labels = (torch.arange(batch, device='cuda') < positive).float()
    rng = torch.Generator(device='cuda').manual_seed(9652)
    best = -1
    with (cache/(name+'-history.jsonl')).open('w', encoding='ascii') as history:
        for epoch in range(1, epochs+1):
            start = time.monotonic()
            losses = []
            for x in batches(inputs, batch, steps):
                vectors = encoder(pixels(vary(x, rng)))
                scores = layer(vectors).flatten()
                loss = F.binary_cross_entropy_with_logits(scores, labels, pos_weight=weight)
                opt.zero_grad(set_to_none=True)
                loss.backward()
                opt.step()
                schedule.step()
                losses.append(loss.detach())
            weights = merged(layer)
            quality, info = metric(val, weights)
            info.update(epoch=epoch, variants=epoch*steps*batch, selected=quality>best,
                        loss=float(torch.stack(losses).mean()), seconds=round(time.monotonic()-start, 1))
            if info['selected']:
                best = quality
                np.savez(cache/(name+'.npz'), weights=weights, threshold=info['threshold'], epoch=epoch)
            print(epoch, info['variants'], info['seconds'], round(info['loss'], 4), round(info['auc'], 4),
                  info['tp'], info['fp'], '*' if info['selected'] else '', flush=True)
            print(json.dumps(info), file=history, flush=True)


def main():
    parser = ArgumentParser()
    parser.add_argument('model', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('--epochs', type=int, default=64)
    parser.add_argument('--batch', type=int, default=128)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    torch.manual_seed(3117)
    torch.set_num_threads(4)
    torch.backends.cudnn.allow_tf32 = False
    print(torch.cuda.get_device_name(), flush=True)
    encoder = check(args.model)
    if not args.out:
        fit(encoder, args.cache, args.epochs, args.batch, layers(args.cache),
            evaluation_inputs(encoder, args.cache, 'val', args.batch),
            samples, selection, 'context', args.batch//8, 5.)
        return
    chosen = np.load(args.cache/'context.npz', allow_pickle=False)
    raw = save_header(args.out, chosen['weights'], float(chosen['threshold']))
    print('Selected epoch', int(chosen['epoch']))
    for split in ('val', 'test'):
        data = evaluation_inputs(encoder, args.cache, split, args.batch)
        print(split, selection(data, raw, 0.)[1], flush=True)


if __name__ == '__main__':
    main()
