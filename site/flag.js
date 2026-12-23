// The waving checkered flag behind every page: RaceFlag_DrawSelf (game/RaceFlag.c)
// with its matrix, wave and shades, drawn by a small Gouraud rasteriser at PS1
// resolution with the GPU's 15-bit dithering. Without JavaScript the page keeps
// the still checkers of style.css.
(function () {
  "use strict";
  const canvas = document.createElement("canvas");
  canvas.className = "flag";
  canvas.setAttribute("aria-hidden", "true");
  const ctx = canvas.getContext("2d", { alpha: false });
  if (!ctx) return;

  const LINES = 240;      // canvas height in pixels
  const VIEW = 384;       // the 216-line screen in square units: 216 / 0.5625
  const FPS = 30;
  const SPEED = 0.3;      // slower than the game's flag, which nobody has to read over
  const PLAIN = 32;       // game time units in one 30 FPS frame
  const POINTS = 30;      // vertices down the flag
  const BEFORE = 10;      // extra columns past the retail 35, for wide windows
  const COLUMNS = 35 + BEFORE + 8;
  // data.matrixTitleFlag; row 1 also squashes to the 512x216 screen, undone by VIEW.
  const M = [[-0xe93, -0x2aa, -0x607], [0xea, -0x8cc, 0x1a9], [-0x662, 0x214, 0xe84]];
  const DITHER = [-4, 0, -3, 1, 2, -2, 3, -1, -3, 1, -4, 0, 3, -1, 2, -2];
  const sin = (a) => Math.sin((a * Math.PI) / 2048) * 4096;

  // data.checkerFlagVariables
  const wave = [0, 0x96, 0, 0xb4, 0];
  let elapsed = 0;
  let width = 0, image = null, pixels = null;
  const sx = new Float32Array(COLUMNS * POINTS);
  const sy = new Float32Array(COLUMNS * POINTS);
  const light = new Float32Array(COLUMNS);

  function step(w, advance) {
    w[4] += advance;
    if (w[4] / 32 > 4095) {
      w[4] %= 0x20000;
      w[0] += 512;
      w[1] = ((sin(w[0]) + 4095) * 32) / 8192 + 150;
      w[2] += 200;
      w[3] = ((sin(w[2]) + 4095) * 64) / 8192 + 180;
    }
    const phase = w[4] / 32;
    return [sin(phase) + 4095, sin(phase + 3200) + 4095];
  }

  function resize() {
    const w = Math.max(120, Math.min(860, Math.round((LINES * innerWidth) / innerHeight)));
    if (w === width) return;
    width = canvas.width = w;
    canvas.height = LINES;
    image = ctx.createImageData(w, LINES);
    pixels = new Uint32Array(image.data.buffer);
  }

  function triangle(ax, ay, ac, bx, by, bc, cx, cy, cc) {
    const area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
    if (!area) return;
    const y0 = Math.max(0, Math.ceil(Math.min(ay, by, cy))), y1 = Math.min(LINES - 1, Math.floor(Math.max(ay, by, cy)));
    const dx = ((bc - ac) * (cy - ay) - (cc - ac) * (by - ay)) / area;
    const dy = ((cc - ac) * (bx - ax) - (bc - ac) * (cx - ax)) / area;
    for (let y = y0; y <= y1; y++) {
      let left = Infinity, right = -Infinity;
      const edge = (px, py, qx, qy) => {
        if ((py <= y) === (qy <= y) && py !== y && qy !== y) return;
        const x = py === qy ? px : px + ((qx - px) * (y - py)) / (qy - py);
        if (x < left) left = x;
        if (x > right) right = x;
      };
      edge(ax, ay, bx, by); edge(bx, by, cx, cy); edge(cx, cy, ax, ay);
      const x0 = Math.max(0, Math.ceil(left)), x1 = Math.min(width - 1, Math.floor(right));
      let shade = ac + (x0 - ax) * dx + (y - ay) * dy;
      for (let x = x0, o = y * width + x0; x <= x1; x++, o++, shade += dx) {
        let v = (shade + DITHER[((y & 3) << 2) | (x & 3)]) >> 3;
        v = v < 0 ? 0 : v > 31 ? 31 : v;
        v = (v << 3) | (v >> 2);
        pixels[o] = 0xff000000 | (v << 16) | (v << 8) | v;
      }
    }
  }

  function draw(time) {
    resize();
    elapsed += time * 100;
    step(wave, wave[3] * time);
    // The columns ripple away from the first one, each 64 ticks further along.
    const w = wave.slice();
    w[4] = (((w[4] - BEFORE * w[3] * 64) % 0x20000) + 0x20000) % 0x20000;
    // The flag fills a 16:9 screen; zoom in for anything wider.
    const scale = (LINES / VIEW) * Math.max(1, width / LINES / 1.7), midX = width / 2, midY = LINES / 2;
    for (let c = 0; c < COLUMNS; c++) {
      const [height, lit] = step(w, c ? w[3] * 64 : 0);
      light[c] = lit;
      const depth = (height * w[1]) / 8192 + 640;
      const x = -3006 + (c - BEFORE) * 100;
      let ripple = elapsed / 32 + (c - BEFORE) * 256;
      for (let p = 0; p < POINTS; p++, ripple += 300) {
        const y = -910 + p * 94;
        const z = depth + ((sin(ripple) + 4095) * 32) / 8192;
        const pz = Math.max(64, (M[2][0] * x + M[2][1] * y + M[2][2] * z) / 4096);
        const i = c * POINTS + p;
        sx[i] = midX + ((M[0][0] * x + M[0][1] * y + M[0][2] * z) / 4096) * (256 / pz) * scale;
        sy[i] = midY + (((M[1][0] * x + M[1][1] * y + M[1][2] * z) / 4096) * (256 / pz) + 12) * scale / 0.5625;
      }
    }
    pixels.fill(0xff696969);
    // The first column is linked last, so it is drawn over the others.
    for (let c = COLUMNS - 1; c > 0; c--) {
      for (let p = 0; p < POINTS - 1; p++) {
        const a = (c - 1) * POINTS + p, b = c * POINTS + p;
        const dark = (((c - BEFORE + 64) >> 2) + (p >> 2)) & 1;
        const near = dark ? 105 : 130, far = dark ? 160 : 255;
        const ca = (light[c - 1] * near + (8192 - light[c - 1]) * far) / 8192;
        const cb = (light[c] * near + (8192 - light[c]) * far) / 8192;
        if (Math.max(sx[a], sx[b], sx[a + 1], sx[b + 1]) < 0 || Math.min(sx[a], sx[b], sx[a + 1], sx[b + 1]) > width) continue;
        triangle(sx[a], sy[a], ca, sx[b], sy[b], cb, sx[a + 1], sy[a + 1], ca);
        triangle(sx[b], sy[b], cb, sx[a + 1], sy[a + 1], ca, sx[b + 1], sy[b + 1], cb);
      }
    }
    ctx.putImageData(image, 0, 0);
  }

  // The side menu's FLAG row stops and starts it; reduced motion starts it still.
  const KEY = "ctr-flag";
  let waving = !matchMedia("(prefers-reduced-motion: reduce)").matches;
  try { const s = localStorage.getItem(KEY); if (s) waving = s === "on"; } catch (e) { /* storage off */ }
  let last = 0, frame = 0;
  function loop(now) {
    frame = requestAnimationFrame(loop);
    if (now - last < 1000 / FPS - 2) return;
    const ms = Math.min(100, now - last);
    last = now;
    draw((ms / 1000) * FPS * PLAIN * SPEED);
  }
  function apply() {
    cancelAnimationFrame(frame);
    if (waving) frame = requestAnimationFrame(loop);
    for (const b of document.querySelectorAll("[data-flag]")) {
      b.setAttribute("aria-pressed", String(waving));
      b.querySelector("[data-flag-state]").textContent = waving ? "On" : "Off";
    }
  }
  for (const b of document.querySelectorAll("[data-flag]")) {
    b.hidden = false;
    b.addEventListener("click", () => {
      waving = !waving;
      try { localStorage.setItem(KEY, waving ? "on" : "off"); } catch (e) { /* storage off */ }
      apply();
    });
  }
  document.body.prepend(canvas);
  draw(3000);
  addEventListener("resize", () => { if (!waving) draw(0); });
  apply();
})();
