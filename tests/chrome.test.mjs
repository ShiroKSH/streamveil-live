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
  for (const file of ["big.onnx", "mobile.onnx", "rating.onnx", "scene.onnx",
                      "hot.onnx", "blood.onnx", "text.onnx", "read.onnx", "ort-wasm-simd-threaded.asyncify.wasm",
    "ort.webgpu.bundle.min.mjs", "veil.wasm"]) assert.ok(readdirSync(join(dir, "runtime")).includes(file));
  assert.deepEqual(WebAssembly.Module.imports(module), []);
});

test("scene checks use raw pixels and require evidence beyond ambiguous artwork", () => {
  const {v, frame, masks} = setup();
  const logits = new Float32Array(v.memory.buffer, v.logits(), 1000);
  frame.fill(123);
  v.select_categories(1983);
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

test("clothing needs a separate local check and cannot clear strict or strong detections", () => {
  const {v, frame, box} = setup();
  const logits = new Float32Array(v.memory.buffer, v.logits(), 1000);
  const patch = new Float32Array(v.memory.buffer, v.patch(), 1);
  v.select_categories(4031);
  frame.fill(123);
  function run(score, strict, local) {
    v.reset_tracks();
    v.prepare(50);
    box(0, 2, score, 120, 160, 50, 45);
    assert.equal(v.decode(.28, strict), 1);
    logits.fill(0);
    logits[578] = 14;
    v.classify(0);
    const check = v.people_input(0, strict);
    assert.equal(check, Number(!strict && score < .78));
    if (check && local) {
      assert.ok(Math.abs(patch[0] - 123) < .001);
      logits.set(local);
      v.people_check(0);
    }
    return v.finish(.3, 50, strict);
  }
  const ordinary = [.02, .04, .94];
  assert.equal(run(.51, 0), 1);
  assert.equal(run(.51, 0, ordinary), 0);
  assert.equal(run(.51, 0, [.02, .95, .03]), 1);
  assert.equal(run(.51, 1, ordinary), 1);
  assert.equal(run(.91, 0, ordinary), 1);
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

test("the square detector enlarges an inset without moving the primary image", () => {
  const {v, frame} = setup();
  for (let y = 110; y < 270; ++y) frame.fill(255, (640*y + 370)*4, (640*y + 510)*4);
  v.prepare(20);
  v.second_input();
  const aux = new Float32Array(v.memory.buffer, v.second(), 640 * 640);
  const image = new Float32Array(v.memory.buffer, v.image(), 640 * 384);
  assert.equal(image[190*640 + 300], 0);
  assert.equal(image[190*640 + 440], 1);
  assert.equal(aux[320*640 + 300], 1);
  assert.ok(Math.abs(aux[0] - 114/255) < .001);
  frame.fill(255);
  v.prepare(20);
  v.second_input();
  assert.equal(aux[128*640], 1);
  assert.ok(Math.abs(aux[0] - 114/255) < .001);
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

test("each checkbox gates its own class, clears tracks and blocks conflicting scene fallback", () => {
  const {v, pred, box} = setup();
  const html = bytes("studio.html").toString();
  const controls = Object.fromEntries([...html.matchAll(/name="(\w+)" data-filter="(\d+)"/g)]
    .map(([, key, value]) => [key, Number(value)]));
  assert.deepEqual(controls, {chest: 1, nipples: 2, female: 4, male: 8, rear: 16, clothing: 32,
    torso: 64, blood: 128, violence: 256, scene: 512, second: 1024, pages: 2048});
  const logits = new Float32Array(v.memory.buffer, v.logits(), 1000);
  v.prepare(20);
  for (const [subject, label] of Object.entries({chest: 2, nipples: 6, female: 9, male: 7, rear: 11,
    clothing: 3, torso: 4})) {
    pred.fill(0);
    box(0, label, .88, 125, 100);
    v.select_categories(2047);
    assert.equal(v.decode(.28, 1), 1);
    assert.equal(v.finish(.3, 20, 1), 1);
    v.select_categories(2047 ^ controls[subject]);
    assert.equal(v.decode(.28, 1), 0);
    assert.equal(v.finish(.3, 20, 1), 0);
    if (controls[subject] < 32) {
      logits.set([0, .98, .02]);
      assert.equal(v.scene_check(), 0);
    }
  }
  v.select_categories(2047 ^ controls.blood);
  logits.set([.99, .01, 0]);
  assert.equal(v.scene_check(), 0);
  logits[500] = .999;
  assert.equal(v.blood_detect(), 0);
  v.select_categories(controls.blood);
  assert.equal(v.blood_detect(), 1);
  assert.equal(v.scene_enabled(), 0);
  assert.equal(v.body_enabled(), 0);
  v.select_categories(0);
  assert.equal(v.blood_enabled(), 0);
});

test("phone masking keeps the country code and respects the phone switch", () => {
  const {v} = setup();
  const dictionary = readFileSync(join(root, "core/alphabet.h"), "utf8").split("{")[1]
    .match(/\d+/g).map(Number);
  const scores = new Float32Array(v.memory.buffer, v.scores(), 1280 * 736);
  const values = new Float32Array(v.memory.buffer, v.values(), 8 * 40 * 852);
  for (const phone of ["+7 (000) 123-45-67", "8 000 123 45 67", "+358 00 123 4567"]) {
    for (const mode of [16, 111]) {
      for (let y = 41; y < 53; y++) {
        scores.fill(.95, 1280 * y + 100, 1280 * y + 127);
        scores.fill(.95, 1280 * y + 146, 1280 * y + 297);
      }
      v.lines(mode);
      assert.equal(v.batch(), 1);
      values.fill(0);
      Array.from(phone).forEach((letter, i) => {
        const index = dictionary.indexOf(letter.charCodeAt(0));
        assert.ok(index > 0);
        values[2 * i * 852 + index] = 1;
      });
      v.recognize();
      assert.equal(v.redact(), mode === 16 ? 1 : 0);
    }
  }
});

test("private data stays in memory and switching categories rechecks identical pixels", () => {
  const {v} = setup();
  const dictionary = readFileSync(join(root, "core/alphabet.h"), "utf8").split("{")[1]
    .match(/\d+/g).map(Number);
  const scores = new Float32Array(v.memory.buffer, v.scores(), 1280 * 736);
  const values = new Float32Array(v.memory.buffer, v.values(), 8 * 40 * 852);
  const page = new Uint8Array(v.memory.buffer, v.page(), scores.length * 4);
  page.fill(185);
  function line(mode) {
    for (let y = 41; y < 53; y++) scores.fill(.95, 1280 * y + 100, 1280 * y + 204);
    v.lines(mode);
    if (v.batch()) {
      values.fill(0);
      Array.from("203.0.113.42").forEach((letter, i) => {
        const index = dictionary.indexOf(letter.charCodeAt(0));
        assert.ok(index > 0);
        values[2 * i * 852 + index] = 1;
      });
      v.recognize();
    }
    return v.redact();
  }
  assert.equal(v.private_match(127), -1);
  assert.equal(line(127), 1);
  assert.equal(v.private_match(127), 1);
  assert.equal(v.private_match(123), -1);
  page[page.length - 1] ^= 1;
  assert.equal(v.private_match(127), -1);
  assert.equal(line(127), 1);
  assert.equal(line(123), 0);
  assert.equal(v.private_match(123), 0);
  assert.equal(line(128), 1);
  assert.equal(v.private_match(128), 1);
  page[0] ^= 1;
  assert.equal(v.private_match(128), -1);
  v.lines(128);
  assert.equal(v.private_match(128), -1);
  assert.equal(v.redact(), 0);
  assert.equal(v.private_match(128), 0);
  v.private_reset();
  assert.equal(v.private_match(128), -1);
  assert.equal(page.some(x => x), false);
});

test("QR masking is independent of OCR and requires three corner markers", () => {
  const {v} = setup();
  const page = new Uint8Array(v.memory.buffer, v.page(), 1280 * 736 * 4);
  const scores = new Float32Array(v.memory.buffer, v.scores(), 1280 * 736);
  page.fill(255);
  const mark = (x, y) => {
    for (let row = 0; row < 7; ++row) for (let col = 0; col < 7; ++col) {
      if (Math.max(Math.abs(3 - row), Math.abs(3 - col)) === 2) continue;
      for (let i = 0; i < 6; ++i) {
        const start = 4 * (1280 * (y + row * 6 + i) + x + col * 6);
        page.fill(0, start, start + 24);
      }
    }
  };
  mark(340, 140);
  mark(424, 140);
  v.lines(256);
  assert.equal(v.redact(), 0);
  mark(340, 224);
  assert.equal(v.private_match(256), -1);
  v.lines(256);
  assert.equal(v.batch(), 0);
  assert.equal(v.redact(), 1);
  assert.equal(v.private_match(256), 1);
  assert.equal(v.private_match(127), -1);
  const [l,t,r,b] = new Float32Array(v.memory.buffer, v.locks(), 4);
  assert.ok(l*1280 < 340 && t*736 < 140 && r*1280 > 466 && b*736 > 266);
  v.lines(127);
  assert.equal(v.redact(), 0);
  for (let y = 41; y < 53; y++) scores.fill(.95, 1280 * y + 100, 1280 * y + 204);
  v.lines(384);
  assert.equal(v.batch(), 0);
  assert.equal(v.redact(), 2);
});

test("a second-choice at-sign needs an email domain and respects its switch", () => {
  const {v} = setup();
  const dictionary = readFileSync(join(root, "core/alphabet.h"), "utf8").split("{")[1]
    .match(/\d+/g).map(Number);
  const scores = new Float32Array(v.memory.buffer, v.scores(), 1280 * 736);
  const values = new Float32Array(v.memory.buffer, v.values(), 8 * 40 * 852);
  const page = new Uint8Array(v.memory.buffer, v.page(), scores.length * 4);
  function run(text, mode) {
    page[1280 * 4 * 45 + 448]++;
    for (let y = 41; y < 53; y++) scores.fill(.95, 1280 * y + 100, 1280 * y + 204);
    v.lines(mode);
    assert.equal(v.batch(), 1);
    values.fill(0);
    Array.from(text).forEach((letter, i) => {
      const base = 2 * i * 852;
      values[base + dictionary.indexOf(letter.charCodeAt(0))] = .83;
      if (i === 4 && text.startsWith("testg")) values[base + dictionary.indexOf(64)] = .17;
    });
    v.recognize();
    return v.redact();
  }
  assert.equal(run("testgexample.com", 127), 1);
  assert.equal(run("testgexample.com", 119), 0);
  assert.equal(run("testgame", 127), 0);
  assert.equal(run("192.0.2.18080", 4), 1);
  assert.equal(run("00000000  search", 16), 1);
  assert.equal(run("00000000  search", 4), 0);
  assert.equal(run("x.ahen.me", 512), 1);
  assert.equal(run("x.ahen.me", 127), 0);
  assert.equal(run("stake.com", 1024), 1);
  assert.equal(run("stake.com", 512), 0);
  assert.equal(run("mistake.com", 1024), 0);
});

test("monochrome panels request a closer look, preserve other masks and respect category switches", () => {
  const {v, frame, masks} = setup(3440, 1440);
  const logits = new Float32Array(v.memory.buffer, v.logits(), 1000);
  const page = new Uint8Array(v.memory.buffer, v.page(), 1280 * 736 * 4);
  function drawPanel(left) {
    frame.fill(255);
    for (let y = 110; y < 218; y++) {
      for (let x = left; x < left + 216; x++) {
        const start = (y * 640 + x) * 4;
        frame.fill(((x + y) % 4) ? 132 : 248, start, start + 3);
      }
    }
  }
  drawPanel(186);
  page.fill(87);
  v.lines(256);
  v.select_categories(4031);
  v.prepare(30);
  v.scene_input();
  assert.ok(v.detail_input(0));
  assert.ok(Math.abs(new Float32Array(v.memory.buffer, v.patch(), 1)[0] - 87) < .001);
  logits.set([.03, .04, .93]);
  assert.equal(v.scene_check(), 2);
  logits.fill(0);
  logits[341] = 15;
  assert.equal(v.scene_confirm(), 0);
  assert.equal(v.combine(0, 0, 30), 0);
  assert.ok(v.detail_input(1));
  assert.ok(v.detail_input(2));
  assert.equal(v.detail_input(3), 0);
  masks.set([0, 0, .125, .125]);
  assert.ok(v.scene_needed(1));
  logits.set([.01, .01, .98]);
  assert.equal(v.scene_rate(), 1);
  assert.equal(v.combine(1, 1, 30), 2);
  assert.deepEqual([...masks.slice(0, 4)], [0, 0, .125, .125]);
  assert.ok(masks[4] > 0 && masks[4] < 186/640 && masks[6] > 402/640 && masks[6] < 1);
  v.private_reset();
  v.prepare(50);
  v.scene_input();
  assert.ok(v.detail_input(0));
  assert.ok(new Float32Array(v.memory.buffer, v.patch(), 1)[0] > 125);
  assert.equal(v.combine(0, 0, 50), 1);
  drawPanel(246);
  v.prepare(50);
  v.scene_input();
  assert.equal(v.combine(0, 0, 50), 1);
  assert.ok(masks[0] > 186/640 && masks[2] > 462/640 && masks[2] < 1);
  v.prepare(500);
  v.scene_input();
  v.combine(0, 0, 500);
  v.prepare(200);
  v.scene_input();
  assert.equal(v.combine(0, 0, 200), 0);
  for (const disabled of [1, 2, 4, 8, 16, 512, 2048]) {
    v.select_categories(4031 & ~disabled);
    v.prepare(30);
    v.scene_input();
    assert.equal(v.detail_input(0), 0);
  }
});

test("the vertical player is covered through a brief miss and released on a cut", () => {
  const {v, frame, masks} = setup();
  v.select_categories(4031);
  frame.fill(255);
  for (let y = 90; y < 256; ++y) frame.fill(112, (640*y + 265)*4, (640*y + 353)*4);
  v.prepare(30);
  assert.ok(v.scene_needed(0));
  v.scene_input();
  for (const i of [0, 1, 2]) assert.ok(v.detail_input(i));
  assert.equal(v.detail_input(3), 0);
  assert.equal(v.combine(0, 1, 30), 1);
  assert.ok(masks[0] > .2 && masks[0] < 265/640 && masks[2] > 353/640 && masks[2] < .8);
  v.prepare(70);
  v.scene_input();
  assert.equal(v.combine(0, 0, 70), 1);
  frame.fill(22);
  v.prepare(40);
  v.scene_input();
  assert.equal(v.combine(0, 0, 40), 0);
});
