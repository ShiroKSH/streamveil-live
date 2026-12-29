"""Extra examples of animals and ordinary photos inside a cropped video player."""
from argparse import ArgumentParser
import csv
from pathlib import Path
import cv2
import h5py
import numpy as np
from encode import decode, encode, session


def annotations(path):
    photos = {}
    with path.open(encoding="ascii") as file:
        for record in csv.DictReader(line for line in file if "LabelName" in line or ",/m/068zj," in line):
            if record["IsDepiction"] == "1":
                continue
            key = record["ImageID"]
            coords = [float(record[name]) for name in ("XMin", "XMax", "YMin", "YMax")]
            photos.setdefault(key, []).append(coords)
    return photos


def window(rgb, rng):
    n = 224
    canvas = np.full((n, n, 3), rng.integers(10, 58), dtype=np.uint8)
    width = rng.integers(86, n + 1)
    left = rng.integers(0, n - width + 1)
    top = rng.integers(0, n // 4)
    h = n - top
    if rng.random() < .5:
        rgb = cv2.flip(rgb, 1)
    img = cv2.resize(rgb, (width, h))
    canvas[top:, left:left+width] = img
    for _ in range(3):
        at = (int(rng.integers(0, n)), int(rng.integers(0, n)))
        cv2.circle(canvas, at, int(rng.integers(2, 8)), (55, 55, 55), -1)
    s = int(rng.integers(64, 190))
    return cv2.resize(canvas, (s, s)), None


def animal_windows(root, boxes, rng):
    for image_id, regions in boxes.items():
        path = root / "test" / (image_id + ".jpg")
        image = decode(path.read_bytes())
        h, w = image.shape[:2]
        for _ in range(32):
            x1, x2, y1, y2 = regions[rng.integers(len(regions))]
            size = max((x2 - x1) * w, (y2 - y1) * h)
            d = max(1, round(size * rng.uniform(.72, 1.65)))
            x = max(0, min(w - d, round((x1 + x2) * w / 2 - d / 2)))
            y = max(0, min(h - d, round((y1 + y2) * h / 2 - d / 2)))
            yield window(image[y:y+d, x:x+d], rng)


def ordinary_windows(root, count, rng):
    with h5py.File(root / "train.hdf5", "r") as file:
        for image in file["images"][:count]:
            yield window(image, rng)


def main():
    parser = ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("model", type=Path)
    args = parser.parse_args()
    root = args.corpus
    rng = np.random.default_rng(433)
    boxes = annotations(root / "boxes.csv")
    if len(boxes) != 128:
        raise ValueError("Expected 128 Open Images pig photos")
    net = session(args.model)
    cv2.setNumThreads(1)
    pigs = encode(net, animal_windows(root, boxes, rng))
    other = encode(net, ordinary_windows(root, len(pigs) * 2, rng))
    np.save(root / "pig_windows.npy", pigs, allow_pickle=False)
    np.save(root / "photo_windows.npy", other, allow_pickle=False)
    print("Training windows", len(pigs), len(other))


if __name__ == "__main__":
    main()
