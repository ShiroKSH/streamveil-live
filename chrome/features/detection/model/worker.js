import * as ort from "../../../runtime/ort.webgpu.bundle.min.mjs";

const url = name => new URL("../../../runtime/" + name, import.meta.url);
const preview = new OffscreenCanvas(640, 384);
const ctx = preview.getContext("2d", {alpha: false, willReadFrequently: true});
const failed = message => self.postMessage({error: message});
let state, detector, guard, rating, scene, image, patch, illustration, lastTime = 0, lastEpoch = -1;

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
  const tensor = (offset, h, w) => new ort.Tensor("float32",
    new Float32Array(state.memory.buffer, offset, h * w * 3), [1, 3, h, w]);
  image = tensor(state.image(), 384, 640);
  patch = tensor(state.patch(), 224, 224);
  illustration = tensor(state.patch(), 384, 384);
  await infer(detector, "images", "output0", image, state.predictions(), 19 * 5040);
  await infer(guard, "pixel_values", "logits", patch, state.logits(), 1000);
  await infer(rating, "input", "output", illustration, state.logits(), 3);
  await infer(scene, "image", "probabilities", patch, state.logits(), 3);
  const device = await ort.env.webgpu.device;
  if (!device || device.adapterInfo?.isFallbackAdapter)
    throw new Error("Missing hardware WebGPU device");
  device.lost.then(() => failed("Соединение с видеокартой прервано. Откройте StreamVeil заново."));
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
  state.scene_input();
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

async function analyze({bitmap, config, epoch, sampleTime}) {
  const start = performance.now();
  const view = state.view(bitmap.width, bitmap.height);
  const [x, y, w, h] = new Int32Array(state.memory.buffer, view, 4);
  ctx.fillStyle = "#727272";
  ctx.fillRect(0, 0, 640, 384);
  ctx.drawImage(bitmap, x, y, w, h);
  const rgba = ctx.getImageData(0, 0, 640, 384).data;
  new Uint8Array(state.memory.buffer, state.pixels(), rgba.length).set(rgba);
  if (epoch !== lastEpoch) state.reset_tracks();
  const elapsed = Math.round(sampleTime - lastTime);
  state.prepare(elapsed);
  await infer(detector, "images", "output0", image, state.predictions(), 19 * 5040);
  const count = state.decode(config.threshold / 100, Number(config.strict));
  for (let i = 0; i < count; i++) {
    state.crop(i);
    await infer(guard, "pixel_values", "logits", patch, state.logits(), 1000);
    state.classify(i);
    if (state.rating_input(i, Number(config.strict))) {
      await infer(rating, "input", "output", illustration, state.logits(), 3);
      state.rate(i);
    }
  }
  let n = state.finish(config.padding / 100, elapsed, Number(config.strict));
  if (!n && config.scene) n = await checkScene();
  lastTime = sampleTime;
  lastEpoch = epoch;
  const masks = new Float32Array(state.memory.buffer, state.masks(), n * 4).slice();
  self.postMessage({bitmap, masks, epoch, sampleTime, ms: performance.now() - start}, [bitmap, masks.buffer]);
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
