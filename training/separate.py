"""Keep both orientations of a near duplicate out of other splits. No image leaves this process."""
from argparse import ArgumentParser
import json
from pathlib import Path
import cv2
import numpy as np
from threadpoolctl import threadpool_limits

from blood_data import dataset


def thumbnails(data):
    small = [cv2.resize(pic, (16, 10), interpolation=cv2.INTER_AREA) for pic in data]
    return np.stack(small).astype(np.float32)


def similar(query, reference, tolerance, same=False):
    """Positive if another split contains a thumbnail within the given 8-bit RGB RMSE."""
    matrix = reference.reshape(len(reference), -1)
    size = matrix.shape[1]
    norms = (matrix*matrix).sum(1)
    matched = np.zeros(len(query), dtype=bool)
    for start in range(0, len(query), 128):
        chunk = query[start:start+128]
        for rows in (chunk, chunk[:, :, ::-1]):
            items = np.ascontiguousarray(rows.reshape(len(rows), -1))
            squared = items @ matrix.T
            squared *= -2
            squared += norms
            squared += (items*items).sum(1)[:, None]
            close = squared <= size * tolerance**2
            if same:
                for j, row in enumerate(close):
                    if (row[:start+j] & ~matched[:start+j]).any():
                        matched[start+j] = True
            else:
                matched[start:start+len(items)] |= close.any(1)
    return matched


def photos(root, cache, split):
    yield split, dataset(root, split)[0]
    yield 'wce-'+split, np.load(cache/f'wce-{split}-images.npy', mmap_mode='r', allow_pickle=False)
    if split == 'train':
        yield 'extra', np.load(root/'extra-images.npy', mmap_mode='r', allow_pickle=False)


def main(root, cache, output):
    output.mkdir(parents=True, exist_ok=True)
    cv2.setNumThreads(1)
    protected = None
    report = {}
    with threadpool_limits(limits=5):
        for split in ('test', 'val', 'train'):
            sources = list(photos(root, cache, split))
            shapes = [len(images) for name, images in sources]
            x = np.concatenate([thumbnails(images) for name, images in sources])
            conflict = similar(x, protected, 12) if protected is not None else np.zeros(len(x), bool)
            internal = np.zeros(len(x), bool)
            if split != 'test':
                eligible = x[~conflict]
                internal[~conflict] = similar(eligible, eligible, 3, same=True)
            keep = ~(conflict | internal)
            if protected is not None and similar(x[keep], protected, 12).any():
                raise RuntimeError('Cross-split near duplicate')
            # Exclude neighbors of all the original test and validation rows, including rejected copies.
            protected = x if protected is None else np.concatenate((protected, x))
            offset = 0
            for (name, images), n in zip(sources, shapes):
                rows = slice(offset, offset+n)
                indices = np.flatnonzero(keep[rows])
                np.save(output/(name+'-indices.npy'), indices, allow_pickle=False)
                report[name] = dict(input=n, held_out=int(conflict[rows].sum()),
                                    within=int(internal[rows].sum()), kept=len(indices))
                print(name, report[name], flush=True)
                offset += n
    (output/'split.json').write_text(json.dumps(report, indent=2)+'\n', encoding='ascii')


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    main(args.corpus, args.cache, args.output)
