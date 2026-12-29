import assert from "node:assert/strict";
import {test} from "node:test";
import {readFileSync, readdirSync} from "node:fs";
import {resolve, join} from "node:path";

const root = resolve(import.meta.dirname, "..");
const dir = resolve(process.env.SV_EXTENSION ?? join(root, "dist", "chrome"));
const bytes = name => readFileSync(join(dir, name));
const json = name => JSON.parse(bytes(name));
const module = new WebAssembly.Module(bytes("runtime/veil.wasm"));

function setup(width = 1920, height = 1080) {
  const v = new WebAssembly.Instance(module).exports;
  const frame = new Uint8Array(v.memory.buffer, v.pixels(), 640 * 384 * 4);
  const pred = new Float32Array(v.memory.buffer, v.predictions(), 19 * 5040);
  const masks = new Float32Array(v.memory.buffer, v.masks(), 24 * 4);
  const view = new Int32Array(v.memory.buffer, v.view(width, height), 4);
  function box(i, label, score, x, y, w = 36, h = 36) {
    for (const [k, num] of [x, y, w, h].entries()) pred[k * 5040 + i] = num;
    pred[(4 + label) * 5040 + i] = score;
  }
  return {v, frame, pred, masks, view, box};
}

test("bundle has only the required permissions and local resources", () => {
  const manifest = json("manifest.json");
  assert.deepEqual(manifest.permissions, ["activeTab", "tabCapture"]);
  assert.equal(manifest.manifest_version, 3);
  assert.ok(manifest.commands["cover-all"].description);
  assert.equal(manifest.version, JSON.parse(readFileSync(join(root, "package.json"))).version);
  for (const key of ["host_permissions", "content_scripts", "web_accessible_resources", "externally_connectable"])
    assert.equal(manifest[key], undefined);
  const csp = manifest.content_security_policy.extension_pages;
  assert.match(csp, /connect-src 'self';/);
  assert.doesNotMatch(csp, /https?:|'unsafe-eval'/);
  for (const path of Object.values(manifest.icons)) assert.equal(bytes(path).readUInt32BE(), 0x89504e47);
  for (const file of ["big.onnx", "mobile.onnx", "rating.onnx", "scene.onnx", "ort-wasm-simd-threaded.asyncify.wasm",
    "ort.webgpu.bundle.min.mjs", "veil.wasm"]) assert.ok(readdirSync(join(dir, "runtime")).includes(file));
  assert.deepEqual(WebAssembly.Module.imports(module), []);
});

test("scene checks use raw pixels and require evidence beyond ambiguous artwork", () => {
  const {v, frame, masks} = setup();
  const logits = new Float32Array(v.memory.buffer, v.logits(), 1000);
  frame.fill(123);
  v.prepare(30);
  v.scene_input();
  assert.ok(Math.abs(new Float32Array(v.memory.buffer, v.patch(), 1)[0] - 123) < .001);
  logits.set([.03, .86, .11]);
  assert.equal(v.scene_check(), 0);
  logits.set([.03, .93, .04]);
  assert.equal(v.scene_check(), 2);
  logits.fill(0);
  logits[341] = 15;
  assert.equal(v.scene_confirm(), 0);
  logits.set([.55, .4, .05]);
  assert.equal(v.scene_rate(), 0);
  logits.set([.1, .1, .8]);
  assert.equal(v.scene_rate(), 1);
  assert.deepEqual([...masks.slice(0, 4)], [0, 0, 1, 1]);
});

test("preview and masks use the same letterbox in landscape and portrait", () => {
  for (const [w, h, expected] of [[1920, 1080, [0, 12, 640, 360]], [720, 1280, [212, 0, 216, 384]]]) {
    const {v, view, box, masks, frame} = setup(w, h);
    assert.deepEqual([...view], expected);
    frame.set([255, 0, 127, 255]);
    v.prepare(16);
    const input = new Float32Array(v.memory.buffer, v.image(), 640 * 384 * 3);
    assert.equal(input[0], 1);
    assert.equal(input[640 * 384], 0);
    assert.ok(Math.abs(input[2 * 640 * 384] - 127 / 255) < .00001);
    box(0, 2, .8, 320, 192);
    box(1, 2, .7, 321, 193);
    assert.equal(v.decode(.28, 0), 1);
    assert.equal(v.finish(.3, 16, 0), 1);
    assert.ok(Math.abs((masks[0] + masks[2]) / 2 - .5) < 1e-5);
    assert.ok(Math.abs((masks[1] + masks[3]) / 2 - .5) < 1e-5);
  }
});

test("recognizing an animal must not remove a separate mask", () => {
  const {v, box, masks} = setup();
  const logits = new Float32Array(v.memory.buffer, v.logits(), 1000);
  v.prepare(16);
  box(0, 2, .91, 150, 200);
  box(1, 9, .85, 500, 220);
  assert.equal(v.decode(.28, 0), 2);
  v.crop(0);
  logits[341] = 100;
  v.classify(0);
  assert.equal(v.finish(.3, 16, 0), 1);
  assert.ok(masks[0] > .6);
});

test("uncertain regions need a current matching track, strict mode includes clothing", () => {
  const {v, box, pred} = setup();
  v.prepare(17);
  box(0, 3, .81, 162, 162);
  v.decode(.28, 0);
  assert.equal(v.finish(.3, 17, 0), 0);
  v.decode(.28, 1);
  assert.equal(v.finish(.3, 17, 1), 1);
  v.reset_tracks();
  pred.fill(0);
  box(0, 2, .68, 240, 160);
  v.decode(.28, 0);
  assert.equal(v.finish(.3, 17, 0), 1);
  box(0, 2, .2, 242, 165);
  assert.equal(v.decode(.28, 0), 1);
  v.prepare(500);
  assert.equal(v.decode(.28, 0), 0);
  assert.equal(v.finish(.3, 500, 0), 0);
});
