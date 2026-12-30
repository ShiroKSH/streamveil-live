"""Learn a local context score for clothed people. Only the train partition is fitted."""
from argparse import ArgumentParser
import csv
from hashlib import sha256
import json
from pathlib import Path
from urllib.parse import urlsplit
from urllib.request import Request, urlopen

import cv2
import numpy as np

from training.ordinary import encode, photo

HERE = Path(__file__).parent
VIEWS = 16


def records():
    with (HERE/'people.csv').open(encoding='ascii') as f:
        rows = list(csv.DictReader(f))
    works = {r['id']: r for r in json.loads((HERE/'works.json').read_text(encoding='ascii'))}
    for key in (HERE/'people-art.txt').read_text(encoding='ascii').splitlines():
        work = works[key]
        fold = int(sha256(key.encode()).hexdigest()[:8], 16) % 5
        split = ['test', 'validation', 'train', 'train', 'train'][fold]
        rows.append(dict(work, split=split, kind='art', left=0, top=0, right=1, bottom=1))
    if len({r['id'] for r in rows}) != len(rows) or len({r['sha256'] for r in rows}) != len(rows):
        raise ValueError('Repeated example')
    return rows


def image(row):
    if row['kind'] == 'art':
        url = row['url']
        if urlsplit(url).netloc not in ('api.nga.gov', 'openaccess-cdn.clevelandart.org') or not url.startswith('https://'):
            raise ValueError('Unknown museum')
        request = Request(url, headers={'User-Agent': 'StreamVeil-Live (+https://github.com/ShiroKSH/streamveil-live)'})
        for attempt in range(3):
            try:
                with urlopen(request, timeout=30) as f:
                    raw = f.read(12*1024*1024+1)
                break
            except OSError:
                if attempt == 2:
                    raise
        if sha256(raw).hexdigest() != row['sha256']:
            raise ValueError('Museum image checksum mismatch')
        bgr = cv2.imdecode(np.frombuffer(raw, np.uint8), cv2.IMREAD_COLOR)
        if bgr is None:
            raise ValueError('Museum image decode failed')
        return bgr
    # The extra holdout comes from the Open Images train bucket, but is
    # excluded from fitting. Only translate the key for the download.
    bgr = photo(dict(row, split='train') if row['split'] == 'holdout' else row)
    scale = 580 / max(bgr.shape[:2])
    if scale < 1:
        bgr = cv2.resize(bgr, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA)
    jpeg = cv2.imencode('.jpg', bgr, [cv2.IMWRITE_JPEG_QUALITY, 94])[1]
    return cv2.imdecode(jpeg, cv2.IMREAD_COLOR)


def views(row, bgr):
    h, w = bgr.shape[:2]
    l, t, r, b = [float(row[k]) for k in ('left', 'top', 'right', 'bottom')]
    if not 0 <= l < r <= 1 or not 0 <= t < b <= 1:
        raise ValueError('Invalid person bounds')
    patches = [bgr]
    # A portrait player and the square context around the upper body, waist and legs.
    for fraction, reach, aspect in ((.5, 1.4, .5625), (.31, .55, 1), (.58, .54, 1), (.71, .72, 1),
                                    (.48, .94, 1), (.5, 1.35, 1.78), (.38, .82, .65)):
        ph = max(1, round(min(h, w/aspect, max((b-t)*h, (r-l)*w)*reach)))
        pw = max(1, min(w, round(ph*aspect)))
        x = max(0, min(w-pw, round(w*(l+r)/2 - pw/2)))
        y = max(0, min(h-ph, round(h*(t+(b-t)*fraction) - ph/2)))
        patches.append(bgr[y:y+ph, x:x+pw])
    batch = []
    for i, patch in enumerate(patches):
        rgb = cv2.cvtColor(patch, cv2.COLOR_BGR2RGB)
        batch.append(cv2.resize(rgb, (224, 224), interpolation=cv2.INTER_LINEAR))
        small = cv2.resize(rgb[:, ::-1], (96, 96), interpolation=cv2.INTER_AREA)
        if i % 2:
            small = cv2.blur(small, (3, 1))
        batch.append(cv2.resize(small, (224, 224)))
    return np.stack(batch)


def fit(rows, features):
    if any(r['split'] != 'train' for r in rows):
        raise ValueError('Evaluation data in training set')
    if features.shape != (len(rows), VIEWS, 1000) or not np.isfinite(features).all():
        raise ValueError('Unexpected MobileNet features')
    # Balance the photo and art controls separately. A negative score is never evidence for a mask.
    group = np.array([{'water': 1, 'art': 2}.get(r['kind'], 0) for r in rows])
    counts = np.bincount(group, minlength=3)
    if not counts.all():
        raise ValueError('Missing reference class')
    weights = (np.array([.50, .30, .20]) / counts)[group].repeat(VIEWS) / VIEWS
    target = np.where(group == 0, 1., -1.).repeat(VIEWS)
    x = features.reshape(-1, 1000)
    center = weights @ x
    gram = np.eye(1000) * .75
    rhs = np.zeros(1000)
    for start in range(0, len(x), 4096):
        sl = slice(start, start+4096)
        a = x[sl] - center
        gram += (a.T * weights[sl]) @ a
        rhs += a.T @ (weights[sl] * target[sl])
    coef = np.linalg.solve(gram, rhs)
    return np.append(coef, -center @ coef)


def write_header(path, coef):
    scale = np.max(np.abs(coef)) / 32760
    values = np.rint(coef / scale).astype(np.int16)
    lines = ['#pragma once', '', '// Local context from training/people.py.',
             f'static const float sv_people_scale = {scale:.9e}f;', 'static const short sv_people[1001] = {']
    for i in range(0, len(values), 16):
        lines.append('    ' + ', '.join(map(str, values[i:i+16])) + ',')
    lines.append('};')
    path.write_text('\n'.join(lines)+'\n', encoding='ascii', newline='\n')


def main():
    parser = ArgumentParser()
    parser.add_argument('model', type=Path)
    parser.add_argument('header', type=Path)
    args = parser.parse_args()
    train = [r for r in records() if r['split'] == 'train']
    features = encode(args.model, train, lambda r: views(r, image(r)), VIEWS)
    write_header(args.header, fit(train, features))
    print(len(train), 'sources,', len(train)*VIEWS, 'views')


if __name__ == '__main__':
    main()
