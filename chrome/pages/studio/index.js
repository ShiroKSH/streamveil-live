import {detector} from "../../features/detection/index.js";
import {createRenderer} from "../../features/render/index.js";
import {capture, watchTab} from "../../features/source/index.js";
import {controls} from "../../features/settings/index.js";

const el = id => document.getElementById(id);
const labels = {
  connecting: "Подключение", checking: "Проверка кадра",
  live: "Фильтр включён", hidden: "Кадр закрыт", failed: "Вывод остановлен"
};

export function mount(tab) {
  const video = document.createElement("video");
  const screen = el("screen"), panic = el("panic");
  const lifetime = new AbortController();
  const {signal} = lifetime;
  let gpu, worker, watchdog, callback, idle;
  let ready = false, capturing = false, hidden = false, busy = false, pending = false;
  let epoch = 0, frames = 0, started = 0;
  let blocked = "", recheck;
  let config = controls(el("settings"), next => {
    const changedSite = config.telegram !== next.telegram || config.sites !== next.sites ||
      config.gambling !== next.gambling;
    const changesAnalysis = config.threshold !== next.threshold ||
      config.strict !== next.strict || config.padding !== next.padding || config.fine !== next.fine ||
      config.categories !== next.categories || config.privacy !== next.privacy ||
      String(config.zone) !== String(next.zone);
    config = next;
    if (changedSite && recheck) recheck();
    else if (changesAnalysis) refresh();
    else {
      pending = true;
      pump();
    }
  });

  function cover(phase, detail = "") {
    if (document.body.dataset.phase !== phase) {
      document.body.dataset.phase = phase;
      el("state").textContent = labels[phase];
    }
    if (phase === "live") return;
    clearTimeout(idle);
    gpu?.clear();
    el("message").textContent = phase === "failed" ? "Вывод остановлен" : "Кадр закрыт";
    el("detail").textContent = detail;
    el("retry").hidden = phase !== "failed";
    el("rate").textContent = el("duration").textContent = el("count").textContent = "-";
    started = frames = 0;
  }

  function stop() {
    clearTimeout(idle);
    lifetime.abort();
    clearTimeout(watchdog);
    if (callback != null) video.cancelVideoFrameCallback(callback);
    worker?.close();
  }

  function fail(reason) {
    if (signal.aborted) return;
    stop();
    cover("failed", reason);
    panic.disabled = true;
  }

  function watch(ms) {
    clearTimeout(watchdog);
    watchdog = setTimeout(() => fail("Время ожидания истекло. Проверьте вкладку и видеокарту."), ms);
  }

  async function pump() {
    if (!pending || busy || hidden || blocked || !ready || !capturing || signal.aborted) return;
    busy = true;
    pending = false;
    const generation = epoch;
    const sampleTime = performance.now();
    watch(10000);
    let bitmap;
    try {
      bitmap = await createImageBitmap(video);
      if (signal.aborted || generation !== epoch) {
        bitmap.close();
        busy = false;
        clearTimeout(watchdog);
        return pump();
      }
      worker.send(bitmap, config, generation, sampleTime);
    } catch {
      bitmap?.close();
      fail("Не удалось получить кадр из вкладки. Откройте видео и запустите захват ещё раз.");
    }
  }

  function tick() {
    if (signal.aborted) return;
    callback = video.requestVideoFrameCallback(tick);
    pending = true;
    pump();
  }

  function refresh() {
    if (signal.aborted) return;
    epoch++;
    pending = true;
    if (blocked) cover("hidden", blocked);
    else if (hidden) cover("hidden", "Нажмите пробел, чтобы возобновить обработку.");
    else {
      cover("checking", "Проверяем кадр перед показом.");
      pump();
    }
  }

  function onMessage(result) {
    if (result.ready) {
      if (signal.aborted) return;
      ready = true;
      el("device").textContent = "WebGPU";
      el("device").title = result.device;
      if (capturing) clearTimeout(watchdog);
      pump();
      return;
    }
    const {bitmap, masks, locks, epoch: generation, ms} = result;
    clearTimeout(watchdog);
    try {
      if (signal.aborted || generation !== epoch || hidden || blocked) return;
      const strength = result.broad ? Math.max(config.strength, Math.floor(Math.min(bitmap.width, bitmap.height) / 18)) : config.strength;
      gpu.draw(bitmap, masks, {...config, strength}, locks);
      cover("live");
      const size = bitmap.width + " × " + bitmap.height;
      if (el("size").textContent !== size) el("size").textContent = size;
      el("count").textContent = (masks.length + locks.length) / 4 + Number(Boolean(config.zone));
      el("duration").textContent = Math.round(ms) + " мс";
      const now = performance.now();
      if (!started) started = now;
      frames++;
      if (now - started >= 750) {
        el("rate").textContent = Math.round(1000 * frames / (now - started)) + " FPS";
        started = now;
        frames = 0;
      }
      clearTimeout(idle);
      idle = setTimeout(() => {
        if (hidden || signal.aborted) return;
        el("rate").textContent = "0 FPS";
        el("state").textContent = "Нет новых кадров";
        started = frames = 0;
      }, 2000);
      const title = config.enabled ? labels.live : "Все категории выключены";
      if (el("state").textContent !== title) el("state").textContent = title;
      document.body.classList.toggle("unfiltered", !config.enabled);
    } catch {
      fail("Видеокарта не смогла вывести кадр. Проверьте WebGL 2.");
    } finally {
      bitmap.close();
      busy = false;
      pump();
    }
  }

  function toggle() {
    if (signal.aborted) return;
    hidden = !hidden;
    panic.setAttribute("aria-pressed", String(hidden));
    el("panicLabel").textContent = hidden ? "Открыть кадр" : "Закрыть кадр";
    panic.title = el("panicLabel").textContent + " (пробел)";
    refresh();
  }

  function clean(value) {
    document.body.classList.toggle("clean", value);
    document.activeElement?.blur();
  }

  el("reset").onclick = () => el("settings").reset();
  el("retry").onclick = () => location.reload();
  panic.onclick = toggle;
  el("clean").onclick = () => clean(true);
  globalThis.chrome?.runtime?.onMessage?.addListener(message => {
    if (message.blackout && !hidden) toggle();
    if (message.showPanel === location.href) {
      clean(false);
      recheck?.();
    }
  });
  screen.ondblclick = () => clean(!document.body.classList.contains("clean"));
  window.addEventListener("keydown", event => {
    if (event.ctrlKey || event.metaKey || event.altKey || event.repeat) return;
    if (event.code === "Space") {
      if (event.target instanceof Element && event.target.closest("button, input[type=checkbox], input[type=radio], summary, select")) return;
      event.preventDefault();
      toggle();
    }
    if (event.code === "KeyF") clean(!document.body.classList.contains("clean"));
    if (event.code === "Escape") clean(false);
  });
  window.addEventListener("pagehide", stop, {once: true});
  screen.addEventListener("webglcontextlost", () => fail("Потеряно соединение с видеокартой."));
  watch(60000);
  try {
    gpu = createRenderer(screen);
    worker = detector(onMessage, fail);
  } catch {
    fail("Требуется аппаратное ускорение WebGL 2. Проверьте настройки Chrome.");
    return;
  }
  if (globalThis.chrome?.tabs?.get && /^\d+$/.test(tab)) {
    recheck = watchTab(chrome.tabs, Number(tab), () => config, reason => {
      blocked = reason;
      epoch++;
      pending = false;
      if (reason) cover("hidden", reason);
      else if (hidden) cover("hidden", "Нажмите пробел, чтобы возобновить обработку.");
      else cover("checking", "Ждём новый кадр вкладки.");
    }, signal);
  }
  capture(tab, video, signal).then(track => {
    if (signal.aborted) return;
    track.addEventListener("ended", () => fail("Захват завершён. Откройте окно заново из нужной вкладки."));
    track.addEventListener("mute", () => fail("Вкладка перестала передавать видео."));
    capturing = true;
    if (ready) clearTimeout(watchdog);
    tick();
  }).catch(() => {
    fail("Запустите StreamVeil Live с обычной вкладки. Служебные страницы Chrome и защищённое видео недоступны.");
  });
}
