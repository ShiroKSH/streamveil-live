export function controls(form, apply) {
  const elements = form.elements;
  function read() {
    const config = {
      style: Number(elements.namedItem("style").value),
      strict: elements.strict.checked,
      scene: elements.scene.checked
    };
    for (const key of ["strength", "threshold", "padding"]) {
      config[key] = elements[key].valueAsNumber;
      const text = config[key] + (key === "strength" ? " пкс" : "%");
      elements[key + "Val"].value = text;
      elements[key].setAttribute("aria-valuetext", text);
    }
    elements.strength.disabled = config.style === 2;
    return config;
  }
  form.addEventListener("input", () => apply(read()));
  form.addEventListener("reset", () => queueMicrotask(() => apply(read())));
  form.addEventListener("submit", event => event.preventDefault());
  return read();
}
