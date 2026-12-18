// wav.js - sounds as numbers: reading WAV (and OGG, MP3 through the browser), writing 16-bit WAV, changing them, finding
// their pitch, simple waves for instruments, and the waveform that pages show. A sound is {rate, ch: [Float32Array, ...]}.
// Holds no game data.
import {t, el} from './core.js';

// ---- files ------------------------------------------------------------------------------------------------------------
export function readWav(bytes) {                             // null: not a WAV this can read
  const d = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), tag = p => String.fromCharCode(...bytes.subarray(p, p + 4));
  if (bytes.length < 44 || tag(0) !== 'RIFF' || tag(8) !== 'WAVE') return null;
  let kind = 0, n = 0, rate = 0, bits = 0;
  for (let p = 12; p + 8 <= bytes.length;) {
    const size = d.getUint32(p + 4, true), at = p + 8;
    if (tag(p) === 'fmt ') { kind = d.getUint16(at, true); n = d.getUint16(at + 2, true); rate = d.getUint32(at + 4, true); bits = d.getUint16(at + 14, true); if (kind === 0xFFFE) kind = d.getUint16(at + 24, true); }
    if (tag(p) === 'data' && rate && n) {
      const w = bits / 8, get = kind === 3 && bits === 32 ? q => d.getFloat32(q, true) : kind !== 1 ? null : bits === 16 ? q => d.getInt16(q, true) / 32768 : bits === 8 ? q => (d.getUint8(q) - 128) / 128
        : bits === 24 ? q => (d.getInt8(q + 2) << 16 | d.getUint16(q, true)) / 8388608 : bits === 32 ? q => d.getInt32(q, true) / 2147483648 : null;
      if (!get) return null;
      const frames = Math.floor(Math.min(size, bytes.length - at) / (w * n)), ch = Array.from({length: Math.min(n, 2)}, () => new Float32Array(frames));
      ch.forEach((x, c) => { for (let i = 0; i < frames; i++) x[i] = get(at + (i * n + c) * w); });
      return frames ? {rate, ch} : null;
    }
    p = at + size + (size & 1);
  }
  return null;
}
export function writeWav({rate, ch}) {
  const n = ch[0].length, c = ch.length, b = new Uint8Array(44 + 2 * n * c), d = new DataView(b.buffer);
  const tag = (p, s) => { for (let i = 0; i < 4; i++) b[p + i] = s.charCodeAt(i); };
  tag(0, 'RIFF'); d.setUint32(4, b.length - 8, true); tag(8, 'WAVE'); tag(12, 'fmt '); d.setUint32(16, 16, true); d.setUint16(20, 1, true); d.setUint16(22, c, true);
  d.setUint32(24, rate, true); d.setUint32(28, rate * 2 * c, true); d.setUint16(32, 2 * c, true); d.setUint16(34, 16, true); tag(36, 'data'); d.setUint32(40, 2 * n * c, true);
  for (let i = 0, p = 44; i < n; i++) for (let k = 0; k < c; k++, p += 2) d.setInt16(p, Math.max(-32768, Math.min(32767, Math.round(ch[k][i] * 32768))), true);
  return b;
}
const fromBuffer = b => ({rate: b.sampleRate, ch: Array.from({length: Math.min(2, b.numberOfChannels)}, (_, i) => new Float32Array(b.getChannelData(i)))});
export async function decode(bytes) {                        // any sound the browser reads, as a pack may hold it
  let w = readWav(bytes);
  if (!w) {
    try { w = fromBuffer(await new OfflineAudioContext(2, 1, 48000).decodeAudioData(bytes.slice().buffer)); }
    catch { throw Error(t('لا يمكن قراءة هذا الملف الصوتي. الصيغ المقبولة: WAV وOGG وMP3.', 'This sound file cannot be read. WAV, OGG and MP3 work.')); }
  }
  return w.rate < 32000 ? resample(w, 32000) : w.rate > 48000 ? resample(w, 48000) : w;
}
export async function resample(w, rate) {
  if (w.rate === rate) return w;
  const n = Math.max(1, Math.round(w.ch[0].length * rate / w.rate));
  if (w.rate < 8000 || w.rate > 96000) {                       // outside what browsers take: straight lines between the samples
    const k = w.rate / rate;
    return {rate, ch: w.ch.map(x => Float32Array.from({length: n}, (_, i) => { const p = i * k, a = Math.floor(p), y = x[Math.min(a, x.length - 1)]; return y + (x[Math.min(a + 1, x.length - 1)] - y) * (p - a); }))};
  }
  const c = new OfflineAudioContext(w.ch.length, n, rate), b = c.createBuffer(w.ch.length, w.ch[0].length, w.rate), s = c.createBufferSource();
  w.ch.forEach((x, i) => b.copyToChannel(x, i));
  s.buffer = b;
  s.connect(c.destination);
  s.start();
  return fromBuffer(await c.startRendering());
}

// ---- changes (each gives a new sound) ----------------------------------------------------------------------------------
export const seconds = w => w.ch[0].length / w.rate;
const each = (w, fn) => ({rate: w.rate, ch: w.ch.map(fn)});
const place = (w, s) => Math.max(0, Math.min(w.ch[0].length, Math.round(s * w.rate)));
export const peak = w => w.ch.reduce((m, x) => { for (const v of x) { const a = v < 0 ? -v : v; if (a > m) m = a; } return m; }, 0);
export const keep = (w, a, b) => each(w, x => x.slice(place(w, a), Math.max(place(w, a) + 1, place(w, b))));
export const takeOut = (w, a, b) => { const p = place(w, a), q = place(w, b); return p === 0 && q >= w.ch[0].length ? w : each(w, x => { const o = new Float32Array(x.length - (q - p)); o.set(x.subarray(0, p)); o.set(x.subarray(q), p); return o; }); };
export const gain = (w, g, a = 0, b = Infinity) => { const p = place(w, a), q = b === Infinity ? w.ch[0].length : place(w, b); return each(w, x => x.map((v, i) => i >= p && i < q ? v * g : v)); };
export const normalise = (w, to = 0.95) => { const m = peak(w); return m ? gain(w, to / m) : w; };
export const reverse = w => each(w, x => x.slice().reverse());
export const mono = w => w.ch.length < 2 ? w : {rate: w.rate, ch: [w.ch[0].map((v, i) => (v + w.ch[1][i]) / 2)]};
export function fade(w, from, to, out) {                      // rises (or falls) between two moments
  const p = place(w, from), q = Math.max(p + 1, place(w, to));
  return each(w, x => x.map((v, i) => { const k = i < p ? 0 : i >= q ? 1 : (i - p) / (q - p); return v * (out ? 1 - k : k); }));
}
export const speed = (w, k) => resample({rate: w.rate * k, ch: w.ch}, w.rate);      // quicker is also higher
export function stretch(w, k) {                               // k times as long, the same pitch: pieces that overlap where they fit best
  const size = Math.round(w.rate * 0.05), hop = size >> 1, look = size >> 2, x0 = w.ch[0], n = Math.max(1, Math.round(x0.length * k));
  const win = Float32Array.from({length: size}, (_, i) => 0.5 - 0.5 * Math.cos(2 * Math.PI * i / size)), out = w.ch.map(() => new Float32Array(n + size)), sum = new Float32Array(n + size);
  let last = 0;
  for (let o = 0; o < n; o += hop) {
    const want = Math.round(o / k);
    let at = want;
    if (o) {
      let best = -Infinity;
      for (let q = Math.max(0, want - look); q <= want + look; q += 2) {
        let s = 0;
        for (let i = 0; i < hop; i += 4) s += (x0[last + hop + i] || 0) * (x0[q + i] || 0);
        if (s > best) { best = s; at = q; }
      }
    }
    for (let i = 0; i < size; i++) { sum[o + i] += win[i]; out.forEach((y, c) => { y[o + i] += win[i] * (w.ch[c][at + i] || 0); }); }
    last = at;
  }
  return {rate: w.rate, ch: out.map(y => y.slice(0, n).map((v, i) => sum[i] > 1e-3 ? v / Math.max(sum[i], 0.2) : v))};
}

let ctx = null, node = null;
export function listen(w, a = 0, b = seconds(w)) {            // in the browser, without the game: a part, or a sound no file has yet
  ctx ||= new AudioContext();
  ctx.resume();
  node?.stop();
  const buf = ctx.createBuffer(w.ch.length, w.ch[0].length, w.rate);
  w.ch.forEach((x, i) => buf.copyToChannel(x, i));
  node = ctx.createBufferSource();
  node.buffer = buf;
  node.connect(ctx.destination);
  node.start(0, a, Math.max(0.01, b - a));
}

// ---- pitch ---------------------------------------------------------------------------------------------------------------
export const hzOf = key => 440 * 2 ** ((key - 45) / 12);       // key 0 is C1, 45 the A of 440 Hz
export const keyOf = hz => 45 + 12 * Math.log2(hz / 440);
export function pitchOf(w) {                                  // the pitch of its loudest part in Hz, 0: it has none
  const x = mono(w).ch[0], size = Math.min(8192, x.length >> 1), most = Math.min(size, Math.round(w.rate / 30));
  if (size < 64) return 0;
  let at = 0, loud = 0;
  for (let p = 0; p + 2 * size <= x.length; p += size >> 1) { let s = 0; for (let i = 0; i < 2 * size; i += 8) s += x[p + i] ** 2; if (s > loud * 1.1) { loud = s; at = p; } }
  const d = new Float32Array(most + 2);
  for (let l = 1; l < d.length; l++) { let s = 0; for (let i = 0; i < size; i++) { const q = x[at + i] - (x[at + i + l] || 0); s += q * q; } d[l] = s; }
  let sum = 0, hit = 0;
  const m = d.map((v, l) => l ? v * l / ((sum += v) || 1) : 1);
  for (let l = Math.floor(w.rate / 4500) + 2; l < most; l++) if (m[l] < 0.15 && m[l] <= m[l - 1] && m[l] <= m[l + 1]) { hit = l; break; }
  if (!hit) return 0;
  const [a, b, c] = [m[hit - 1], m[hit], m[hit + 1]], z = a - 2 * b + c;
  return w.rate / (hit + (z ? (a - c) / (2 * z) : 0));
}

// ---- simple instruments: one held tone that loops, or one beat -------------------------------------------------------------
export const WAVES = [['sine', 'ناعم', 'Soft'], ['triangle', 'ناي', 'Flute'], ['square', 'مربع', 'Square'], ['pulse', 'نبضة', 'Pulse'], ['saw', 'منشار', 'Saw'], ['organ', 'أورغن', 'Organ'],
  ['strings', 'أوتار', 'Strings'], ['kick', 'طبل كبير', 'Kick drum'], ['snare', 'طبل صغير', 'Snare drum'], ['hat', 'صنج', 'Hi-hat']];
export const shape = (kind, p) => { p -= Math.floor(p); return kind === 'sine' ? Math.sin(2 * Math.PI * p) : kind === 'triangle' ? 1 - 4 * Math.abs(p - 0.5) : kind === 'square' ? (p < 0.5 ? 1 : -1) : kind === 'pulse' ? (p < 0.2 ? 1 : -0.4) : 2 * p - 1; };
export function simpleWave(kind) {                            // {wav, key, tune, loop, adsr}
  const rate = 32000;
  if (['kick', 'snare', 'hat'].includes(kind)) {
    let p = 0, old = 0;
    const len = {kick: 0.32, snare: 0.24, hat: 0.07}[kind], x = Float32Array.from({length: Math.round(len * rate)}, (_, i) => {
      const s = i / rate, n = Math.random() * 2 - 1, hi = n - old;
      old = n;
      p += (kind === 'kick' ? 45 + 130 * Math.exp(-s * 28) : 190) / rate;
      return kind === 'kick' ? Math.sin(2 * Math.PI * p) * Math.exp(-s * 11) : kind === 'snare' ? 0.35 * Math.sin(2 * Math.PI * p) * Math.exp(-s * 25) + 0.6 * n * Math.exp(-s * 19) : 0.45 * hi * Math.exp(-s * 55);
    });
    return {wav: normalise({rate, ch: [x]}, 0.9), key: 36};
  }
  const cycles = kind === 'strings' ? 200 : 8, hz = hzOf(36), n = Math.round(cycles * rate / hz), x = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    const p = i / n * cycles;
    if (kind === 'organ') x[i] = [1, 2, 3, 4, 6, 8].reduce((s, h, k) => s + Math.sin(2 * Math.PI * h * p) / (1 + k * 0.8), 0);
    else if (kind === 'strings') for (const off of [-1, 0, 1]) for (let h = 1; h <= 9; h++) x[i] += Math.sin(2 * Math.PI * h * (cycles + off) * i / n) / h ** 1.2;
    else if (kind === 'sine') x[i] = Math.sin(2 * Math.PI * p);
    else for (let h = 1; h < 16000 / hz; h++) { const s = Math.sin(2 * Math.PI * h * p); x[i] += kind === 'saw' ? s / h : kind === 'square' ? (h & 1 ? s / h : 0) : kind === 'triangle' ? (h & 1 ? Math.cos(2 * Math.PI * h * p) / (h * h) : 0) : Math.sin(Math.PI * h * 0.2) * Math.cos(2 * Math.PI * h * p) / h; }
  }
  return {wav: normalise({rate, ch: [x]}, 0.7), key: 36, tune: +(hz * n / (cycles * rate)).toFixed(5), loop: 0, adsr: {strings: [8, 5, 7, 0], organ: [15, 7, 7, 0]}[kind] || [14, 5, 5, 8]};
}

// ---- the waveform ------------------------------------------------------------------------------------------------------------
// opt: {view: {a, b, from, to} kept by the page (a-b what is marked, from-to what is shown, in seconds), act, height,
//       handles: [{at, label, color, set(seconds)}], marked(a, b)}
export function waveform(w, opt = {}) {
  const v = opt.view || {}, len = seconds(w), x = w.ch[0], H = opt.height || 130;
  if (v.to == null || v.to > len) { v.from = 0; v.to = len; }
  const c = el('canvas.wave', {data: {act: opt.act || 'wave', key: opt.act || 'wave'}, tabIndex: 0, style: {height: H + 'px'}});
  const sec = e => { const r = c.getBoundingClientRect(); return Math.max(0, Math.min(len, v.from + (e.clientX - r.left) / r.width * (v.to - v.from))); };
  const draw = () => {
    const W = c.width = Math.max(50, c.clientWidth || 600), g = c.getContext('2d'), px = s => (s - v.from) / (v.to - v.from) * W;
    c.height = H;
    if (v.b > v.a) { g.fillStyle = '#4fb3a540'; g.fillRect(px(v.a), 0, px(v.b) - px(v.a), H); }
    g.fillStyle = '#343a4a'; g.fillRect(0, H / 2, W, 1);
    g.fillStyle = '#4fb3a5';
    const per = (v.to - v.from) * w.rate / W;
    for (let i = 0; i < W; i++) {
      const p = Math.floor(v.from * w.rate + i * per), q = Math.max(p + 1, Math.floor(p + per)), step = Math.max(1, Math.floor((q - p) / 60));
      let lo = 1, hi = -1;
      for (let k = p; k < q && k < x.length; k += step) { if (x[k] < lo) lo = x[k]; if (x[k] > hi) hi = x[k]; }
      if (hi >= lo) g.fillRect(i, (1 - hi) * H / 2, 1, Math.max(1, (hi - lo) * H / 2));
    }
    g.font = '11px sans-serif'; g.fillStyle = '#9aa3b8';
    const unit = [0.001, 0.005, 0.01, 0.05, 0.1, 0.5, 1, 5, 10, 30, 60].find(u => u / (v.to - v.from) * W > 60) || 120;
    for (let s = Math.ceil(v.from / unit) * unit; s < v.to; s += unit) { g.fillRect(px(s), H - 5, 1, 5); g.fillText(+s.toFixed(3), px(s) + 3, H - 3); }
    for (const h of opt.handles || []) { g.fillStyle = h.color || '#e8a04c'; g.fillRect(px(h.at) - 1, 0, 2, H); g.fillRect(px(h.at) - 5, 0, 10, 12); g.fillText(h.label, Math.min(px(h.at) + 8, W - 60), 11); }
  };
  c.addEventListener('pointerdown', e => {
    c.setPointerCapture(e.pointerId);
    const s = sec(e), r = c.getBoundingClientRect(), near = (opt.handles || []).find(h => Math.abs((h.at - v.from) / (v.to - v.from) * r.width - (e.clientX - r.left)) < 8);
    const move = f => { const q = sec(f); if (near) near.at = q; else { v.a = Math.min(s, q); v.b = Math.max(s, q); } draw(); };
    c.onpointermove = move;
    c.onpointerup = f => { c.onpointermove = c.onpointerup = null; move(f); if (near) near.set(near.at); else { if (v.b - v.a < (v.to - v.from) / 200) v.a = v.b = null; draw(); opt.marked?.(v.a, v.b); } };
  });
  const zoom = (k, s = (v.from + v.to) / 2) => { const n = Math.max(0.002, Math.min(len, (v.to - v.from) * k)), f = (s - v.from) / (v.to - v.from); v.from = Math.max(0, Math.min(len - n, s - f * n)); v.to = v.from + n; draw(); };
  c.addEventListener('wheel', e => { e.preventDefault(); if (e.shiftKey) { const d = Math.max(-v.from, Math.min(len - v.to, (v.to - v.from) * Math.sign(e.deltaY || e.deltaX) / 8)); v.from += d; v.to += d; draw(); } else zoom(e.deltaY > 0 ? 1.25 : 0.8, sec(e)); }, {passive: false});
  new ResizeObserver(draw).observe(c);
  const small = (text, act, title, fn) => el('button', {title, data: {act: (opt.act || 'wave') + '-' + act}, onclick: fn}, text);
  return el('div.wavebox', {dir: 'ltr'}, c, el('div.row', {},
    small('+', 'in', t('تكبير', 'Zoom in'), () => zoom(0.5)), small('−', 'out', t('تصغير', 'Zoom out'), () => zoom(2)), small('⟷', 'all', t('كله', 'All of it'), () => zoom(1e9)),
    small('◀', 'left', t('إلى ما قبل', 'Earlier'), () => { const d = Math.min(v.from, (v.to - v.from) / 2); v.from -= d; v.to -= d; draw(); }), small('▶', 'right', t('إلى ما بعد', 'Later'), () => { const d = Math.min(len - v.to, (v.to - v.from) / 2); v.from += d; v.to += d; draw(); }),
    el('small.note', {}, len.toFixed(2) + ' s · ' + w.rate + ' Hz · ' + (w.ch.length > 1 ? t('ستيريو', 'stereo') : t('أحادي', 'mono')))));
}
