"""Download the training inputs for the blood and exposure models, never for a normal build."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import time
from urllib.parse import urlparse
from urllib.request import urlopen

from tools.fetch import fetch, verified, ROOT, MODELS

FILES = {
    "read.onnx": MODELS["read.onnx"],
    "initial.pth": (
        "https://download.pytorch.org/models/mobilenet_v3_small-047dcff4.pth",
        "047dcff4addef86ea5bc2eff13c9614dc11f47ab1160d0a71a25e7db994f4e1f",
    ),
    "shot.zip": (
        "https://huggingface.co/datasets/petre-bit/BloodshotNet-Dataset/resolve/"
        "509fc2c32e3d36dd4c2d66c0719dfc28a1b9b819/BloodshotNet-Dataset.zip",
        "ca31b4c9eba745d6b319326a822a6e3ef876e12ca443351ce2d1a7a46987f279",
    ),
    "read-inference.yml": (
        "https://huggingface.co/PaddlePaddle/cyrillic_PP-OCRv5_mobile_rec_onnx/resolve/"
        "2cef88145434beb8afa9dd82d77d799eb1ad7b29/inference.yml",
        "5c76cc91fa98410178a09f498db10050d0ec1634a660053d3005ab7be581f501",
    ),
}


def get_art(record, root, check):
    key, digest = int(record["id"]), record["sha256"]
    path = root / f"{key}.jpg"
    if verified(path, digest):
        return
    if check:
        raise ValueError(f"Missing work or changed digest for {key}")
    time.sleep(2)
    with urlopen(f"https://collectionapi.metmuseum.org/public/collection/v1/objects/{key}", timeout=30) as data:
        info = json.load(data)
    image = info["primaryImageSmall"]
    url = urlparse(image)
    if not info["isPublicDomain"] or url.scheme != "https" or url.hostname != "images.metmuseum.org":
        raise ValueError(f"Unexpected rights or URL for {key}")
    with urlopen(image, timeout=30) as source:
        payload = source.read(32 * 1024 * 1024)
    if sha256(payload).hexdigest() != digest:
        raise ValueError(f"Museum image changed for {key}")
    path.write_bytes(payload)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    base = args.corpus.resolve()
    folder = base / "manual-art"
    folder.mkdir(parents=True, exist_ok=True)
    old = json.loads((ROOT / "training/sources.json").read_text(encoding="utf-8"))
    for name in ("train.hdf5", "train.json", "icons-00.parquet", "pig.zip"):
        FILES[name] = old[name]
    for name, (url, digest) in FILES.items():
        dest = base / name
        if not args.verify_only:
            fetch(dest, url, digest)
        if not verified(dest, digest):
            raise ValueError(f"Missing or changed file {name}")
        print(name, "verified", flush=True)
    records = json.loads((ROOT / "training/art.json").read_text(encoding="utf-8"))
    for item in records:
        get_art(item, folder, args.verify_only)
    print(len(records), "works verified")
