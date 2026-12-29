import {createRenderer} from "../chrome/features/render/index.js";

// Run in a browser with a real WebGL2 context. The mask only covers the upper left.
export async function testRenderer() {
  const size = 128;
  const canvas = document.createElement("canvas");
  const target = createRenderer(canvas);
  const gl = canvas.getContext("webgl2");
  const image = new ImageData(size, size);
  const buffer = new Uint8Array(size * size * 4);
  for (let y = 0; y < size; y++) {
    for (let x = 0; x < size; x++) {
      const c = (x + y) % 2 ? 240 : 16;
      image.data.set([c, c, y, 255], (x + y * size) * 4);
    }
  }
  const bitmap = await createImageBitmap(image);
  try {
    for (const style of [0, 1, 2]) {
      target.draw(bitmap, new Float32Array([0, 0, .5, .5]), {style, strength: 16});
      gl.readPixels(0, 0, size, size, gl.RGBA, gl.UNSIGNED_BYTE, buffer);
      for (let y = 0; y < size; y++) {
        for (let x = 0; x < size; x++) {
          const index = (x + (size - y - 1) * size) * 4;
          const pixel = buffer[index];
          if (x >= 64 || y >= 64) {
            const original = (x + y * size) * 4;
            if (Math.abs(pixel - image.data[original]) > 1 || Math.abs(buffer[index + 2] - y) > 1)
              throw new Error("Unmasked pixels changed");
          } else if (style === 2 ? pixel > 16 : Math.abs(pixel - 128) > 3) {
            throw new Error("Unexpected mask output in mode " + style);
          }
          if (buffer[index + 3] !== 255) throw new Error("Transparent output");
        }
      }
    }
    for (const style of [0, 1, 2]) {
      target.draw(bitmap, new Float32Array([0, 0, 1, 1]),
        {style, strength: 16, zone: [.75, .75, 1, 1]}, new Float32Array([.25, .25, .50, .50]));
      gl.readPixels(0, 0, size, size, gl.RGBA, gl.UNSIGNED_BYTE, buffer);
      for (const [x, y] of [[48, 48], [112, 112]]) {
        const index = (x + (size - y - 1) * size) * 4;
        if (buffer[index] > 16 || buffer[index + 2] > 16 || buffer[index+3] !== 255)
          throw new Error("Overlapping private mask was not opaque");
      }
    }
    target.draw(bitmap, new Float32Array(), {style: 2, strength: 16});
    gl.readPixels(0, 0, size, size, gl.RGBA, gl.UNSIGNED_BYTE, buffer);
    if (buffer[(49 + (size - 49) * size) * 4] < 200) throw new Error("Previous text mask survived");
    target.clear();
    gl.readPixels(0, 0, size, size, gl.RGBA, gl.UNSIGNED_BYTE, buffer);
    if (buffer.some((c, i) => i % 4 === 3 ? c !== 255 : c > 16)) throw new Error("Blackout failed");
    for (const bad of [[NaN, 0, .5, .5], [0], Array(100).fill(0)]) {
      let rejected = false;
      try { target.draw(bitmap, bad, {style: 2, strength: 16}); } catch { rejected = true; }
      if (!rejected) throw new Error("Accepted invalid masks");
    }
  } finally {
    bitmap.close();
  }
}
