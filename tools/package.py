"""Make both installable archives from clean build directories."""
from argparse import ArgumentParser
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory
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


def chrome_setup(archive, icon, version):
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise ValueError("Invalid version")
    compiler = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    target = archive.with_name(archive.stem + "-Setup.exe")
    with archive.open("rb") as file:
        digest = hashlib.file_digest(file, "sha256").hexdigest()
    with TemporaryDirectory() as tmp:
        path = Path(tmp)
        png = icon.read_bytes()
        ico = path / "app.ico"
        ico.write_bytes(struct.pack("<HHHBBBBHHII", 0, 1, 1, 128, 128, 0, 0, 1, 32, len(png), 22) + png)
        meta = path / "Version.cs"
        meta.write_text(f'''using System.Reflection;
[assembly: AssemblyTitle("StreamVeil Live")]
[assembly: AssemblyProduct("StreamVeil Live")]
[assembly: AssemblyCompany("ShiroKSH")]
[assembly: AssemblyVersion("{version}.0")]
static class Package {{
    internal const string Version = "{version}";
    internal const string Digest = "{digest}";
}}''', encoding="ascii")
        subprocess.run([compiler, "/nologo", "/target:winexe", "/platform:x64", "/optimize+", "/debug-",
                        "/codepage:65001", "/r:System.IO.Compression.dll", "/r:System.Windows.Forms.dll",
                        "/r:System.Drawing.dll", f"/resource:{archive},chrome.zip", f"/win32icon:{ico}",
                        f"/out:{target}", ROOT / "tools/ChromeSetup.cs", meta], check=True)
    with target.open("rb") as file:
        sha = hashlib.file_digest(file, "sha256").hexdigest()
    print(target.name, target.stat().st_size, sha)
    return f"{sha}  {target.name}\n"


if __name__ == "__main__":
    parser = ArgumentParser()
    parser.add_argument("--obs", type=Path, default=ROOT / "dist" / "streamveil")
    parser.add_argument("--chrome", type=Path, default=ROOT / "dist" / "chrome")
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    parser.add_argument("--setup", action="store_true", help="Build the Windows x64 Chrome setup assistant")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    version = json.loads((ROOT / "package.json").read_text(encoding="utf-8"))["version"]
    if version != json.loads((args.chrome / "manifest.json").read_text(encoding="utf-8"))["version"]:
        raise ValueError("Versions differ")
    base = args.out / f"StreamVeil-Live-{version}"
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
    archive = base.with_name(base.name + "-Chrome.zip")
    hashes += build(args.chrome, chrome, archive)
    if args.setup:
        hashes += chrome_setup(archive, args.chrome / "icons/128.png", version)
    (args.out / "SHA256SUMS.txt").write_text(hashes, encoding="ascii", newline="\n")
