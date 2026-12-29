"""Cache square context crops, never for distribution. Split paired views by source first."""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import json
from pathlib import Path
import cv2
import numpy as np
from scipy.spatial.distance import cdist

from encode import pig_examples, icons, photos, preprocess, decode

SIDE = 128
ART = 224


def controls(root, dest):
    cv2.setNumThreads(1)
    def resized(sample):
        return cv2.resize(preprocess(sample), (SIDE, SIDE), interpolation=cv2.INTER_AREA)

    def convert(name, source, maximum):
        import itertools
        images = np.lib.format.open_memmap(dest / (name+'.npy'), 'w+', np.uint8, (maximum, SIDE, SIDE, 3))
        count = 0
        with ThreadPoolExecutor(4) as pool:
            while batch := list(itertools.islice(source, 128)):
                if name == 'ordinary':
                    frames = [cv2.resize(x[0], (SIDE, SIDE), interpolation=cv2.INTER_AREA) for x in batch]
                else:
                    frames = list(pool.map(resized, batch))
                images[count:count+len(batch)] = frames
                count += len(batch)
        images.flush()
        print(name, count, flush=True)
        return count
    totals = {
        'ordinary': convert('ordinary', photos(root/'train.hdf5'), 100000),
        'icons': convert('icons', icons(root/'icons-00.parquet'), 7693),
        'farm': convert('farm', pig_examples(root, 'train'), 7293),
    }
    (dest/'sources.json').write_text(json.dumps(totals), encoding='ascii')


def art_records(root, cache, manifest):
    previous = json.loads((Path(__file__).with_name('art.json')).read_text(encoding='ascii'))
    new = json.loads(manifest.read_text(encoding='ascii'))
    for item in previous+new:
        key = str(item['id'])
        if not key.isascii() or not key.isalnum():
            raise ValueError('Invalid work identifier')
        path = (root/'manual-art' if key.isnumeric() else cache/'museum')/(key+'.jpg')
        raw = path.read_bytes()
        if sha256(raw).hexdigest() != item['sha256']:
            raise ValueError(f'Unexpected file {key}')
        part = int(sha256(key.encode()).hexdigest()[:8], 16)
        # Keep the older test split exactly. New sources have independent validation and test groups.
        split = 'test' if part%5==0 else ('val' if part%5==1 else 'train')
        yield key, item['class'], split, decode(raw)


def museum(root, dest, manifest):
    cv2.setNumThreads(1)
    records, thumbs, frames = [], [], []
    for key, target, split, rgb in art_records(root, dest, manifest):
        gray = cv2.cvtColor(rgb, cv2.COLOR_RGB2GRAY)
        thumbs.append(cv2.resize(gray, (20, 20), interpolation=cv2.INTER_AREA).astype(float))
        frames.append(cv2.resize(rgb, (ART, ART), interpolation=cv2.INTER_AREA))
        records.append((key, target, split))
    values = np.stack(thumbs)
    n = len(records)
    scores = np.minimum(cdist(values.reshape(n, -1), values.reshape(n, -1), 'correlation'),
                        cdist(values.reshape(n, -1), values[:, :, ::-1].reshape(n, -1), 'correlation'))
    # Give evaluation priority across near-duplicate engravings and mirrored prints.
    keep = []
    for fold in ('test', 'val', 'train'):
        selected = []
        for i, (_, _, split) in enumerate(records):
            if split != fold or (keep and scores[i, keep].min() < .045):
                continue
            keep.append(i)
            selected.append(i)
        items = [records[i] for i in selected]
        print(fold, len(items), 'labelled', sum(x[1] for x in items), flush=True)
        (dest / ('works-'+fold+'.json')).write_text(json.dumps(items), encoding='ascii')
        np.save(dest / ('works-'+fold+'.npy'), np.stack([frames[i] for i in selected]), allow_pickle=False)
    print('Dropped', n-len(keep), flush=True)


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('--manifest', type=Path)
    args = parser.parse_args()
    args.cache.mkdir(parents=True, exist_ok=True)
    if args.manifest:
        museum(args.corpus, args.cache, args.manifest)
    else:
        controls(args.corpus, args.cache)
