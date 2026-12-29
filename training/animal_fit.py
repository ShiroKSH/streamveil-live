"""Train an animal context check with a strict limit on suppressing real masks."""
from argparse import ArgumentParser
import json
from pathlib import Path

import numpy as np
from sklearn.metrics import roc_auc_score
import torch
from torch.nn import functional as F

from context_fit import fit, pixels, save_header, vary, works
from frozen import check


def pools(cache, split):
    x, y = works(cache, split)
    folder = cache/'fauna'
    def read(name):
        return torch.from_numpy(np.load(folder/f'{name}-{split}.npy', allow_pickle=False)).cuda()
    sources = [read('wild'), read('objects'), read('injury'), read('injury-wce'), x[y==1], x[y==0]]
    if split == 'train':
        counts = json.loads((cache/'sources.json').read_text(encoding='ascii'))
        for key in ('farm', 'icons'):
            raw = np.load(cache/(key+'.npy'), mmap_mode='c', allow_pickle=False)[:counts[key]]
            sources.append(torch.from_numpy(raw).cuda())
    print(split, 'groups', [len(data) for data in sources], flush=True)
    return sources


def samples(data, batch, steps):
    assert batch%16 == 0
    # Positive context groups have to come first to match the fixed target vector.
    index = (0, 6, 1, 2, 3, 4, 5, 7)
    weights = (6, 2, 2, 2, 1, 1, 1, 1)
    groups = []
    for i, n in zip(index, weights, strict=True):
        x, count = data[i], n*batch//16
        order = torch.cat([torch.randperm(len(x), device='cuda')
                           for _ in range((count*steps+len(x)-1)//len(x))])
        groups.append((x, order[:steps*count].reshape(steps, count)))
    for k in range(steps):
        parts = []
        for x, order in groups:
            chunk = x.index_select(0, order[k]).permute(0, 3, 1, 2).float()
            parts.append(F.interpolate(chunk, size=(160, 160), mode='bilinear', align_corners=False))
        yield torch.cat(parts).div_(255)


@torch.no_grad()
def validation(encoder, cache, batch):
    rng = torch.Generator(device='cuda').manual_seed(8355)
    features, groups = [], []
    for i, data in enumerate(pools(cache, 'val')):
        for view in range(3):
            for chunk in data.split(batch):
                raw = chunk.permute(0, 3, 1, 2).float().div_(255)
                x = vary(raw, rng) if view else F.interpolate(raw, size=(224, 224),
                                                              mode='bilinear', align_corners=False)
                features.append(encoder(pixels(x)))
                groups.extend([i]*len(x))
    return torch.cat(features).cpu().numpy(), np.asarray(groups)


def selection(features, weights, threshold=None):
    x, groups = features
    z = x @ weights[:-1] + weights[-1]
    y = groups == 0
    # Require extremely few suppressed injury / artwork examples, even in altered views.
    sensitive = np.isin(groups, (2, 3, 4))
    if threshold is None:
        threshold = float(max(0., np.quantile(z[~y], .999), np.quantile(z[sensitive], .9998)))
    pred = z >= threshold
    auc = float(roc_auc_score(y, z))
    tpr = float(pred[y].mean())
    stats = {'auc': auc, 'threshold': threshold, 'tp': int(pred[y].sum()), 'positive': int(y.sum()),
             'fp': int(pred[~y].sum()), 'negative': int((~y).sum()),
             'by_group': [int(pred[groups==i].sum()) for i in range(6)]}
    return tpr + .45*auc, stats


def main():
    parser = ArgumentParser()
    parser.add_argument('model', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('--epochs', type=int, default=64)
    parser.add_argument('--batch', type=int, default=128)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    torch.manual_seed(3449)
    torch.set_num_threads(4)
    torch.backends.cudnn.allow_tf32 = False
    print(torch.cuda.get_device_name(), flush=True)
    encoder = check(args.model)
    val = validation(encoder, args.cache, args.batch)
    if not args.out:
        fit(encoder, args.cache, args.epochs, args.batch, pools(args.cache, 'train'), val,
            samples, selection, 'fauna', args.batch//2, 1.)
        return
    chosen = np.load(args.cache/'fauna.npz', allow_pickle=False)
    raw = save_header(args.out, chosen['weights'], float(chosen['threshold']), 'fauna')
    print('Selected epoch', int(chosen['epoch']))
    print('val', selection(val, raw, 0.)[1], flush=True)
    x, groups = val
    score = x @ raw[:-1] + raw[-1]
    animal = x[:, :398].max(1)
    margin = animal - x[:, 398:].max(1)
    confirmed = (animal > 5) & (margin > 4) & (score > 2. - float(chosen['threshold']))
    decisions = (score > 0) | confirmed
    print('With species confirmation', [int(decisions[groups==i].sum()) for i in range(6)])


if __name__ == '__main__':
    main()
