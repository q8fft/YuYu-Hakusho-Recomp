// sprite_data.js - the sprites of a fighter as data: which there are and where each stands (the engine's "sprites"), what a pack
// has put in their place, their pixels, putting others there, giving the game's own back, and the drawings a sprite had
// before. js/sprites.js shows it and hands these functions on. Holds no game data.
import {S, t, api, edit, put, at, full, numberOf, origin, outUrl, fileUrl, fileList, getFile, putFile, ready, on, parse, write, CODES} from './core.js';
import {picture} from './parts.js';
import {PARTS} from './live.js';
import {readPng, writePng} from './png.js';
import {chainOf, stateAt, lastTick} from './scene.js';
import {sha} from './zip.js';
import {colorsOf, quantise, whole, bounds, clip, sized, abgr, tidy} from './art.js';

// A sprite: {id, key, keys, w, h, ox, oy, part, colors, clear, uses, url}, w h ox oy the original's in the game's pixels. One the pack
// itself put into a scene or a stance of its own has `own`: {path, value, mine}. GROUP: "stance", "down.b", "hurt" ...
export const FOLDER = 'sprites/';                            // where the files of replaced sprites go in a pack
const exact = x => Math.round(x * 1000) / 1000;
const pair = v => v.map(exact);
const norm = k => k[0] === '#' ? k.toUpperCase() : k;
const within = (d, id) => /[@:]/.test(id) ? id : d.id + ':' + id;
const bytesIn = d => new Uint8Array(d.buffer, d.byteOffset, d.byteLength);

// ---- who says something of a fighter ------------------------------------------------------------------------------------------
let listed = {};                                             // packs.json: which packs are off, and their order
on('loaded', async () => { try { listed = S.files.some(([n]) => n === 'packs.json') ? parse(new TextDecoder().decode(await getFile('packs.json'))) : {}; } catch { listed = {}; } });
function docs() {                                           // the packs as the engine puts them on top of each other, the newest first
  const all = Object.entries(S.docs).filter(([n, d]) => d && !(listed.off || []).includes(n)), place = n => { const i = (listed.order || []).indexOf(n); return i < 0 ? 0 : i - 1e4; };
  const rank = (d, deep = 0) => deep > 20 ? 0 : Math.max(0, ...(d.requires || []).map(r => { const q = all.find(([, x]) => x.id === r); return q ? 1 + rank(q[1], deep + 1) : 0; }));
  return all.map(([n, d]) => [rank(d), place(n) || d.order || 0, d]).sort((a, b) => a[0] - b[0] || a[1] - b[1] || (a[2].id < b[2].id ? -1 : 1)).map(x => x[2]).reverse();
}
function layers(kind, ref) {                                // [{doc, key, v}]: the newest change first, then those of the base
  const list = docs(), o = [];
  for (let r = full(ref), i = 0; r && i < 32; i++) {
    let base = null;
    for (const d of list) for (const [k, v] of Object.entries(d[kind] || {})) if (within(d, k) === r) { o.push({doc: d, key: k, v}); if (v.base) base ||= within(d, v.base); }
    r = base;
  }
  return o;
}

// ---- which there are --------------------------------------------------------------------------------------------------------------
const answers = new Map(), known = new WeakMap();
async function engine(ref) {                                 // the engine's answer; asked again only when it can be another one
  await ready(S.trying);
  const who = numberOf(ref), sign = JSON.stringify([who, ref[0] === '@' ? 0 : layers('fighters', ref).map(l => [l.v.base, l.v.moves, l.v.palette]), Object.entries(S.docs).map(([, d]) => Object.entries(d.moves || {}).map(([k, m]) => [k, m.base, PARTS.map(p => typeof m[p])]))]);
  const was = answers.get(ref);
  if (was?.sign === sign) return was.r;
  const r = api('sprites', {who, out: 'sp' + who}).then(a => {
    if (!a.ok) throw Error(a.error || t('تعذر أخذ السبريتات', 'The sprites cannot be taken'));
    // turned 2 or 3: upside down too, which only the longer form says
    const turned = l => l.map(f => f.map(x => x[3] > 1 ? [x[0], x[1], x[2], x[3] & 1, 1, 1, 0, 1, 1] : x));
    for (const g of a.groups) { if (g.ticks) g.ticks = turned(g.ticks); g.parts = (g.parts || []).filter(p => p.ticks?.some(f => f.length)); for (const p of g.parts) p.ticks = turned(p.ticks); if (!g.parts.length) delete g.parts; }
    for (const s of a.sprites) { s.id = norm(s.id); s.keys = [...new Set([s.key, ...(s.keys || []), s.id])].map(norm); s.url = outUrl(s.file); }
    return a;
  });
  answers.set(ref, {sign, r});
  r.catch(() => answers.delete(ref));
  return r;
}
async function measured(value, doc, ref) {                   // a picture of a pack: {url, w, h, ox, oy} in the game's pixels
  const p = await picture(value, ref, undefined, doc.id);
  if (!p) return {w: 0, h: 0, ox: 0, oy: 0, url: '', broken: true};
  const q = placing(value, p);
  return {w: q.size[0], h: q.size[1], ox: q.origin[0], oy: q.origin[1], url: p.url};
}
/* where a value puts a picture of w x h pixels, in the game's pixels */
export function placing(v, p) {
  const o = v && typeof v === 'object' ? v : {}, size = o.size || [p.w, p.h];
  return {size: pair(size), origin: pair(o.origin || (o.size ? [size[0] / 2, size[1] / 2] : [p.ox ?? p.w >> 1, p.oy ?? p.h >> 1]))};
}
async function own(ref, r) {                                 // the pictures of the fighter's own stances and scenes
  const sprites = [], groups = [], seen = new Map(), fighter = layers('fighters', ref);
  const add = async (id, value, doc, path, use, more) => {
    if (seen.has(id)) { const s = seen.get(id); if (!s.uses.includes(use)) s.uses.push(use); return id; }
    const s = {id, key: id, keys: [id], uses: [use], part: 'own', own: {path, value, doc, mine: doc === S.doc, ...more}};
    seen.set(id, s);
    Object.assign(s, await measured(value, doc, ref));
    sprites.push(s);
    return id;
  };
  const frames = [], every = fighter.find(l => l.v.stance?.every)?.v.stance.every || 8;
  for (let i = 0; i < 10; i++) {
    const l = fighter.find(x => x.v.stance?.[i] != null), v = l?.v.stance[i];
    if (l) for (const [k, x] of (Array.isArray(v) ? v : [v]).entries()) frames.push([await add(`stance:${i}.${k}`, x, l.doc, ['fighters', l.key, 'stance', String(i), ...(Array.isArray(v) ? [k] : [])], 'own:stance', {pose: i}), every]);
  }
  if (frames.length) groups.push({id: 'own:stance', kind: 'own', frames});
  const codes = [...CODES, ...['forward', 'back', 'up', 'down', 'down2'].flatMap(d => [d + '.l', d + '.r'])], done = new Map();
  for (const c of codes) {
    const l = fighter.find(x => x.v.moves?.[c] !== undefined), v = l ? l.v.moves[c] : /[lr]$/.test(c) ? null : (r.origin != null ? '@' + (r.origin >> 1) : origin('fighters', ref)) + '/' + c;
    for (const m of (Array.isArray(v) ? v.map(x => x.use) : [v]).filter(Boolean)) {
      const chain = layers('moves', l ? within(l.doc, m) : m);
      for (const part of PARTS) {
        const q = chain.find(x => x.v[part] !== undefined);
        if (q) for (const {path, scene} of chainOf(q.doc, q.key, part)) {          // and those it goes over into
        if (!scene) continue;                                  // one of the game's own
        const sid = path[0] === 'scenes' ? path[1] : path.slice(1).join('.'), gid = 'own:' + sid;
        if (done.has(gid)) { done.get(gid).commands.push(c); continue; }
        const of = new Map(), g = {id: gid, kind: 'own', part, move: within(q.doc, q.key), commands: [c], length: scene.length, ticks: []};
        done.set(gid, g);
        groups.push(g);
        for (const [n, x] of Object.entries(scene.images || {})) of.set(n, await add(`scene:${sid}/${n}`, x, q.doc, [...path, 'images', n], gid));
        for (const a of scene.actors || []) for (const k of a.keys || []) for (const f of Array.isArray(k.frame) ? k.frame : k.frame == null ? [] : [k.frame]) if (!of.has(f)) of.set(f, await add(`scene:${sid}/=${typeof f === 'string' ? f : JSON.stringify(f)}`, f, q.doc, path, gid, {frame: f}));
        for (let k = 0, end = lastTick(scene); k <= end && k < 6000; k++) g.ticks.push((scene.actors || []).map(a => stateAt(a, k)).filter(s => s.seen && of.has(s.frame)).map(s => [of.get(s.frame), s.x, s.y, s.flip.includes('h') ? 1 : 0, s.sx, s.sy, s.rotate, s.alpha, s.flip.includes('v') ? 1 : 0]).reverse());
        }
      }
    }
  }
  return {sprites, groups};
}
/* {who, origin, sprites, groups} as the engine says it, with the pack's own pictures; by: id -> sprite; names: any key -> id;
 * art: id -> {"" or GROUP: {value, doc, path, mine}}, what stands in the place of the game's */
export function catalogue(ref) {
  const doc = S.doc;
  if (!known.has(doc)) known.set(doc, new Map());
  const kept = known.get(doc);
  if (!kept.has(ref)) kept.set(ref, (async () => {
    const r = await engine(ref), o = await own(ref, r), sprites = [...r.sprites, ...o.sprites], by = new Map(sprites.map(s => [s.id, s])), names = new Map(), art = new Map();
    for (const s of sprites) for (const k of s.keys) if (!names.has(k)) names.set(k, s.id);
    const note = (l, g, k, value, path) => { const id = names.get(norm(k)), q = id && (art.get(id) || art.set(id, {}).get(id)); if (q && !(g in q)) q[g] = {value, doc: l.doc, path, mine: l.doc === S.doc, group: g}; };
    for (const l of layers('fighters', ref)) {
      for (const [k, v] of Object.entries(l.v.art || {})) note(l, '', k, v, ['fighters', l.key, 'art', k]);
      for (const [g, list] of Object.entries(l.v.art_in || {})) for (const [k, v] of Object.entries(list)) note(l, g, k, v, ['fighters', l.key, 'art_in', g, k]);
    }
    const groups = [...r.groups.filter(g => !o.groups.some(x => x.kind === 'own' && g.own && x.id === 'own:' + g.own)), ...o.groups];
    const hurt = groups.find(g => g.id === 'hurt'), hits = new Map();
    /* a group by its id; also "hurt:@N/MOVE", what that one move shows of him, and the poses that can follow any move */
    const group = id => groups.find(g => g.id === id) || (/^hurt:/.test(id) && hurt?.of?.[id.slice(5)] ? hits.get(id) || hits.set(id, {id, kind: 'hurt', by: id.slice(5), ids: [...new Set([...hurt.of[id.slice(5)], ...hurt.after || []].map(norm))]}).get(id) : undefined);
    return {ref, who: r.who, origin: r.origin, sprites, groups, group, by, names, art};
  })());
  kept.get(ref).catch(() => kept.delete(ref));
  return kept.get(ref);
}
/* what stands in a sprite's place while a group plays: {value, doc, path, mine, group} or null for the game's own */
export function standing(cat, id, group = '') {
  const s = cat.by.get(id), a = cat.art.get(id);
  if (s?.own) return {...s.own, group: ''};
  return a && (a[group] || /^hurt:/.test(group) && a.hurt || a['']) || null;
}
export const current = async (ref, id, group) => standing(await catalogue(ref), id, group);
/* the ids of a group in the order they come up */
export const idsOf = g => g.ids ? [...new Set(g.ids)] : [...new Set(g.frames ? g.frames.map(f => f[0]) : (g.ticks || []).flat().map(x => x[0]))];
/* a move tick by tick: its scene, then what can follow it (a hit, a miss, in the air ...): {ticks, marks: [[from, part], ...]} */
export function filmOf(g) {
  if (g.parts) { const ticks = [...g.ticks || []], marks = ticks.length ? [[0, 'scene']] : []; for (const p of g.parts) { marks.push([ticks.length, p.part]); for (const l of p.ticks) ticks.push(l); } return {ticks, marks}; }
  return {ticks: g.ticks?.length ? g.ticks : (g.frames || idsOf(g).map(id => [id, 10])).flatMap(([id, n]) => Array.from({length: Math.max(1, n)}, () => [[id, 0, 0, 0]])), marks: []};
}
/* when each sprite of a group stands: id -> [[from, to], ...] */
export function timesOf(g) {
  const o = new Map(), see = (id, a, b) => { const l = o.get(id) || o.set(id, []).get(id), z = l.at(-1); if (z && z[1] >= a - 1) z[1] = Math.max(z[1], b); else l.push([a, b]); };
  if (g.ticks) g.ticks.forEach((l, i) => l.forEach(x => see(x[0], i, i)));
  else if (g.frames) { let n = 0; for (const [id, k] of g.frames) { see(id, n, n + k - 1); n += k; } }
  return o;
}

// ---- pixels ------------------------------------------------------------------------------------------------------------------------
const plain = c => c.doc === S.doc && (typeof c.value === 'string' ? /\.png$/i.test(c.value) : !!c.value?.file);
async function ofFile(v, ref) {                              // a file of this pack as a value shows it: {w, h, d}, d whole colours; numbers: its colour numbers
  const o = typeof v === 'string' ? {file: v} : v, p = await readPng(await getFile(S.dir + '/' + o.file)), r = o.rect && {x: o.rect[0], y: o.rect[1], w: o.rect[2], h: o.rect[3]};
  if (o.colors !== 'fighter' || !p.index) { const q = {w: p.w, h: p.h, d: whole(p.rgba)}; return r ? clip(q, r) : q; }
  const pal = Uint32Array.from((await colorsOf(ref)).first, c => abgr(...c)), n = r ? Uint8Array.from(clip({w: p.w, h: p.h, d: p.index}, r).d) : p.index.map(i => p.colors[i]?.[3] === 0 ? 0 : i & 15);
  return {w: r ? r.w : p.w, h: r ? r.h : p.h, d: Uint32Array.from(n, i => pal[i]), numbers: n};
}
const drawn = async url => { const p = await readPng(new Uint8Array(await (await fetch(url)).arrayBuffer())); return {w: p.w, h: p.h, d: whole(p.rgba)}; };
export async function ofBytes(b) { const p = await readPng(b); return {w: p.w, h: p.h, d: whole(p.rgba), index: p.index, colors: p.colors}; }
/* a picture in w x h pixels: larger by repeating its pixels, smaller by their mean */
export function resample(p, w, h) {
  w = Math.max(1, Math.round(w)); h = Math.max(1, Math.round(h));
  if (w >= p.w && h >= p.h) return sized(p, w, h);
  const a = new OffscreenCanvas(p.w, p.h), b = new OffscreenCanvas(w, h), x = b.getContext('2d');
  a.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(p.d.buffer, p.d.byteOffset, p.d.byteLength), p.w, p.h), 0, 0);
  x.imageSmoothingQuality = 'high';
  x.drawImage(a, 0, 0, w, h);
  return {w, h, d: whole(x.getImageData(0, 0, w, h).data)};
}
/* what stands there now (or the game's own): {w, h, d, ox, oy} in its own pixels, size and origin in the game's. scale: so many
 * pixels for one of the game's; left out, its own */
export async function pixels(ref, id, {group = '', original = false, scale = 0} = {}) {
  const cat = await catalogue(ref), s = cat.by.get(id), c = original ? s?.own ? first(s) : null : standing(cat, id, group);
  if (!s) throw Error(t('لا سبريت بهذا الاسم: ', 'There is no such sprite: ') + id);
  let p, q;
  if (c && plain(c)) { p = await ofFile(c.value, ref); q = placing(c.value, p); }
  else if (c) { const m = await picture(c.value, ref, undefined, c.doc.id); if (!m) throw Error(t('الصورة لا تُقرأ: ', 'The picture cannot be read: ') + id); p = await drawn(m.url); q = placing(c.value, {...p, ox: m.ox, oy: m.oy}); }
  else { p = await drawn(s.url); q = {size: [s.w, s.h], origin: [s.ox, s.oy]}; }
  if (scale) p = resample(p, q.size[0] * scale, q.size[1] * scale);
  return {...p, ...q, ox: exact(q.origin[0] * p.w / q.size[0]), oy: exact(q.origin[1] * p.h / q.size[1]), value: c?.value};
}
const first = s => { const v = S.doc.pictures?.[typeof s.own.value === 'string' ? s.own.value : s.own.value?.file]?.was; return v === undefined ? s.own : {...s.own, value: v}; };
const looks = new Map();
/* the same as a picture to draw: {img, url, w, h, ox, oy} in the game's pixels, fine: its own pixels for one of the game's */
export function look(cat, id, group = '', original = false) {
  const s = cat.by.get(id), c = original ? s.own ? first(s) : null : standing(cat, id, group), file = c && plain(c) ? typeof c.value === 'string' ? c.value : c.value.file : '';
  const key = c ? JSON.stringify([c.doc.id, c.value, file && S.stamp[file], file && c.value.colors ? cat.ref : 0]) : s.url;
  if (!looks.has(key)) looks.set(key, (async () => {
    let url, p = null, q;
    if (!c) { url = s.url; q = {size: [s.w, s.h], origin: [s.ox, s.oy]}; }
    else if (file && !c.value.rect && c.value.colors !== 'fighter') url = fileUrl(file);
    else if (file) { p = await ofFile(c.value, cat.ref); url = URL.createObjectURL(new Blob([await writePng({w: p.w, h: p.h, rgba: bytesIn(p.d)})], {type: 'image/png'})); }
    else { const m = await picture(c.value, cat.ref, undefined, c.doc.id); if (!m) throw Error('no picture'); url = m.url; p = m; }
    const img = new Image();
    img.src = url;
    await img.decode();
    q ||= placing(c.value, p || {w: img.naturalWidth, h: img.naturalHeight});
    return {img, url, w: q.size[0], h: q.size[1], ox: q.origin[0], oy: q.origin[1], fine: img.naturalWidth / q.size[0]};
  })().catch(() => { looks.delete(key); return null; }));
  return looks.get(key);
}

// ---- how large and where ------------------------------------------------------------------------------------------------------------
/* {size, origin} a new picture {w, h, d} gets so that it looks as large and stands as the one before. Of the same shape as the one
 * before: exactly its size. Otherwise what is drawn in it is laid over what was drawn; one without clear pixels does not tell what
 * is drawn, so its whole canvas counts. how: auto, height, width, inside, or so
 * many of the game's pixels for one of its own */
export async function fitting(p, ref, id, group = '', how = 'auto') {
  const cat = await catalogue(ref), now = standing(cat, id, group) ? await pixels(ref, id, {group}).catch(() => null) : null, was = await pixels(ref, id, {original: true}).catch(() => now);
  const solid = !p.d.includes(0), extent = q => !solid && bounds(q) || {x: 0, y: 0, w: q.w, h: q.h}, B = extent(p), part = (b, q) => [b.x / q.w, b.y / q.h, b.w / q.w, b.h / q.h];
  if (how === 'auto') for (const q of [now, was]) {
    if (!q || Math.abs(p.w / p.h / (q.size[0] / q.size[1]) - 1) > .02) continue;
    const a = part(extent(q), q), b = part(B, p);
    if (a.every((x, i) => Math.abs(x - b[i]) < .15)) return {size: pair(q.size), origin: pair(q.origin)};
  }
  const q = was || now, z = extent(q), g = q.size[0] / q.w, f = q.size[1] / q.h, A = {x: z.x * g, y: z.y * f, w: z.w * g, h: z.h * f};
  const k = typeof how === 'number' ? how : how === 'height' ? A.h / B.h : how === 'width' ? A.w / B.w : how === 'inside' ? Math.min(A.w / B.w, A.h / B.h) : A.h >= A.w ? A.h / B.h : A.w / B.w;
  return {size: pair([p.w * k, p.h * k]), origin: pair([(B.x + (q.origin[0] - A.x) / A.w * B.w) * k, (B.y + (q.origin[1] - A.y) / A.h * B.h) * k])};
}
/* the colour numbers of a picture that has nothing but the fighter's own colours; null: it has others */
export function numbers(p, colors) {
  const of = new Map(colors.slice(1, 16).map((c, i) => [abgr(...c), i + 1]).reverse()), n = new Uint8Array(p.d.length);
  if (p.index && p.colors.length <= 17 && p.index.every((i, k) => !p.d[k] || i > 0 && i < 16 && p.d[k] === abgr(...colors[i]))) return p.index.map((i, k) => p.d[k] ? i : 0);
  for (let i = 0; i < n.length; i++) if (p.d[i] && !(n[i] = of.get(p.d[i]) || 0)) return null;
  return n;
}
export const same = (a, b) => { if (a.w !== b.w || a.h !== b.h) return false; for (let i = 0; i < a.d.length; i++) if (a.d[i] !== b.d[i]) return false; return true; };
export const encode = (p, n, colors) => writePng(n ? {w: p.w, h: p.h, index: n, colors: colors.slice(0, 16)} : {w: p.w, h: p.h, rgba: bytesIn(p.d)});

// ---- changing ---------------------------------------------------------------------------------------------------------------------------
export const fileName = (s, group = '') => (s.key[0] === '#' ? '' : s.key.replace(/[^A-Za-z0-9]+/g, '_') + '__') + (s.id[0] === '#' ? s.id.slice(1).replace(/[^A-Za-z0-9]+/g, '-') : 'own') + (group ? '__' + group.replace(/[^A-Za-z0-9]+/g, '_') : '');
const folderOf = ref => FOLDER + ref.replace(/[^A-Za-z0-9_-]+/g, '') + '/';
function usedFiles(d) { const o = new Set(), go = v => { if (typeof v === 'string') o.add(v); else if (v && typeof v === 'object') for (const x of Object.values(v)) go(x); }; for (const [k, v] of Object.entries(d)) if (k !== 'pictures' && k !== 'art_from') go(v); return o; }
/* one step of the history; files of replaced sprites that nothing uses any more go out with it */
/* work on many pictures takes seconds; what was begun in one pack must not end up in the one opened meanwhile */
export function stay() { const dir = S.dir; return () => { if (S.dir !== dir) throw Error(t('فُتحت حزمة أخرى قبل أن ينتهي العمل، فلم يتغير شيء.', 'Another pack was opened before this was done; nothing was changed.')); }; }
async function change(label, fn, files = {}, opt) {
  const next = structuredClone(S.doc), out = {...files};
  fn(next);
  const used = usedFiles(next), gone = [...new Set([...fileList(/\.png$/i), ...Object.keys(files)])].filter(n => n.startsWith(FOLDER) && !used.has(n));
  for (const n of gone) if (S.files.some(([f]) => f === S.dir + '/' + n)) out[n] = null; else delete out[n];
  await edit(label, d => { fn(d); for (const n of gone) { delete d.pictures?.[n]; delete d.art_from?.[n]; } tidy(d); }, {files: out, ...opt});
}
function write1(d, ref, s, group, v) {                      // v in a sprite's place; undefined: what was there goes
  if (s.own) {
    if (!('frame' in s.own)) return put(d, s.own.path, v);
    const scene = at(d, s.own.path), was = JSON.stringify(s.own.frame), n = 'p' + (Object.keys(scene.images || {}).length + 1);     // a frame that names its picture itself gets a name
    (scene.images ||= {})[n] = v;
    for (const a of scene.actors) for (const k of a.keys || []) if (k.frame != null) k.frame = Array.isArray(k.frame) ? k.frame.map(f => JSON.stringify(f) === was ? n : f) : JSON.stringify(k.frame) === was ? n : k.frame;
    return;
  }
  const path = ['fighters', ref, ...(group ? ['art_in', group] : ['art'])];
  for (const k of Object.keys(at(d, path) || {})) if (s.keys.includes(norm(k)) && (v === undefined || k !== s.key)) put(d, [...path, k], undefined);
  if (v !== undefined) put(d, [...path, s.key], v);
}
export const single = g => g === 'stance' || g === 'outcome' || g === 'screen' || /^hurt(:|$)/.test(g || '') || /^(forward|back|up|down2?)\.[abxylr]$/.test(g || '');      // groups a picture can be for alone
const groupFor = (s, g) => !s.own && single(g) ? g : '';
/* [{id, group, picture, size, origin, smooth, colors}] in one step. picture: {w, h, d} or PNG bytes (then a file is made for it) or a
 * picture value or the name of a file in `files`. Without size and origin: as fitting() says. colors: 'fighter' (numbered in the
 * fighter's 16 colours), 'full', 'own' (true colours that never change with his), or left out: numbered only when it has no others and is drawn in them */
export async function replace(ref, list, label, {files = {}, more} = {}) {
  const same1 = stay(), cat = await catalogue(ref), out = {...files}, puts = [], taken = new Set([...fileList(/./), ...Object.keys(files), ...(await earlier()).map(e => e.file)]), colors = (await colorsOf(ref)).first;
  for (const x of list) {
    const s = cat.by.get(x.id) || cat.by.get(cat.names.get(norm(x.id)));
    if (!s) throw Error(t('لا سبريت بهذا الاسم: ', 'There is no such sprite: ') + x.id);
    if (s.own && !s.own.mine) throw Error(t('هذه الصورة من حزمة أخرى: ', 'This picture is of another pack: ') + s.own.doc.id);
    const group = groupFor(s, x.group), raw = x.picture instanceof Uint8Array;
    let v = x.picture, p = null, made = !raw && !v?.d;
    if (made) { v = typeof v === 'string' ? /\.png$/i.test(v) ? {file: v} : {ref: v} : {...v}; if (v.file && !(x.size && x.origin || v.size && v.origin)) p = await ofBytes(files[v.file] || await getFile(S.dir + '/' + v.file)); }
    else p = raw ? await ofBytes(v) : v;
    const q = x.size && x.origin ? {size: pair(x.size), origin: pair(x.origin)} : made && v.size && v.origin ? {size: v.size, origin: v.origin} : p ? await fitting(p, ref, s.id, group) : {};
    if (x.size) q.size = pair(x.size);
    if (!made) {
      const body = s.part === 'body' || s.own, n = x.colors === 'full' || x.colors === 'own' || !body && x.colors !== 'fighter' ? null : numbers(p, colors) || (x.colors === 'fighter' ? quantise(p, colors, x.dither) : null);
      let name = folderOf(ref) + fileName(s, group), k = 2;
      const base = name;
      name += '.png';
      while (taken.has(name)) name = base + '_' + k++ + '.png';
      taken.add(name);
      out[name] = raw && !n ? x.picture : await encode(p, n, colors);
      v = {file: name, ...(n ? {colors: 'fighter'} : x.colors === 'own' ? {colors: 'own'} : {})};
    }
    v = {...v, ...q, ...(x.smooth == null ? {} : {smooth: x.smooth})};
    puts.push({s, group, v, note: v.file && (v.file in out) && {...(v.colors ? {colors: v.colors} : {}), size: v.size, origin: v.origin, for: ref, ...(s.own ? {was: first(s).value} : {})}});
  }
  await remember(ref, puts.map(p => ({s: p.s, group: p.group, c: p.s.own ? standing(cat, p.s.id) : cat.art.get(p.s.id)?.[p.group]})));
  same1();
  await change(label || t('استبدال سبريت', 'Replace a sprite') + (puts.length > 1 ? ' × ' + puts.length : ' ' + puts[0]?.s.key), d => {
    for (const p of puts) { write1(d, ref, p.s, p.group, structuredClone(p.v)); if (p.note) (d.pictures ||= {})[p.v.file] = {...structuredClone(p.note), ...(d.pictures?.[p.v.file] || {})}; }
    more?.(d);
  }, out);
  await remember(ref, puts.map(p => ({s: p.s, group: p.group, c: {value: p.v, doc: S.doc}})));
  return puts.map(p => ({id: p.s.id, group: p.group, value: p.v}));
}
/* the game's own again. group: undefined everywhere, "" only what is shared, a group only there. A picture of an own scene or stance
 * goes back to what stood there first. Answers with the ids that another pack or a base still changes */
export async function restore(ref, ids, group, label) {
  const same1 = stay(), cat = await catalogue(ref), list = ids.map(i => cat.by.get(i)).filter(Boolean), left = [], do1 = [];
  for (const s of list) {
    if (s.own) { if (s.own.mine && (first(s) !== s.own || s.own.pose != null)) do1.push([s, '', first(s) !== s.own ? first(s).value : undefined]); continue; }
    for (const [g, c] of Object.entries(cat.art.get(s.id) || {})) if (group === undefined || g === group) { if (c.mine && c.path[1] === ref) do1.push([s, g, undefined]); else left.push(s.id); }
  }
  if (do1.length) {
    await remember(ref, do1.map(([s, g]) => ({s, group: g, c: s.own ? standing(cat, s.id) : cat.art.get(s.id)[g]})));
    same1();
    // from the end, so that a pose with several pictures keeps its places while some go
    do1.sort((a, b) => (b[0].own?.path.at(-1) ?? 0) - (a[0].own?.path.at(-1) ?? 0));
    await change(label || t('إعادة الأصلي', "The game's own again") + (list.length > 1 ? ' × ' + do1.length : ' ' + list[0].key), d => {
      for (const [s, g, v] of do1) {
        const p = s.own?.path;
        if (s.own && v === undefined && typeof p.at(-1) === 'number') { const l = at(d, p.slice(0, -1)); l.splice(p.at(-1), 1); if (l.length < 2) put(d, p.slice(0, -1), l[0]); } else write1(d, ref, s, g, v);
      }
    });
  }
  return {done: do1.length, left};
}
/* another size, anchor or reading of the pixels for what stands there; for the game's own picture too, which then counts as changed */
export async function place(ref, id, group, {size, origin: o, smooth, colors}) {
  const same1 = stay(), cat = await catalogue(ref), s = cat.by.get(id), c = standing(cat, id, group), g = groupFor(s, c?.mine ? c.group : group);
  if (s.own && !s.own.mine) return;
  same1();
  await change(t('مقاس سبريت ', 'Size of a sprite ') + s.key, d => {
    const was = s.own || c ? c.value : 'self/' + s.key, v = typeof was === 'string' ? /\.png$/i.test(was) ? {file: was} : {ref: was} : structuredClone(was);
    if (size) v.size = pair(size);
    if (o) v.origin = pair(o);
    for (const [k, x] of [['smooth', smooth], ['colors', colors]]) if (x === null) delete v[k]; else if (x !== undefined) v[k] = x;
    write1(d, ref, s, g, v);
    const n = v.file && d.pictures?.[v.file];
    if (n) { if (v.size) n.size = v.size; if (v.origin) n.origin = v.origin; }
  }, {}, {merge: 'place' + ref + id + g});
}
/* shared pictures and those of one move turned into each other. how: 'all' what stands in the group stands everywhere; 'only' the
 * shared one stands only in the group, the others have the game's; 'copy' the group gets one of its own, the same for now */
export async function rescope(ref, ids, group, how) {
  const same1 = stay(), cat = await catalogue(ref), files = {}, do1 = [], taken = new Set([...fileList(/./), ...(await earlier()).map(e => e.file)]);
  for (const id of ids) {
    const s = cat.by.get(id), a = cat.art.get(id) || {}, g = groupFor(s, group), c = how === 'all' ? a[g] : a[g] || a[''];
    if (!c?.mine || !g) continue;
    let v = c.value;
    if (how === 'copy') {
      if (c.group === g) continue;
      const f = typeof v === 'string' ? v : v.file;
      if (f) { let n = folderOf(ref) + fileName(s, g) + '.png', k = 2; while (taken.has(n)) n = folderOf(ref) + fileName(s, g) + '_' + k++ + '.png'; taken.add(n); files[n] = await getFile(S.dir + '/' + f); v = typeof v === 'string' ? n : {...v, file: n}; }
    }
    do1.push([s, g, v]);
  }
  same1();
  if (do1.length) await change(how === 'all' ? t('في كل الحركات', 'In every move') : t('في حركة واحدة: ', 'In one move: ') + group, d => {
    for (const [s, g, v] of do1) {
      if (how === 'all') { write1(d, ref, s, g, undefined); write1(d, ref, s, '', structuredClone(v)); continue; }
      if (how === 'only') write1(d, ref, s, '', undefined);
      write1(d, ref, s, g, structuredClone(v));
      if (v.file in files) (d.pictures ||= {})[v.file] = {...(v.colors ? {colors: v.colors} : {}), ...(v.size ? {size: v.size} : {}), ...(v.origin ? {origin: v.origin} : {}), for: ref};
    }
  }, files);
  return do1.length;
}

// ---- the drawings a sprite had before -----------------------------------------------------------------------------------------------------
// Every drawing that ever stood in a sprite's place is kept beside the packs (.earlier/PACK/), where no pack holds it and the engine
// does not look: it can be taken back after it left the history, also when the studio was closed in between.
const PAST = () => '.earlier/' + S.dir + '/';
const past = {dir: null, list: []};
let keeping = Promise.resolve();
export async function earlier() {
  if (past.dir !== S.dir) { const dir = S.dir; past.list = await getFile(PAST() + 'sprites.json').then(b => JSON.parse(new TextDecoder().decode(b)), () => []); past.dir = dir; }
  return past.list;
}
function remember(ref, list) {
  const mine = S.dir, work = async () => {
    const all = await earlier();
    let more = 0;
    for (const {s, group, c} of list) {
      if (!c || c.doc !== S.doc && c.doc.id !== S.doc.id || S.dir !== mine) continue;
      const file = typeof c.value === 'string' ? /\.png$/i.test(c.value) && c.value : c.value.file, value = structuredClone(c.value);
      const b = file && await getFile(S.dir + '/' + file).catch(() => null), sum = (b ? await sha(b) : '') + JSON.stringify([typeof value === 'string' ? value : {...value, file: undefined}]);
      if (file && !b || all.some(e => e.ref === ref && e.id === s.id && e.group === group && e.sum === sum)) continue;
      if (b && !all.some(e => e.file === file)) await putFile(PAST() + file, b);
      all.push({ref, id: s.id, key: s.key, group, value, file: file || '', sum, when: Date.now()});
      more++;
    }
    if (more) await putFile(PAST() + 'sprites.json', new TextEncoder().encode(write(all) + '\n'));
  };
  return keeping = keeping.then(work).catch(e => console.error(e));
}
/* the earlier drawings of a sprite, the newest first: [{when, url, value, ...}]; `now`: the one that stands there */
export async function drawings(ref, id, group = '') {
  await keeping;
  const cat = await catalogue(ref), c = standing(cat, id, group), text = c && JSON.stringify(c.value);
  return (await earlier()).filter(e => e.ref === ref && e.id === id).map(e => ({...e, now: !!c && e.group === c.group && JSON.stringify(e.value) === text, url: e.file ? '/packs/' + (PAST() + e.file).split('/').map(encodeURIComponent).join('/') : ''})).reverse();
}
export async function takeBack(ref, e, group = e.group) {
  const same1 = stay(), v = typeof e.value === 'string' ? {} : e.value;
  const picture = e.file ? await getFile(PAST() + e.file) : e.value;
  same1();
  return replace(ref, [{id: e.id, group, picture, size: v.size, origin: v.origin, smooth: v.smooth, colors: v.colors || (e.file ? 'full' : undefined)}], t('رسم سابق ', 'An earlier drawing ') + e.key);
}
