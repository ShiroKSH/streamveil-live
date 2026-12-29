"""Make both installable archives from clean build directories."""
from argparse import ArgumentParser
import hashlib
import json
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo
from fetch import MODELS, ROOT, verified


def build(root, expected, target, prefix=""):
    files = {path.relative_to(root).as_posix() for path in root.rglob("*") if path.is_file()}
    if files != expected:
        raise ValueError(f"Unexpected or missing files in {root}: {sorted(files ^ expected)}")
    with ZipFile(target, "w", compression=ZIP_DEFLATED, compresslevel=6) as archive:
        for name in sorted(files):
            path = root / name
            if path.resolve() != root.resolve() / name or not path.stat().st_size:
                raise ValueError(f"Invalid release file {name}")
            if path.name in MODELS and not verified(path, MODELS[path.name][1]):
                raise ValueError(f"Unexpected model {name}")
            info = ZipInfo(prefix + name)
            info.compress_type = ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            archive.writestr(info, path.read_bytes(), compresslevel=6)
    with ZipFile(target) as archive:
        if archive.testzip() is not None:
            raise OSError("Corrupt ZIP archive")
    with target.open("rb") as file:
        sha = hashlib.file_digest(file, "sha256").hexdigest()
    print(target.name, target.stat().st_size, sha)
    return f"{sha}  {target.name}\n"


if __name__ == "__main__":
    parser = ArgumentParser()
    parser.add_argument("--obs", type=Path, default=ROOT / "dist" / "streamveil")
    parser.add_argument("--chrome", type=Path, default=ROOT / "dist" / "chrome")
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    version = json.loads((ROOT / "package.json").read_text(encoding="utf-8"))["version"]
    if version != json.loads((args.chrome / "manifest.json").read_text(encoding="utf-8"))["version"]:
        raise ValueError("Versions differ")
    base = args.out / f"StreamVeil-{version}"
    common = {"licenses/LICENSE", "licenses/NOTICE.md", "licenses/Apache-2.0.txt",
              "licenses/DeepGHS-MIT.txt", "licenses/Scene-MIT.txt", "licenses/TorchVision-BSD.txt"}
    obs = common | {"data/" + name for name in MODELS} | {
        "bin/64bit/streamveil.dll", "data/veil.effect", "data/locale/ru-RU.ini", "data/locale/en-US.ini",
        "data/runtime/DirectML.dll", "data/runtime/onnxruntime.dll", "data/runtime/onnxruntime_providers_shared.dll",
        "licenses/DirectML/LICENSE.txt", "licenses/DirectML/ThirdPartyNotices.txt",
        "licenses/ONNX/LICENSE", "licenses/ONNX/ThirdPartyNotices.txt",
    }
    chrome = common | {"runtime/" + name for name in MODELS} | {
        "runtime/ort.webgpu.bundle.min.mjs", "runtime/ort-wasm-simd-threaded.asyncify.wasm", "runtime/veil.wasm",
        "licenses/ONNX-MIT.txt", "licenses/ONNX-ThirdPartyNotices.txt",
        "icons/16.png", "icons/32.png", "icons/48.png", "icons/128.png",
    }
    source = ROOT / "chrome"
    for path in source.rglob("*"):
        if path.is_file() and path.suffix in {".json", ".html", ".js", ".css"}:
            name = path.relative_to(source).as_posix()
            if path.read_bytes() != (args.chrome / name).read_bytes():
                raise ValueError(f"Rebuild extension before packaging {name}")
            chrome.add(name)
    hashes = build(args.obs, obs, base.with_name(base.name + "-OBS-Windows-x64.zip"), "streamveil/")
    hashes += build(args.chrome, chrome, base.with_name(base.name + "-Chrome.zip"))
    (args.out / "SHA256SUMS.txt").write_text(hashes, encoding="ascii", newline="\n")
