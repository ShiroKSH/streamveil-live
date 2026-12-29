"""Build separate WCEbleedGen folds with numeric blocks and a thumbnail duplicate guard."""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile

import cv2
import numpy as np
from scipy.spatial import cKDTree

if __package__:
    from .blood_data import W, H, S
else:
    from blood_data import W, H, S

ARCHIVE = '3e776583ea6dadc4b8a596ba0aeaccb778a21f2179371cc7e8e2725df116bacb'


def folds(root, dest):
    path = root / 'blood.zip'
    if sha256(path.read_bytes()).hexdigest() != ARCHIVE:
        raise ValueError('Different WCEbleedGen archive')
    cv2.setNumThreads(1)
    records, thumbs, seen = [], [], set()
    with ZipFile(path) as archive:
        def load(name, mode):
            data = archive.read('WCEBleedGen (updated)/' + name)
            return cv2.imdecode(np.frombuffer(data, np.uint8), mode)

        for k in range(1, 1310):
            for positive in (0, 1):
                prefix = 'bleeding/Images' if positive else 'non-bleeding/images'
                image = load(f'{prefix}/img- ({k}).png', 1)
                label = load(f'bleeding/Annotations/ann- ({k}).png', 0) if positive else None
                if positive and not label.any():
                    continue
                key = sha256(image).digest()
                if key in seen:
                    continue
                seen.add(key)
                thumbs.append(cv2.resize(image, (12, 12), interpolation=cv2.INTER_AREA).flatten())
                x = np.full((H, W, 3), 114, np.uint8)
                y = np.zeros((H, W), np.uint8)
                left = (W - H)//2
                x[:, left:left+H] = cv2.resize(image, (H, H))[:, :, ::-1]
                if positive:
                    y[:, left:left+H] = cv2.resize(label, (H, H), interpolation=cv2.INTER_NEAREST)
                mask = y.reshape(H//S, S, W//S, S).max(axis=(1, 3))
                if (mask.max() == 255) != positive:
                    raise ValueError('Unexpected label')
                records.append(((k-1)//50, x, mask, k, positive))

    # Blocks are a proxy. The archive has no reliable patient identifier.
    partitions = {'test': {2, 9, 15, 23}, 'val': {5, 12, 18, 25}}
    partitions['train'] = set(range(27)) - partitions['test'] - partitions['val']
    thumbnails = np.array(thumbs, dtype=np.float32)
    protected = []
    for split, blocks in partitions.items():
        idx = np.array([i for i, row in enumerate(records) if row[0] in blocks])
        if protected:
            distance = cKDTree(thumbnails[protected]).query(thumbnails[idx], k=1)[0]
            idx = idx[distance > 6 * np.sqrt(thumbnails.shape[1])]
        protected.extend(idx)
        images = np.stack([records[i][1] for i in idx])
        masks = np.stack([records[i][2] for i in idx])
        ids = np.asarray([records[i][3:] for i in idx], dtype=np.int32)
        np.save(dest / f'wce-{split}-ids.npy', ids, allow_pickle=False)
        print(split, 'clinical examples', len(idx), 'positive', masks.any(axis=(1, 2)).sum(), flush=True)
        yield split, (images, masks)


if __name__ == '__main__':
    from argparse import ArgumentParser
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('cache', type=Path)
    args = parser.parse_args()
    args.cache.mkdir(parents=True, exist_ok=True)
    for part, pair in folds(args.corpus, args.cache):
        for kind, array in zip(('images', 'masks'), pair):
            np.save(args.cache / f'wce-{part}-{kind}.npy', array, allow_pickle=False)
