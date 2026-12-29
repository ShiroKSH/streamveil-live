const stored = "streamveil.settings.v2";
const clamp = (value, min, max) => Math.min(max, Math.max(min, value));

function preferences(form) {
  const inputs = Array.from(form.querySelectorAll("input[name], select[name]"));
  try {
    const saved = JSON.parse(localStorage.getItem(stored));
    if (saved) for (const input of inputs) {
      const value = saved[input.name];
      if (input.type === "checkbox" && typeof value === "boolean") input.checked = value;
      if (!Number.isInteger(value)) continue;
      if (input.type === "radio" && input.value === String(value)) input.checked = true;
      if (input.type === "select-one" && [0, 1, 2].includes(value)) input.value = String(value);
      if (["number", "range"].includes(input.type) && value >= +input.min && value <= +input.max)
        input.value = String(value);
    }
  } catch { /* A restricted profile can still use in-memory controls. */ }
  return () => {
    const save = {};
    for (const item of inputs) {
      if (item.type === "radio" && !item.checked) continue;
      if (!item.validity.valid || item.value === "") continue;
      save[item.name] = item.type === "checkbox" ? item.checked : Number(item.value);
    }
    try { localStorage.setItem(stored, JSON.stringify(save)); } catch {}
  };
}

function selectArea(form, screen, change) {
  const button = form.querySelector("#selectArea");
  const marker = document.getElementById("selection");
  const fields = form.elements;
  let start, active = false;
  function selecting(on) {
    active = on;
    start = null;
    marker.hidden = true;
    screen.classList.toggle("selecting", active);
    button.setAttribute("aria-pressed", String(on));
    button.textContent = on ? "Отменить выделение" : "Выделить на видео";
  }
  function point(event) {
    const bounds = screen.getBoundingClientRect();
    const scale = Math.min(bounds.width / screen.width, bounds.height / screen.height);
    const w = screen.width * scale, h = screen.height * scale;
    const dx = (bounds.width - w) / 2, dy = (bounds.height - h) / 2;
    const x = clamp((event.clientX - bounds.left - dx) / w, 0, 1);
    const y = clamp((event.clientY - bounds.top - dy) / h, 0, 1);
    return {x, y, left: dx + x * w, top: dy + y * h};
  }
  button.onclick = () => selecting(!active);
  screen.addEventListener("pointerdown", event => {
    if (!active || !event.isPrimary || event.button) return;
    screen.setPointerCapture(event.pointerId);
    start = point(event);
  });
  screen.addEventListener("pointermove", event => {
    if (!start || !event.isPrimary) return;
    const end = point(event);
    marker.hidden = false;
    Object.assign(marker.style, {
      left: Math.min(start.left, end.left) + "px", top: Math.min(start.top, end.top) + "px",
      width: Math.abs(start.left - end.left) + "px", height: Math.abs(start.top - end.top) + "px"
    });
  });
  screen.addEventListener("pointerup", event => {
    if (!start || !event.isPrimary) return;
    const end = point(event);
    if (Math.abs(end.left - start.left) > 2 && Math.abs(end.top - start.top) > 2) {
      const x = Math.floor(Math.min(start.x, end.x) * 100);
      const y = Math.floor(Math.min(start.y, end.y) * 100);
      fields.zone_left.value = x;
      fields.zone_top.value = y;
      fields.zone_width.value = Math.ceil(Math.max(start.x, end.x) * 100) - x;
      fields.zone_height.value = Math.ceil(Math.max(start.y, end.y) * 100) - y;
      fields.pin.checked = true;
      change();
    }
    selecting(false);
  });
  screen.addEventListener("pointercancel", () => selecting(false));
  form.addEventListener("reset", () => selecting(false));
  window.addEventListener("keydown", event => {
    if (event.code === "Escape" || event.code === "KeyF") selecting(false);
  });
}

export function controls(form, apply) {
  const elements = form.elements;
  const store = preferences(form);
  const el = key => form.querySelector("#" + key);
  const choices = [...form.querySelectorAll("[data-filter]")];
  const fields = [...form.querySelectorAll("[data-private]")];
  const count = items => items.filter(item => item.checked).length;
  const flags = (items, key) => items.reduce((all, item) =>
    item.checked && !item.disabled ? all | Number(item.dataset[key]) : all, 0);
  const readZone = () => {
    if (!elements.pin.checked) return null;
    const percent = name => {
      const input = elements["zone_" + name];
      const value = input.valueAsNumber;
      return clamp(Number.isFinite(value) ? value : Number(input.defaultValue), +input.min, +input.max) / 100;
    };
    const x = percent("left"), y = percent("top");
    return [x, y, Math.min(1, x + percent("width")), Math.min(1, y + percent("height"))];
  };
  function read() {
    const mode = Number(elements.privacy.value);
    const regions = choices.filter(item => Number(item.dataset.filter) < 128);
    elements.scene.disabled = regions.some(item => Number(item.dataset.filter) < 32 && !item.checked);
    elements.pages.disabled = elements.scene.disabled || !elements.scene.checked;
    elements.violence.disabled = !elements.blood.checked;
    el("privateFields").hidden = mode !== 1;
    const qr = elements.qr.checked;
    const status = ["Выкл.", count(fields) + " из " + fields.length, "Весь текст"][mode];
    el("textStatus").value = qr ? (mode ? status + ", QR" : "Только QR") : status;
    el("zoneStatus").value = elements.pin.checked ? "Вкл." : "Выкл.";
    el("bodyStatus").value = count(regions) + " из " + regions.length;
    el("siteStatus").value = count([elements.telegram, elements.sites, elements.gambling]) + " из 3";
    const config = {
      style: Number(elements.namedItem("style").value),
      strict: elements.strict.checked,
      categories: flags(choices, "filter"),
      telegram: elements.telegram.checked,
      sites: elements.sites.checked,
      gambling: elements.gambling.checked,
      fine: elements.fine.checked,
      privacy: [0, flags(fields, "private"), 128][mode] | (qr ? 256 : 0) |
        (elements.sites.checked ? 512 : 0) | (elements.gambling.checked ? 1024 : 0),
      zone: readZone()
    };
    for (const key of ["strength", "threshold", "padding"]) {
      config[key] = elements[key].valueAsNumber;
      const text = config[key] + (key === "strength" ? " пкс" : "%");
      elements[key + "Val"].value = text;
      elements[key].setAttribute("aria-valuetext", text);
    }
    elements.strength.disabled = config.style === 2;
    config.enabled = regions.some(item => item.checked && item.name !== "clothing") ||
      elements.blood.checked || Boolean(config.zone || config.privacy || config.telegram);
    return config;
  }
  const change = () => {
    const next = read();
    store();
    apply(next);
  };
  selectArea(form, document.getElementById("screen"), change);
  form.addEventListener("input", change);
  form.addEventListener("reset", () => queueMicrotask(change));
  form.addEventListener("submit", event => event.preventDefault());
  return read();
}
