"""Measure QR coverage using locally generated placeholder codes. No contents are read."""
from argparse import ArgumentParser
from collections import Counter
import json
from pathlib import Path
import subprocess

import cv2
import numpy as np


def pattern(length):
    matrix = cv2.QRCodeEncoder_create().encode('Sample ' + 'x'*length)
    rows, cols = np.nonzero(matrix == 0)
    return matrix[rows.min():rows.max()+1, cols.min():cols.max()+1]


def tile(cells, side, reverse, angle, soft):
    n = len(cells)
    quiet = int(np.ceil(4*side/n))
    square = cv2.resize(cells, (side, side), interpolation=cv2.INTER_NEAREST_EXACT)
    pad = quiet + int(np.ceil(.22*side))
    frame = np.pad(square, pad, constant_values=255)
    target = np.pad(np.ones_like(square), pad)
    size = frame.shape[0]
    if angle:
        transform = cv2.getRotationMatrix2D(((size-1)/2, (size-1)/2), angle, 1)
        frame = cv2.warpAffine(frame, transform, (size, size), borderValue=255)
        target = cv2.warpAffine(target, transform, (size, size), flags=cv2.INTER_NEAREST)
    if soft:
        frame = cv2.GaussianBlur(frame, (3, 3), .66)
        frame = cv2.convertScaleAbs(frame, alpha=.68, beta=32)
    return (255-frame if reverse else frame), target


def layout(tiles):
    canvas = np.full((736, 1280), 55, np.uint8)
    marked = np.zeros_like(canvas)
    for i, (frame, mask) in enumerate(tiles):
        h, w = frame.shape
        x = round((i+1)*1280/(len(tiles)+1)) - w//2
        y = 368-h//2
        canvas[y:y+h, x:x+w] = frame
        marked[y:y+h, x:x+w] = mask
    return cv2.cvtColor(canvas, cv2.COLOR_GRAY2RGBA), marked.astype(bool)


def covered(target, masks):
    hidden = np.zeros_like(target)
    for l,t,r,b in masks:
        hidden[round(t*736):round(b*736), round(l*1280):round(r*1280)] = True
    return bool(hidden[target].all()), hidden.sum()/target.sum()


def evaluate(scan):
    counts, over = Counter(), []
    for length in (4, 28, 76, 158):
        cells = pattern(length)
        for side in (62, 84, 105, 137, 200, 290):
            for reverse in (False, True):
                for angle in (0, 7, -13, 90):
                    for soft in (False, True):
                        rgb, target = layout([tile(cells, side, reverse, angle, soft)])
                        complete, ratio = covered(target, scan(rgb))
                        group = 'small' if side < 3*len(cells) else 'normal'
                        counts[group,'total'] += 1
                        counts[group,'hidden'] += complete
                        if complete:
                            over.append(ratio)
    print('Single codes', dict(counts), 'masked area / symbol', np.round(np.percentile(over, [50,95]), 2))
    hits = 0
    for side in (96, 123, 158, 191):
        for angle in (0, 5, 90):
            a = tile(pattern(15), side, False, angle, False)
            b = tile(pattern(60), side, True, 0, True)
            rgb, target = layout([a,b])
            hits += int(covered(target, scan(rgb))[0])
    print('Pairs', hits, 'of 12')
    stretched = Counter()
    for ratio in (1, .65, 1.3, 1.5, .5, 2, .4, 3.1):
        for length in (4, 28, 76, 158):
            cells = pattern(length)
            for side in (112, 155, 204):
                for reverse in (False, True):
                    for angle in (0, -5, 9):
                        frame, truth = tile(cells, side, reverse, angle, True)
                        size = (int(len(frame)*max(1,ratio)), int(len(frame)*max(1,1/ratio)))
                        if size[1]>=736 or size[0]>=1280:
                            continue
                        picture = cv2.resize(frame, size)
                        mask = cv2.resize(truth, size, interpolation=cv2.INTER_NEAREST)
                        rgb, target = layout([(picture, mask)])
                        stretched['total'] += 1
                        stretched['covered'] += int(covered(target, scan(rgb))[0])
    print('Aspect ratios', dict(stretched))
    if stretched['covered'] < .97*stretched['total']:
        raise ValueError('Coverage regressed on nonstandard aspect ratios')
    if counts['normal','hidden'] < .97*counts['normal','total'] or hits < 11:
        raise ValueError('Insufficient coverage of standard QR codes')


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('--reader', type=Path, default=Path('build/Release/reader.exe'))
    parser.add_argument('--data', type=Path, default=Path('dist/streamveil/data'))
    args = parser.parse_args()
    cv2.setNumThreads(1)
    with subprocess.Popen([args.reader, args.data], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as reader:
        def scan(rgb, mode=0, qr=True):
            reader.stdin.write((b'\xff' if qr else b'') + bytes([mode]) + rgb.tobytes())
            reader.stdin.flush()
            return json.loads(reader.stdout.readline())['masks']
        evaluate(scan)
        sample, target = layout([tile(pattern(20), 214, False, 0, False)])
        for mode in (0, 127, 128):
            assert covered(target, scan(sample, mode))[0]
            assert not covered(target, scan(sample, mode, False))[0]
        reader.stdin.close()
        if reader.wait() != 0:
            raise OSError('Reader failed')
