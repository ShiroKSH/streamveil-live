"""Build local context examples with an independent Open Images test split."""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import json
from pathlib import Path
import re

import cv2
import numpy as np
from threadpoolctl import threadpool_limits

from encode import decode
from separate import similar

SIDE = 160


def scale(rgb):
    return cv2.resize(rgb, (SIDE, SIDE), interpolation=cv2.INTER_AREA)


def load_record(root, item):
    key, info = item
    if not re.fullmatch('[a-f0-9]{16}', key):
        raise ValueError('Unexpected photograph identifier')
    raw = (root/(key+'.jpg')).read_bytes()
    if sha256(raw).hexdigest() != info['sha256']:
        raise ValueError('Unexpected image')
    image = decode(raw)
    thumb = cv2.resize(image, (16, 10), interpolation=cv2.INTER_AREA)
    if root.name == 'test':
        return thumb
    h, w = image.shape[:2]
    l, t, r, b = info['box']
    if not 0 <= l < r <= 1 or not 0 <= t < b <= 1:
        raise ValueError('Unexpected bounding box')
    span = min(w, h, round(1.48*max(w*(r-l), h*(b-t))))
    x = max(0, min(w-span, round((w*(l+r)-span)/2)))
    y = max(0, min(h-span, round((h*(t+b)-span)/2)))
    return thumb, (scale(image), scale(image[y:y+span, x:x+span]))


def data(cache):
    folder = cache/'fauna'
    protected = None
    with ThreadPoolExecutor(4) as pool, threadpool_limits(limits=4):
        for split in ('test', 'val', 'train'):
            source = 'test' if split == 'test' else 'train'
            items = json.loads((folder/(source+'-verified.json')).read_text(encoding='ascii'))
            if split != 'test':
                items = {k:v for k,v in items.items()
                         if (int(sha256(k.encode()).hexdigest()[:8], 16)%5==0) == (split=='val')}
            rows = pool.map(lambda x: load_record(folder/source, x), items.items())
            if split == 'test':
                # Use no labels or model outputs from test here. Only reject similar training images.
                protected = np.stack(list(rows)).astype(np.float32)
                continue
            thumbs, crops = zip(*rows)
            x = np.stack(thumbs).astype(np.float32)
            near = similar(x, protected, 12)
            near[~near] = similar(x[~near], x[~near], 3, same=True)
            protected = np.concatenate((protected, x))
            y = np.asarray([o['animal'] for o in items.values()])
            for name, value in (('wild', 1), ('objects', 0)):
                chosen = [p for i in np.flatnonzero((y==value) & ~near) for p in crops[i]]
                np.save(folder/f'{name}-{split}.npy', np.stack(chosen), allow_pickle=False)
                print(split, name, len(chosen)//2, 'images', len(chosen), 'views', flush=True)
            print(split, 'omitted', int(near.sum()), flush=True)


def blood(root, cache, split, medical):
    prefix = 'wce-'+split if medical else split
    base = cache if medical else root
    chosen = np.load(cache/'clean'/(prefix+'-indices.npy'), allow_pickle=False)
    images, masks = [np.load(base/(prefix+'-'+kind+'.npy'), mmap_mode='r', allow_pickle=False)
                     for kind in ('images', 'masks')]
    result = []
    for i in chosen:
        yy, xx = np.where(masks[i] > 0)
        if not len(xx):
            continue
        # Square around a labeled region, analogous to the crop used by the live filter.
        y, x = int(np.median(yy)*8+4), int(np.median(xx)*8+4)
        side = min(192, max(66, int(max(np.ptp(xx), np.ptp(yy))*24)))
        left = max(0, min(320-side, x-side//2))
        top = max(0, min(192-side, y-side//2))
        result.append(scale(images[i, top:top+side, left:left+side]))
    np.save(cache/'fauna'/('injury-'+prefix+'.npy'), np.stack(result), allow_pickle=False)
    print(prefix, 'injury contexts', len(result), flush=True)


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('--group', choices=('animals', 'blood', 'both'), default='both')
    args = parser.parse_args()
    cv2.setNumThreads(1)
    if args.group != 'blood':
        data(args.cache)
    if args.group != 'animals':
        (args.cache/'fauna').mkdir(exist_ok=True, parents=True)
        for fold in ('train', 'val'):
            for medical in (False, True):
                blood(args.corpus, args.cache, fold, medical)
