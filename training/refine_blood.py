"""Fine-tune a blood mask on varied screen layouts. Selection never loads the test folds."""
from argparse import ArgumentParser
from copy import deepcopy
import json
from pathlib import Path
import time

import cv2
import numpy as np
import torch
from torch.nn import functional as F

from blood import Blood, criterion, score
from blood_data import dataset, H, S, W


def clinical(cache, split):
    return tuple(np.load(cache / f'wce-{split}-{key}.npy', allow_pickle=False) for key in ('images', 'masks'))


def subset(output, key, data):
    indices = np.load(output/(key+'-indices.npy'), allow_pickle=False)
    return tuple(array[indices] for array in data)


def edges(images):
    # Find the exact neutral bars added by the cache, before resizing.
    def bounds(active):
        size = active.shape[1]
        return (2*active.argmax(1)/size-1, 1-2*active[:, ::-1].argmax(1)/size)
    result = []
    for offset in range(0, len(images), 256):
        active = (images[offset:offset+256] != 114).any(3)
        left, right = bounds(active.any(1))
        top, bottom = bounds(active.any(2))
        result.append(np.stack((left, top, right, bottom), 1))
    return np.concatenate(result).astype(np.float32)


def tensor_pool(root, cache, out):
    x, y = subset(out, 'train', dataset(root, 'train'))
    wx, wy = subset(out, 'wce-train', clinical(cache, 'train'))
    extra = np.load(root / 'extra-images.npy', mmap_mode='r', allow_pickle=False)
    extra, = subset(out, 'extra', (extra,))
    images = np.concatenate((x, extra, wx))
    masks = np.concatenate((y, np.zeros((len(extra), H//S, W//S), np.uint8), wy))
    print('Training pool', len(x), len(extra), len(wx), len(images), flush=True)
    limits = torch.from_numpy(edges(images)).cuda()
    return torch.from_numpy(images).cuda(), torch.from_numpy(masks).cuda(), len(x), len(x)+len(extra), limits


def make_examples(pool, indices, iteration):
    b = len(indices)
    p = torch.rand(b, 23, device='cuda')
    image = pool[0].index_select(0, indices).permute(0, 3, 1, 2).float().div_(255)
    target = pool[1].index_select(0, indices).unsqueeze(1).float().div_(255)
    # A mix of full screens, inset videos and partially cropped windows.
    factor = .94 + .87 * p[:, 0].pow(2.4)
    factor = torch.where(p[:, 12] < .15, 1., factor)
    dx = (p[:, 1]*2 - 1) * (factor - 1)
    dy = (p[:, 2]*2 - 1) * (factor - 1)
    sx = factor * torch.where(p[:, 3] < .5, -1., 1.)
    sy = factor * (.94 + .12*p[:, 11])
    angle = (p[:, 13] - .5) * .19 * (p[:, 14] < .25)
    theta = torch.stack((sx, -angle*H/W, dx, angle*W/H, sy, dy), 1).view(-1, 2, 3)
    def parameter(a):
        return a[:, None, None, None]
    bg = parameter(torch.where(p[:, 15] < .25, 1 - p[:, 4]*.12, p[:, 4]*.45))
    grid = F.affine_grid(theta, image.shape, align_corners=False)
    mask_grid = F.affine_grid(theta, target.shape, align_corners=False)
    image = F.grid_sample(image - bg, grid, align_corners=False).add_(bg)
    target = F.grid_sample(target, mask_grid, mode='nearest', align_corners=False)
    if iteration % 4:
        left, top, right, bottom = pool[4].index_select(0, indices).view(-1, 1, 1, 4).unbind(3)
        u, v = grid.unbind(3)
        outside = ((u < left) | (u > right) | (v < top) | (v > bottom)).unsqueeze(1)
        image = torch.where(outside, bg, image)
    else:
        outside = (grid.abs().amax(3) > 1).unsqueeze(1)
    if iteration % 3 == 0:
        # A video window floating above an everyday scene or another app.
        extra = torch.randint(pool[2], pool[3], (b,), device='cuda')
        background = pool[0].index_select(0, extra).permute(0, 3, 1, 2).float().div_(255)
        image = torch.where(outside, background, image)
    gain = (p[:, 5:8, None, None]*.22 + .89) * parameter(p[:, 8]*.38 + .82)
    image.mul_(gain).add_(parameter(.11*(p[:, 9] - .5)))
    # Different display capture and re-encoding conditions.
    if iteration % 4 == 0:
        pooled = F.avg_pool2d(image, 2)
        image.lerp_(F.interpolate(pooled, scale_factor=2, mode='bilinear', align_corners=False),
                    parameter(.25 + .65*p[:, 10]))
    elif iteration % 4 == 1:
        image.lerp_(image.mean(1, keepdim=True).expand_as(image), parameter(p[:, 16]*.48 - .20))
    elif iteration % 4 == 2:
        quality = parameter(30 + p[:, 17]*110)
        image.mul_(quality).round_().div_(quality)
        image.add_(torch.randn_like(image).mul_(parameter(p[:, 18]*.023)))
    else:
        image.lerp_(F.avg_pool2d(image, 3, 1, 1), parameter(p[:, 19]*.73))
    return image.clamp_(0, 1).contiguous(memory_format=torch.channels_last), target.flatten(1)


def metrics(result, cutoff):
    truth, scores, heat, target = result
    found = scores >= cutoff
    mask = (heat >= .28) & found[:, None]
    tp = int((found & truth).sum())
    fp = int((found & ~truth).sum())
    recall = float(tp / truth.sum())
    pixels = float((mask & target).sum() / target.sum())
    dice = float(2*(mask & target).sum() / (mask.sum()+target.sum()))
    return dict(tp=tp, fp=fp, positive=int(truth.sum()), negative=int((~truth).sum()),
                recall=recall, coverage=pixels, dice=dice)


def displayed(data):
    images, labels = data
    preview = np.stack([cv2.resize(cv2.resize(x, (640, 384)), (320, 192), interpolation=cv2.INTER_AREA)
                        for x in images])
    return preview, labels


def validation(net, splits, batch):
    results = [score(net, data, batch) for data in splits]
    # Maximum 7 triggers on the general validation negatives at either scale.
    cuts = [float(np.sort(scores[~truth])[-8]) for truth, scores, *_ in results[:2]]
    cutoff = float(np.nextafter(np.float32(max(.75, *cuts)), np.float32(1)))
    stats = [metrics(r, cutoff) for r in results]
    def composite(group):
        return group['recall'] + .25*group['coverage'] + .20*group['dice']
    utility = .4*composite(stats[0]) + .6*composite(stats[1]) + .10*composite(stats[2])
    utility -= .25*(stats[2]['fp']/stats[2]['negative'])
    return utility, cutoff, stats


def save(state, path):
    temp = path.with_suffix('.partial')
    torch.save(state, temp)
    temp.replace(path)


def train(root, cache, epochs, batch, resume):
    torch.manual_seed(751)
    np.random.seed(751)
    torch.set_num_threads(4)
    cv2.setNumThreads(1)
    torch.backends.cudnn.allow_tf32 = True
    torch.set_float32_matmul_precision('high')
    print(torch.cuda.get_device_name(), flush=True)
    net = Blood(root/'initial.pth').to(device='cuda', memory_format=torch.channels_last)
    output = cache/'clean'
    ema = deepcopy(net).eval().requires_grad_(False)
    pool = tensor_pool(root, cache, output)
    main = subset(output, 'val', dataset(root, 'val'))
    val = [main, displayed(main), subset(output, 'wce-val', clinical(cache, 'val'))]
    back = [*net.local.parameters(), *net.middle.parameters(), *net.deep.parameters()]
    heads = [*net.top.parameters(), *net.mix.parameters(), *net.dense.parameters(), *net.presence.parameters()]
    opt = torch.optim.AdamW([{'params': back}, {'params': heads}], fused=True, weight_decay=.02)
    steps = 32768//batch
    assert steps*batch == 32768 and len(pool[0]) < steps*batch < 2*len(pool[0])
    rates = [.00055, .0021]
    schedule = torch.optim.lr_scheduler.OneCycleLR(opt, rates, epochs=epochs,
                steps_per_epoch=steps, pct_start=.09, div_factor=6, final_div_factor=10)
    scaler = torch.amp.GradScaler('cuda', init_scale=1024)
    best = -1
    total = 0
    first = 1
    history = output/'blood-history.jsonl'
    checkpoint = output/'resume.pt'
    if resume:
        state = torch.load(checkpoint, weights_only=True, map_location='cpu')
        if (state['epochs'], state['batch']) != (epochs, batch):
            raise ValueError('Resume with the same epoch count and batch size')
        net.load_state_dict(state['model'])
        ema.load_state_dict(state['ema'])
        opt.load_state_dict(state['optimizer'])
        schedule.load_state_dict(state['schedule'])
        scaler.load_state_dict(state['scaler'])
        torch.set_rng_state(state['cpu'])
        torch.cuda.set_rng_state(state['cuda'])
        best, first = state['best'], state['epoch']+1
        total = state['epoch']*steps*batch
        previous = history.read_text(encoding='utf-8').splitlines()[:first-1]
        if len(previous) != first-1:
            raise ValueError('Missing epoch history')
        history.write_text('\n'.join(previous)+'\n', encoding='utf-8')
        print('Resuming at epoch', first, flush=True)
    with history.open('a' if resume else 'w', encoding='utf-8') as out:
        for epoch in range(first, epochs+1):
            start = time.monotonic()
            net.train()
            losses = []
            n = len(pool[0])
            indices = torch.cat((torch.randperm(n, device='cuda'),
                                 torch.randperm(n, device='cuda')[:steps*batch-n]))
            for i, ids in enumerate(indices.split(batch)):
                x, y = make_examples(pool, ids, i)
                opt.zero_grad(set_to_none=True)
                with torch.autocast(device_type='cuda', dtype=torch.float16):
                    prediction = net(x)
                logits = prediction.float()
                loss = criterion(logits, y)
                # Penalize isolated false peaks on the negative images.
                max_score = logits[:, 1:].amax(1)
                loss += .04*(F.softplus(max_score)*(1-y.amax(1))).mean()
                scaler.scale(loss).backward()
                scaler.step(opt)
                scaler.update()
                schedule.step()
                losses.append(loss.detach())
                total += len(ids)
                if i % 4 == 3:
                    with torch.no_grad():
                        torch._foreach_lerp_(list(ema.parameters()), list(net.parameters()), .035)
                        for a, b in zip(ema.buffers(), net.buffers()):
                            if a.is_floating_point():
                                a.lerp_(b, .035)
            quality, threshold, stats = validation(ema, val, batch)
            info = dict(epoch=epoch, variants=total, seconds=round(time.monotonic()-start, 1),
                        loss=round(torch.stack(losses).mean().item(), 6), threshold=threshold, score=quality,
                        native=stats[0], preview=stats[1], wce=stats[2], selected=quality>best)
            if info['selected']:
                best = quality
                save(dict(weights=ema.state_dict(), epoch=epoch, threshold=threshold), output/'variant-best.pt')
            print(epoch, total, info['seconds'], info['loss'], round(threshold, 6),
                  [(r['tp'], r['fp']) for r in stats], '*' if info['selected'] else '', flush=True)
            print(json.dumps(info), file=out, flush=True)
            save(dict(epoch=epoch, epochs=epochs, batch=batch, best=best, model=net.state_dict(),
                      ema=ema.state_dict(), optimizer=opt.state_dict(), schedule=schedule.state_dict(),
                      scaler=scaler.state_dict(), cpu=torch.get_rng_state(), cuda=torch.cuda.get_rng_state()),
                 checkpoint)


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('--epochs', type=int, default=72)
    parser.add_argument('--batch', type=int, default=128)
    parser.add_argument('--resume', action='store_true', help='Continue after the last complete epoch')
    args = parser.parse_args()
    train(args.corpus, args.cache, args.epochs, args.batch, args.resume)
