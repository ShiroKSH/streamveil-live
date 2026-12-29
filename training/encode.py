"""Extract MobileNet features locally for the auxiliary context classifier."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import time
from zipfile import ZipFile

import cv2
import numpy as np
import onnxruntime as rt
import pyarrow.parquet as pq

BATCH = 64
SIZE = 224


def decode(raw):
    image = cv2.imdecode(np.frombuffer(raw, np.uint8), cv2.IMREAD_COLOR)
    if image is None:
        raise ValueError("Unreadable image")
    return cv2.cvtColor(image, cv2.COLOR_BGR2RGB)


def pig_examples(root, split):
    labels = json.loads((root / (split + ".json")).read_text(encoding="utf-8"))
    by_image = {}
    for item in labels["annotations"]:
        by_image.setdefault(item["image_id"], []).append(item["bbox"])
    with ZipFile(root / "pig.zip") as archive:
        files = {Path(p).name: p for p in archive.namelist() if "/images/" in p}
        for item in labels["images"]:
            raw = archive.read(files[item["file_name"]])
            boxes = sorted(by_image.get(item["id"], []), key=lambda b: -b[2] * b[3])
            # Two large animals from different parts of the pen, no adjacent video split.
            yield raw, None
            if boxes:
                yield raw, boxes[0]
                if len(boxes) > 1:
                    yield raw, boxes[len(boxes) // 2]


def figures(path):
    with ZipFile(path) as archive:
        files = sorted(name for name in archive.namelist() if name.endswith(".png"))
        if len(files) != 10000:
            raise ValueError("Unexpected FBAnimeHQ shard size")
        for i, name in enumerate(files):
            # Mix full poses with square views, similar to the two context crops.
            box = None if i % 3 == 0 else (0, (i % 3 - 1) * 256, 512, 512)
            yield archive.read(name), box


def icons(path):
    for batch in pq.ParquetFile(path).iter_batches(256, columns=["image"]):
        for row in batch.column(0).to_pylist():
            yield row["bytes"], None


def photos(path):
    import h5py
    with h5py.File(path, "r") as file:
        data, = list(file.values())
        if data.shape != (100000, 180, 180, 3) or data.dtype != np.uint8:
            raise ValueError(f"Unexpected image array {data.shape} {data.dtype}")
        for offset in range(0, len(data), 256):
            for image in data[offset:offset+256]:
                yield image, None


def preprocess(sample):
    raw, box = sample
    rgb = raw if isinstance(raw, np.ndarray) else decode(raw)
    if box is not None:
        x, y, w, h = box
        side = min(round(max(w, h) * 1.65), *rgb.shape[:2])
        l = max(0, min(rgb.shape[1] - side, round(x + w * .5 - side * .5)))
        t = max(0, min(rgb.shape[0] - side, round(y + h * .5 - side * .5)))
        if side > 0:
            rgb = rgb[t:t+side, l:l+side]
    return cv2.resize(rgb, (SIZE, SIZE), interpolation=cv2.INTER_LINEAR)


def session(path):
    options = rt.SessionOptions()
    options.enable_mem_pattern = False
    options.intra_op_num_threads = 2
    options.execution_mode = rt.ExecutionMode.ORT_SEQUENTIAL
    options.add_session_config_entry("session.disable_cpu_ep_fallback", "1")
    for dim, n in zip(("batch_size", "num_channels", "height", "width"), (BATCH, 3, SIZE, SIZE)):
        options.add_free_dimension_override_by_name(dim, n)
    net = rt.InferenceSession(str(path), options, providers=["DmlExecutionProvider"])
    if "DmlExecutionProvider" not in net.get_providers():
        raise RuntimeError("DirectML required for training feature extraction")
    return net


def encode(net, samples):
    from itertools import islice
    values = np.empty((BATCH, 3, SIZE, SIZE), np.float32)
    mean = np.array([.485, .456, .406], dtype=np.float32)[None, :, None, None]
    std = np.array([.229, .224, .225], dtype=np.float32)[None, :, None, None]
    features = []
    total = 0
    start = time.monotonic()
    with ThreadPoolExecutor(max_workers=4) as pool:
        while batch := list(islice(samples, BATCH)):
            for idx, image in enumerate(pool.map(preprocess, batch)):
                values[idx] = image.transpose(2, 0, 1)
            values[len(batch):] = 0
            values /= 255
            values -= mean
            values /= std
            out, = net.run(None, {"pixel_values": values})
            features.append(out[:len(batch)].copy())
            total += len(batch)
            if total % 4096 == 0:
                print(total, round(total / (time.monotonic() - start)), "samples/s", flush=True)
    return np.concatenate(features)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("parts", nargs="+")
    args = parser.parse_args()
    cv2.setNumThreads(1)
    net = session(args.model)
    for name in args.parts:
        if name in ("train", "val", "test"):
            source = pig_examples(args.corpus, name)
        elif name == "photos":
            source = photos(args.corpus / "train.hdf5")
        elif name.startswith("figures-") and name[8:].isdecimal():
            source = figures(args.corpus / f"{name}.zip")
        elif name.startswith("icons-") and name[6:].isdecimal():
            source = icons(args.corpus / f"{name}.parquet")
        else:
            raise ValueError("Unexpected corpus part")
        print(name, flush=True)
        items = encode(net, source)
        if not np.isfinite(items).all():
            raise ValueError("Invalid features")
        np.save(args.corpus / f"{name}.npy", items, allow_pickle=False)
        print(name, items.shape, flush=True)


if __name__ == "__main__":
    main()
