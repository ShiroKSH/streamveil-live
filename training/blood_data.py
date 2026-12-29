"""Build a labeled pixel cache from the pinned BloodshotNet archive."""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile
import cv2
import numpy as np

W, H, S = 320, 192, 8


def raster(raw, labels):
    bgr = cv2.imdecode(np.frombuffer(raw, np.uint8), cv2.IMREAD_COLOR | cv2.IMREAD_IGNORE_ORIENTATION)
    if bgr is None:
        raise ValueError("Invalid training image")
    h, w = bgr.shape[:2]
    scale = min(W / w, H / h)
    w, h = max(1, round(w * scale)), max(1, round(h * scale))
    x, y = (W - w) // 2, (H - h) // 2
    frame = np.full((H, W, 3), 114, np.uint8)
    frame[y:y+h, x:x+w] = cv2.resize(bgr, (w, h))[:, :, ::-1]
    mask = np.zeros((H, W), np.uint8)
    for line in labels.splitlines():
        if not line.strip():
            continue
        category, *values = map(float, line.split())
        if category != 0 or len(values) % 2:
            raise ValueError("Unexpected annotation")
        if len(values) == 4:
            cx, cy, dx, dy = values
            x0, x1, y0, y1 = cx - dx/2, cx + dx/2, cy - dy/2, cy + dy/2
            values = [x0, y0, x1, y0, x1, y1, x0, y1]
        points = np.array(values).reshape(-1, 2)
        points = np.rint(points * [w, h] + [x, y]).astype(np.int32)
        cv2.fillPoly(mask, [points], 255)
    target = mask.reshape(H//S, S, W//S, S).max(axis=(1, 3))
    return frame, target


def cache(root):
    cv2.setNumThreads(1)
    seen = set()
    with ZipFile(root / "shot.zip") as archive, ThreadPoolExecutor(6) as pool:
        # Keep test images out of the training and selection splits.
        for split in ("test", "val", "train"):
            files = sorted(n for n in archive.namelist() if n.startswith(f"images/{split}/") and n.endswith(".jpg"))
            dest = root / split
            images = np.lib.format.open_memmap(str(dest) + "-images.npy", "w+", np.uint8, (len(files), H, W, 3))
            masks = np.lib.format.open_memmap(str(dest) + "-masks.npy", "w+", np.uint8, (len(files), H//S, W//S))
            n = 0

            def convert(name):
                return raster(archive.read(name), archive.read("labels/" + name[7:-4] + ".txt"))

            for k in range(0, len(files), 128):
                for frame, mask in pool.map(convert, files[k:k+128]):
                    key = sha256(frame).digest()
                    if key in seen:
                        continue
                    seen.add(key)
                    images[n] = frame
                    masks[n] = mask
                    n += 1
            images.flush()
            masks.flush()
            np.save(str(dest) + "-count.npy", np.int32(n), allow_pickle=False)
            print(split, "files", len(files), "distinct", n, "positive", int(masks[:n].any(axis=(1, 2)).sum()), flush=True)


def dataset(root, split):
    def load(field):
        return np.load(root / f"{split}-{field}.npy", mmap_mode="c", allow_pickle=False)
    n = int(load("count"))
    return load("images")[:n], load("masks")[:n]


def background(root):
    """Unlabeled everyday scenes as weak negative examples, never evaluation data."""
    import h5py
    import json
    import pyarrow.parquet as pq
    random = np.random.default_rng(1322)
    with h5py.File(root / "train.hdf5", "r") as file:
        photos, = list(file.values())
        for offset in range(0, 100000, 250):
            batch = photos[offset:offset+250]
            for idx in random.choice(250, 16, replace=False):
                yield batch[idx]
    with ZipFile(root / "pig.zip") as archive:
        annotations = json.loads((root / "train.json").read_text(encoding="utf-8"))
        files = sorted("dev/images/" + item["file_name"] for item in annotations["images"])
        for name in random.choice(files, 600, replace=False):
            yield cv2.imdecode(np.frombuffer(archive.read(name), np.uint8), 1)[:, :, ::-1]
    for batch in pq.ParquetFile(root / "icons-00.parquet").iter_batches(batch_size=64, columns=["image"]):
        for row in batch.column(0).to_pylist():
            yield cv2.imdecode(np.frombuffer(row["bytes"], np.uint8), 1)[:, :, ::-1]


def negatives(root):
    cv2.setNumThreads(1)
    rng = np.random.default_rng(850)
    count = 9000
    frames = np.lib.format.open_memmap(root / "extra-images.npy", "w+", np.uint8, (count, H, W, 3))
    for i, image in enumerate(background(root)):
        h, w = image.shape[:2]
        scale = min(W / w, H / h)
        w, h = max(1, round(w * scale)), max(1, round(h * scale))
        x, y = (W - w) // 2, (H - h) // 2
        canvas = frames[i]
        canvas.fill(int(rng.choice([16, 20, 32, 114, 255])))
        canvas[y:y+h, x:x+w] = cv2.resize(image, (w, h))
        if i + 1 == count:
            frames.flush()
            print("Weak negatives", count, flush=True)
            return
    raise ValueError("Missing background examples")


if __name__ == "__main__":
    parser = ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("--negatives", action="store_true")
    args = parser.parse_args()
    (negatives if args.negatives else cache)(args.corpus)
