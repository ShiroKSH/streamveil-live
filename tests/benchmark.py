"""Evaluate actual plugin masking decisions on holdout views, without exporting pixels."""
from argparse import ArgumentParser
from collections import Counter
import json
from hashlib import sha256
from pathlib import Path
import re
import subprocess
from zipfile import ZipFile

import cv2
import numpy as np
import pyarrow.parquet as pq


def read(raw):
    bgr = cv2.imdecode(np.frombuffer(raw, np.uint8), 1)
    if bgr is None:
        raise ValueError('Unreadable file')
    return bgr[:, :, ::-1]


def layout(rgb, index=0):
    h, w = rgb.shape[:2]
    fraction = (1., .86, .62, .5, .76, .93)[index]
    factor = min(640 / w, 360 / h) * fraction
    w, h = max(1, round(w*factor)), max(1, round(h*factor))
    frame = np.full((384, 640, 3), 114, np.uint8)
    frame[12:372] = (20, 32, 245, 16, 215, 8)[index]
    left = (640-w)//2 if index < 2 else (640-w)*(1 if index%2 else 4)//5
    top = (384-h)//2
    frame[top:top+h, left:left+w] = cv2.resize(rgb[:, ::-1] if index%2 else rgb, (w,h))
    return frame


def image(folder, key, props):
    if not re.fullmatch('[a-f0-9]{16}', key):
        raise ValueError('Invalid photo identifier')
    raw = (folder/(key+'.jpg')).read_bytes()
    if sha256(raw).hexdigest()!=props['sha256']:
        raise ValueError('Unexpected photograph')
    return read(raw)


def animals(cache, target):
    folder = cache/'fauna'
    records = json.loads((folder/'test-verified.json').read_text(encoding='ascii'))
    keys = sorted(records, key=lambda x: sha256(x.encode()).digest())
    for key in keys:
        if records[key]['animal']==target:
            yield image(folder/'test', key, records[key])


def panels(root, cache, split, neighbor):
    # Same left panel on each run, with or without a photo in the neighboring window.
    images, masks = [np.load(root/f'{split}-{suffix}.npy', mmap_mode='r', allow_pickle=False)
                     for suffix in ('images', 'masks')]
    photos = animals(cache, 1)
    for i in np.load(cache/'clean'/f'{split}-indices.npy', allow_pickle=False):
        frame = np.full((384, 640, 3), 114, np.uint8)
        frame[12:372] = 20
        frame[96:288, :320] = images[i]
        if neighbor:
            frame[96:288, 320:] = cv2.resize(layout(next(photos)), (320, 192))
        target = np.zeros((24, 40), bool)
        target[6:18, :20] = masks[i].reshape(12, 2, 20, 2).max((1, 3))>0
        yield int(target.any()), frame, target


def views(group, args):
    root, cache, split = args.corpus, args.cache, args.split
    if group in ('blood', 'scope'):
        base = root / split if group=='blood' else cache / ('wce-'+split)
        x, y = [np.load(str(base)+'-'+s+'.npy', mmap_mode='r', allow_pickle=False) for s in ('images','masks')]
        if group=='blood':
            count = int(np.load(str(base)+'-count.npy', allow_pickle=False))
            x, y = x[:count], y[:count]
        indices = np.load(cache/'clean'/(base.name+'-indices.npy'), allow_pickle=False)
        for i in indices:
            yield int(y[i].max()>0), cv2.resize(x[i], (640,384)), y[i]>0
    elif group=='scope-player':
        pairs = np.load(cache/f'wce-{split}-ids.npy', allow_pickle=False)
        indices = np.load(cache/'clean'/f'wce-{split}-indices.npy', allow_pickle=False)
        with ZipFile(root/'blood.zip') as archive:
            for idx in indices:
                num, positive = pairs[idx]
                folder = 'bleeding/Images' if positive else 'non-bleeding/images'
                path = f'WCEBleedGen (updated)/{folder}/img- ({num}).png'
                yield int(positive), layout(read(archive.read(path))), None
    elif group in ('works', 'insets'):
        records = json.loads((cache/('works-'+split+'.json')).read_text(encoding='ascii'))
        for key, label, _ in records:
            if not str(key).isascii() or not str(key).isalnum():
                raise ValueError('Invalid work identifier')
            base = root/'manual-art' if str(key).isnumeric() else cache/'museum'
            rgb = read((base/(str(key)+'.jpg')).read_bytes())
            for index in (range(1,6) if group=='insets' else [0]):
                yield int(label), layout(rgb, index), None
    elif group=='pigs':
        with ZipFile(root/'pig.zip') as archive:
            for fn in archive.namelist():
                if fn.startswith('test/images/') and fn.endswith(('jpg','png')):
                    yield 0, layout(read(archive.read(fn))), None
    elif group in ('pets', 'art-control'):
        for batch in pq.ParquetFile(root/(group+'.parquet')).iter_batches(batch_size=16, columns=['image']):
            for r in batch.column(0).to_pylist():
                yield 0, layout(read(r['bytes'])), None
    elif group in ('animal','clothes','other'):
        records = json.loads((cache/'control.json').read_text(encoding='ascii'))
        for key, props in records.items():
            if props['kind']!=group:
                continue
            yield 0, layout(image(cache/'ordinary', key, props)), None
    elif group in ('fauna', 'neutral'):
        for rgb in animals(cache, int(group=='fauna')):
            yield 0, layout(rgb), None
    elif group in ('two-panels', 'one-panel'):
        yield from panels(root, cache, split, group=='two-panels')
    else:
        raise ValueError('Unknown group')


def cell_mask(masks):
    # Map normalized masks to the centers of the 40 by 24 annotated cells.
    x = (np.arange(40)*16 + 8)/640
    y = (np.arange(24)*16 + 8 - 12)/360
    covered = np.zeros((24, 40), bool)
    for l,t,r,b in masks:
        covered |= ((x>=l) & (x<r))[None] & ((y>=t) & (y<b))[:,None]
    return covered


def evaluate(process, group, args):
    stats = Counter()
    hits = Counter()
    for i, (target, rgb, truth) in enumerate(views(group, args)):
        process.stdin.write(cv2.cvtColor(rgb, cv2.COLOR_RGB2RGBA).tobytes())
        process.stdin.flush()
        result = json.loads(process.stdout.readline())
        masks = result['masks']
        if group in ('two-panels', 'one-panel'):
            stats['right_panel_center'] += int(any(r>.6 and l<.9 and t<.69 and b>.31
                                                    for l,t,r,b in masks))
        stats['positive' if target else 'negative'] += 1
        if masks:
            stats['tp' if target else 'fp'] += 1
            if [0,0,1,1] in masks:
                stats['full'] += 1
            if not target:
                hits[','.join(str(h[0]) for h in result['hits']) or 'none'] += 1
        if target and truth is not None:
            covered = cell_mask(masks)
            stats['target_cells'] += int(truth.sum())
            stats['covered_cells'] += int((truth & covered).sum())
            stats['target_hit'] += int((truth & covered).any())
        if args.limit and i+1>=args.limit:
            break
    if not stats['positive'] and not stats['negative']:
        raise ValueError('Empty evaluation set')
    if stats['target_cells']:
        stats['coverage'] = round(stats['covered_cells']/stats['target_cells'], 5)
    print(group, dict(stats), 'candidates on controls', hits.most_common(5), flush=True)
    return dict(stats)


def main(args):
    cv2.setNumThreads(1)
    reports = {}
    cmd = [args.probe, args.data, '1280', '720', '0.28', '0', '250', '1', str(args.categories)]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
        for group in args.groups:
            reports[group] = evaluate(process, group, args)
        process.stdin.close()
        if process.wait():
            raise OSError('Probe failed')
    if args.report:
        args.report.write_text(json.dumps(reports, indent=2)+'\n', encoding='ascii')


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('groups', nargs='+')
    parser.add_argument('--probe', type=Path, default=Path('build/Release/probe.exe'))
    parser.add_argument('--data', type=Path, default=Path('dist/streamveil/data'))
    parser.add_argument('--categories', type=int, default=1983)
    parser.add_argument('--split', choices=['val','test'], default='test')
    parser.add_argument('--limit', type=int)
    parser.add_argument('--report', type=Path)
    main(parser.parse_args())
