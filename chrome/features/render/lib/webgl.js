const vertex = `#version 300 es
out vec2 uv;
void main() {
  vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
  uv = vec2(p.x, 1.0 - p.y);
}`;

const fragment = `#version 300 es
precision highp float;
uniform sampler2D frame;
uniform sampler2D privacy;
uniform bool redacting;
uniform int count;
uniform int style;
uniform float strength;
uniform vec4 masks[24];
in vec2 uv;
out vec4 color;
void main() {
  if (redacting && textureLod(privacy, uv, 0.0).r > 0.5) {
    color = vec4(0.038, 0.045, 0.055, 1.0);
    return;
  }
  bool covered = false;
  for (int i = 0; i < count; i++) {
    vec4 r = masks[i];
    if (uv.x >= r.x && uv.y >= r.y && uv.x <= r.z && uv.y <= r.w) {
      covered = true;
      break;
    }
  }
  if (!covered) { color = textureLod(frame, uv, 0.0); return; }
  if (style == 2) { color = vec4(0.038, 0.045, 0.055, 1.0); return; }
  vec2 stepUV = vec2(strength) / vec2(textureSize(frame, 0));
  float level = log2(strength);
  if (style == 1) {
    vec2 cell = (floor(uv / stepUV) + 0.5) * stepUV;
    color = vec4(textureLod(frame, cell, level).rgb, 1.0);
    return;
  }
  vec3 sum = vec3(0.0);
  for (int i = -1; i <= 1; i++) {
    for (int j = -1; j <= 1; j++) {
      float weight = float((2 - abs(i)) * (2 - abs(j)));
      sum += weight * textureLod(frame, uv + vec2(i, j) * stepUV, level).rgb;
    }
  }
  color = vec4(sum * 0.0625, 1.0);
}`;

export function createRenderer(canvas) {
  const gl = canvas.getContext("webgl2", {alpha: false, antialias: false, powerPreference: "high-performance"});
  if (!gl) throw new Error("Требуется WebGL 2. Проверьте аппаратное ускорение.");
  const program = gl.createProgram();
  for (const [type, source] of [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]]) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
    gl.attachShader(program, shader);
    gl.deleteShader(shader);
  }
  gl.linkProgram(program);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
  gl.useProgram(program);
  const uniform = key => gl.getUniformLocation(program, key);
  const count = uniform("count"), masks = uniform("masks[0]");
  const style = uniform("style"), strength = uniform("strength");
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  gl.uniform1i(uniform("frame"), 0);
  const redacting = uniform("redacting");
  const ink = new Uint8Array(640 * 384);
  gl.uniform1i(uniform("privacy"), 1);
  gl.activeTexture(gl.TEXTURE1);
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.R8, 640, 384);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.activeTexture(gl.TEXTURE0);

  function solid(boxes) {
    for (let i = 0; i < boxes.length; i += 4) {
      const x = Math.floor(boxes[i] * 640), y = Math.floor(boxes[i + 1] * 384);
      const right = Math.min(640, 1 + Math.floor(boxes[i + 2] * 640));
      const bottom = Math.min(384, 1 + Math.floor(boxes[i + 3] * 384));
      if (!(x >= 0 && y >= 0 && right > x && bottom > y)) throw new Error("Invalid redaction");
      for (let row = y; row < bottom; row++) ink.fill(255, row * 640 + x, row * 640 + right);
    }
  }
  return {
    clear() {
      gl.clearColor(.025, .03, .04, 1);
      gl.clear(gl.COLOR_BUFFER_BIT);
    },
    draw(bitmap, regions, config, locks = []) {
      if (regions.length > 96 || regions.length % 4 || !regions.every(Number.isFinite))
        throw new Error("Invalid mask");
      if (canvas.width !== bitmap.width || canvas.height !== bitmap.height) {
        canvas.width = bitmap.width;
        canvas.height = bitmap.height;
        gl.viewport(0, 0, canvas.width, canvas.height);
      }
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, bitmap);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, regions.length ? gl.LINEAR_MIPMAP_LINEAR : gl.LINEAR);
      if (regions.length) {
        gl.generateMipmap(gl.TEXTURE_2D);
        gl.uniform4fv(masks, regions);
      }
      gl.uniform1i(count, regions.length / 4);
      const zone = config.zone;
      if (locks.length > 1024 || locks.length % 4 || !locks.every(Number.isFinite) ||
          (zone && (zone.length !== 4 || !zone.every(Number.isFinite)))) throw new Error("Invalid redaction");
      if (locks.length || zone) {
        ink.fill(0);
        solid(locks);
        if (zone) solid(zone);
        gl.activeTexture(gl.TEXTURE1);
        gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 640, 384, gl.RED, gl.UNSIGNED_BYTE, ink);
        gl.activeTexture(gl.TEXTURE0);
      }
      gl.uniform1i(redacting, locks.length || zone ? 1 : 0);
      gl.uniform1i(style, config.style);
      gl.uniform1f(strength, config.strength);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
      if (gl.getError() !== gl.NO_ERROR || gl.isContextLost()) throw new Error("GPU draw failed");
    }
  };
}
