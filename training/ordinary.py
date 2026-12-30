"""Fit local food and garment scores from the training split of Open Images."""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
import csv
from hashlib import sha256
from pathlib import Path
import re
from urllib.request import urlopen

import cv2
import numpy as np
import onnxruntime as ort

FOOD = {'Strawberry', 'Peach', 'Tomato', 'Apple', 'Cake'}
GARMENTS = {'Jeans', 'Jacket', 'Shirt', 'Shorts', 'Suit', 'Coat', 'Skirt', 'Dress'}
MODEL = 'a88a7545cb3fbafffeb6f09140d56c88f73cebf6a892cd80cf8c5ce4f2a0293d'


def records():
    with Path(__file__).with_name('openimages.csv').open(encoding='ascii') as f:
        return [r for r in csv.DictReader(f) if r['split'] == 'train' and r['kind'] == 'control']


def photo(row):
    key, split = row['id'], row['split']
    if not re.fullmatch('[a-f0-9]{16}', key) or split not in ('train', 'validation', 'test'):
        raise ValueError('Invalid photo key')
    for attempt in range(3):
        try:
            with urlopen(f'https://open-images-dataset.s3.amazonaws.com/{split}/{key}.jpg', timeout=15) as f:
                raw = f.read(12 * 1024 * 1024 + 1)
            break
        except OSError:
            if attempt == 2:
                raise
    if sha256(raw).hexdigest() != row['sha256']:
        raise ValueError('Image checksum mismatch')
    bgr = cv2.imdecode(np.frombuffer(raw, np.uint8), cv2.IMREAD_REDUCED_COLOR_2)
    if bgr is None:
        raise ValueError('Image decode failed')
    return bgr


def views(row):
    bgr = photo(row)
    h, w = bgr.shape[:2]
    l, t, r, b = (float(row[k]) for k in ('left', 'top', 'right', 'bottom'))
    if not 0 <= l < r <= 1 or not 0 <= t < b <= 1:
        raise ValueError('Invalid annotation')
    side = max(1, min(w, h, round(1.48 * max(w * (r-l), h * (b-t)))))
    x = max(0, min(w-side, round((w*(l+r)-side)/2)))
    y = max(0, min(h-side, round((h*(t+b)-side)/2)))
    batch = []
    for patch in (bgr, bgr[y:y+side, x:x+side]):
        for n in (144, 64):
            small = cv2.resize(patch, (n, n), interpolation=cv2.INTER_AREA)
            rgb = cv2.cvtColor(cv2.resize(small, (224, 224)), cv2.COLOR_BGR2RGB)
            gray = cv2.cvtColor(rgb, cv2.COLOR_RGB2GRAY)
            batch.extend((rgb, cv2.cvtColor(gray, cv2.COLOR_GRAY2RGB)))
    return np.stack(batch)


def encode(model, rows, render=views, batch_size=8):
    if sha256(model.read_bytes()).hexdigest() != MODEL:
        raise ValueError('Unexpected MobileNet weights')
    options = ort.SessionOptions()
    options.enable_mem_pattern = False
    options.intra_op_num_threads = 1
    options.add_session_config_entry('session.disable_cpu_ep_fallback', '1')
    options.add_free_dimension_override_by_name('batch_size', batch_size)
    net = ort.InferenceSession(str(model), options, providers=['DmlExecutionProvider'])
    if net.get_providers()[0] != 'DmlExecutionProvider':
        raise RuntimeError('DirectML required')
    features = []
    cv2.setNumThreads(1)
    with ThreadPoolExecutor(6) as pool:
        batches = (v for start in range(0, len(rows), 64) for v in pool.map(render, rows[start:start+64]))
        for i, batch in enumerate(batches, 1):
            if batch.shape != (batch_size, 224, 224, 3):
                raise ValueError('Bad batch shape')
            values = ((batch/255. - [.485, .456, .406]) / [.229, .224, .225]).astype(np.float32)
            features.append(net.run(['logits'], {'pixel_values': values.transpose(0,3,1,2)})[0])
            if i % 100 == 0:
                print(i, 'photos on DirectML', flush=True)
    return np.stack(features)


def fit(x, y):
    # Ridge regression with an unpenalized intercept. Keep the two decisions independent.
    x = x.astype(np.float64)
    center = x.mean(axis=0)
    x -= center
    weight = np.linalg.solve(x.T @ x / len(x) + np.eye(1000), x.T @ y / len(x))
    return np.vstack((weight, y.mean(axis=0) - center @ weight)).T


def write_header(path, weights):
    lines = ['#pragma once', '', '// Open Images training split. See training/ordinary.py.']
    for name, row in zip(('food', 'garment'), weights, strict=True):
        scale = np.max(np.abs(row)) / 32760
        values = np.rint(row / scale).astype(np.int16)
        lines.append(f'static const float sv_{name}_scale = {scale:.9e}f;')
        lines.append(f'static const short sv_{name}[1001] = {{')
        for k in range(0, len(row), 16):
            lines.append('    ' + ', '.join(map(str, values[k:k+16])) + ',')
        lines.append('};')
    path.write_text('\n'.join(lines)+'\n', encoding='ascii', newline='\n')


def train(rows, features, out):
    if features.shape != (len(rows), 8, 1000) or not np.isfinite(features).all():
        raise ValueError('Bad feature matrix')
    labels = np.array([[r['name'] in FOOD, r['name'] in GARMENTS] for r in rows], dtype=float)
    x = features.reshape(-1, 1000)
    y = labels.repeat(8, axis=0)
    weights = fit(x, y)
    print('Training photos', len(rows), 'views', len(x), 'positive photos', labels.sum(axis=0))
    write_header(out, weights)


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('model', type=Path)
    parser.add_argument('header', type=Path)
    args = parser.parse_args()
    rows = records()
    train(rows, encode(args.model, rows), args.header)
