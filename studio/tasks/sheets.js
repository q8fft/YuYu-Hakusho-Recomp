// sheets.js - pictures together on sheets and back again: equal cells with one scale, one floor and the anchors in line; finding
// the plain ground of what came back, fitting the whole sheet onto what went out, cutting it by cell and measuring every figure
// against the original and against the others. Nothing but numbers and pixels: no page, no pack, no agent. Holds no game data.
// A picture is {w, h, d}: d one value a pixel (a << 24 | b << 16 | g << 8 | r), 0 clear. "Game pixels" are those of the original.
import {lab, far} from '../js/style_check.js';

const clamp = (x, a, b) => Math.min(b, Math.max(a, x));
export const rgb = v => [v & 255, v >>> 8 & 255, v >>> 16 & 255, v >>> 24];
export const abgr = (r, g, b, a = 255) => (a << 24 | b << 16 | g << 8 | r) >>> 0;
const apart = (a, b) => Math.max(Math.abs(a[0] - b[0]), Math.abs(a[1] - b[1]), Math.abs(a[2] - b[2]));

// ---- going out -----------------------------------------------------------------------------------------------------------
const GROUNDS = [[255, 0, 255], [0, 255, 0], [0, 255, 255], [0, 0, 255], [255, 255, 0]];
export function groundFor(colors) {                          // the plain colour farthest from all of the figure's
  const L = colors.map(c => lab(c[0], c[1], c[2]));
  return GROUNDS.map(g => [Math.min(...L.map(c => far(c, lab(...g))), 9), g]).sort((a, b) => b[0] - a[0])[0][1];
}
export const bounds = ({w, h, d}, least = 1) => { let a = w, b = h, c = -1, e = -1; for (let i = 0; i < d.length; i++) if (d[i] >>> 24 >= least) { const x = i % w, y = i / w | 0; if (x < a) a = x; if (x > c) c = x; if (y < b) b = y; e = y; } return c < 0 ? null : {x: a, y: b, w: c - a + 1, h: e - b + 1}; };
export function clip(p, r) { const d = new Uint32Array(r.w * r.h); for (let y = Math.max(0, -r.y); y < r.h && y + r.y < p.h; y++) for (let x = Math.max(0, -r.x); x < r.w && x + r.x < p.w; x++) d[y * r.w + x] = p.d[(y + r.y) * p.w + x + r.x]; return {w: r.w, h: r.h, d}; }
/* src onto dst with its corner at x, y and kx by ky pixels of dst for one of src: repeated when larger, averaged when smaller */
export function place(dst, src, x, y, kx, ky = kx) {
  const X0 = Math.max(0, Math.round(x)), Y0 = Math.max(0, Math.round(y)), X1 = Math.min(dst.w, Math.round(x + src.w * kx)), Y1 = Math.min(dst.h, Math.round(y + src.h * ky));
  const small = kx < .999 || ky < .999;
  for (let b = Y0; b < Y1; b++) for (let a = X0; a < X1; a++) {
    const u = (a + .5 - x) / kx, v = (b + .5 - y) / ky;
    const c = small ? mean(src, u - .5 / kx, v - .5 / ky, 1 / kx, 1 / ky) : src.d[clamp(Math.floor(v), 0, src.h - 1) * src.w + clamp(Math.floor(u), 0, src.w - 1)], n = c >>> 24;
    if (n === 255) dst.d[b * dst.w + a] = c;
    else if (n) { const q = rgb(c), o = rgb(dst.d[b * dst.w + a]), A = n / 255, B = o[3] / 255 * (1 - A), s = A + B; dst.d[b * dst.w + a] = abgr(...[0, 1, 2].map(k => Math.round((q[k] * A + o[k] * B) / s)), Math.round(s * 255)); }
  }
}
function mean(p, x, y, w, h) {                               // the colour of a part of a picture, by how much of each pixel lies in it
  let r = 0, g = 0, b = 0, a = 0, all = 0;
  for (let j = Math.floor(y); j < y + h - 1e-6; j++) for (let i = Math.floor(x); i < x + w - 1e-6; i++) {
    const n = (Math.min(i + 1, x + w) - Math.max(i, x)) * (Math.min(j + 1, y + h) - Math.max(j, y));
    all += n;
    if (i < 0 || j < 0 || i >= p.w || j >= p.h) continue;
    const c = p.d[j * p.w + i], k = (c >>> 24) * n;
    r += (c & 255) * k; g += (c >>> 8 & 255) * k; b += (c >>> 16 & 255) * k; a += k;
  }
  return a < all ? 0 : abgr(Math.round(r / a), Math.round(g / a), Math.round(b / a), Math.round(a / all));
}
function most(p, x, y, w, h) {                               // the commonest colour of a part: one pixel of the game out of many
  const n = new Map();
  let clear = 0, all = 0;
  const m = Math.min(w, h) > 4 ? .15 : 0, X1 = Math.max(x + w * m + 1, x + w * (1 - m)), Y1 = Math.max(y + h * m + 1, y + h * (1 - m));
  for (let j = Math.floor(y + h * m + .5); j < Y1 - .49; j++) for (let i = Math.floor(x + w * m + .5); i < X1 - .49; i++) {
    all++;
    const c = i < 0 || j < 0 || i >= p.w || j >= p.h ? 0 : p.d[j * p.w + i];
    if (c >>> 24 < 128) { clear++; continue; }
    const k = c >>> 4 & 0xF0F0F, o = n.get(k);
    if (o) { o[0]++; o[1] += c & 255; o[2] += c >>> 8 & 255; o[3] += c >>> 16 & 255; } else n.set(k, [1, c & 255, c >>> 8 & 255, c >>> 16 & 255]);
  }
  if (clear * 2 >= all) return 0;
  const o = [...n.values()].sort((a, b) => b[0] - a[0])[0];
  return abgr(...[1, 2, 3].map(k => Math.round(o[k] / o[0])));
}

/* How the figures stand on sheets. items: [{w, h, ox, oy}] in game pixels; scale: at least so many pixels a game pixel;
 * limit: [w, h] the largest sheet the one who works on it can make; per: figures on a sheet at most; sizes: the sheets it can make.
 * -> {scale, cell: [w, h], anchor: [x, y], w, h, cols, rows, count}: pixels of the sheet, the same for all of them */
export function layout(items, {scale = 4, sizes = [[1024, 1024], [1536, 1024], [1024, 1536]], per = 8, room = 4, fixed = true} = {}) {
  const L = Math.max(1, ...items.map(i => i.ox)) + room, R = Math.max(1, ...items.map(i => i.w - i.ox)) + room, U = Math.max(1, ...items.map(i => i.oy)) + room, D = Math.max(0, ...items.map(i => i.h - i.oy)) + room;
  const cw = L + R, ch = U + D, want = Math.max(1, scale);
  let best = null;
  for (const [W, H] of sizes) {
    for (let cols = 1; cols <= items.length; cols++) for (let rows = 1; rows <= Math.ceil(items.length / cols) && cols * rows <= Math.max(per, 1); rows++) {
      let s = Math.min(W / cols / cw, H / rows / ch);
      s = s >= 1 ? Math.floor(s) : s;                         // whole pixels stay whole pixels
      const n = Math.min(items.length, cols * rows), sheets = Math.ceil(items.length / n), enough = Math.min(1, s / want), waste = 1 - n * cw * ch * s * s / (W * H);
      const mark = [-(enough < 1 ? 1 - enough : 0), -sheets, -(cols * rows - n) , s, -waste];
      if (!best || cmp(mark, best.mark) > 0) best = {mark, s, cols, rows, W, H};
    }
  }
  let {s, cols, rows, W, H} = best;
  if (!fixed || s < want && fixed !== 'hard') {               // nobody is bound to a size: the sheet is as large as it has to be
    s = Math.max(s, Math.ceil(want));
    W = Math.max(fixed ? W : 0, Math.ceil(cols * cw * s)); H = Math.max(fixed ? H : 0, Math.ceil(rows * ch * s));
  }
  const cell = [Math.floor(W / cols), Math.floor(H / rows)];
  return {scale: s, cell, anchor: [Math.round((cell[0] - cw * s) / 2 + L * s), Math.round((cell[1] - ch * s) / 2 + U * s)], w: W, h: H, cols, rows, count: Math.min(items.length, cols * rows)};
}
const cmp = (a, b) => { for (let i = 0; i < a.length; i++) if (Math.abs(a[i] - b[i]) > 1e-9) return a[i] - b[i]; return 0; };
export const cellAt = (y, n) => [n % y.cols * y.cell[0], (n / y.cols | 0) * y.cell[1]];
/* pics: [{w, h, d, kx, ky, ox, oy} or null] (ox, oy in their own pixels; kx, ky of them are one game pixel) in their cells */
export function sheet(y, pics, ground = null) {
  const p = {w: y.w, h: y.h, d: new Uint32Array(y.w * y.h)};
  if (ground) p.d.fill(abgr(...ground));
  pics.forEach((q, n) => { if (!q) return; const [x, t] = cellAt(y, n), a = y.scale / (q.kx || 1), b = y.scale / (q.ky || 1); place(p, q, x + y.anchor[0] - q.ox * a, t + y.anchor[1] - q.oy * b, a, b); });
  return p;
}

// ---- coming back: the ground ------------------------------------------------------------------------------------------------
/* what lies behind the figures: {alpha} clear already, {colors, off} one plain colour (or the two of a painted checkerboard), null nothing plain */
export function findGround(p, expected) {
  const edge = [], at = (x, y) => p.d[y * p.w + x], step = Math.max(1, Math.round((p.w + p.h) / 1500));
  for (const k of [0, 1, 2]) { for (let x = 0; x < p.w; x += step) edge.push(at(x, Math.min(k, p.h - 1)), at(x, Math.max(0, p.h - 1 - k))); for (let y = 0; y < p.h; y += step) edge.push(at(Math.min(k, p.w - 1), y), at(Math.max(0, p.w - 1 - k), y)); }
  if (edge.filter(c => c >>> 24 < 40).length > edge.length * .5) return {alpha: true};
  const bins = new Map();
  for (const c of edge) { const k = c >>> 4 & 0xF0F0F; bins.set(k, (bins.get(k) || 0) + 1); }
  const main = list => { const near = list[0], l = edge.filter(c => apart(rgb(c), near) <= 28); return l.length ? [0, 1, 2].map(k => Math.round(l.reduce((s, c) => s + rgb(c)[k], 0) / l.length)) : near; };
  const tops = [...bins].sort((a, b) => b[1] - a[1]).map(([k]) => [(k & 15) * 17, (k >>> 8 & 15) * 17, (k >>> 16 & 15) * 17]), colors = [main([tops[0]])];
  const covered = () => edge.filter(c => colors.some(g => apart(rgb(c), g) <= 40)).length / edge.length;
  if (covered() < .75) { const other = tops.find(c => apart(c, colors[0]) > 40); if (other) colors.push(main([other])); }
  if (covered() < .7) return null;
  const spread = edge.map(c => Math.min(...colors.map(g => apart(rgb(c), g)))).filter(x => x <= 40).sort((a, b) => a - b);
  return {colors, off: clamp(Math.round((spread[Math.floor(spread.length * .97)] || 0) * 1.5 + 14), 14, 60), ours: !!expected && apart(colors[0], expected) <= 70};
}
/* the ground becomes clear, and what is half ground at an edge half clear. hint(x, y): the original was clear there; own: the figure's
 * colours if it keeps them, by which what is left of our ground in its edges is known */
export function unground(p, g, hint, own = []) {
  if (!g || g.alpha) return p;
  const {w, h} = p, n = w * h, d = p.d.slice(), like = new Uint8Array(n), done = new Uint8Array(n), memo = new Map();
  const near = c => { let v = memo.get(c); if (v === undefined) { const q = rgb(c); memo.set(c, v = q[3] < 8 || g.colors.some(k => apart(q, k) <= g.off) ? 1 : 0); } return v; };
  for (let i = 0; i < n; i++) like[i] = near(d[i]);
  const stack = [], flood = i => { const part = [i]; done[i] = 1; stack.push(i); while (stack.length) { const k = stack.pop(), x = k % w; for (const q of [x ? k - 1 : -1, x < w - 1 ? k + 1 : -1, k - w, k + w]) if (q >= 0 && q < n && like[q] && !done[q]) { done[q] = 1; stack.push(q); part.push(q); } } return part; };
  const wipe = part => { for (const i of part) d[i] = 0; };
  for (let x = 0; x < w; x++) for (const i of [x, n - w + x]) if (like[i] && !done[i]) wipe(flood(i));
  for (let y = 0; y < h; y++) for (const i of [y * w, y * w + w - 1]) if (like[i] && !done[i]) wipe(flood(i));
  for (let i = 0; i < n; i++) if (like[i] && !done[i]) {       // closed in by the figure: ours for certain, or clear in the original too
    const part = flood(i);
    if (g.ours || hint && part.filter(k => hint(k % w, k / w | 0)).length > part.length * .6) wipe(part);
  }
  // a smooth drawing's edge is some pixels wide, and between two hairs all of them are mixed: look as far as that where the ground is ours
  const o = d.slice(), R = g.ours ? 4 : 2, around = R => {
    const by = new Uint8Array(n), to = new Uint8Array(n);
    for (let y = 0, i = 0; y < h; y++) for (let x = 0, last = -1e9; x < w; x++, i++) { if (!d[i]) { for (let a = Math.max(0, last + R + 1, x - R); a < x; a++) by[i - x + a] = 1; last = x; } if (x - last <= R) by[i] = 1; }
    for (let x = 0; x < w; x++) for (let y = 0, last = -1e9; y < h; y++) { const i = y * w + x; if (by[i]) { for (let b = Math.max(0, last + R + 1, y - R); b < y; b++) to[b * w + x] = 1; last = y; } if (y - last <= R) to[i] = 1; }
    return to;
  }, rim = around(R);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const i = y * w + x;
    if (!d[i] || !rim[i]) continue;
    const c = rgb(d[i]);
    const most = g.ours && g.colors.some(k => apart(c, k) < 130) ? 70 : 14;       // so near our ground is no colour of the figure: some of it must be ground
    let best = null, mark = 1e9;
    for (const k of g.colors) for (let b = Math.max(0, y - R); b <= Math.min(h - 1, y + R); b++) for (let a = Math.max(0, x - R); a <= Math.min(w - 1, x + R); a++) {
      const v = d[b * w + a];
      if (!v || v === d[i]) continue;
      const f = rgb(v), q = [0, 1, 2].map(m => f[m] - k[m]), len = q[0] ** 2 + q[1] ** 2 + q[2] ** 2, t = len ? [0, 1, 2].reduce((s, m) => s + (c[m] - k[m]) * q[m], 0) / len : 1;
      if (t > .93) continue;
      const miss = Math.hypot(...[0, 1, 2].map(m => c[m] - k[m] - t * q[m])), now = miss - .25 * Math.sqrt(len);       // the neighbour with the least ground in itself
      if (miss < most && now < mark) { mark = now; best = [t, f]; }
    }
    if (best) o[i] = abgr(best[1][0], best[1][1], best[1][2], Math.round(Math.max(0, best[0]) * 255));
  }
  if (g.ours) {                                                // ours is a pure colour the figure has nothing near: more of it than the figure's own colours have, from the edge on inwards, is ground
    const k = g.colors[0], [H, L] = [[0, 1, 2].filter(m => k[m] > 127), [0, 1, 2].filter(m => k[m] < 128)], much = c => Math.min(...H.map(m => c[m])) - Math.max(...L.map(m => c[m])), inner = [], seen = new Uint8Array(n);
    if (!own.length) { const wide = around(3 * R); for (let i = 0; i < n; i += 3) if (d[i] && !wide[i]) inner.push(much(rgb(d[i]))); }
    const most = Math.max(0, ...own.map(much), inner.length > 60 ? inner.sort((a, b) => a - b)[Math.floor(inner.length * .9)] : 0), go = [];
    for (let i = 0; i < n; i++) if (!d[i]) go.push(i);
    while (go.length) { const i = go.pop(), x = i % w, y = i / w | 0; for (let b = Math.max(0, y - 1); b <= Math.min(h - 1, y + 1); b++) for (let a = Math.max(0, x - 1); a <= Math.min(w - 1, x + 1); a++) { const q = b * w + a; if (d[q] && !seen[q]) { seen[q] = 1; if (much(rgb(d[q])) > most + 10) go.push(q); } } }
    for (let i = 0; i < n; i++) {
      if (!o[i] || !seen[i]) continue;
      const c = rgb(o[i]), v = much(c), s = Math.min(1, (v - most) / Math.max(1, much(k) - most));
      if (v > most + 10) o[i] = s > .95 ? 0 : abgr(...[0, 1, 2].map(m => clamp(Math.round((c[m] - s * k[m]) / (1 - s)), 0, 255)), Math.round(c[3] * (1 - s)));
    }
  }
  return {w, h, d: o};
}

/* specks smaller than `least` pixels go: what a generator leaves on the ground or in a corner */
export function dust(p, least) {
  const {w, h, d} = p, n = w * h, done = new Uint8Array(n), stack = [];
  for (let i = 0; i < n; i++) {
    if (done[i] || !d[i]) continue;
    const part = [i];
    done[i] = 1; stack.push(i);
    while (stack.length) { const k = stack.pop(), x = k % w, y = k / w | 0; for (let b = Math.max(0, y - 1); b <= Math.min(h - 1, y + 1); b++) for (let a = Math.max(0, x - 1); a <= Math.min(w - 1, x + 1); a++) { const q = b * w + a; if (d[q] && !done[q]) { done[q] = 1; stack.push(q); if (part.length < least) part.push(q); } } }
    if (part.length < least) for (const k of part) d[k] = 0;
  }
  return p;
}

// ---- coming back: where everything stands ----------------------------------------------------------------------------------------
/* The points of the originals on their sheet, one a game pixel: x, y in the sheet's pixels, on: the figure is there. Cells without an
 * original (a pose still to be drawn) have none. originals: [{w, h, d, kx, ky, ox, oy} or null] */
export function points(y, originals, only) {
  const X = [], Y = [], on = [], cw = y.cell[0] / y.scale, ch = y.cell[1] / y.scale, ax = y.anchor[0] / y.scale, ay = y.anchor[1] / y.scale;
  originals.forEach((q, n) => {
    if (!q || only != null && n !== only) return;
    const [cx, cy] = cellAt(y, n), kx = q.kx || 1, ky = q.ky || 1;
    for (let b = Math.ceil(-ay); b < ch - ay - .5; b++) for (let a = Math.ceil(-ax); a < cw - ax - .5; a++) {
      const u = Math.floor((a + .5) * kx + q.ox), v = Math.floor((b + .5) * ky + q.oy);
      X.push(cx + y.anchor[0] + (a + .5) * y.scale); Y.push(cy + y.anchor[1] + (b + .5) * y.scale);
      on.push(u >= 0 && v >= 0 && u < q.w && v < q.h && q.d[v * q.w + u] >>> 24 >= 128 ? 1 : 0);
    }
  });
  return {X: Float32Array.from(X), Y: Float32Array.from(Y), on: Uint8Array.from(on)};
}
/* how much of the two outlines falls together, 0 to 1. T: the sheet's pixel x stands at x * sx + tx of the picture */
export function overlap(P, p, T, step = 1) {
  let both = 0, any = 0;
  for (let i = 0; i < P.X.length; i += step) {
    const x = Math.floor(P.X[i] * T.sx + T.tx), y = Math.floor(P.Y[i] * T.sy + T.ty), n = x >= 0 && y >= 0 && x < p.w && y < p.h && p.d[y * p.w + x] >>> 24 >= 128;
    if (n && P.on[i]) both++;
    if (n || P.on[i]) any++;
  }
  return any ? both / any : 0;
}
/* from a first guess to the place that fits best; unit: the sheet's pixels of one game pixel; about: the point that stays when it grows */
function settle(P, p, T, unit, about, {far: reach = 8, grow = .06, free = true} = {}) {
  let best = {...T}, mark = overlap(P, p, best, 1), step = reach * unit, g = grow;
  const tryIt = q => { const m = overlap(P, p, q, 1); if (m > mark + 1e-4) { mark = m; best = q; return true; } return false; };
  const scaled = (q, a, b) => ({sx: q.sx * a, sy: q.sy * b, tx: q.tx + about[0] * q.sx * (1 - a), ty: q.ty + about[1] * q.sy * (1 - b)});
  while (step > unit * .12) {
    let moved = false;
    for (const [a, b] of [[1, 0], [-1, 0], [0, 1], [0, -1], [1, 1], [-1, -1], [1, -1], [-1, 1]]) moved = tryIt({...best, tx: best.tx + a * step * best.sx, ty: best.ty + b * step * best.sy}) || moved;
    if (g) for (const [a, b] of [[1 + g, 1 + g], [1 - g, 1 - g], ...(free ? [[1 + g, 1], [1 - g, 1], [1, 1 + g], [1, 1 - g]] : [])]) moved = tryIt(scaled(best, a, b)) || moved;
    if (!moved) { step /= 2; g /= 2; }
  }
  return {T: best, mark};
}
/* the whole sheet onto what went out: one shift and one scale for all figures of it, never one for each */
export function fitSheet(y, originals, p) {
  const P = points(y, originals), rx = p.w / y.w, ry = p.h / y.h, mid = [y.w / 2, y.h / 2], plain = {sx: rx, sy: ry, tx: 0, ty: 0};
  if (!P.on.includes(1)) return {T: plain, mark: 1, before: 1, shift: [0, 0], grown: [1, 1], moved: false};
  const s = Math.min(rx, ry), S = Math.max(rx, ry), about = k => ({sx: k, sy: k, tx: (p.w - y.w * k) / 2, ty: (p.h - y.h * k) / 2});
  const guesses = [plain, ...(Math.abs(rx / ry - 1) > .005 ? [about(s), about(S), {sx: s, sy: s, tx: 0, ty: 0}] : [])], before = overlap(P, p, plain);
  const start = guesses.map(T => [overlap(P, p, T), T]).sort((a, b) => b[0] - a[0]).slice(0, 2);
  const r = start.map(([, T]) => settle(P, p, T, y.scale, mid)).sort((a, b) => b.mark - a.mark)[0];
  const T = r.T, shift = [(T.tx + mid[0] * T.sx - mid[0] * rx) / rx / y.scale, (T.ty + mid[1] * T.sy - mid[1] * ry) / ry / y.scale], grown = [T.sx / rx, T.sy / ry];
  const worth = r.mark > before + .012 && (Math.hypot(...shift) > .35 || Math.abs(grown[0] - 1) > .006 || Math.abs(grown[1] - 1) > .006);
  return worth ? {T, mark: r.mark, before, shift, grown, moved: true} : {T: plain, mark: before, before, shift: [0, 0], grown: [1, 1], moved: false};
}
/* one figure against its original: how far off it stands and how much larger it is, in game pixels; nothing is changed by it */
export function fitOne(y, originals, p, T, n) {
  const P = points(y, originals, n), [cx, cy] = cellAt(y, n), foot = [cx + y.anchor[0], cy + y.anchor[1]], now = overlap(P, p, T);
  const r = settle(P, p, T, y.scale, foot, {far: 6, grow: .12, free: false}), k = r.T.sx / T.sx;
  if (r.mark < now + .01) return {iou: now, best: now, dx: 0, dy: 0, size: 1};
  return {iou: now, best: r.mark, dx: (r.T.tx + foot[0] * r.T.sx - foot[0] * T.sx - T.tx) / T.sx / y.scale, dy: (r.T.ty + foot[1] * r.T.sy - foot[1] * T.sy - T.ty) / T.sy / y.scale, size: k, T: r.T};
}

// ---- coming back: cutting ------------------------------------------------------------------------------------------------------------
/* cell n of picture p as a sprite of its own: {w, h, d, ox, oy, kx, ky} (kx by ky of its pixels are one game pixel), or null when nothing
 * is in it. factor: so many pixels a game pixel at most (0: as they came); game: one game pixel is one pixel, hard edges */
export function cut(y, p, T, n, {factor = 0, game = false} = {}) {
  const [cx, cy] = cellAt(y, n), kx = y.scale * T.sx, ky = y.scale * T.sy, AX = (cx + y.anchor[0]) * T.sx + T.tx, AY = (cy + y.anchor[1]) * T.sy + T.ty;
  const x0 = cx * T.sx + T.tx, y0 = cy * T.sy + T.ty, x1 = x0 + y.cell[0] * T.sx, y1 = y0 + y.cell[1] * T.sy;
  let q;
  if (game || factor && (kx > factor * 1.02 || ky > factor * 1.02)) {
    const f = game ? 1 : factor, l = Math.floor((AX - x0) / kx * f), u = Math.floor((AY - y0) / ky * f), w = l + Math.floor((x1 - AX) / kx * f), h = u + Math.floor((y1 - AY) / ky * f), a = kx / f, b = ky / f, d = new Uint32Array(w * h);
    for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) d[j * w + i] = (game ? most : mean)(p, AX + (i - l) * a, AY + (j - u) * b, a, b);
    q = {w, h, d, ox: l, oy: u, kx: f, ky: f};
  } else {
    const X = Math.round(x0), Y = Math.round(y0);
    q = {...clip(p, {x: X, y: Y, w: Math.max(1, Math.round(x1) - X), h: Math.max(1, Math.round(y1) - Y)}), ox: AX - X, oy: AY - Y, kx, ky};
  }
  const b = bounds(q, 24);
  if (!b) return null;
  const edge = [b.x <= 0, b.y <= 0, b.x + b.w >= q.w, b.y + b.h >= q.h].some(Boolean);
  return {...clip(q, b), ox: q.ox - b.x, oy: q.oy - b.y, kx: q.kx, ky: q.ky, edge};
}
export const area = q => { let n = 0; for (const c of q.d) if (c >>> 24 >= 128) n++; return n / (q.kx || 1) / (q.ky || 1); };       // in game pixels
/* how much of a figure is just the original's pixels blown up: the share of its pixels that have the colour that stood there */
export function kept(o, q, off = {dx: 0, dy: 0, size: 1}) {
  let n = 0, s = 0;
  for (let y = 0; y < q.h; y++) for (let x = 0; x < q.w; x++) {
    const c = q.d[y * q.w + x];
    if (c >>> 24 < 200) continue;
    const a = Math.floor(((x + .5 - q.ox) / q.kx - off.dx) / off.size * (o.kx || 1) + o.ox), b = Math.floor(((y + .5 - q.oy) / q.ky - off.dy) / off.size * (o.ky || 1) + o.oy), k = a >= 0 && b >= 0 && a < o.w && b < o.h ? o.d[b * o.w + a] : 0;
    n++;
    if (k >>> 24 >= 128 && Math.abs((c & 255) - (k & 255)) + Math.abs((c >>> 8 & 255) - (k >>> 8 & 255)) + Math.abs((c >>> 16 & 255) - (k >>> 16 & 255)) <= 12) s++;
  }
  return n ? s / n : 0;
}
/* the mean colour of the new figure over each colour of the original: [[count, L, a, b] or null for each of the colours].
 * off: where the new one stands, as fitOne measured it */
export function colourOf(o, q, palette, off = {dx: 0, dy: 0, size: 1}) {
  const P = palette.map(c => lab(c[0], c[1], c[2])), memo = new Map(), sum = palette.map(() => [0, 0, 0, 0]), kx = o.kx || 1, ky = o.ky || 1;
  for (let v = Math.ceil(-o.oy / ky); v < (o.h - o.oy) / ky; v++) for (let u = Math.ceil(-o.ox / kx); u < (o.w - o.ox) / kx; u++) {
    const a = Math.floor((u + .5) * kx + o.ox), b = Math.floor((v + .5) * ky + o.oy), c = a >= 0 && b >= 0 && a < o.w && b < o.h ? o.d[b * o.w + a] : 0;
    if (c >>> 24 < 128) continue;
    const x = Math.floor(((u + .5) * off.size + off.dx) * q.kx + q.ox), y = Math.floor(((v + .5) * off.size + off.dy) * q.ky + q.oy), m = x >= 0 && y >= 0 && x < q.w && y < q.h ? q.d[y * q.w + x] : 0;
    if (m >>> 24 < 128) continue;
    let k = memo.get(c);
    if (k === undefined) { const l = lab(c & 255, c >>> 8 & 255, c >>> 16 & 255); k = 0; for (let i = 1; i < P.length; i++) if (far(P[i], l) < far(P[k], l)) k = i; memo.set(c, k); }
    const l = lab(m & 255, m >>> 8 & 255, m >>> 16 & 255), s = sum[k];
    s[0]++; s[1] += l[0]; s[2] += l[1]; s[3] += l[2];
  }
  return sum.map(s => s[0] ? [s[0], s[1] / s[0], s[2] / s[0], s[3] / s[0]] : null);
}
/* how far apart two such lists are, weighted by how much there is of each. A finer drawing has thinner lines and more shades where one
 * colour was: that alone changes how light a colour's places are, so lightness counts over the whole figure and less than the hue */
export function colourGap(one, like) {
  let n = 0, s = 0, light = 0;
  one.forEach((c, i) => { const k = like[i]; if (!c || !k) return; const l = c[1] - k[1]; n += c[0]; s += c[0] * Math.hypot(.25 * l, c[2] - k[2], c[3] - k[3]); light += c[0] * l; });
  return n ? s / n + .4 * Math.abs(light) / n : 0;
}
export function middle(lists) {                              // what most of the figures have
  const mid = l => l.sort((a, b) => a - b)[l.length >> 1];
  return lists[0].map((_, k) => { const l = lists.map(x => x[k]).filter(c => c && c[0] > 3); return l.length ? [1, mid(l.map(c => c[1])), mid(l.map(c => c[2])), mid(l.map(c => c[3]))] : null; });
}
