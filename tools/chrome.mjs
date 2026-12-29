import {execFileSync} from "node:child_process";
import {mkdirSync, cpSync, copyFileSync, readFileSync, writeFileSync} from "node:fs";
import {join, resolve} from "node:path";
import {icon} from "./icons.mjs";

const root = resolve(import.meta.dirname, "..");
const deps = resolve(process.env.SV_DEPS ?? join(root, ".deps"));
const out = resolve(process.env.SV_EXTENSION ?? join(root, "dist", "chrome"));
const runtime = join(out, "runtime");
const licenses = join(out, "licenses");
for (const path of [runtime, licenses, join(out, "icons")]) mkdirSync(path, {recursive: true});
cpSync(join(root, "chrome"), out, {recursive: true});
for (const size of [16, 32, 48, 128]) writeFileSync(join(out, "icons", size + ".png"), icon(size));
const wasm = join(runtime, "veil.wasm");
execFileSync(process.env.ZIG ?? "zig", [
  "cc", "-target", "wasm32-freestanding", "-O3", "-nostdlib", "-mbulk-memory", "-fvisibility=hidden",
  "-Wl,--no-entry", "-Wl,--export-dynamic", "-Wl,--export-memory", "-Wl,--strip-all",
  "core/veil.c", "core/media.c", "core/mirror.c", "core/blood.c", "core/exposure.c",
  "core/privacy.c", "core/header.c", "core/qr.c", "core/sensitive.c", "core/web.c", "-o", wasm
], {stdio: "inherit", cwd: root});
const module = new WebAssembly.Module(readFileSync(wasm));
if (WebAssembly.Module.imports(module).length) throw new Error("Unexpected native import");
for (const name of ["big.onnx", "mobile.onnx", "rating.onnx", "scene.onnx",
                    "hot.onnx", "blood.onnx", "text.onnx", "read.onnx"])
  copyFileSync(join(deps, name), join(runtime, name));
for (const name of ["ort.webgpu.bundle.min.mjs", "ort-wasm-simd-threaded.asyncify.wasm"])
  copyFileSync(join(root, "node_modules/onnxruntime-web/dist", name), join(runtime, name));
for (const name of ["LICENSE", "NOTICE.md"]) copyFileSync(join(root, name), join(licenses, name));
for (const name of ["Apache-2.0.txt", "DeepGHS-MIT.txt", "Scene-MIT.txt", "TorchVision-BSD.txt"])
  copyFileSync(join(root, "licenses", name), join(licenses, name));
copyFileSync(join(deps, "ortweb.txt"), join(licenses, "ONNX-MIT.txt"));
copyFileSync(join(deps, "web-notices.txt"), join(licenses, "ONNX-ThirdPartyNotices.txt"));
console.log("StreamVeil", out);
