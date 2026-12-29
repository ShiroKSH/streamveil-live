import {crc32, deflateSync} from "node:zlib";

function uint(n) {
  const b = Buffer.alloc(4);
  b.writeUInt32BE(n);
  return b;
}

function chunk(name, body) {
  const payload = Buffer.concat([Buffer.from(name), body]);
  return Buffer.concat([uint(body.length), payload, uint(crc32(payload))]);
}

function sample(x, y) {
  const r = Math.hypot(Math.max(0, Math.abs(x - 16) - 9), Math.max(0, Math.abs(y - 16) - 9));
  if (r > 7) return 0;
  const left = 5.3 + .445 * (y - 8);
  const slit = 17 + .445 * (y - 8);
  return (y >= 8 && y < 24 && x >= left && x <= 32 - left &&
    !(x >= left + 6 && x < 32 - left - 6) && !(x >= slit && x < slit + 2.2 && y < 16)) ? 2 : 1;
}

// Draw the same mark at small sizes without bundling an image library.
export function icon(size) {
  const pixels = Buffer.alloc((4 * size + 1) * size);
  const lime = [192, 249, 86], ink = [18, 22, 24];
  let p = 0;
  for (let y = 0; y < size; y++) {
    p++;
    for (let x = 0; x < size; x++) {
      const area = [0, 0, 0];
      for (let i = 0; i < 8; i++) for (let j = 0; j < 8; j++)
        area[sample((x + (i + .5) / 8) * 32 / size, (y + (j + .5) / 8) * 32 / size)]++;
      const n = area[1] + area[2];
      for (let k = 0; k < 3; k++) pixels[p++] = n ? Math.round((ink[k] * area[2] + lime[k] * area[1]) / n) : 0;
      pixels[p++] = Math.round(n * 255 / 64);
    }
  }
  return Buffer.concat([
    Buffer.from("89504e470d0a1a0a", "hex"),
    chunk("IHDR", Buffer.concat([uint(size), uint(size), Buffer.from([8, 6, 0, 0, 0])])),
    chunk("IDAT", deflateSync(pixels)), chunk("IEND", Buffer.alloc(0))
  ]);
}
