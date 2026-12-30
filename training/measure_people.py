"""Measure mask counts on held-out photos, with optional vertical camera movement."""
from argparse import ArgumentParser
from collections import Counter, defaultdict
import json
from pathlib import Path
import subprocess

import cv2
import numpy as np

from training.people import image, records

MODES = ('wide', 'short', 'fit', 'embed')


def layout(bgr, row, mode, phase=None):
    h, w = bgr.shape[:2]
    x = (float(row['left']) + float(row['right'])) / 2
    y = (float(row['top']) + float(row['bottom'])) / 2
    frame = np.full((360, 640, 3), 18, np.uint8)
    if mode == 'short':
        tw, th = 202, 360
    elif mode == 'embed':
        tw, th = 448, 252
    elif mode == 'fit':
        scale = min(640/w, 360/h)
        tw, th = max(1, round(w*scale)), max(1, round(h*scale))
    elif mode == 'wide':
        tw, th = 640, 360
    else:
        raise ValueError('Unknown layout')
    scale = max(tw/w, th/h)
    if phase is not None:
        x += .08 * (2*phase - 1)
        y += .04 * (1 - 2*phase)
        scale *= 1 + .18*phase
    iw, ih = max(1, min(w, round(tw/scale))), max(1, min(h, round(th/scale)))
    sx = max(0, min(w-iw, int(w*x-iw/2)))
    sy = max(0, min(h-ih, int(h*y-ih/2)))
    dx, dy = (640-tw)//2, (360-th)//2
    patch = cv2.resize(bgr[sy:sy+ih, sx:sx+iw], (tw, th),
                       interpolation=cv2.INTER_AREA if scale < 1 else cv2.INTER_LINEAR)
    frame[dy:dy+th, dx:dx+tw] = patch
    return frame


def masked(process, frame):
    preview = cv2.copyMakeBorder(frame, 12, 12, 0, 0, cv2.BORDER_CONSTANT, value=(114, 114, 114))
    process.stdin.write(cv2.cvtColor(preview, cv2.COLOR_BGR2RGBA).tobytes())
    process.stdin.flush()
    return bool(json.loads(process.stdout.readline())['masks'])


def evaluate(probe, data, rows, motion, load=image):
    command = [probe, data, '1920', '1080', '0.28', '0', '33' if motion else '10000', '1', '4031', '0']
    totals = defaultdict(Counter)
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        for row in rows:
            if row['split'] not in ('validation', 'test', 'holdout'):
                raise ValueError('Expected held-out examples')
            kind = row['kind']
            if motion and kind not in ('dance', 'shorts'):
                continue
            if kind == 'art':
                kind += str(row['class'])
            bgr = load(row)
            if motion:
                # The cut to white clears temporal state between independent sequences.
                if masked(process, np.full((360, 640, 3), 255, np.uint8)):
                    raise RuntimeError('Unexpected mask between clips')
                frames = (('pan', layout(bgr, row, 'short', i/11)) for i in range(12))
            else:
                frames = ((key, layout(bgr, row, key)) for key in MODES)
            any_mask = False
            for key, frame in frames:
                hit = masked(process, frame)
                any_mask |= hit
                totals[kind]['views'] += 1
                totals[kind]['masked'] += int(hit)
                totals[kind][key] += int(hit)
            totals[kind]['sources'] += 1
            totals[kind]['sources_masked'] += int(any_mask)
        process.stdin.close()
        if process.wait():
            raise RuntimeError('Probe failed')
    if not totals:
        raise ValueError('Empty evaluation set')
    return totals


def main():
    parser = ArgumentParser()
    parser.add_argument('--probe', type=Path, default=Path('build/Release/probe.exe'))
    parser.add_argument('--data', type=Path, default=Path('dist/streamveil/data'))
    parser.add_argument('--split', choices=['validation', 'test', 'holdout'], default='test')
    parser.add_argument('--motion', action='store_true')
    args = parser.parse_args()
    rows = (r for r in records() if r['split'] == args.split)
    print(json.dumps(evaluate(args.probe, args.data, rows, args.motion), indent=2, sort_keys=True))


if __name__ == '__main__':
    main()
