import * as ort from "../../../runtime/ort.webgpu.bundle.min.mjs";

const url = name => new URL("../../../runtime/" + name, import.meta.url);
const preview = new OffscreenCanvas(640, 384);
const ctx = preview.getContext("2d", {alpha: false, willReadFrequently: true});
const page = new OffscreenCanvas(1280, 736);
const textContext = page.getContext("2d", {alpha: false, willReadFrequently: true});
const failed = message => self.postMessage({error: message});
let state, detector, guard, rating, scene, image, patch, illustration, lastTime = 0, lastEpoch = -1;
let second, blood, text, read, square, small, documentImage, words;
let headerImage, headerWords;

async function session(name, extra = {}) {
  const config = {
    executionProviders: ["webgpu"],
    graphOptimizationLevel: "all",
    extra: {session: {disable_cpu_ep_fallback: "1"}},
    ...extra
  };
  return ort.InferenceSession.create(url(name).href, config);
}

async function start() {
  const adapter = await navigator.gpu?.requestAdapter({powerPreference: "high-performance"});
  if (!adapter || adapter.info?.isFallbackAdapter || adapter.isFallbackAdapter) {
    failed("WebGPU недоступен. Включите аппаратное ускорение в Chrome и обновите драйвер видеокарты.");
    return;
  }
  ort.env.wasm.numThreads = 1;
  ort.env.wasm.proxy = false;
  ort.env.webgpu.adapter = adapter;
  const wasm = await WebAssembly.instantiateStreaming(fetch(url("veil.wasm")));
  state = wasm.instance.exports;
  detector = await session("big.onnx");
  guard = await session("mobile.onnx", {
    freeDimensionOverrides: {batch_size: 1, num_channels: 3, height: 224, width: 224}
  });
  rating = await session("rating.onnx", {freeDimensionOverrides: {batch: 1, height: 384, width: 384}});
  scene = await session("scene.onnx", {freeDimensionOverrides: {batch_size: 1}});
  second = await session("hot.onnx");
  blood = await session("blood.onnx");
  text = await session("text.onnx", {freeDimensionOverrides: {
    "DynamicDimension.0": 1, "DynamicDimension.1": 736, "DynamicDimension.2": 1280
  }});
  read = await session("read.onnx", {freeDimensionOverrides: {
    "DynamicDimension.0": 8, "DynamicDimension.1": 320
  }});
  const tensor = (offset, h, w, batch = 1) => new ort.Tensor("float32",
    new Float32Array(state.memory.buffer, offset, h * w * 3 * batch), [batch, 3, h, w]);
  image = tensor(state.image(), 384, 640);
  patch = tensor(state.patch(), 224, 224);
  illustration = tensor(state.patch(), 384, 384);
  square = tensor(state.second(), 640, 640);
  small = tensor(state.patch(), 192, 320);
  documentImage = tensor(state.text_image(), 736, 1280);
  words = tensor(state.words(), 48, 320, 8);
  state.select_header(1);
  headerImage = tensor(state.text_image(), 736, 1280);
  headerWords = tensor(state.words(), 48, 320, 8);
  state.select_header(0);
  await infer(detector, "images", "output0", image, state.predictions(), 19 * 5040);
  await infer(guard, "pixel_values", "logits", patch, state.logits(), 1000);
  await infer(rating, "input", "output", illustration, state.logits(), 3);
  await infer(scene, "image", "probabilities", patch, state.logits(), 3);
  await infer(second, "images", "output0", square, state.auxiliary(), 20 * 8400);
  await infer(blood, "frame", "blood", small, state.logits(), 961);
  await infer(text, "x", "fetch_name_0", documentImage, state.scores(), 1280 * 736);
  await infer(read, "x", "fetch_name_0", words, state.values(), 8 * 40 * 852);
  const device = await ort.env.webgpu.device;
  if (!device || device.adapterInfo?.isFallbackAdapter)
    throw new Error("Missing hardware WebGPU device");
  device.lost.then(() => failed("Соединение с видеокартой прервано. Откройте StreamVeil Live заново."));
  self.postMessage({ready: true, device: device.adapterInfo?.vendor || "WebGPU"});
}

async function infer(net, input, output, tensor, offset, length) {
  const result = await net.run({[input]: tensor});
  const value = result[output];
  if (!value || value.size !== length || value.type !== "float32") throw new Error("Invalid model result");
  try {
    const data = value.data;
    for (let i = 0; i < length; i++) if (!Number.isFinite(data[i])) throw new Error("Invalid tensor");
    new Float32Array(state.memory.buffer, offset, length).set(data);
  } finally {
    value.dispose();
  }
}

async function checkScene() {
  const CONTEXT = 2, RATING = 3;
  await infer(scene, "image", "probabilities", patch, state.logits(), 3);
  let decision = state.scene_check();
  if (decision === CONTEXT) {
    await infer(guard, "pixel_values", "logits", patch, state.logits(), 1000);
    decision = state.scene_confirm();
  }
  if (decision === RATING) {
    await infer(rating, "input", "output", illustration, state.logits(), 3);
    decision = state.scene_rate();
  }
  return decision;
}

async function checkBody(config, elapsed) {
  await infer(detector, "images", "output0", image, state.predictions(), 19 * 5040);
  if (state.second_enabled()) {
    state.second_input();
    await infer(second, "images", "output0", square, state.auxiliary(), 20 * 8400);
    state.fuse(config.threshold / 100);
  }
  const count = state.decode(config.threshold / 100, Number(config.strict));
  for (let i = 0; i < count; i++) {
    state.crop(i);
    await infer(guard, "pixel_values", "logits", patch, state.logits(), 1000);
    state.classify(i);
    if (state.rating_input(i, Number(config.strict))) {
      await infer(rating, "input", "output", illustration, state.logits(), 3);
      state.rate(i);
    }
    if (state.people_input(i, Number(config.strict))) {
      await infer(scene, "image", "probabilities", patch, state.logits(), 3);
      state.people_check(i);
    }
  }
  return state.finish(config.padding / 100, elapsed, Number(config.strict));
}

async function checkBlood(n) {
  state.blood_input();
  await infer(blood, "frame", "blood", small, state.logits(), 961);
  const stains = state.blood_detect();
  for (let i = 0; i < stains; i++) {
    state.blood_crop(i);
    await infer(guard, "pixel_values", "logits", patch, state.logits(), 1000);
    n = state.blood_finish(n, i);
  }
  return n;
}

async function readPage(mode, source, crops) {
  const rgba = textContext.getImageData(0, 0, page.width, page.height).data;
  new Uint8Array(state.memory.buffer, state.page(), rgba.length).set(rgba);
  const cached = state.private_match(mode);
  if (cached >= 0) return;
  if (mode & (255 | 512 | 1024)) {
    state.private_input();
    await infer(text, "x", "fetch_name_0", source, state.scores(), page.width * page.height);
  }
  state.lines(mode);
  while (state.batch()) {
    await infer(read, "x", "fetch_name_0", crops, state.values(), 8 * 40 * 852);
    state.recognize();
  }
  state.redact();
}

async function redact(bitmap, mode, fine) {
  const plan = state.header_plan(bitmap.width, bitmap.height, fine ? mode : 0);
  if (!mode) {
    state.private_reset();
    textContext.clearRect(0, 0, page.width, page.height);
    return new Float32Array(0);
  }
  textContext.drawImage(bitmap, 0, 0, page.width, page.height);
  await readPage(mode, documentImage, words);
  const tiles = new Int32Array(state.memory.buffer, plan, 25);
  const count = tiles[24];
  if (count) {
    textContext.clearRect(0, 0, page.width, page.height);
    for (let i = 0; i < count; ++i)
      textContext.drawImage(bitmap, ...tiles.subarray(i * 8, i * 8 + 8));
    state.select_header(1);
    try { await readPage((mode & ~256) | 2048, headerImage, headerWords); }
    finally { state.select_header(0); }
  }
  const n = state.merge_locks();
  return new Float32Array(state.memory.buffer, state.merged_locks(), n * 4).slice();
}

async function analyze({bitmap, config, epoch, sampleTime}) {
  const start = performance.now();
  if (epoch !== lastEpoch) state.reset_tracks();
  state.select_categories(config.categories);
  const locks = await redact(bitmap, config.privacy, config.fine);
  let n = 0;
  if (state.body_enabled() || state.blood_enabled()) {
    const view = state.view(bitmap.width, bitmap.height);
    const [x, y, w, h] = new Int32Array(state.memory.buffer, view, 4);
    ctx.fillStyle = "#727272";
    ctx.fillRect(0, 0, 640, 384);
    ctx.drawImage(bitmap, x, y, w, h);
    const rgba = ctx.getImageData(0, 0, 640, 384).data;
    new Uint8Array(state.memory.buffer, state.pixels(), rgba.length).set(rgba);
    const elapsed = Math.round(sampleTime - lastTime);
    state.prepare(elapsed);
    if (state.body_enabled()) n = await checkBody(config, elapsed);
    if (state.blood_enabled()) n = await checkBlood(n);
    if (state.scene_needed(n)) {
      state.scene_input();
      let decision = await checkScene();
      for (let i = 0; !decision && state.detail_input(i); i++) decision = await checkScene();
      n = state.combine(n, decision, elapsed);
    }
  }
  lastTime = sampleTime;
  lastEpoch = epoch;
  const masks = new Float32Array(state.memory.buffer, state.masks(), n * 4).slice();
  self.postMessage({bitmap, masks, locks, broad: Boolean(n && state.broad()), epoch, sampleTime, ms: performance.now() - start},
    [bitmap, masks.buffer, locks.buffer]);
}

self.onmessage = event => analyze(event.data).catch(error => {
  event.data.bitmap.close();
  console.error(error);
  failed("Ошибка распознавания. Вывод закрыт. Запустите расширение заново.");
});
start().catch(error => {
  console.error(error);
  failed("Не удалось загрузить модели WebGPU. Проверьте файлы расширения и аппаратное ускорение.");
});
