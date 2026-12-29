"""Learn a weakly supervised score for two detectors agreeing on one location.

The public-domain artwork label belongs to the whole work. These are not
ground-truth boxes or an adult photography benchmark.
"""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
import json
from zipfile import ZipFile

import cv2
import numpy as np
import onnxruntime as rt
from scipy.optimize import minimize
from scipy.special import expit

# Nevermore, HotScreen output indices. The second model has no nipple label.
PAIRS = [(2, 7), (7, 11), (9, 3), (11, 5), (11, 12)]
COVERED = {2: 3, 7: 8, 9: 10, 11: 12}


def session(path):
    opts = rt.SessionOptions()
    opts.enable_mem_pattern = False
    opts.intra_op_num_threads = 1
    opts.add_session_config_entry("session.disable_cpu_ep_fallback", "1")
    return rt.InferenceSession(str(path), opts, providers=["DmlExecutionProvider"])


def proposals(net, image):
    tensor = np.ascontiguousarray(image.transpose(2, 0, 1)[None], dtype=np.float32) / 255
    output = net.run(None, {"images": tensor})[0][0].T
    output[:, 1] -= (image.shape[0] - 384) // 2
    return output


def match(a, b):
    # IoU in the 640 x 384 preview, evaluated before nonmaximum suppression.
    lo = np.maximum(a[None, :2] - a[None, 2:4] * .5, b[:, :2] - b[:, 2:4] * .5)
    hi = np.minimum(a[None, :2] + a[None, 2:4] * .5, b[:, :2] + b[:, 2:4] * .5)
    overlap = np.prod((hi - lo).clip(min=0), axis=1)
    return overlap / (a[2] * a[3] + b[:, 2] * b[:, 3] - overlap).clip(min=1)


def features(first, second, rgb):
    a = proposals(first, rgb)
    b = proposals(second, np.pad(rgb, ((128, 128), (0, 0), (0, 0)), constant_values=114))
    for primary, reference in PAIRS:
        pa, pb = a[:, primary + 4], b[:, reference + 4]
        keep = pb >= .015
        if not keep.any() or pa.max() < .015:
            continue
        selected = np.flatnonzero(pa >= .015)
        # One proposal per label per image prevents a dense group dominating a fit.
        best = None
        for anchor in selected:
            agreement = match(a[anchor], b[keep])
            other = pb[keep]
            k = (agreement * other).argmax()
            p, q, iou = pa[anchor], other[k], agreement[k]
            if iou < .15:
                continue
            weight = p * q * iou
            if best is None or weight > best[0]:
                x, y = a[anchor, :2]
                dx = np.abs(a[:, 0] - x) / np.maximum(a[:, 2], 1)
                dy = np.abs(a[:, 1] - y) / np.maximum(a[:, 3], 1)
                person = a[(dx <= .6) & (dy <= .6), 4].max(initial=0)
                garment = a[(dx <= .6) & (dy <= .6), 4 + COVERED[primary]].max(initial=0)
                best = (weight, primary, p, q, iou, person, garment)
        if best:
            yield best[1:]


def views(image, count):
    h, w = image.shape[:2]
    for i, size in enumerate([1., .86, .62, .5, .76, .93][:count]):
        scale = min(640 / w, 360 / h) * size
        iw, ih = max(1, round(w * scale)), max(1, round(h * scale))
        frame = np.full((384, 640, 3), 114, np.uint8)
        frame[12:372] = [20, 32, 245, 16, 215, 8][i]
        x, y = (640 - iw) // 2, (384 - ih) // 2
        if i >= 2:
            x = (640 - iw) * (1 if i % 2 else 4) // 5
        frame[y:y+ih, x:x+iw] = cv2.resize(image[:, ::-1] if i % 2 else image, (iw, ih))
        yield frame


def process(root, models, records):
    cv2.setNumThreads(1)
    first, second = session(models / "big.onnx"), session(models / "hot.onnx")
    cache = root / "pairs"
    cache.mkdir(exist_ok=True)

    def decode(raw):
        return cv2.imdecode(np.frombuffer(raw, np.uint8), 1)[:, :, ::-1]

    def collect(key, label, load, count):
        path = cache / (key + ".json")
        if path.is_file():
            return
        rows = [list(features(first, second, frame)) for frame in views(load(), count)]
        path.write_text(json.dumps([label, rows], default=float), encoding="utf-8")

    for item in records:
        raw = (root / "manual-art" / f"{item['id']}.jpg").read_bytes()
        if sha256(raw).hexdigest() != item["sha256"]:
            raise ValueError(f"Image hash mismatch for {item['id']}")
        collect(str(item["id"]), item["class"], lambda: decode(raw), 6)
    print("Museum works", len(records), flush=True)

    import h5py
    import pyarrow.parquet as pq
    with h5py.File(root / "train.hdf5", "r") as file:
        photos, = list(file.values())
        for i in range(11000, 14000):
            collect(f"photos-{i}", 0, lambda: photos[i], 1)
    with ZipFile(root / "pig.zip") as archive:
        annotations = json.loads((root / "train.json").read_text(encoding="utf-8"))
        for item in annotations["images"][::5]:
            name = item["file_name"]
            collect("farm-" + Path(name).stem, 0, lambda: decode(archive.read("dev/images/" + name)), 1)
    dataset = pq.ParquetFile(root / "icons-00.parquet")
    for j, batch in enumerate(dataset.iter_batches(batch_size=64, columns=["image"])):
        if j < 32 or j >= 64:
            continue
        for i, row in enumerate(batch.column(0).to_pylist()):
            collect(f"icons-{64*j+i}", 0, lambda: decode(row["bytes"]), 1)


def vector(p, q, iou, person, covered):
    return [p, q, iou, min(p, q), q * iou, person, -covered]


def fit(root, records, output):
    rows = []
    ids = {str(record["id"]) for record in records}
    for path in sorted((root / "pairs").glob("*.json")):
        if path.stem.isnumeric() and path.stem not in ids:
            continue
        target, views = json.loads(path.read_text(encoding="utf-8"))
        split = int(sha256(path.stem.encode()).hexdigest()[:8], 16) % 5
        for view in views:
            for label, *raw in view:
                rows.append([split, target, label, *vector(*raw)])
    values = np.asarray(rows)
    train = values[:, 0] != 0
    x, y = values[:, 3:], values[:, 1].astype(int)
    # More evidence of a matching region must not lower its confidence.
    inputs = np.column_stack((x, np.ones(len(x))))
    sample = y[train]
    scale = .5 * len(sample) / np.bincount(sample)[sample]

    def objective(w):
        z = inputs[train] @ w
        loss = np.sum(scale * (np.logaddexp(0., z) - sample*z)) + .25 * (w[:-1] @ w[:-1])
        grad = inputs[train].T @ (scale * (expit(z) - sample)) + np.r_[.5*w[:-1], 0.]
        return loss, grad

    result = minimize(objective, np.zeros(8), jac=True, method="L-BFGS-B",
                      bounds=[(0, None)]*7 + [(None, None)])
    if not result.success:
        raise ValueError(result.message)
    print("Candidates", len(y), "fit", np.bincount(y[train]), "held out", np.bincount(y[~train]))
    weights = result.x
    print("Coefficients", weights)
    if output:
        data = ", ".join(f"{weight:.9f}f" for weight in weights)
        output.write_text("#pragma once\n\nstatic const float sv_exposure[8] = {" + data + "};\n",
                          encoding="ascii", newline="\n")
    scores = inputs @ weights
    for k in (0, 1):
        for split in (train, ~train):
            group = (y == k) & split
            hits = group & (x[:, 0] < .28) & (x[:, 0] >= .03) & (x[:, 1] >= .10) & (x[:, 2] >= .25)
            print("Weak label", k, "candidates", group.sum(), "threshold counts",
                  [int(np.sum(hits & (scores >= t))) for t in (-1, 0, .5, 1, 1.5, 2)])


if __name__ == "__main__":
    parser = ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("--models", type=Path)
    parser.add_argument("--manifest", type=Path, default=Path(__file__).with_name("art.json"))
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    items = json.loads(args.manifest.read_text(encoding="utf-8"))
    if args.models:
        process(args.corpus, args.models, items)
    fit(args.corpus, items, args.out)
