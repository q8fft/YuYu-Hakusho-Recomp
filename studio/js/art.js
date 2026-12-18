// art.js - the pictures of the pack: drawing, colours, copying an original picture to change it, frame sequences, bringing in
// pictures of every kind the browser reads and Aseprite files, the style check, and seeing a picture in the game at once. Holds no game data.
import {S, t, el, on, emit, api, edit, page, go, ask, dialog, toast, button, select, card, note, field, choices, label, numberOf, origin, fileList, fileUrl, getFile, putFile, bytesOf, download} from './core.js';
import {duel, command, play, ticks, live} from './live.js';
import {pickPicture, row, tick} from './parts.js';
import {readPng, writePng, readAny, PICTURES} from './png.js';
import {readAse} from './ase.js';
import {checkStyle, lab, far} from './style_check.js';
import {between} from './tween.js';

document.head.append(el('link', {rel: 'stylesheet', href: 'css/art.css'}));

// A picture here is {w, h, d, full, ox, oy}: d holds one value a pixel, 0 is clear; colour numbers (Uint8Array, the
// fighter's 1-15, 16 clears in a picture painted over an original) or, when full, whole colours (Uint32Array, ABGR).
// sx, sy: how many of the game's pixels one of its pixels is, when that is not one ("size" in the pack); ox, oy are its own.
const PNG = /\.png$/i, CLEARS = 16, MOST_UNDO = 100, UNDO_BYTES = 4e8, MOST = 16384;      // MOST: what a browser can draw
const cells = (full, n) => full ? new Uint32Array(n) : new Uint8Array(n);
export const rgb = v => [v & 255, v >>> 8 & 255, v >>> 16 & 255, v >>> 24];
export const abgr = (r, g, b, a = 255) => (a << 24 | b << 16 | g << 8 | r) >>> 0;
const hex = c => '#' + c.slice(0, 3).map(x => x.toString(16).padStart(2, '0')).join('');
const unhex = s => [1, 3, 5].map(i => parseInt(s.slice(i, i + 2), 16));
const five = x => x & 0xF8 | x >> 5;                         // a colour of the game as the screen shows it
export const whole = rgba => { const b = new Uint8Array(rgba), d = new Uint32Array(b.buffer); for (let i = 0; i < d.length; i++) if (!(d[i] >>> 24)) d[i] = 0; return d; };
const exact = x => Math.round(x * 1000) / 1000;
const clamp = (x, a, b) => Math.min(b, Math.max(a, x));

// ---- the fighters' colours -----------------------------------------------------------------------------------------------
const pals = new Map();
on('loaded', async () => {                                    // a fighter's colours may have changed
  const was = E && JSON.stringify(E.pal);
  pals.clear();
  if (E && document.body.dataset.page === 'art') { const e = E, p = await colorsOf(e.who); if (JSON.stringify(p) !== was) { e.pal = p; draw(); colourPanel(); panels(); } }
});
export async function colorsOf(ref) {                              // {first, second}: 17 colours each, number 0 clear
  if (!pals.has(ref)) pals.set(ref, api('values', {who: numberOf(ref)}).then(v => {
    const all = (v.palette || []).map(c => [...unhex(c).map(five), 255]), half = i => Array.from({length: 17}, (_, k) => !k ? [0, 0, 0, 0] : k === CLEARS ? [255, 0, 255, 255] : all[i + k] || [128, 128, 128, 255]);
    return {first: half(0), second: half(16)};
  }));
  return pals.get(ref);
}
function raster({w, h, d, full}, colors) {                   // a canvas with the picture on it
  const c = el('canvas', {width: w, height: h}), x = c.getContext('2d'), m = x.createImageData(w, h), o = new Uint32Array(m.data.buffer);
  if (full) o.set(d); else { const v = Uint32Array.from(colors, q => abgr(...q)); for (let i = 0; i < d.length; i++) o[i] = v[d[i]]; }
  x.putImageData(m, 0, 0);
  return c;
}
export const show = (pic, colors, scale = 2) => { const c = raster(pic, colors); Object.assign(c.style, {width: pic.w * scale + 'px', height: pic.h * scale + 'px'}); c.className = 'art-checks'; return c; };
const bytesIn = d => new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
export const encode = (p, colors) => writePng(p.full ? {w: p.w, h: p.h, rgba: bytesIn(p.d)} : {w: p.w, h: p.h, index: p.d, colors: colors.slice(0, p.d.includes(CLEARS) ? 17 : 16)});
export function decode(m) {                                        // sixteen numbered colours or fewer: they are a fighter's
  const most = m.index ? m.index.reduce((a, b) => Math.max(a, b), 0) : 99;
  if (!m.index || m.colors.length > 17 || most > CLEARS) return {w: m.w, h: m.h, full: true, d: whole(m.rgba)};
  return {w: m.w, h: m.h, full: false, d: m.index.map(i => m.colors[i]?.[3] === 0 ? 0 : i)};
}
/* whole colours -> the nearest of the fighter's, as the eye sees it; dither: a regular 4 x 4 pattern */
const BAYER = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];
export function quantise({w, h, d}, colors, dither) {
  const L = colors.slice(1, 16).map(c => lab(c[0], c[1], c[2])), o = new Uint8Array(w * h), seen = new Map();
  for (let i = 0; i < d.length; i++) {
    if (d[i] >>> 24 < 128) continue;
    const e = dither ? BAYER[(i / w | 0) % 4 * 4 + i % w % 4] : 0, key = (d[i] & 0xFFFFFF) * 16 + e;
    let k = seen.get(key);
    if (!k) { const c = rgb(d[i]), q = lab(c[0], c[1], c[2]); q[0] += dither ? (e / 15 - .5) * .12 : 0; k = 1; for (let j = 1; j < 15; j++) if (far(L[j], q) < far(L[k - 1], q)) k = j + 1; seen.set(key, k); }
    o[i] = k;
  }
  return o;
}

// ---- pictures in the pack ---------------------------------------------------------------------------------------------------
// pack.json: "pictures": {"a.png": {"colors": "fighter", "origin": [x, y], "for": "@0"}} is what the studio knows of a file,
// "art_from": {"a.png": "@0/stance/0"} which original picture it was copied from.
const value = (name, p) => !p.full || p.origin || p.size ? {file: name, ...(p.full ? {} : {colors: 'fighter'}), ...(p.size ? {size: p.size} : {}), ...(p.origin ? {origin: p.origin} : {})} : name;
export function pictureValue(name) { const p = S.doc.pictures?.[name]; return p ? value(name, {full: p.colors !== 'fighter', origin: p.origin, size: p.size}) : name; }
// where a picture stands and how large, as the pack says it: nothing when its middle stands there pixel for pixel
const place = p => p.sx ? {size: [exact(p.w * p.sx), exact(p.h * p.sy)], origin: [exact(p.ox * p.sx), exact(p.oy * p.sy)]} : p.ox === p.w >> 1 && p.oy === p.h >> 1 ? {} : {origin: [p.ox, p.oy]};
const standing = (p, size, origin) => size ? {sx: size[0] / p.w, sy: size[1] / p.h, ox: origin ? exact(origin[0] * p.w / size[0]) : p.w / 2, oy: origin ? exact(origin[1] * p.h / size[1]) : p.h / 2} : {sx: 0, sy: 0, ox: origin?.[0] ?? p.w >> 1, oy: origin?.[1] ?? p.h >> 1};
function walk(o, fn, path = []) {
  for (const [k, v] of Object.entries(o || {})) {
    if (!path.length && (k === 'pictures' || k === 'art_from')) continue;
    fn(o, k, v, [...path, k]);
    if (v && typeof v === 'object') walk(v, fn, [...path, k]);
  }
}
export function uses(name) { const o = []; walk(S.doc, (_, k, v, path) => { if (v === name) o.push(k === 'file' || k === 'image' ? path.slice(0, -1) : path); }); return o; }
export const tidy = d => { for (const k of ['pictures', 'art_from', 'sequences']) if (d[k] && !Object.keys(d[k]).length) delete d[k]; };
export const freeName = (want, taken = new Set(fileList(PNG))) => { const base = want.toLowerCase().replace(PNG, '').replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '') || 'picture'; let n = base + '.png', i = 2; while (taken.has(n)) n = base + '_' + i++ + '.png'; return n; };
const freeSequence = (want, d = S.doc) => { let n = want, i = 2; while (d.sequences?.[n]) n = want + ' ' + i++; return n; };
function describe(d, name, p) {                             // what pack.json says of a file
  (d.pictures ||= {})[name] = {...(p.full ? {} : {colors: 'fighter'}), ...place(p), for: p.who, ...(p.made ? {made: p.made} : {})};
  if (p.from) (d.art_from ||= {})[name] = p.from; else if (d.art_from) { delete d.art_from[name]; tidy(d); }
}
export async function add(what, list, more) {                      // [{name, w, h, d, full, ox, oy, who, from}]
  const files = {};
  for (const p of list) files[p.name] = await encode(p, (await colorsOf(p.who)).first);
  await edit(what, d => { for (const p of list) describe(d, p.name, p); more?.(d); }, {files});
}
async function make() {
  const v = {w: 96, h: 96, who: E?.who || '@0', full: false}, n = el('input', {value: 'picture', data: {act: 'new-name'}, dir: 'ltr'});
  const num = k => el('input', {type: 'number', min: 1, max: MOST, value: String(v[k]), data: {act: 'new-' + k}, onchange: e => { v[k] = clamp(+e.target.value | 0, 1, MOST); }});
  const r = await dialog(t('صورة جديدة', 'A new picture'), [field(t('الاسم', 'Name'), n), field(t('العرض والارتفاع بالنقاط', 'Width and height in pixels'), el('div.two', {}, num('w'), num('h'))),
    field(t('الألوان', 'Colours'), select([['', t('ألوان حرة', 'Any colours')], ...choices('fighters')], v.who, x => { v.full = !x; if (x) v.who = x; }, {key: 'new-who'})),
    note(t('بألوان المقاتل تتبعه الصورة: ألوانه الثانية والتعتيم والتحول.', "In a fighter's colours the picture follows the fighter: second colours, darkening, transformation."))],
    [[t('أنشئ', 'Make'), () => n.value.trim() || undefined], [t('إلغاء', 'Cancel'), null]]);
  if (!r) return;
  const name = freeName(r);
  await add(t('صورة جديدة ', 'New picture ') + name, [{name, ...v, d: cells(v.full, v.w * v.h), ox: v.w >> 1, oy: v.h}]);
  go('art', name);
}
async function original(ref) {                              // an original picture: {w, h, d, full, ox, oy}; in the fighter's colours if it can be
  if (!original.kept.has(ref)) original.kept.set(ref, (async () => {
    const who = 2 * +/^@(\d+)/.exec(ref)[1], r = await api('image', {value: ref, self: who, target: who === 6 ? 0 : 6, pixels: 1});
    if (!r.ok || !r.pixels) throw Error(t('تعذر أخذ الصورة', 'The picture cannot be taken'));
    const d = Uint8Array.from(r.pixels.match(/../g), x => parseInt(x, 16)), own = r.body >= 0 && d.every(c => !c || c > r.body && c < r.body + 16), all = r.colors.map(unhex);
    return {w: r.w, h: r.h, ox: r.ox, oy: r.oy, full: !own, d: own ? d.map(c => c && c - r.body) : Uint32Array.from(d, c => c ? abgr(...all[c]) : 0), rgb: own ? all.slice(r.body, r.body + 16) : null};
  })());
  return original.kept.get(ref);
}
original.kept = new Map();
async function copyOriginal() {
  const who = origin('fighters', E?.who || '@0') || '@0', v = await pickPicture({self: who});
  if (!v) return;
  if (typeof v !== 'string' || !v.includes('/')) return go('art', v.file || v);
  const ref = v.replace(/^self/, who), p = await original(ref), name = freeName(ref.replace('@', 'copy_').replace(/[/.]/g, '_'));
  await add(t('نسخ صورة أصلية ', 'Copy an original picture ') + ref, [{...p, d: p.d.slice(), name, who: /^@\d+/.exec(ref)[0], from: ref}]);
  toast(t('نسخة من رسوم اللعبة: غيّرها حتى تصير من صنعك قبل مشاركتها.', "A copy of the game's art: change it until it is your own before you share it."), 'info', 7000);
  go('art', name);
}
/* how much of a picture is no longer the original's, wherever it was moved to: percent of the pixels */
async function changed(p, ref) {
  if (p.sx) p = {...p, ...sized(p, Math.max(1, Math.round(p.w * p.sx)), Math.max(1, Math.round(p.h * p.sy))), ox: Math.round(p.ox * p.sx), oy: Math.round(p.oy * p.sy)};
  const o = await original(ref), same = !p.full && !o.full;
  const list = (q, colors) => Array.from(q.d, v => !v ? 0 : same ? v : q.full ? rgb(v) : colors[v]), A = list(p, p.pal.first), B = list(o, o.rgb);
  const eq = (x, y) => same ? x === y : Math.abs(x[0] - y[0]) < 12 && Math.abs(x[1] - y[1]) < 12 && Math.abs(x[2] - y[2]) < 12;
  const na = A.filter(Boolean).length, nb = B.filter(Boolean).length;
  let most = 0, all = na + nb;                               // all: the places where one of them has a pixel
  for (const flip of [0, 1]) for (let dy = -16; dy <= 16; dy++) for (let dx = -16; dx <= 16; dx++) {
    const X = dx + p.ox - (flip ? o.w - o.ox : o.ox), Y = dy + p.oy - o.oy;
    let hit = 0, both = 0;
    for (let y = Math.max(0, -Y); y < o.h && y + Y < p.h; y++) for (let x = Math.max(0, -X); x < o.w && x + X < p.w; x++) {
      const u = B[y * o.w + (flip ? o.w - 1 - x : x)], v = A[(y + Y) * p.w + x + X];
      if (u && v) { both++; if (eq(u, v)) hit++; }
    }
    if (hit > most) { most = hit; all = na + nb - both; }
  }
  return all ? 100 * (1 - most / all) : 100;
}

// ---- the picture being drawn ----------------------------------------------------------------------------------------------------
let E = null;                                               // it, with its own history; stays while the page is made afresh
const V = {tool: 'pencil', size: 1, number: 1, colour: abgr(255, 255, 255), filled: false, grid: true, onion: '', onionPic: null, clip: null, other: '@3', use: null, pose: 0, slot: '', tint: null};
let canvas = null, parts = {};
const snapshot = () => ({w: E.w, h: E.h, d: E.d.slice(), full: E.full, ox: E.ox, oy: E.oy, from: E.from, sel: E.sel, float: E.float});
function mark() {
  E.undo.push(snapshot());
  if (E.undo.length > MOST_UNDO) E.undo.shift();
  for (let i = E.undo.length - 1, n = 0; i > 0; i--) if ((n += E.undo[i].d.byteLength) > UNDO_BYTES) { E.undo.splice(0, i); break; }
  E.redo.length = 0; E.dirty = true; }
function back(from, to) { const s = from.pop(); if (!s) return; to.push(snapshot()); const full = E.full; Object.assign(E, s); E.dirty = true; V.tint = null; touch(full !== E.full); }
const ink = () => E.full ? V.colour : V.number;
function flat(e = E) {                                      // the pixels with the lifted part put back
  if (!e.float) return e.d;
  const d = e.d.slice(), f = e.float;
  for (let y = 0; y < f.h; y++) for (let x = 0; x < f.w; x++) { const X = x + f.x, Y = y + f.y, c = f.d[y * f.w + x]; if (c && X >= 0 && Y >= 0 && X < e.w && Y < e.h) d[Y * e.w + X] = c; }
  return d;
}
function settle() { if (!E.float) return; const f = E.float; E.d = flat(); E.float = null; E.sel = part(f.x, f.y, f.w, f.h); }
function part(x, y, w, h) { const a = clamp(x, 0, E.w), b = clamp(y, 0, E.h), c = clamp(x + w, 0, E.w), d = clamp(y + h, 0, E.h); return c > a && d > b ? {x: a, y: b, w: c - a, h: d - b} : null; }
function take(s) { const d = cells(E.full, s.w * s.h); for (let y = 0; y < s.h; y++) d.set(E.d.subarray((y + s.y) * E.w + s.x, (y + s.y) * E.w + s.x + s.w), y * s.w); return {...s, d}; }
function wipe(s) { for (let y = s.y; y < s.y + s.h; y++) E.d.fill(0, y * E.w + s.x, y * E.w + s.x + s.w); }
function lift() { if (E.float || !E.sel) return; E.float = take(E.sel); wipe(E.sel); }
const setSel = f => { E.float = f; E.sel = {x: f.x, y: f.y, w: f.w, h: f.h}; };
const ways = {
  h: ({w, h, d}) => ({w, h, d: d.map((_, i) => d[(i / w | 0) * w + w - 1 - i % w])}),
  v: ({w, h, d}) => ({w, h, d: d.map((_, i) => d[(h - 1 - (i / w | 0)) * w + i % w])}),
  r: ({w, h, d}) => ({w: h, h: w, d: d.map((_, i) => d[(h - 1 - i % h) * w + (i / h | 0)])}),
};
function turn(way) {                                        // the chosen part, or all of it
  mark();
  if (E.sel) { lift(); const f = E.float, g = ways[way](f); setSel({...g, x: f.x + (f.w - g.w >> 1), y: f.y + (f.h - g.h >> 1)}); }
  else { const {w, h, ox, oy} = E; Object.assign(E, ways[way](E), way === 'h' ? {ox: w - ox} : way === 'v' ? {oy: h - oy} : {ox: h - oy, oy: ox}); }
  touch();
}
function shift(dx, dy) {
  mark();
  if (E.sel) { lift(); setSel({...E.float, x: E.float.x + dx, y: E.float.y + dy}); }
  else { const {w, h, d} = E; E.d = d.map((_, i) => d[((i / w | 0) - dy + h) % h * w + (i % w - dx + w) % w]); }
  touch();
}
function copy(cut) {
  if (!E.sel) return toast(t('حدد جزءًا أولًا', 'Select a part first'));
  const f = E.float || take(E.sel);
  V.clip = {w: f.w, h: f.h, d: f.d.slice(), full: E.full, pal: E.pal.first, from: E.from};
  if (cut) { mark(); lift(); E.float = null; E.sel = null; }
  touch();
}
function paste() {
  if (!V.clip) return toast(t('لا شيء منسوخ', 'Nothing was copied'));
  const c = V.clip, d = c.full === E.full ? c.d.slice() : E.full ? Uint32Array.from(c.d, i => i ? abgr(...c.pal[i]) : 0) : quantise(c, E.pal.first);
  mark();
  settle();
  E.from ||= c.from;                                         // a part of the game's art stays marked wherever it goes
  setSel({w: c.w, h: c.h, d, x: E.sel ? E.sel.x : E.w - c.w >> 1, y: E.sel ? E.sel.y : E.h - c.h >> 1});
  V.tool = 'select';
  touch(true);
}
function crop(x, y, w, h) {
  mark();
  settle();
  const d = cells(E.full, w * h);
  for (let b = 0; b < h; b++) for (let a = 0; a < w; a++) if (a + x >= 0 && b + y >= 0 && a + x < E.w && b + y < E.h) d[b * w + a] = E.d[(b + y) * E.w + a + x];
  Object.assign(E, {w, h, d, ox: E.ox - x, oy: E.oy - y, sel: null});
  fit();
  touch(true);
}
export function bounds({w, h, d}) { let a = w, b = h, c = -1, e = -1; for (let i = 0; i < d.length; i++) if (d[i]) { const x = i % w, y = i / w | 0; if (x < a) a = x; if (x > c) c = x; if (y < b) b = y; e = y; } return c < 0 ? null : {x: a, y: b, w: c - a + 1, h: e - b + 1}; }
function recode(full, dither) {                             // the fighter's colours <-> whole colours
  if (full === E.full) return;
  mark();
  settle();
  E.d = full ? Uint32Array.from(E.d, i => i && i !== CLEARS ? abgr(...E.pal.first[i]) : 0) : quantise(E, E.pal.first, dither);
  E.full = full;
  touch(true);
}
function tinted(d, {hue, light, contrast}, sel, w) {        // whole colours with another hue, brightness, contrast
  const a = hue * Math.PI / 180, c = Math.cos(a), s = Math.sin(a), seen = new Map();
  const M = [.213 + c * .787 - s * .213, .715 - c * .715 - s * .715, .072 - c * .072 + s * .928, .213 - c * .213 + s * .143, .715 + c * .285 + s * .14, .072 - c * .072 - s * .283, .213 - c * .213 - s * .787, .715 - c * .715 + s * .715, .072 + c * .928 + s * .072];
  return d.map((v, i) => {
    if (!v || sel && (i % w < sel.x || i % w >= sel.x + sel.w || (i / w | 0) < sel.y || (i / w | 0) >= sel.y + sel.h)) return v;
    if (!seen.has(v)) { const q = rgb(v), o = [0, 3, 6].map(k => clamp(Math.round((M[k] * q[0] + M[k + 1] * q[1] + M[k + 2] * q[2] - 128) * (1 + contrast / 100) + 128 + light * 1.28), 0, 255)); seen.set(v, abgr(...o, q[3])); }
    return seen.get(v);
  });
}
async function open(name) {
  const stamp = S.stamp[name] || 0;
  if (E && E.dir === S.dir && E.name === name && (E.stamp === stamp || E.saving)) { E.stamp = stamp; return; }
  const info = S.doc.pictures?.[name] || {}, p = decode(await readPng(await getFile(S.dir + '/' + name))), from = S.doc.art_from?.[name] || null;
  let who = info.for, at = info.origin, size = info.size;
  for (const path of uses(name)) { if (path[0] === 'fighters') who ||= path[1]; let v = S.doc; for (const k of path) v = v?.[k]; if (!size && !at) size = v?.size; at ||= v?.origin; }
  who ||= from ? /^@\d+/.exec(from)[0] : '@0';
  if (!choices('fighters').some(([r]) => r === who)) who = '@0';
  const old = E?.dir === S.dir && E?.name === name ? E : null;
  const e = {...p, dir: S.dir, name, stamp, who, from, ...standing(p, size, at), undo: [], redo: [], dirty: false, sel: null, float: null, zoom: old?.zoom || 0, px: old?.px, py: old?.py, pal: await colorsOf(who)};
  try {                                                       // strokes that were not applied when the window closed
    const k = JSON.parse(localStorage.artDraft || 'null');
    if (k && k.dir === S.dir && k.name === name) {
      const b = Uint8Array.from(atob(k.d), x => x.charCodeAt(0));
      e.undo.push({w: e.w, h: e.h, d: e.d, full: e.full, ox: e.ox, oy: e.oy, from: e.from, sel: null, float: null});
      Object.assign(e, {w: k.w, h: k.h, full: k.full, ox: k.ox, oy: k.oy, from: k.from, d: k.full ? new Uint32Array(b.buffer) : b, dirty: true});
      delete localStorage.artDraft;
      toast(t('استُعيد رسم لم يكن قد طُبّق.', 'Strokes that had not been applied are back.'), 'good');
    }
  } catch { delete localStorage.artDraft; }
  E = e;
  V.tint = null;
  V.use = null;
}
addEventListener('pagehide', () => {
  if (!E?.dirty) return;
  const b = bytesIn(flat());
  let s = '';
  for (let i = 0; i < b.length; i += 8192) s += String.fromCharCode(...b.subarray(i, i + 8192));
  try { localStorage.artDraft = JSON.stringify({dir: E.dir, name: E.name, w: E.w, h: E.h, full: E.full, ox: E.ox, oy: E.oy, from: E.from, d: btoa(s)}); } catch { /* too large */ }
});
/* the strokes become one step of the studio's history */
async function apply() {
  const e = E;
  if (!e?.dirty) return;
  const was = S.doc.pictures?.[e.name], old = JSON.stringify(value(e.name, {full: was?.colors !== 'fighter', origin: was?.origin, size: was?.size}));
  e.dirty = false;
  e.saving = true;
  try {
    const p = {...e, d: flat(e)}, bytes = await encode(p, e.pal.first);
    if (e.dir !== S.dir) { await putFile(e.dir + '/' + e.name, bytes); return; }
    if (!S.files.some(([n]) => n === e.dir + '/' + e.name)) return;      // it was deleted meanwhile
    await edit(t('رسم ', 'Draw ') + e.name, d => {
      describe(d, e.name, p);
      const now = value(e.name, {full: e.full, ...place(p)});
      if (JSON.stringify(now) === old) return;
      walk(d, (o, k, v, path) => {                              // where it is used, its colours and its point follow
        if (k === 'file' && v === e.name && !o.rect) { delete o.colors; delete o.origin; delete o.size; if (typeof now === 'object') Object.assign(o, now); }
        else if (v === e.name && k !== 'file' && typeof now === 'object' && (path.includes('stance') || path.includes('art') || path.includes('images'))) o[k] = {...now};
      });
    }, {files: {[e.name]: bytes}});
    e.stamp = S.stamp[e.name] || 0;
  } catch (x) { e.dirty = true; throw x; } finally { e.saving = false; }
  if (e === E) states();
}

// ---- the canvas --------------------------------------------------------------------------------------------------------------------
function fit() {
  if (!canvas?.clientWidth) { E.zoom = 0; return; }
  const z = Math.min((canvas.clientWidth - 24) / E.w, (canvas.clientHeight - 24) / E.h);
  E.zoom = z < 1 ? Math.max(1 / 16, 1 / Math.ceil(1 / z)) : clamp(Math.floor(z), 1, 24);
  E.px = Math.round((canvas.clientWidth - E.w * E.zoom) / 2);
  E.py = Math.round((canvas.clientHeight - E.h * E.zoom) / 2);
}
function zoom(by, x = canvas.clientWidth / 2, y = canvas.clientHeight / 2) {
  const small = Math.round(1 / E.zoom), z = by > 0 ? E.zoom < 1 ? 1 / Math.max(1, small - 1) : Math.min(40, Math.max(E.zoom + 1, Math.round(E.zoom * 1.25))) : E.zoom <= 1 ? 1 / Math.min(16, small + 1) : Math.max(1, Math.min(E.zoom - 1, Math.round(E.zoom / 1.25)));
  E.px = Math.round(x - (x - E.px) / E.zoom * z);
  E.py = Math.round(y - (y - E.py) / E.zoom * z);
  E.zoom = z;
  draw();
}
let checks = null, hover = null, asked = false;
function draw() { if (asked) return; asked = true; requestAnimationFrame(() => { asked = false; if (canvas?.isConnected && E) paint(); }); }
function paint() {
  const k = devicePixelRatio || 1, W = canvas.clientWidth, H = canvas.clientHeight;
  if (!W || !H) return;
  if (canvas.width !== Math.round(W * k) || canvas.height !== Math.round(H * k)) { canvas.width = Math.round(W * k); canvas.height = Math.round(H * k); }
  if (!E.zoom) fit();
  const x = canvas.getContext('2d'), z = E.zoom, {px, py, w, h} = E;
  x.setTransform(k, 0, 0, k, 0, 0);
  x.imageSmoothingEnabled = z < 1;
  x.clearRect(0, 0, W, H);
  if (!checks) { const c = el('canvas', {width: 16, height: 16}), q = c.getContext('2d'); q.fillStyle = '#5b6178'; q.fillRect(0, 0, 16, 16); q.fillStyle = '#676e87'; q.fillRect(0, 0, 8, 8); q.fillRect(8, 8, 8, 8); checks = x.createPattern(c, 'repeat'); }
  x.fillStyle = checks;
  x.fillRect(px, py, w * z, h * z);
  if (V.onionPic) { const o = V.onionPic; x.globalAlpha = .4; x.drawImage(o.canvas, px + (E.ox - o.ox) * z, py + (E.oy - o.oy) * z, o.w * z, o.h * z); x.globalAlpha = 1; }
  x.drawImage(raster({w, h, d: V.tint && E.full ? tinted(flat(), V.tint, E.sel, w) : flat(), full: E.full}, E.pal.first), px, py, w * z, h * z);
  if (V.grid && z >= 6) {
    x.lineWidth = 1;
    for (const [n, len, way] of [[w, h, 0], [h, w, 1]]) for (let i = 0; i <= n; i++) {
      x.strokeStyle = i % 8 ? '#ffffff14' : '#ffffff38';
      x.beginPath();
      if (way) { x.moveTo(px, py + i * z + .5); x.lineTo(px + len * z, py + i * z + .5); } else { x.moveTo(px + i * z + .5, py); x.lineTo(px + i * z + .5, py + len * z); }
      x.stroke();
    }
  }
  x.lineWidth = 1;
  x.strokeStyle = '#4fb3a5';
  x.strokeRect(px - .5, py - .5, w * z + 1, h * z + 1);
  if (E.sel) { const s = E.float || E.sel, r = [px + s.x * z + .5, py + s.y * z + .5, s.w * z, s.h * z]; x.strokeStyle = '#000'; x.strokeRect(...r); x.setLineDash([5, 4]); x.strokeStyle = '#fff'; x.strokeRect(...r); x.setLineDash([]); }
  const X = px + E.ox * z, Y = py + E.oy * z;
  for (const [c, n] of [['#000', 3], ['#e8a04c', 1]]) { x.strokeStyle = c; x.lineWidth = n; x.beginPath(); x.moveTo(X - 9, Y); x.lineTo(X + 9, Y); x.moveTo(X, Y - 9); x.lineTo(X, Y + 9); x.stroke(); }
  if (hover && ['pencil', 'eraser', 'line', 'rect'].includes(V.tool)) { const s = V.tool === 'rect' ? 1 : V.size, o = s >> 1; x.lineWidth = 1; x.strokeStyle = '#fff'; x.strokeRect(px + (hover[0] - o) * z + .5, py + (hover[1] - o) * z + .5, s * z, s * z); }
}
function dot(x, y, c, s = V.size) { const o = s >> 1; for (let b = y - o; b < y - o + s; b++) for (let a = x - o; a < x - o + s; a++) if (a >= 0 && b >= 0 && a < E.w && b < E.h) E.d[b * E.w + a] = c; }
function stroke(x0, y0, x1, y1, c, s) { const n = Math.max(Math.abs(x1 - x0), Math.abs(y1 - y0)); for (let i = 0; i <= n; i++) dot(Math.round(x0 + (n && (x1 - x0) * i / n)), Math.round(y0 + (n && (y1 - y0) * i / n)), c, s); }
function fill(x, y, c) {
  const {w, h, d} = E, from = d[y * w + x], stack = [y * w + x];
  if (from === c) return;
  while (stack.length) { const i = stack.pop(); if (d[i] !== from) continue; d[i] = c; const a = i % w; if (a) stack.push(i - 1); if (a < w - 1) stack.push(i + 1); if (i >= w) stack.push(i - w); if (i < w * (h - 1)) stack.push(i + w); }
}
function pick(x, y) {
  if (x < 0 || y < 0 || x >= E.w || y >= E.h) return;
  const c = flat()[y * E.w + x];
  if (!c) V.tool = 'eraser';
  else {
    if (E.full) { V.colour = c; recent(c); } else V.number = c;
    if (V.tool === 'eraser' || V.tool === 'pick') V.tool = 'pencil';
  }
  states();
  colourPanel();
}
const recents = () => (localStorage.artRecent || '').split(',').filter(Boolean).map(Number);
const recent = c => { localStorage.artRecent = [c, ...recents().filter(x => x !== c)].slice(0, 16).join(','); };
let drag = null;
function down(e) {
  const r = canvas.getBoundingClientRect(), x = Math.floor((e.clientX - r.left - E.px) / E.zoom), y = Math.floor((e.clientY - r.top - E.py) / E.zoom), inside = x >= 0 && y >= 0 && x < E.w && y < E.h;
  canvas.focus({preventScroll: true});
  try { canvas.setPointerCapture(e.pointerId); } catch { /* a pointer made by a script */ }
  if (e.button === 2) return pick(x, y);
  if (e.button === 1 || V.tool === 'pan') { e.preventDefault(); drag = {pan: [e.clientX - E.px, e.clientY - E.py]}; return; }
  if (V.tool === 'pick') return pick(x, y);
  if (V.tool === 'fill' || V.tool === 'replace') {
    if (!inside) return;
    mark();
    settle();
    if (V.tool === 'fill') { E.sel = null; fill(x, y, ink()); }
    else { const from = E.d[y * E.w + x], s = E.sel, c = ink(); E.d = E.d.map((v, i) => v === from && (!s || i % E.w >= s.x && i % E.w < s.x + s.w && (i / E.w | 0) >= s.y && (i / E.w | 0) < s.y + s.h) ? c : v); }
    if (E.full) recent(ink());
    return touch();
  }
  if (V.tool === 'select') {
    const s = E.float || E.sel;
    if (s && x >= s.x && y >= s.y && x < s.x + s.w && y < s.y + s.h) { mark(); lift(); drag = {move: [x - E.float.x, y - E.float.y]}; } else { settle(); E.sel = null; drag = {sel: [clamp(x, 0, E.w - 1), clamp(y, 0, E.h - 1)]}; }
    return draw();
  }
  mark();
  if (V.tool === 'origin') { drag = {origin: 1}; return move(e); }
  settle();
  E.sel = null;
  drag = {draw: [x, y], base: V.tool === 'line' || V.tool === 'rect' ? E.d.slice() : null};
  if (E.full && V.tool !== 'eraser') recent(ink());
  move(e);
}
function move(e) {
  const r = canvas.getBoundingClientRect(), fx = (e.clientX - r.left - E.px) / E.zoom, fy = (e.clientY - r.top - E.py) / E.zoom, x = Math.floor(fx), y = Math.floor(fy);
  hover = [x, y];
  if (parts.where) parts.where.textContent = `${x}, ${y}`;
  if (!drag) return draw();
  if (drag.pan) { E.px = e.clientX - drag.pan[0]; E.py = e.clientY - drag.pan[1]; }
  else if (drag.move) setSel({...E.float, x: x - drag.move[0], y: y - drag.move[1]});
  else if (drag.sel) { const [a, b] = drag.sel, X = clamp(x, 0, E.w - 1), Y = clamp(y, 0, E.h - 1); E.sel = {x: Math.min(a, X), y: Math.min(b, Y), w: Math.abs(X - a) + 1, h: Math.abs(Y - b) + 1}; }
  else if (drag.origin) { E.ox = Math.round(fx); E.oy = Math.round(fy); }
  else {
    const [a, b] = drag.draw, c = V.tool === 'eraser' ? 0 : ink();
    if (!drag.base) { stroke(a, b, x, y, c); drag.draw = [x, y]; }
    else {
      E.d.set(drag.base);
      if (V.tool === 'line') stroke(a, b, x, y, c);
      else for (let q = Math.min(b, y); q <= Math.max(b, y); q++) for (let p = Math.min(a, x); p <= Math.max(a, x); p++) if (V.filled || q === b || q === y || p === a || p === x) dot(p, q, c, 1);
    }
  }
  draw();
}
function up() { const was = drag; drag = null; if (was && !was.pan) touch(); }
const KEYS = {b: 'pencil', e: 'eraser', l: 'line', r: 'rect', g: 'fill', c: 'replace', i: 'pick', m: 'select', h: 'pan', o: 'origin'};
function key(e) {
  const c = e.ctrlKey || e.metaKey, k = e.code.startsWith('Key') ? e.code[3].toLowerCase() : e.code, arrows = {ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1]};
  const f = c ? {z: () => e.shiftKey ? back(E.redo, E.undo) : back(E.undo, E.redo), y: () => back(E.redo, E.undo), c: () => copy(), x: () => copy(true), v: paste, s: apply, a: () => { settle(); E.sel = part(0, 0, E.w, E.h); V.tool = 'select'; touch(); }}[k]
    : KEYS[k] ? () => { V.tool = KEYS[k]; states(); } : arrows[k] ? () => shift(...arrows[k]) : {Delete: erase, Backspace: erase, Escape: () => { settle(); E.sel = null; touch(); }, Equal: () => zoom(1), NumpadAdd: () => zoom(1), Minus: () => zoom(-1), NumpadSubtract: () => zoom(-1), BracketLeft: () => size(V.size - 1), BracketRight: () => size(V.size + 1)}[k];
  if (!f) return;
  e.preventDefault();
  e.stopPropagation();
  Promise.resolve(f()).catch(x => toast(x.message, 'bad'));
}
function erase() { if (!E.sel) return; mark(); if (E.float) E.float = null; else wipe(E.sel); E.sel = null; touch(); }
const size = n => { V.size = clamp(n, 1, 16); states(); };
function makeCanvas() {
  const c = canvas = el('canvas', {tabIndex: 0, 'aria-label': t('لوحة الرسم', 'Drawing area'), data: {act: 'canvas', key: 'art-canvas'}, onpointerdown: down, onpointermove: move, onpointerup: up, onpointercancel: up, onpointerleave: () => { hover = null; draw(); }, oncontextmenu: e => e.preventDefault(), onkeydown: key});
  c.addEventListener('wheel', e => { e.preventDefault(); const r = c.getBoundingClientRect(); zoom(-Math.sign(e.deltaY), e.clientX - r.left, e.clientY - r.top); }, {passive: false});
  new ResizeObserver(() => { if (c === canvas) draw(); }).observe(c);
  return c;
}

// ---- what stands around it ------------------------------------------------------------------------------------------------------------
let later = 0;
function touch(all) {                                       // the picture changed
  draw();
  states();
  if (all) colourPanel();
  clearTimeout(later);
  later = setTimeout(panels, 250);
}
const refocus = fn => async () => { await fn(); canvas?.focus({preventScroll: true}); };
const TOOLS = [['pencil', '✏', 'قلم', 'Pencil', 'B'], ['eraser', '⌫', 'ممحاة', 'Eraser', 'E'], ['line', '╱', 'خط', 'Line', 'L'], ['rect', '▭', 'مستطيل', 'Rectangle', 'R'], ['fill', '◧', 'ملء', 'Fill', 'G'], ['replace', '⇄', 'استبدال لون', 'Replace a colour', 'C'],
  ['pick', '◉', 'التقاط لون', 'Pick a colour', 'I'], ['select', '⬚', 'تحديد', 'Select', 'M'], ['pan', '✥', 'تحريك العرض', 'Move the view', 'H'], ['origin', '⌖', 'نقطة الارتكاز', 'Standing point', 'O']];
const HINT = {replace: ['انقر لونًا في الصورة ليحل محله اللون المختار في كل مكان.', 'Click a colour in the picture: the chosen one takes its place everywhere.'], select: ['اسحب لتحديد جزء، ثم اسحب الجزء لنقله.', 'Drag to select a part, then drag the part to move it.'],
  origin: ['النقطة التي تقف عند الموضع المطلوب في اللعبة: عند القدمين للواقف.', 'The point that stands at the given place in the game: at the feet of a standing figure.']};
function states() {
  if (!parts.tools || !E) return;
  const b = (icon, ar, en, fn, act, cls = '') => { const e = button(icon, refocus(fn), cls, act); e.title = t(ar, en); return e; };
  parts.tools.replaceChildren(...TOOLS.map(([id, icon, ar, en, k]) => { const e = button(icon + ' ' + t(ar, en), refocus(() => { V.tool = id; states(); }), V.tool === id ? 'on' : '', 'tool-' + id); e.title = t(ar, en) + ' (' + k + ')'; return e; }));
  parts.more.replaceChildren(
    ...(['pencil', 'eraser', 'line'].includes(V.tool) ? [el('span', {}, t('السُمك', 'Size')), ...[1, 2, 3, 4, 6, 8].map(n => button(String(n), refocus(() => size(n)), V.size === n ? 'on' : '', 'size-' + n))] : []),
    ...(V.tool === 'rect' ? [tick(t('ممتلئ', 'Filled'), V.filled, v => { V.filled = v; }, 'art-filled')] : []),
    ...(HINT[V.tool] ? [note(t(...HINT[V.tool]))] : []));
  parts.acts.replaceChildren(
    b('↶', 'تراجع في الرسم', 'Undo a stroke', () => back(E.undo, E.redo), 'art-undo', E.undo.length ? '' : 'off'), b('↷', 'إعادة في الرسم', 'Redo a stroke', () => back(E.redo, E.undo), 'art-redo', E.redo.length ? '' : 'off'), el('span.gap'),
    b('⇋', 'اقلب أفقيًا', 'Flip left and right', () => turn('h'), 'flip-h'), b('⥮', 'اقلب رأسيًا', 'Flip up and down', () => turn('v'), 'flip-v'), b('⟳', 'أدر ٩٠ درجة', 'Turn by 90 degrees', () => turn('r'), 'rotate'), el('span.gap'),
    el('span.art-bar', {dir: 'ltr', style: 'margin: 0'}, [['←', -1, 0, 'left'], ['→', 1, 0, 'right'], ['↑', 0, -1, 'up'], ['↓', 0, 1, 'down']].map(([i, x, y, way]) => b(i, 'أزح نقطة واحدة', 'Shift by a pixel', () => shift(x, y), 'shift-' + way))), el('span.gap'),
    b(t('نسخ', 'Copy'), 'انسخ الجزء المحدد', 'Copy the selected part', () => copy(), 'copy', E.sel ? '' : 'off'), b(t('قص', 'Cut'), 'قص الجزء المحدد', 'Cut the selected part', () => copy(true), 'cut', E.sel ? '' : 'off'), b(t('لصق', 'Paste'), 'الصق', 'Paste', paste, 'paste', V.clip ? '' : 'off'), b(t('امسح المحدد', 'Clear part'), 'امسح الجزء المحدد', 'Clear the selected part', erase, 'clear-part', E.sel ? '' : 'off'));
  parts.view.replaceChildren(...[b('−', 'تصغير العرض', 'Zoom out', () => zoom(-1), 'zoom-out'), b('+', 'تكبير العرض', 'Zoom in', () => zoom(1), 'zoom-in'), b('⛶', 'الصورة كلها', 'All of it', () => { fit(); draw(); }, 'zoom-fit'),
    tick(t('شبكة', 'Grid'), V.grid, v => { V.grid = v; draw(); }, 'art-grid'), el('span.gap'), el('label', {}, t('صورة خلفه', 'Picture behind'), select(fileList(PNG).filter(n => n !== E.name).map(n => [n, n]), V.onion, v => behind(v), {none: '—', key: 'art-onion'})),
    button(t('الحجم…', 'Size…'), resize, '', 'resize'), E.sel && button(t('اقتطع المحدد', 'Crop to the part'), () => { const f = E.float || E.sel, s = part(f.x, f.y, f.w, f.h); if (s) crop(s.x, s.y, s.w, s.h); }, '', 'crop'),
    button(t('أزل الفراغ حوله', 'Trim the empty edge'), () => { const q = bounds({...E, d: flat()}); if (q) crop(q.x, q.y, q.w, q.h); }, '', 'trim'), parts.where].filter(Boolean));
  parts.save.replaceChildren(button(E.dirty ? t('طبّق', 'Apply') : t('مُطبَّق', 'Applied'), apply, E.dirty ? 'main' : 'off', 'apply'), el('span.art-size', {data: {act: 'info'}}, `${E.w} × ${E.h} · ${E.full ? 'RGBA' : '1-15'} · ⌖ ${E.ox}, ${E.oy}` + (E.sx ? ` · ${t('في اللعبة', 'in the game')} ${exact(E.w * E.sx)} × ${exact(E.h * E.sy)}` : '')));
}
async function behind(name) {
  V.onion = name;
  V.onionPic = null;
  if (name) { const p = decode(await readPng(await getFile(S.dir + '/' + name))), i = S.doc.pictures?.[name] || {}; const q = standing(p, i.size, i.origin), k = (q.sx || 1) / (E.sx || 1), l = (q.sy || 1) / (E.sy || 1); V.onionPic = {w: p.w * k, h: p.h * l, ox: q.ox * k, oy: q.oy * l, canvas: raster(p, (await colorsOf(i.for || E.who)).first)}; }
  draw();
}
async function resize() {
  let ax = 1, ay = 1;
  const w = el('input', {type: 'number', min: 1, max: MOST, value: String(E.w), data: {act: 'size-w'}}), h = el('input', {type: 'number', min: 1, max: MOST, value: String(E.h), data: {act: 'size-h'}}), grid = el('div.art-anchor');
  const spots = () => grid.replaceChildren(...Array.from({length: 9}, (_, i) => button(i % 3 === ax && (i / 3 | 0) === ay ? '●' : '·', () => { ax = i % 3; ay = i / 3 | 0; spots(); }, '', 'anchor-' + i)));
  spots();
  const r = await dialog(t('حجم اللوحة', 'Size of the picture'), [field(t('العرض والارتفاع', 'Width and height'), el('div.two', {}, w, h)), field(t('أين يبقى الرسم', 'Where the drawing stays'), grid), note(t('يتغير حجم اللوحة وحده، والرسم يبقى كما هو.', 'Only the room around the drawing changes, never the drawing.'))], [[t('غيّر', 'Change'), () => [clamp(+w.value | 0, 1, MOST), clamp(+h.value | 0, 1, MOST)]], [t('إلغاء', 'Cancel'), null]]);
  if (r) crop(Math.round((E.w - r[0]) * ax / 2), Math.round((E.h - r[1]) * ay / 2), r[0], r[1]);
}
function colourPanel() {
  if (!parts.colours || !E) return;
  const pal = E.pal.first, swatch = (c, on, fn, act, title) => el('button', {class: (c ? '' : 'clear') + (on ? ' on' : ''), style: c ? {background: hex(c)} : {}, title, data: {act}, onclick: refocus(fn)});
  const who = field(t('ألوان المقاتل', "The fighter's colours"), select(choices('fighters'), E.who, async v => { E.pal = await colorsOf(v); E.who = v; E.dirty = true; touch(true); }, {key: 'art-who'}));
  const none = swatch(null, V.tool === 'eraser', () => { V.tool = 'eraser'; states(); colourPanel(); }, 'colour-0', t('شفاف', 'Clear'));
  if (!E.full) {
    const n = flat().includes(CLEARS) || uses(E.name).some(p => p.at(-1) === 'paint') ? 16 : 15;
    parts.colours.replaceChildren(who, el('div.art-colours', {}, none, Array.from({length: n}, (_, i) => swatch(pal[i + 1], V.number === i + 1 && V.tool !== 'eraser', () => { V.number = i + 1; if (V.tool === 'eraser') V.tool = 'pencil'; states(); colourPanel(); }, 'colour-' + (i + 1), i + 1 === CLEARS ? t('يمسح الأصل', 'Clears the original') : String(i + 1)))),
      note(t('بألوان المقاتل: أرقام من ١ إلى ١٥ تتبعه في اللعبة.', 'In the colours of the fighter: numbers 1 to 15, which follow the fighter in the game.')), button(t('حوّلها إلى ألوان حرة', 'Turn it into any colours'), () => recode(true), '', 'to-full'));
    return;
  }
  const set = c => { V.colour = c; recent(c); if (V.tool === 'eraser') V.tool = 'pencil'; states(); colourPanel(); }, count = new Map();
  for (const c of flat()) if (c) count.set(c, (count.get(c) || 0) + 1);
  const used = [...count].sort((a, b) => b[1] - a[1]).slice(0, 48).map(x => x[0]), list = (title, l, act) => l.length ? [note(title), el('div.art-colours', {}, l.map((c, i) => swatch(rgb(c), c === V.colour && V.tool !== 'eraser', () => set(c), act + i, hex(rgb(c)))))] : [];
  const zero = {hue: 0, light: 0, contrast: 0}, bar = (k, name, a) => field(name, el('input', {type: 'range', min: -a, max: a, value: String((V.tint || zero)[k]), data: {act: 'tint-' + k}, oninput: e => { V.tint = {...(V.tint || zero), [k]: +e.target.value}; draw(); }}));
  let dither = false;
  parts.colours.replaceChildren(...[el('div.row', {}, el('input', {type: 'color', value: hex(rgb(V.colour)), data: {act: 'colour'}, onchange: e => set(abgr(...unhex(e.target.value)))}), t('أي لون', 'Any colour'), el('div.art-colours', {}, none)), list(t('الأخيرة', 'Recent'), recents(), 'recent-'), list(t('في الصورة', 'In the picture'), used, 'used-'),
    who, el('div.art-colours', {}, pal.slice(1, 16).map((c, i) => swatch(c, false, () => set(abgr(...c)), 'colour-' + (i + 1), String(i + 1)))),
    el('details', {open: !!V.tint}, el('summary', {data: {act: 'tint'}}, t('تغيير الألوان كلها', 'Change all colours')), bar('hue', t('الصبغة', 'Hue'), 180), bar('light', t('السطوع', 'Brightness'), 100), bar('contrast', t('التباين', 'Contrast'), 100),
      row(button(t('اعتمد', 'Keep'), () => { if (!V.tint) return; mark(); settle(); E.d = tinted(E.d, V.tint, E.sel, E.w); V.tint = null; touch(true); }, 'main', 'tint-keep'), button(t('كما كانت', 'As it was'), () => { V.tint = null; touch(true); }, '', 'tint-drop'))),
    row(button(t('حوّلها إلى ألوان المقاتل', "Turn it into the fighter's colours"), () => recode(false, dither), '', 'to-fighter'), tick(t('بتنقيط', 'with dithering'), false, v => { dither = v; }, 'art-dither'))].flat(3));
}
async function panels() {                                   // the same picture in other colours, and what the check says
  if (!parts.shows?.isConnected || !E) return;
  const e = E, p = {...e, d: flat()}, fig = (c, text) => el('figure', {}, c, el('figcaption', {dir: 'auto'}, text)), k = e.sx || 1, big = (p.w * k > 200 ? 1 : 2) * k;
  const other = e.full ? null : await colorsOf(V.other), percent = e.from ? await changed(p, e.from).catch(() => null) : null;
  if (e !== E) return;
  parts.shows.replaceChildren(fig(show(p, e.pal.first, k), '1×'), fig(show(p, e.pal.first, big), t('الألوان الأولى', 'First colours')), ...(p.full ? [] : [fig(show(p, e.pal.second, big), t('الألوان الثانية', 'Second colours')), fig(show(p, (other || await colorsOf(V.other)).first, big), label('fighters', V.other))]));
  const r = k < 1 ? {ok: false, notes: [{key: 'fine', level: 'info', text: t(`صورة عالية الدقة: ${exact(1 / k)} من نقاطها بعرض نقطة واحدة من اللعبة. حدود رسوم اللعبة لا تنطبق عليها.`, `A picture in high resolution: ${exact(1 / k)} of its pixels are as wide as one of the game's. The limits of the game's art do not hold for it.`)}]} : checkStyle(p.full ? {w: p.w, h: p.h, rgba: bytesIn(p.d)} : {w: p.w, h: p.h, index: p.d.map(c => c === CLEARS ? 0 : c), colors: e.pal.first});
  parts.style.replaceChildren(...[r.ok && !r.notes.some(n => n.key === 'empty') && el('p.good', {data: {note: 'ok'}}, '✔ ' + t('يشبه رسوم اللعبة.', "It looks like the game's art.")), ...r.notes.map(n => el('p', {class: n.level, data: {note: n.key}}, (n.level === 'error' ? '✖ ' : n.level === 'warning' ? '⚠ ' : '') + n.text)),
    e.from && el('p', {class: percent == null || percent < 50 ? 'warning' : 'info', data: {act: 'changed', percent: percent?.toFixed(1) ?? ''}}, t('نُسخت من رسوم اللعبة ', "Copied from the game's art "), el('bdi', {dir: 'ltr'}, e.from), (percent == null ? '' : t(`. تغيّر منها ${percent.toFixed(1)}%.`, `. ${percent.toFixed(1)}% of its pixels differ from it.`)))].filter(Boolean));
}

// ---- in the game ----------------------------------------------------------------------------------------------------------------------------
async function usePicture(path, what) {
  await apply();
  const ref = V.use, name = E.name, v = value(name, {full: E.full, ...(path.length > 1 ? place(E) : {})});
  await edit(what + ' ' + name, d => { let o = (d.fighters ||= {})[ref] ||= {}; for (const k of path.slice(0, -1)) o = o[k] ||= {}; o[path.at(-1)] = v; });
}
async function awake() { live.on = false; await ticks(1); for (let k = 0; live.main === 0 && k < 900; k += 20) await ticks(20); }      // a battle asked for while the game still starts is lost
function gameCard() {
  const refs = choices('fighters'), all = t('ضعها وشاهد', 'Use it and see');
  V.use ||= refs.some(([r]) => r === E.who) ? E.who : refs[0][0];
  const see = async () => { await awake(); await duel(V.use, '@3', {idle: true}); };
  const badge = (key, w, h, what, text) => button(text, async () => { if (E.w < w || E.h < h) return toast(t(`هذا المكان يحتاج صورة ${w}×${h} على الأقل.`, `This place needs a picture of ${w}×${h} at least.`), 'bad'); await usePicture([key], what); await see(); }, '', 'use-' + key);
  const list = uses(E.name);
  const leave = p => edit(t('ترك الصورة ', 'No longer use ') + E.name, d => { const f = d.fighters[p[1]], o = p.length > 3 ? f[p[2]] : f; if (Array.isArray(o)) return; delete o[p.at(-1)]; if (p.length > 3 && !Object.keys(o).length) delete f[p[2]]; });
  return card(t('شاهدها في اللعبة', 'See it in the game'),
    field(t('المقاتل', 'Fighter'), select(refs, V.use, v => { V.use = v; }, {key: 'use-who'})),
    row(t('صورة الوقوف رقم', 'Standing picture'), select(Array.from({length: 10}, (_, i) => [i, String(i)]), V.pose, v => { V.pose = +v; }, {key: 'use-pose'}), button(all, async () => { await usePicture(['stance', String(V.pose)], t('صورة وقوف', 'Standing picture')); await see(); }, 'main', 'use-stance')),
    row(t('بدل صورة أصلية', 'In place of an original picture'), el('b', {dir: 'ltr', data: {act: 'slot'}}, V.slot || '—'), button(t('اختر الأصلية', 'Choose the original'), async () => {
      const who = origin('fighters', V.use) || '@0', v = await pickPicture({self: who}), m = typeof v === 'string' && /^(self|@\d+)\/(.+)$/.exec(v);
      if (!v) return;
      if (!m || m[1] !== 'self' && m[1] !== who) return toast(t('اختر صورة أصلية للمقاتل نفسه.', 'Choose an original picture of the same fighter.'), 'bad');
      V.slot = m[2];
      emit('refresh');
    }, '', 'choose-slot'), button(all, async () => {
      if (!V.slot) return toast(t('اختر الصورة الأصلية أولًا.', 'Choose the original picture first.'));
      await usePicture(['art', V.slot], t('بدل صورة أصلية', 'In place of an original'));
      const move = V.slot.split('/')[0];
      if (move === 'stance') return see();
      await awake();
      await duel(V.use, '@3', {idle: true, full: true, seen: false});
      await command(move);                                     // the fighter does the move the picture belongs to
      play();
    }, 'main', 'use-art')),
    row(badge('portrait', 32, 32, t('وجه', 'Portrait'), t('اجعلها الوجه (٣٢×٣٢)', 'Use as portrait (32×32)')), badge('plate', 64, 16, t('لوحة الاسم', 'Name plate'), t('اجعلها لوحة الاسم (٦٤×١٦)', 'Use as name plate (64×16)')), button('▶ ' + t('شاهد المقاتل', 'See the fighter'), async () => { await apply(); await see(); }, '', 'see')),
    note(t('يظهر الوجه ولوحة الاسم في شاشة الاختيار.', 'The portrait and the name plate show on the select screen.')),
    list.length ? [el('h4', {}, t('مستعملة في', 'Used in')), list.map(p => row(el('span', {dir: 'ltr'}, p.join(' / ')), p[0] === 'fighters' && ['stance', 'art', 'portrait', 'plate'].includes(p[2]) && button('✕', () => leave(p), 'danger')))] : note(t('لم تُستعمل بعد.', 'Not used yet.')));
}

// ---- sequences ----------------------------------------------------------------------------------------------------------------------------------
const P = {at: 0, on: false, onion: false, speed: 1, left: 0, name: null};       // the preview
let timer = 0;
const change = (name, what, fn) => edit(what + ' ' + name, d => fn(d.sequences[name], d), {quiet: true});
async function shot(name) {
  try { const p = decode(await readPng(await getFile(S.dir + '/' + name))), i = S.doc.pictures?.[name] || {}, q = standing(p, i.size, i.origin), k = q.sx || 1, l = q.sy || 1; return {canvas: raster(p, (await colorsOf(i.for || '@0')).first), w: p.w * k, h: p.h * l, ox: q.ox * k, oy: q.oy * l}; } catch { return null; }
}
async function sequencePage(root, name) {
  const list = S.doc.sequences[name];
  if (P.name !== name) Object.assign(P, {name, at: 0, on: false});
  P.at = clamp(P.at, 0, Math.max(0, list.length - 1));
  const each = new Map(await Promise.all([...new Set(list.map(f => f.image))].map(async n => [n, await shot(n)]))), shots = list.map(f => each.get(f.image)), ok = shots.filter(Boolean);
  const L = Math.max(1, ...ok.map(s => s.ox)), U = Math.max(1, ...ok.map(s => s.oy)), R = Math.max(1, ...ok.map(s => s.w - s.ox)), D = Math.max(1, ...ok.map(s => s.h - s.oy));
  const z = clamp(Math.floor(320 / (U + D)), 1, 4), screen = el('canvas.art-checks', {width: (L + R) * z, height: (U + D) * z, data: {act: 'sequence-show'}}), cards = el('div.art-frames'), head = el('div.row');
  Object.assign(screen.style, {width: (L + R) * z + 'px', height: (U + D) * z + 'px', imageRendering: 'pixelated'});
  const put = () => {
    const x = screen.getContext('2d'), one = (i, a) => { const s = shots[(i + list.length) % list.length]; if (s) { x.globalAlpha = a; x.imageSmoothingEnabled = s.canvas.width > s.w; x.drawImage(s.canvas, (L - s.ox) * z, (U - s.oy) * z, s.w * z, s.h * z); } };
    x.clearRect(0, 0, screen.width, screen.height);
    if (!list.length) return;
    if (P.onion) one(P.at - 1, .35);
    one(P.at, 1);
    screen.dataset.frame = P.at;
    [...cards.children].forEach((c, i) => c.classList.toggle('on', i === P.at));
  };
  const stop = at => { P.on = false; P.left = 0; if (list.length) P.at = (at + list.length) % list.length; controls(); put(); };
  const controls = () => head.replaceChildren(button(P.on ? '⏸' : '▶', () => { P.on = !P.on; controls(); }, 'main', 'seq-play'), button('⏮', () => stop(P.at - 1), '', 'seq-back'), button('⏭', () => stop(P.at + 1), '', 'seq-next'),
    select([[.25, '¼×'], [.5, '½×'], [1, '1×']], P.speed, v => { P.speed = +v; }, {key: 'seq-speed'}), tick(t('أظهر ما قبله', 'Show the one before'), P.onion, v => { P.onion = v; put(); }, 'seq-onion'), el('span.art-size', {}, `${list.length} · ${list.reduce((a, f) => a + f.ticks, 0)} / 60 s`));
  controls();
  const swap = (a, b) => change(name, t('ترتيب', 'Order'), l => { const [f] = l.splice(a, 1); l.splice(b, 0, f); });
  cards.append(...list.map((f, i) => el('div.art-frame', {draggable: 'true', data: {act: 'frame-' + i}, onclick: e => { if (!e.target.closest('button, input')) stop(i); }, ondragstart: e => e.dataTransfer.setData('text/frame', String(i)), ondragover: e => e.preventDefault(), ondrop: e => { const from = e.dataTransfer.getData('text/frame'); if (from !== '' && +from !== i) { e.preventDefault(); swap(+from, i); } }},
    el('img', {src: fileUrl(f.image), alt: ''}), el('small', {title: f.image}, (shots[i] ? '' : '⚠ ') + f.image),
    el('input', {type: 'number', min: 1, max: 600, value: String(f.ticks), title: t('المدة: ٦٠ في الثانية', 'How long: 60 a second'), data: {key: 'ticks' + i, act: 'ticks-' + i}, onchange: e => change(name, t('مدة', 'Duration'), l => { l[i].ticks = clamp(+e.target.value | 0, 1, 600); })}),
    el('div.row', {}, button('◀', () => i && swap(i, i - 1), i ? '' : 'off', 'frame-left-' + i), button('▶', () => i < list.length - 1 && swap(i, i + 1), i < list.length - 1 ? '' : 'off', 'frame-right-' + i), button('⧉', () => change(name, t('تكرار صورة في', 'Repeat a frame of'), l => { l.splice(i + 1, 0, {...l[i]}); }), '', 'frame-copy-' + i), button('✕', () => change(name, t('حذف صورة من', 'Remove a frame of'), l => { l.splice(i, 1); }), 'danger', 'frame-drop-' + i)))));
  const all = el('input', {type: 'number', min: 1, max: 600, value: '6', data: {key: 'seq-all', act: 'seq-all'}});
  root.append(el('h1', {}, name), el('div.tools', {}, button(t('غيّر الاسم', 'Rename'), async () => {
    const n = await ask(t('اسم التتابع', 'Name of the sequence'), t('الاسم', 'Name'), name);
    if (!n || n === name) return;
    const to = freeSequence(n);
    await edit(t('تسمية ', 'Rename ') + name, d => { d.sequences = Object.fromEntries(Object.entries(d.sequences).map(([k, v]) => [k === name ? to : k, v])); }, {quiet: true});
    go('art', 'seq:' + to);
  }, '', 'seq-rename'), button(t('نسخ', 'Duplicate'), async () => { const to = freeSequence(name); await edit(t('نسخ ', 'Copy ') + name, d => { d.sequences[to] = structuredClone(d.sequences[name]); }, {quiet: true}); go('art', 'seq:' + to); }, '', 'seq-copy'),
    button(t('حذف', 'Delete'), async () => { await edit(t('حذف ', 'Delete ') + name, d => { delete d.sequences[name]; tidy(d); }, {quiet: true}); go('art'); }, 'danger', 'seq-delete')),
    card(t('معاينة', 'Preview'), el('div', {dir: 'ltr'}, screen), head),
    card(t('الصور بالترتيب', 'The frames in order'), cards, !list.length && note(t('أضف صورًا من القائمة أدناه.', 'Add pictures from the list below.')), row(t('المدة نفسها للجميع', 'The same duration for all'), all, button(t('طبّق', 'Apply'), () => change(name, t('مدة', 'Duration'), l => l.forEach(f => { f.ticks = clamp(+all.value | 0, 1, 600); })), '', 'seq-all-set'))),
    list.length > 1 && (() => {
      const n = el('input', {type: 'number', min: 1, max: 8, value: String(P.between || 2), data: {key: 'between-n', act: 'between-n'}, onchange: e => { P.between = clamp(+e.target.value | 0, 1, 8); }});
      return card(t('الصور البينية', 'In-betweens'), note(t('يرسم الاستوديو ما بين صورتين: يتتبع كل جزء من مكانه في الأولى إلى مكانه في الثانية، بألوانهما نفسها. كلما تقاربت الوضعيتان كانت النتيجة أنظف.', 'The studio draws what lies between two pictures: it follows every part from its place in the first to its place in the second, in their own colours. The nearer the poses, the cleaner the result.')),
        row(t('عددها', 'How many'), n, button(t('بين الصورة المختارة والتي تليها', 'Between the chosen frame and the next'), () => inBetween(name, P.at, clamp(+n.value | 0, 1, 8)), 'main', 'between'), button(t('بين كل الصور', 'Between all of them'), () => inBetween(name, 0, clamp(+n.value | 0, 1, 8), true), '', 'between-all')));
    })(),
    card(t('أضف صورة', 'Add a picture'), el('div.pics', {}, fileList(PNG).map(n => el('button.pic', {title: n, data: {act: 'seq-add:' + n}, onclick: () => change(name, t('إضافة صورة إلى', 'Add a frame to'), l => { l.push({image: n, ticks: l.at(-1)?.ticks || 6}); })}, el('img', {src: fileUrl(n), alt: n}))))));
  put();
  clearInterval(timer);
  let last = performance.now(), seen = false;
  timer = setInterval(() => {
    if (root.isConnected) seen = true; else if (seen) return clearInterval(timer);
    const now = performance.now(), gone = (now - last) * .06 * P.speed;
    last = now;
    if (!P.on || !list.length) return;
    P.left += gone;
    let moved = false;
    for (let k = 0; P.left >= list[P.at].ticks && k < 1000; k++) { P.left -= list[P.at].ticks; P.at = (P.at + 1) % list.length; moved = true; }
    if (moved) put();
  }, 16);
}
export async function picture(name) {                         // a picture of the pack as it is worked on here: {w, h, d, full, ox, oy, who, from}
  const p = decode(await readPng(await getFile(S.dir + '/' + name))), i = S.doc.pictures?.[name] || {};
  return {...p, ...standing(p, i.size, i.origin), who: i.for || '@0', from: S.doc.art_from?.[name]};
}
async function inBetween(name, at, count, every) {           // drawings between a frame and the next, or between all of them
  const list = S.doc.sequences[name], pairs = every ? list.slice(1).map((_, i) => i) : [at], made = [], taken = new Set(fileList(PNG));
  for (const i of pairs) {
    if (!list[i + 1] || list[i].image === list[i + 1].image) continue;
    const two = [await picture(list[i].image), await picture(list[i + 1].image)], c = await Promise.all(two.map(p => colorsOf(p.who)));
    if (two[0].full !== two[1].full || !two[0].full && two[0].who !== two[1].who) two.forEach((p, k) => { if (!p.full) { p.d = Uint32Array.from(p.d, v => v ? abgr(...c[k].first[v]) : 0); p.full = true; } });
    const seen = new Map(), like = v => { if (!seen.has(v)) { const q = two[0].full ? rgb(v) : c[0].first[v]; seen.set(v, lab(q[0], q[1], q[2])); } return seen.get(v); };
    const each = Math.max(1, Math.round(list[i].ticks / (count + 1)));      // they share the time of the first one
    const ps = between(...two, count, (u, v) => Math.min(1, .25 + 2 * far(like(u), like(v)))).map(p => { const n = freeName(list[i].image.replace(PNG, '') + '_between', taken); taken.add(n); return {...p, ...(two[0].sx ? {sx: two[0].sx, sy: two[0].sy} : {}), name: n, who: two[0].who, from: two[0].from || two[1].from}; });
    made.push({i, ps, each});
  }
  if (!made.length) return toast(t('اختر صورة تليها صورة مختلفة.', 'Choose a frame that another picture follows.'), 'bad');
  await add(t('صور بينية في ', 'In-betweens in ') + name, made.flatMap(m => m.ps), d => {
    const l = d.sequences[name];
    for (const m of [...made].reverse()) { l[m.i].ticks = Math.max(1, l[m.i].ticks - m.each * count); l.splice(m.i + 1, 0, ...m.ps.map(p => ({image: p.name, ticks: m.each}))); }
  });
  toast(t(`أُضيفت ${made.flatMap(m => m.ps).length} صورة. افتح ما يحتاج لمسة بالقلم.`, `${made.flatMap(m => m.ps).length} pictures added. Open any that want a touch of the pencil.`), 'good');
}
async function newSequence() {
  const n = await ask(t('تتابع جديد', 'A new sequence'), t('الاسم', 'Name'), E ? E.name.replace(PNG, '') : '');
  if (!n) return;
  const name = freeSequence(n);
  await edit(t('تتابع جديد ', 'New sequence ') + name, d => { (d.sequences ||= {})[name] = []; }, {quiet: true});
  go('art', 'seq:' + name);
}

// ---- bringing in ---------------------------------------------------------------------------------------------------------------------------------
/* a background colour becomes clear. outer: only where it reaches the edge of the picture, so white eyes before a white wall
 * stay; soft: pixels beside it that are partly its colour become half clear and lose it, so many steps of colour away */
export function unground({w, h, d}, how, colour, near, {outer = false, soft = 0} = {}) {
  if (how === 'none') return d;
  const c = how === 'corner' ? rgb(d[0]) : [...colour, 255], off = v => Math.max(Math.abs((v & 255) - c[0]), Math.abs((v >>> 8 & 255) - c[1]), Math.abs((v >>> 16 & 255) - c[2]));
  if (!c[3]) return d;
  if (!outer && !soft) return d.map(v => off(v) <= near ? 0 : v);
  const gone = new Uint8Array(w * h), stack = [], go = i => { if (!gone[i] && (!d[i] || off(d[i]) <= near)) { gone[i] = 1; stack.push(i); } };
  if (outer) {
    for (let x = 0; x < w; x++) { go(x); go((h - 1) * w + x); }
    for (let y = 0; y < h; y++) { go(y * w); go(y * w + w - 1); }
    while (stack.length) { const i = stack.pop(), x = i % w; if (x) go(i - 1); if (x < w - 1) go(i + 1); if (i >= w) go(i - w); if (i < w * (h - 1)) go(i + w); }
  } else for (let i = 0; i < d.length; i++) go(i);
  const o = d.slice();
  for (let i = 0; i < d.length; i++) {
    if (gone[i]) { o[i] = 0; continue; }
    const x = i % w, far = soft ? off(d[i]) : 255;
    if (far >= near + soft || !(x && gone[i - 1] || x < w - 1 && gone[i + 1] || i >= w && gone[i - w] || i < w * (h - 1) && gone[i + w])) continue;
    const a = Math.max(.05, (far - near) / soft), q = rgb(d[i]);      // what is left of the colour when the wall's share is out of it
    o[i] = abgr(...[0, 1, 2].map(k => clamp(Math.round((q[k] - c[k] * (1 - a)) / a), 0, 255)), Math.round(q[3] * a));
  }
  return o;
}
export function findSprites({w, h, d}, gap = 1) {              // the separate drawings of a sheet, row by row
  const seen = new Uint8Array(w * h);
  let boxes = [];
  for (let i = 0; i < d.length; i++) {
    if (!d[i] || seen[i]) continue;
    const b = {x0: w, y0: h, x1: 0, y1: 0, n: 0}, stack = [i];
    seen[i] = 1;
    while (stack.length) {
      const k = stack.pop(), x = k % w, y = k / w | 0;
      b.n++; b.x0 = Math.min(b.x0, x); b.x1 = Math.max(b.x1, x); b.y0 = Math.min(b.y0, y); b.y1 = Math.max(b.y1, y);
      for (let q = Math.max(0, y - 1); q <= Math.min(h - 1, y + 1); q++) for (let p = Math.max(0, x - 1); p <= Math.min(w - 1, x + 1); p++) if (d[q * w + p] && !seen[q * w + p]) { seen[q * w + p] = 1; stack.push(q * w + p); }
    }
    boxes.push(b);
  }
  for (let again = true; again;) {                             // loose bits belong to the drawing beside them
    again = false;
    const o = [];
    for (const b of boxes) {
      const a = o.find(a => b.x0 <= a.x1 + gap + 1 && a.x0 <= b.x1 + gap + 1 && b.y0 <= a.y1 + gap + 1 && a.y0 <= b.y1 + gap + 1);
      if (a) { Object.assign(a, {x0: Math.min(a.x0, b.x0), y0: Math.min(a.y0, b.y0), x1: Math.max(a.x1, b.x1), y1: Math.max(a.y1, b.y1), n: a.n + b.n}); again = true; } else o.push({...b});
    }
    boxes = o;
  }
  const rows = [];
  for (const b of boxes.filter(b => b.n > 3).sort((a, b) => a.y0 - b.y0)) { const r = rows.find(r => b.y0 < (r.y0 + r.y1) / 2); if (r) { r.l.push(b); r.y1 = Math.max(r.y1, b.y1); } else rows.push({y0: b.y0, y1: b.y1, l: [b]}); }
  return rows.flatMap(r => r.l.sort((a, b) => a.x0 - b.x0)).map(b => ({x: b.x0, y: b.y0, w: b.x1 - b.x0 + 1, h: b.y1 - b.y0 + 1}));
}
export const clip = (p, r) => { const d = new Uint32Array(r.w * r.h); for (let y = 0; y < r.h; y++) for (let x = 0; x < r.w; x++) if (x + r.x < p.w && y + r.y < p.h) d[y * r.w + x] = p.d[(y + r.y) * p.w + x + r.x]; return {w: r.w, h: r.h, d}; };
function scaled(p, k) {                                     // k whole: larger; 1/k: every k-th pixel
  if (k === 1) return p;
  const w = Math.max(1, Math.round(p.w * k)), h = Math.max(1, Math.round(p.h * k)), d = new Uint32Array(w * h), o = k < 1 ? .5 / k : 0;
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) d[y * w + x] = p.d[Math.min(p.h - 1, Math.floor(y / k + o + 1e-6)) * p.w + Math.min(p.w - 1, Math.floor(x / k + o + 1e-6))];
  return {w, h, d};
}
export function sized(p, w, h) {                            // the same picture in w x h pixels: nothing new, every pixel as it was
  if (w === p.w && h === p.h) return {w, h, d: p.d};
  const d = new p.d.constructor(w * h), X = Int32Array.from({length: w}, (_, x) => Math.min(p.w - 1, Math.floor((x + .5) * p.w / w)));
  for (let y = 0; y < h; y++) { const at = Math.min(p.h - 1, Math.floor((y + .5) * p.h / h)) * p.w; for (let x = 0; x < w; x++) d[y * w + x] = p.d[at + X[x]]; }
  return {w, h, d};
}
/* files -> {shots: [{name, w, h, d, ms, sheet}], tags: [{name, shots: [n, ...]}], missing} */
export async function readFiles(files) {
  const shots = [], tags = [], missing = [];
  for (const f of files) {
    const base = f.name.replace(/\.[^.]*$/, ''), bytes = await bytesOf(f), bad = x => { throw Error(f.name + ': ' + (x.message || t('ملف تالف أو ناقص', 'a damaged or incomplete file'))); };
    if (!/\.(ase|aseprite)$/i.test(f.name)) {
      const l = await readAny(bytes, f.name).catch(bad), from = shots.length;
      l.forEach((p, i) => shots.push({name: l.length > 1 ? base + '_' + i : base, w: p.w, h: p.h, d: whole(p.rgba), ...(l.length > 1 ? {ms: p.ms} : {sheet: true, index: p.index, colors: p.colors})}));
      if (l.length > 1) tags.push({name: base, shots: l.map((_, i) => from + i)});
      continue;
    }
    const a = await readAse(bytes).catch(bad), from = shots.length;
    a.frames.forEach((q, i) => shots.push({name: a.frames.length > 1 ? base + '_' + i : base, w: a.w, h: a.h, d: whole(q.rgba), ms: q.ms}));
    if (a.tags.length) for (const g of a.tags) tags.push({name: g.name || base, shots: g.frames.map(i => from + i)}); else if (a.frames.length > 1) tags.push({name: base, shots: a.frames.map((_, i) => from + i)});
    missing.push(...a.missing);
  }
  return {shots, tags, missing};
}
export async function bringPictures(files) {
  files = [...files].filter(f => PICTURES.test(f.name));
  if (!files.length) return toast(t('اختر ملفات صور (PNG وJPG وWebP وBMP وGIF) أو Aseprite.', 'Choose picture files (PNG, JPG, WebP, BMP, GIF) or Aseprite files.'), 'bad');
  const src = await readFiles(files), sheet = src.shots.some(s => s.sheet), many = src.shots.filter(s => s.sheet).length > 1, solid = src.shots.every(s => s.d.every(v => v >>> 24 === 255));
  const old = files.some(f => /\.(png|ase|aseprite)$/i.test(f.name));        // photos and the like come in as they are, in true colours
  const o = {cut: 'whole', cw: 64, ch: 64, margin: 0, gap: 0, near: 1, ground: solid && old ? 'corner' : 'none', colour: '#ff00ff', off: 8, outer: false, soft: 0, scale: 1, stands: 1, who: E?.who || '@0', full: !old, dither: false, trim: true, stand: 'bottom', sequence: many, ticks: 6, name: files.length === 1 ? files[0].name.replace(/\.[^.]*$/, '') : ''};
  const found = el('div.art-found'), says = note(''), opts = el('div.art-opt');
  let result = null, round = 0;
  async function work() {
    const me = ++round, colors = (await colorsOf(o.who)).first, list = [], of = src.shots.map(() => []);
    if (me !== round) return;
    src.shots.forEach((s, n) => {
      const p = {w: s.w, h: s.h, d: unground(s, o.ground, unhex(o.colour), o.off, o)}, cuts = !s.sheet || o.cut === 'whole' ? [{x: 0, y: 0, w: p.w, h: p.h}] : o.cut === 'find' ? findSprites(p, o.near) : [];
      if (s.sheet && o.cut === 'grid') for (let y = o.margin; y + o.ch <= p.h; y += o.ch + o.gap) for (let x = o.margin; x + o.cw <= p.w; x += o.cw + o.gap) cuts.push({x, y, w: o.cw, h: o.ch});
      for (const r of cuts) {
        let q = clip(p, r), ox = q.w / 2, oy = o.stand === 'bottom' ? q.h : q.h / 2;
        const b = bounds(q);
        if (!b && s.sheet) continue;                           // an empty place of a sheet
        if (o.trim && b) { ox -= b.x; oy -= b.y; q = clip(q, b); }
        q = scaled(q, o.scale);
        of[n].push(list.length);
        list.push({w: q.w, h: q.h, full: o.full, d: o.full ? q.d : quantise(q, colors, o.dither), ox: Math.round(ox * o.scale), oy: Math.round(oy * o.scale), ...(o.stands === 1 ? {} : {sx: o.stands, sy: o.stands}), who: o.who, base: files.length === 1 && o.name || s.name, alone: src.shots.length === 1 && cuts.length === 1 || many && cuts.length === 1});
      }
    });
    // the same frame twice is one file
    const keys = new Map(), to = [], kept = [];
    list.forEach((p, i) => { const k = [p.w, p.h, p.ox, p.oy, src.tags.length ? p.d.join() : i].join('|'); if (!keys.has(k)) { keys.set(k, kept.length); kept.push(p); } to.push(keys.get(k)); });
    result = {kept, to, of};
    found.replaceChildren(...kept.slice(0, 80).map(p => el('div.art-thumb', {}, show(p, colors, Math.min(1, 128 / Math.max(p.w, p.h))))));
    says.textContent = t(`${kept.length} صورة`, `${kept.length} pictures`) + (src.tags.length ? t(`، ${src.tags.length} تتابع`, `, ${src.tags.length} sequences`) : '') + (src.missing.length ? ' — ' + t('لم يُقرأ كما رُسم: ', 'Not read as drawn: ') + src.missing.join(', ') : '');
    says.dataset.count = kept.length;
  }
  const num = (k, min, max) => el('input', {type: 'number', min, max, value: String(o[k]), data: {act: 'in-' + k}, onchange: e => { o[k] = clamp(+e.target.value | 0, min, max); work(); }});
  const choose = (k, list, conv = x => x) => { const s = select(list, o[k], v => { o[k] = conv(v); layout(); work(); }); s.dataset.act = 'in-' + k; return s; };
  const flag = (k, text) => { const e = tick(text, o[k], v => { o[k] = v; layout(); work(); }); e.querySelector('input').dataset.act = 'in-' + k; return e; };
  function layout() {
    const who = select([['', t('كما هي', 'As they are')], ...choices('fighters').map(([r, l]) => [r, t('ألوان ', 'Colours of ') + l])], o.full ? '' : o.who, v => { o.full = !v; if (v) o.who = v; layout(); work(); });
    who.dataset.act = 'in-who';
    opts.replaceChildren(...[
      files.length === 1 && field(t('الاسم', 'Name'), el('input', {value: o.name, dir: 'ltr', data: {act: 'in-name'}, onchange: e => { o.name = e.target.value.trim(); work(); }})),
      sheet && field(t('التقطيع', 'Cutting'), choose('cut', [['whole', t('كل ملف صورة واحدة', 'Each file is one picture')], ['grid', t('شبكة متساوية', 'An even grid')], ['find', t('كل رسم منفصل وحده', 'Each separate drawing')]])),
      sheet && o.cut === 'grid' && field(t('عرض الخانة وارتفاعها', 'Width and height of a cell'), el('div.row', {}, num('cw', 1, MOST), num('ch', 1, MOST))), sheet && o.cut === 'grid' && field(t('الحافة، والفراغ بين الخانات', 'Margin, and gap between cells'), el('div.row', {}, num('margin', 0, 256), num('gap', 0, 256))),
      sheet && o.cut === 'find' && field(t('اجمع ما بينه هذا العدد من النقاط', 'Join parts this many pixels apart'), num('near', 0, 64)),
      field(t('الخلفية', 'Background'), choose('ground', [['none', t('كما هي', 'As it is')], ['corner', t('أزل لون الزاوية', 'Remove the colour of the corner')], ['colour', t('أزل هذا اللون', 'Remove this colour')]])),
      solid && o.ground === 'none' && el('p.note', {data: {act: 'in-solid'}}, t('لا شفافية في الصورة: خلفيتها ستظهر في اللعبة، ويمكن إزالتها من هنا.', 'The picture has no clear pixels: its background will show in the game. It can be removed here.')),
      o.ground === 'colour' && field(t('اللون', 'The colour'), el('input', {type: 'color', value: o.colour, data: {act: 'in-colour'}, onchange: e => { o.colour = e.target.value; work(); }})), o.ground !== 'none' && field(t('التسامح في اللون', 'How near a colour may be'), num('off', 0, 128)),
      o.ground !== 'none' && flag('outer', t('من الأطراف فقط، وما بداخل الرسم يبقى', 'Only from the edges; what is inside the drawing stays')), o.ground !== 'none' && field(t('تنعيم الحافة (٠ بلا)', 'Soft edge (0: none)'), num('soft', 0, 255)),
      field(t('الحجم', 'Scale'), choose('scale', [[1 / 8, '1/8'], [1 / 6, '1/6'], [1 / 5, '1/5'], [1 / 4, '1/4'], [1 / 3, '1/3'], [1 / 2, '1/2'], [1, '1'], [2, '2'], [3, '3'], [4, '4']], Number)),
      field(t('قياسها في اللعبة', 'How large in the game'), choose('stands', [[1, t('كل نقطة بنقطة', 'Pixel for pixel')], ...[2, 3, 4, 5, 6, 8, 10, 12, 16].map(n => [1 / n, t(`${n} نقاط منها بنقطة (دقة عالية)`, `${n} of its pixels to one (high resolution)`)])], Number)),
      field(t('الألوان', 'Colours'), who), field(t('نقطة الارتكاز', 'Standing point'), choose('stand', [['bottom', t('وسط الأسفل', 'Middle of the bottom')], ['middle', t('الوسط', 'The middle')]])),
      !o.full && flag('dither', t('تنقيط منتظم', 'Regular dithering')), flag('trim', t('أزل الفراغ حول الرسم', 'Trim the empty edge')), !src.tags.length && flag('sequence', t('اجعلها تتابعًا', 'Make a sequence of them')), !src.tags.length && o.sequence && field(t('مدة كل صورة (٦٠ في الثانية)', 'Duration of each (60 a second)'), num('ticks', 1, 600)),
    ].filter(Boolean));
  }
  layout();
  await work();
  const yes = await dialog(t('استيراد رسوم', 'Bring in art'), [opts, says, found], [[t('أضفها', 'Add them'), () => result?.kept.length ? true : undefined], [t('إلغاء', 'Cancel'), null]]);
  if (!yes) return;
  await work();
  const {kept, to, of} = result, taken = new Set(fileList(PNG)), count = {};
  for (const p of kept) { p.name = freeName(p.alone ? p.base : p.base + '_' + (count[p.base] = (count[p.base] ?? -1) + 1), taken); taken.add(p.name); }
  const sequences = src.tags.length ? src.tags.map(g => [g.name, g.shots.flatMap(n => of[n].map(i => ({image: kept[to[i]].name, ticks: Math.max(1, Math.round((src.shots[n].ms || 100) * .06))})))]) : o.sequence ? [[o.name || kept[0].base, to.map(i => ({image: kept[i].name, ticks: o.ticks}))]] : [];
  await add(t('استيراد ', 'Bring in ') + files.map(f => f.name).join(', '), kept, d => { for (const [n, l] of sequences) if (l.length) { const to = freeSequence(n, d); (d.sequences ||= {})[to] = l; } });
  toast(t(`أُضيفت ${kept.length} صورة`, `${kept.length} pictures added`), 'good');
  go('art', kept[0].name);
}

// ---- the page ------------------------------------------------------------------------------------------------------------------------------------
function side(arg) {
  const names = fileList(PNG), sequences = Object.keys(S.doc.sequences || {}), bring = f => bringPictures(f).catch(x => { console.error(x); toast(x.message, 'bad'); });
  const box = el('div.art-side', {ondragover: e => { if (e.dataTransfer.types.includes('Files')) { e.preventDefault(); box.classList.add('over'); } }, ondragleave: () => box.classList.remove('over'), ondrop: e => { box.classList.remove('over'); if (e.dataTransfer.files.length) { e.preventDefault(); bring(e.dataTransfer.files); } }, data: {act: 'drop'}},
    button('+ ' + t('صورة جديدة', 'New picture'), make, 'main', 'new-picture'), button(t('انسخ صورة أصلية', 'Copy an original picture'), copyOriginal, '', 'copy-original'),
    el('label.art-file', {}, t('استيراد صور أو Aseprite', 'Bring in pictures or Aseprite'), el('input', {type: 'file', multiple: true, accept: 'image/*,.ase,.aseprite', data: {act: 'import-files'}, onchange: e => { const f = [...e.target.files]; e.target.value = ''; bring(f); }})),
    el('h4', {}, t('الصور', 'Pictures') + ' (' + names.length + ')'),
    el('div.entries.art-list', {}, names.map(n => el('a.entry', {class: n === arg ? 'on' : '', href: '#/art/' + encodeURIComponent(n), data: {act: 'pic:' + n}}, el('img', {src: fileUrl(n), alt: ''}), el('span', {dir: 'ltr'}, n), S.doc.art_from?.[n] && el('i.tag', {title: S.doc.art_from[n]}, t('منسوخة', 'copied')))), !names.length && note(t('لا صور بعد.', 'No pictures yet.'))),
    el('h4', {}, t('التتابعات', 'Sequences')), el('div.entries', {}, sequences.map(n => el('a.entry', {class: 'seq:' + n === arg ? 'on' : '', href: '#/art/' + encodeURIComponent('seq:' + n), data: {act: 'seq:' + n}}, '▤', el('span', {dir: 'auto'}, n)))), button('+ ' + t('تتابع جديد', 'New sequence'), newSequence, '', 'new-sequence'));
  return box;
}
function fileTools(name) {
  return el('div.tools', {},
    button(t('غيّر الاسم', 'Rename'), async () => {
      const n = await ask(t('اسم الصورة', 'Name of the picture'), t('الاسم', 'Name'), name.replace(PNG, ''));
      if (!n || n === name.replace(PNG, '')) return;
      await apply();
      const to = freeName(n), bytes = await getFile(S.dir + '/' + name);
      if (V.onion === name) behind('');
      await edit(t('تسمية ', 'Rename ') + name, d => { walk(d, (o, k, v) => { if (v === name) o[k] = to; }); for (const k of ['pictures', 'art_from']) if (d[k] && name in d[k]) { d[k][to] = d[k][name]; delete d[k][name]; } }, {files: {[to]: bytes, [name]: null}});
      go('art', to);
    }, '', 'rename'),
    button(t('نسخ', 'Duplicate'), async () => { await apply(); const to = freeName(name), bytes = await getFile(S.dir + '/' + name); await edit(t('نسخ ', 'Copy ') + name, d => { for (const k of ['pictures', 'art_from']) if (d[k]?.[name]) d[k][to] = structuredClone(d[k][name]); }, {files: {[to]: bytes}}); go('art', to); }, '', 'duplicate'),
    button(t('نزّلها', 'Download'), async () => { await apply(); download(name, await getFile(S.dir + '/' + name), 'image/png'); }, '', 'download'),
    button(t('حذف', 'Delete'), async () => {
      const u = uses(name);
      if (u.length && !await dialog(t('الصورة مستعملة', 'The picture is in use'), [note(t('ستبقى هذه المواضع بلا صورة:', 'These places will be without their picture:')), el('ul', {dir: 'ltr'}, u.map(p => el('li', {}, p.join(' / '))))], [[t('احذفها', 'Delete it'), true], [t('إلغاء', 'Cancel'), null]])) return;
      E = null;
      await edit(t('حذف ', 'Delete ') + name, d => { delete d.pictures?.[name]; delete d.art_from?.[name]; tidy(d); }, {files: {[name]: null}});
      go('art');
    }, 'danger', 'delete'));
}
let opening = Promise.resolve();
page({id: 'art', order: 30, icon: '✎', ar: 'الرسوم', en: 'Art', leave: () => { P.on = false; apply().catch(e => toast(e.message, 'bad')); }, async render(root, arg) {
  if (!S.doc) return void root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  const main = el('div'), sequence = arg?.startsWith('seq:') ? arg.slice(4) : null;
  if (E?.dirty && !E.saving && (E.name !== arg || E.dir !== S.dir)) await apply();
  if (sequence && S.doc.sequences?.[sequence]) await sequencePage(main, sequence);
  else if (fileList(PNG).includes(arg)) {
    await (opening = opening.then(() => open(arg), () => open(arg)));
    parts = {tools: el('div.art-bar'), more: el('div.art-bar'), acts: el('div.art-bar'), view: el('div.art-bar'), save: el('div.row'), where: el('span.art-size'), colours: el('div'), shows: el('div.art-shows'), style: el('div.art-notes')};
    const others = select(choices('fighters'), V.other, v => { V.other = v; panels(); }, {key: 'art-other'});
    main.append(el('h1', {}, el('bdi', {}, arg)), fileTools(arg),
      el('section.card', {}, parts.tools, parts.more, parts.acts, el('div.art-stage', {}, makeCanvas()), parts.view, parts.save),
      card(t('الألوان', 'Colours'), parts.colours), card(t('كيف تبدو', 'How it looks'), parts.shows, !E.full && field(t('بألوان مقاتل آخر', 'In the colours of another fighter'), others)), card(t('هل تشبه رسوم اللعبة؟', "Does it look like the game's art?"), parts.style), gameCard());
    states();
    colourPanel();
    clearTimeout(later);
    later = setTimeout(panels, 60);
  } else {
    if (arg) main.append(note(t('لا يوجد شيء بهذا الاسم: ', 'There is nothing of this name: ') + arg));
    main.append(el('h1', {}, t('الرسوم', 'Art')), card(null, note(t('ارسم صورة جديدة، أو انسخ صورة أصلية لتغييرها، أو أحضر رسومك من ملفات الصور (PNG وJPG وWebP وBMP وGIF) وAseprite. يمكن سحب الملفات إلى القائمة أيضًا.', 'Draw a new picture, copy an original one to change it, or bring in your own from picture files (PNG, JPG, WebP, BMP, GIF) and Aseprite. Files may also be dropped on the list.')), note(t('الصور بألوان المقاتل الخمسة عشر تتبعه في كل حال. والصور المنسوخة من اللعبة تبقى معلَّمة ليُعرف ما ليس من صنعك.', "Pictures in the fifteen colours of a fighter follow the fighter everywhere. Copies of the game's own pictures stay marked, so you know what is not your own."))));
  }
  root.append(el('div.split', {}, side(arg), main));
}});
