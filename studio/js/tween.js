// tween.js - the frames between two drawings. Every spot of one drawing looks for where it went in the other; a frame in between takes
// the first one's pixels part of the way, and the second one's where the first has none. Pixels are moved, never mixed, so a
// frame has only colours the two have. Holds no game data.

const CLEAR = 1.2, LEVELS = [4, 2, 1];
const half = (p, k) => {                                     // every k-th pixel: the one seen most in its square
  const w = Math.ceil(p.w / k), h = Math.ceil(p.h / k), d = new p.d.constructor(w * h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const n = new Map();
    let best = 0, most = 0;
    for (let b = y * k; b < Math.min(p.h, y * k + k); b++) for (let a = x * k; a < Math.min(p.w, x * k + k); a++) { const v = p.d[b * p.w + a], c = (n.get(v) || 0) + 1; n.set(v, c); if (c > most) { most = c; best = v; } }
    d[y * w + x] = best;
  }
  return {w, h, d};
};
/* where each drawn pixel of a went in b: [dx, dy] for every pixel; far(u, v) says how unlike two colours are, 0 to 1 */
function follow(a, b, far) {
  let X = null, Y = null, pw = 0;
  for (const k of LEVELS) {
    const p = half(a, k), q = half(b, k), {w, h} = p, nx = new Int16Array(w * h), ny = new Int16Array(w * h), R = X ? 1 : 10, W = k === 1 ? 3 : 2;
    const unlike = (x, y, dx, dy) => {
      let s = 0;
      for (let j = -W; j <= W; j++) for (let i = -W; i <= W; i++) {
        const x1 = x + i, y1 = y + j, x2 = x1 + dx, y2 = y1 + dy;
        const u = x1 >= 0 && y1 >= 0 && x1 < w && y1 < h ? p.d[y1 * w + x1] : 0, v = x2 >= 0 && y2 >= 0 && x2 < w && y2 < h ? q.d[y2 * w + x2] : 0;
        if (u !== v) s += u && v ? far(u, v) : CLEAR;
      }
      return s;
    };
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      const at = y * w + x;
      if (!p.d[at]) continue;
      const from = new Set();                                  // where to look: around what the coarser look found, here and beside it
      if (X) for (let j = -1; j <= 1; j++) for (let i = -1; i <= 1; i++) { const c = ((y >> 1) + j) * pw + (x >> 1) + i; if ((x >> 1) + i >= 0 && (x >> 1) + i < pw && X[c] !== undefined) from.add(2 * X[c] + ',' + 2 * Y[c]); }
      else from.add('0,0');
      let best = Infinity;
      const tried = new Set();
      for (const f of from) {
        const [fx, fy] = f.split(',').map(Number);
        for (let dy = fy - R; dy <= fy + R; dy++) for (let dx = fx - R; dx <= fx + R; dx++) {
          const key = (dy + 512) * 1024 + dx + 512;
          if (tried.has(key)) continue;
          tried.add(key);
          const s = unlike(x, y, dx, dy) + .06 * k * (Math.abs(dx) + Math.abs(dy));
          if (s < best) { best = s; nx[at] = dx; ny[at] = dy; }
        }
      }
    }
    X = new Int16Array(w * h); Y = new Int16Array(w * h); pw = w;
    const mid = (n, x, y) => { const l = []; for (let j = -2; j <= 2; j++) for (let i = -2; i <= 2; i++) if (x + i >= 0 && y + j >= 0 && x + i < w && y + j < h && p.d[(y + j) * w + x + i]) l.push(n[(y + j) * w + x + i]); l.sort((c, e) => c - e); return l[l.length >> 1]; };
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (p.d[y * w + x]) { X[y * w + x] = mid(nx, x, y); Y[y * w + x] = mid(ny, x, y); }
  }
  return {X, Y};
}
const on = (p, L, U, w, h) => { const d = new p.d.constructor(w * h); for (let y = 0; y < p.h; y++) d.set(p.d.subarray(y * p.w, y * p.w + p.w), (y + U - p.oy) * w + L - p.ox); return {w, h, d}; };

/* n drawings between a and b ({w, h, d, full, ox, oy}, both of the same kind), standing on the same point */
export function between(a, b, n, far = () => 1) {
  const L = Math.max(a.ox, b.ox), U = Math.max(a.oy, b.oy), w = L + Math.max(a.w - a.ox, b.w - b.ox), h = U + Math.max(a.h - a.oy, b.h - b.oy);
  const A = on(a, L, U, w, h), B = on(b, L, U, w, h), go = follow(A, B, far), come = follow(B, A, far), out = [];
  for (let k = 1; k <= n; k++) {
    const t = k / (n + 1), near = t <= .5, d = new A.d.constructor(w * h), hit = new Uint8Array(w * h);
    const lay = (p, f, part, what) => {
      for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
        const c = p.d[y * w + x];
        if (!c) continue;
        const q = (y + Math.round(f.Y[y * w + x] * part)) * w + x + Math.round(f.X[y * w + x] * part), X = x + Math.round(f.X[y * w + x] * part);
        if (X >= 0 && X < w && q >= 0 && q < w * h && !hit[q]) { d[q] = c; hit[q] = what; }
      }
    };
    if (near) { lay(A, go, t, 1); } else lay(B, come, 1 - t, 1);
    // cracks the movement opened: there the other drawing shows, or else what stands beside them
    const other = near ? [B, come, 1 - t] : [A, go, t], second = new A.d.constructor(w * h);
    { const keep = d.slice(), was = hit.slice(); d.fill(0); hit.fill(0); lay(...other, 1); second.set(d); d.set(keep); hit.set(was); }
    // the figure without narrow gaps: made wider by three, then narrower again (a side it was cut off at counts as drawn)
    const grow = (m, v) => { const o = m.slice(); for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (m[y * w + x] === v) { if (x) o[y * w + x - 1] = v; if (x < w - 1) o[y * w + x + 1] = v; if (y) o[(y - 1) * w + x] = v; if (y < h - 1) o[(y + 1) * w + x] = v; } return o; };
    let m = Uint8Array.from(d, c => c ? 1 : 0);
    for (let i = 0; i < 3; i++) m = grow(m, 1);
    for (let i = 0; i < 3; i++) m = grow(m, 0);
    const open = new Uint8Array(w * h), [P, F, T] = near ? [A, go, t] : [B, come, 1 - t];      // gaps the drawing itself has move along
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      if (P.d[y * w + x]) continue;
      let by = -1, r0 = 99;
      for (let j = -3; j <= 3; j++) for (let i = -3; i <= 3; i++) { const X = x + i, Y = y + j; if (X >= 0 && Y >= 0 && X < w && Y < h && P.d[Y * w + X] && i * i + j * j < r0) { r0 = i * i + j * j; by = Y * w + X; } }
      if (by < 0) continue;
      const X = x + Math.round(F.X[by] * T), Y = y + Math.round(F.Y[by] * T);
      if (X >= 0 && Y >= 0 && X < w && Y < h) open[Y * w + X] = 1;
    }
    for (let round = 0; round < 6; round++) {
      const now = d.slice();
      for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
        const q = y * w + x;
        if (now[q] || !m[q] || open[q]) continue;
        const l = [x && now[q - 1], x < w - 1 && now[q + 1], y && now[q - w], y < h - 1 && now[q + w]].filter(Boolean);
        if (!l.length) continue;
        d[q] = second[q] || l.sort((u, v) => l.filter(z => z === v).length - l.filter(z => z === u).length)[0];
      }
    }
    for (let y = 1; y < h - 1; y++) for (let x = 1; x < w - 1; x++) {   // single pixels that lost their place
      const q = y * w + x;
      if (d[q] && !d[q - 1] && !d[q + 1] && !d[q - w] && !d[q + w] && !d[q - w - 1] && !d[q - w + 1] && !d[q + w - 1] && !d[q + w + 1]) d[q] = 0;
    }
    out.push({w, h, d, full: !!a.full, ox: L, oy: U});
  }
  return out;
}
