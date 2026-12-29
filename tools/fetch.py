"""Fetch only pinned builds and models. No package install or training data."""
from argparse import ArgumentParser
import hashlib
from pathlib import Path
import shutil
import tarfile
import time
from urllib.request import urlopen
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
HF = "https://huggingface.co/"
NUGET = "https://api.nuget.org/v3-flatcontainer/"
MODELS = {
    "blood.onnx": (
        None, "031b290c77e410fd1a0030d8c7e00045f9e7cc4a886552429f8a86fa63f6c013",
    ),
    "hot.onnx": (
        HF + "Perfectfox256/hotscreen-detection-models/resolve/8134f9ea866820684cdb9f022a5ce3d306bed0a2/yolo-07-2025/hs-real-anime-y11n-640-fp32.onnx",
        "fecf08b62cf091df6b46222e163ac1721570d5f0a9cffa93591e5bb46f61bccf",
    ),
    "text.onnx": (
        HF + "PaddlePaddle/PP-OCRv5_mobile_det_onnx/resolve/e6f4fa85f00e168c862bc462aebca69eef9b3d3d/inference.onnx",
        "a431985659dc921974177a95adcfbb90fd9e51989a5e04d70d0b75f597b6e61d",
    ),
    "read.onnx": (
        HF + "PaddlePaddle/cyrillic_PP-OCRv5_mobile_rec_onnx/resolve/2cef88145434beb8afa9dd82d77d799eb1ad7b29/inference.onnx",
        "5371ee1ddaa7983cc62d0818d99e982b6804638c85e4f960d59a574094e172e5",
    ),
    "scene.onnx": (
        HF + "OwenElliott/image-safety-classifier-xs/resolve/2b33625727f94d117e9896bec2521d8fa030caa2/onnx/image-safety-classifier-xs.onnx",
        "8c28c49d9075f3ad15ebdc2961f02d5b3f99be944815b848b49c9f0e6f3fb689",
    ),
    "big.onnx": (
        HF + "kinkyrvn/nevermore/resolve/4073646a040264b7a9dd14d973d90d2aa03fdbee/det_v2_big/det_v2_big_640x384.onnx",
        "3e01e90f79bc2044d254d9c2c0484a4b2226adcb45255de6951354173465f66b",
    ),
    "rating.onnx": (
        HF + "deepghs/anime_rating/resolve/46be80bfe01a415efa5aa7c025528cac82a8b88a/mobilenetv3_sce_dist/model.onnx",
        "31814ba076d65d129b89322a767d55d0669c54015134c117da3cf2717defde4e",
    ),
    "mobile.onnx": (
        HF + "onnx-community/mobilenetv3_large_100.ra_in1k/resolve/ded3e24c1c5a7972b79cf589903e00353a253217/onnx/model.onnx",
        "a88a7545cb3fbafffeb6f09140d56c88f73cebf6a892cd80cf8c5ce4f2a0293d",
    ),
}
ORT_WEB = "https://raw.githubusercontent.com/microsoft/onnxruntime/v1.31.1/"
WEB = {
    "ortweb.txt": (ORT_WEB + "LICENSE", "2f07c72751aed99790b8a4869cf2311df85a860b22ded05fa22803587a48922c"),
    "web-notices.txt": (
        ORT_WEB + "ThirdPartyNotices.txt",
        "143764b952fdb1a7c69ce653bfba74a7744d6a8a573bfb73e235fba356c83de3",
    ),
}
SDK = {
    "ort.zip": (
        NUGET + "microsoft.ml.onnxruntime.directml/1.24.4/microsoft.ml.onnxruntime.directml.1.24.4.nupkg",
        "57e9f11b73437bef7a309496135d4c1f96b1a8e9ddba60013fa27bfc1d788681",
    ),
    "dml.zip": (
        NUGET + "microsoft.ai.directml/1.15.4/microsoft.ai.directml.1.15.4.nupkg",
        "4e7cb7ddce8cf837a7a75dc029209b520ca0101470fcdf275c1f49736a3615b9",
    ),
    "obs.tar.gz": (
        "https://codeload.github.com/obsproject/obs-studio/tar.gz/refs/tags/32.1.2",
        "b4a59410cddb46d0e31df1ee13b8ec66f30862d7e980c1a8c4e3b5d16fae6053",
    ),
}


def verified(path, digest):
    if not path.is_file():
        return False
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest() == digest


def fetch(target, url, digest):
    if verified(target, digest):
        return
    if target.exists():
        raise ValueError(f"{target.name} checksum mismatch, check the existing file")
    temp = target.with_suffix(target.suffix + ".part")
    for attempt in range(5):
        try:
            with urlopen(url, timeout=90) as response, temp.open("wb") as file:
                shutil.copyfileobj(response, file)
            break
        except OSError:
            if attempt == 4:
                raise
            time.sleep(2**attempt)
    if not verified(temp, digest):
        raise ValueError(f"{target.name} checksum mismatch")
    temp.replace(target)


if __name__ == "__main__":
    parser = ArgumentParser()
    parser.add_argument("--target", choices=["all", "chrome", "obs", "models"], default="all")
    parser.add_argument("--dir", type=Path, default=ROOT / ".deps")
    args = parser.parse_args()
    args.dir.mkdir(parents=True, exist_ok=True)
    manifest = MODELS.copy()
    if args.target in ("chrome", "all"):
        manifest.update(WEB)
    if args.target in ("obs", "all"):
        manifest.update(SDK)
    for name, spec in manifest.items():
        target = args.dir / name
        if spec[0] is None:
            source = ROOT / "models" / name
            if not verified(source, spec[1]):
                raise ValueError(f"{name} checksum mismatch")
            if source.resolve() != target.resolve():
                shutil.copyfile(source, target)
        else:
            fetch(target, *spec)
        if name.endswith(".zip"):
            with ZipFile(target) as package:
                package.extractall(args.dir / target.stem)
        elif name.endswith(".tar.gz"):
            with tarfile.open(target) as package:
                package.extractall(args.dir, filter="data")
        print(name, "verified")
