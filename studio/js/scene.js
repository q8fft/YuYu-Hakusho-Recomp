// scene.js - a move's scene as data: what stands where at any tick, changing it at a tick, and an original move's scene
// opened as actors, keys and events. The same reading as engine/content/scene.c. Holds no game data.
export const EASES = ['linear', 'hold', 'in', 'out', 'inout'];
const FRAME = new Set(['t', 'frame', 'every', 'times']);
export const isMove = k => Object.keys(k).some(x => !FRAME.has(x));
const START = {x: 128, y: 64, sx: 1, sy: 1, rotate: 0, alpha: 1, flip: '', hide: false, ease: 'linear', tint: '#000000', tint_by: 0, tremble: 0, level: 2};
const ease = (e, t) => e === 'hold' ? 0 : e === 'in' ? t * t : e === 'out' ? t * (2 - t) : e === 'inout' ? t * t * (3 - 2 * t) : t;
const rel = (v, b) => v == null ? b : typeof v === 'number' ? v : /^[+-]/.test(v) ? b + +v : /^[x*]/.test(v) ? b * v.slice(1) : +String(v).replace('=', '');
function read(s, k) {
  const o = {...s};
  o.x = rel(k.x, s.x); o.y = rel(k.y, s.y);
  if (k.scale != null) [o.sx, o.sy] = Array.isArray(k.scale) ? k.scale : [k.scale, k.scale];
  if (k.rotate != null) o.rotate = rel(k.rotate, s.rotate);
  if (k.alpha != null) o.alpha = rel(k.alpha, s.alpha);
  if (k.flip != null) o.flip = k.flip;
  if (k.hide != null) o.hide = k.hide;
  if (k.tremble != null) o.tremble = k.tremble;             // so far off every other tick
  if (k.level != null) o.level = k.level;                   // among the layers of its scene: 3 in front of all, 0 behind
  if (k.ease) o.ease = k.ease;
  if (k.tint) { o.tint = k.tint; o.tint_by = k.tint_by ?? 0.5; }
  return o;
}
// the two tracks of an actor: [{t, ...state}] and [{t, frame}]
export function tracks(a) {
  let s = read(START, a);
  const moves = [], shots = [];
  for (const k of a.keys || []) {
    const t = k.t ?? moves.at(-1)?.t ?? 0;
    s = read(s, k);
    if (isMove(k) || !moves.length) moves.push({...s, t});
    if (k.frame != null) {
      while (shots.length && shots.at(-1).t >= t) shots.pop();
      const list = Array.isArray(k.frame) ? k.frame : [k.frame], every = Array.isArray(k.frame) ? k.every ?? 6 : 0;
      for (let n = 0, q = t; n < (every ? k.times ?? 1 : 1); n++) for (const f of list) { shots.push({t: q, frame: f}); q += every; }
    }
  }
  return {moves, shots};
}
export function stateAt(a, t) {                               // what the actor is at a tick; null before its first key
  const {moves, shots} = tracks(a);
  let i = -1, f = -1;
  while (i + 1 < moves.length && moves[i + 1].t <= t) i++;
  while (f + 1 < shots.length && shots[f + 1].t <= t) f++;
  const s = {...(moves[Math.max(i, 0)] || START)}, n = moves[i + 1];
  if (i >= 0 && n && !n.hide && n.t > s.t) { const q = ease(s.ease, (t - s.t) / (n.t - s.t)); for (const k of ['x', 'y', 'sx', 'sy', 'rotate', 'alpha', 'tint_by']) s[k] += (n[k] - s[k]) * q; }
  return {...s, frame: shots[f]?.frame ?? null, seen: i >= 0 && f >= 0 && !s.hide};
}
// a move's scene of this kind and those it goes over into: {path, scene} one of the pack's, {game: '@N/MOVE/PART'} one of the game's
export function chainOf(doc, move, kind) {
  const out = [], met = new Set(), at = path => path.reduce((o, k) => o?.[k], doc);
  for (let v = doc.moves?.[move]?.[kind], inside = ['moves', move, kind]; v && out.length < 8; ) {
    if (typeof v === 'string' && v[0] === '@') { out.push({game: v}); break; }
    const path = typeof v === 'string' ? ['scenes', v] : inside, scene = at(path), key = path.join('/');
    if (!scene || met.has(key)) break;
    met.add(key); out.push({path, scene}); inside = [...path, 'then']; v = scene.then;
  }
  return out;
}
const round = v => Math.round(v * 1000) / 1000;
const scaleOf = s => round(s.sx) === round(s.sy) ? round(s.sx) : [round(s.sx), round(s.sy)];
// changes an actor at a tick: in the key that is there, or in a new one that keeps everything else where it was
export function setAt(a, t, change) {
  a.keys ||= [];
  t = Math.round(t);
  let k = a.keys.find(x => (x.t ?? 0) === t);
  const moving = Object.keys(change).some(x => !FRAME.has(x));
  if (!k || moving && !isMove(k)) {
    const s = stateAt(a, t), i = a.keys.findIndex(x => (x.t ?? 0) > t), fresh = !k;
    const full = moving ? {x: round(s.x), y: round(s.y), scale: scaleOf(s), rotate: round(s.rotate), alpha: round(s.alpha)} : {};
    if (moving && s.tint_by) Object.assign(full, {tint: s.tint, tint_by: round(s.tint_by)});
    if (fresh) { k = {t, ...full}; a.keys.splice(i < 0 ? a.keys.length : i, 0, k); } else Object.assign(k, full);
  }
  Object.assign(k, change);
  for (const [n, v] of Object.entries(k)) if (v === undefined) delete k[n];
  return k;
}
export const sortKeys = a => a.keys.sort((p, q) => (p.t ?? 0) - (q.t ?? 0));
export const lastTick = s => Math.max(s.length || 1, ...(s.actors || []).flatMap(a => (a.keys || []).map(k => k.t ?? 0)));

// ---- an original scene, from the engine's "scene" answer ---------------------------------------------------------------
// The bodies become actors: one for each object of the scene, with its straight movements, its runs of pictures, its level and its
// row of colours. Everything else of it - background, aura, rays, light, effect sprites and sounds - goes on by itself ("effects").
// part: which scene of the move ("strike", "arrive", "arrive2" ...). The answer has the user on the left; a scene has the user on
// the right, and the game mirrors the one into the other as 256 - x.
const TURN = ['', 'h', 'v', 'hv'];
const near = v => +v.toFixed(3);
// The longest straight movement from l[i] on that stands on these very pixels: the game adds a speed to a place finer than a pixel and
// cuts the rest off. d: it trembles, so far off every other tick. Answers with the last one it holds for and where it begins and ends.
function reach(l, i, d) {
  const p = l[i], line = (v0, get) => {                       // for each beginning inside the first pixel: the speeds that are left
    let left = Array.from({length: 16}, (_, f) => ({f: f / 16, lo: -1e9, hi: 1e9}));
    return {add(q) {
      const n = q.t - p.t, v = get(q), next = [];
      for (const c of left) { const lo = Math.max(c.lo, (v - v0 - c.f) / n), hi = Math.min(c.hi, (v + 1 - v0 - c.f) / n); if (lo < hi - 1e-9) next.push({f: c.f, lo, hi}); }
      if (next.length) left = next;
      return next.length > 0;
    }, ends(n) {                                                // the plainest numbers that do
      let best = null;
      for (const c of left) for (const s of [1, .5, .25, .125, 0]) {
        const a = v0 + c.f + c.lo * n, b = v0 + c.f + c.hi * n, e = s ? Math.ceil((a + 1e-6) / s) * s : (a + b) / 2, cost = (s ? 1 / s : 99) + (c.f ? 2 + (c.f * 8 % 1 ? 8 : 0) : 0);
        if (e < b - 1e-6 && (!best || cost < best.cost)) best = {cost, at: [v0 + c.f, e]};
      }
      return best.at;
    }};
  };
  const X = q => q.x - (q.t & 1 ? d : 0), x = line(X(p), X), y = line(p.y, q => q.y);
  let j = i;
  while (j + 1 < l.length && l[j + 1].t === l[j].t + 1 && l[j + 1].turn === p.turn && l[j + 1].level === p.level && l[j + 1].row === p.row) {
    const q = l[j + 1];
    if (Math.abs(q.x - l[j].x) > 60 || !x.add(q) || !y.add(q)) break;
    j++;
  }
  if (j === i) return {j, to: [[X(p), p.y], [X(p), p.y]]};
  const n = l[j].t - p.t, [x0, x1] = x.ends(n), [y0, y1] = y.ends(n);
  return {j, to: [[x0, y0], [x1, y1]]};
}
export function fromOriginal(r, name, code, part = 'strike') {
  const shown = {}, track = {}, images = {}, actors = [];
  for (const o of r.objects) for (const f of o.frames) shown[o.object + '/' + f.frame] = f;
  r.ticks.forEach((list, t) => { for (const [o, pic, x, y, turn, level, row, whose] of list) { const p = shown[o + '/' + pic]; if (p && whose >= 0) (track[o] ||= []).push({t, o, pic, x, y, turn, level, row, whose, p}); } });
  const effects = Object.entries(shown).filter(([, p]) => p.whose < 0).map(([k]) => +k.split('/')[0]), before = effects.length ? Math.min(...effects) : -1;
  const img = s => { const id = 'p' + s.p.id.slice(3); images[id] = `${name}/${s.p.id}`; return id; };
  for (const [o, l] of Object.entries(track).sort((a, b) => b[0] - a[0])) {       // the first object stands in front: the last actor
    const keys = [], at = (t, v) => { const k = keys.find(q => q.t === t); if (k) Object.assign(k, v); else keys.push({t, ...v}); };
    const changes = l.filter((s, i) => !i || s.pic !== l[i - 1].pic), gaps = new Set(changes.slice(1).map((s, i) => s.t - changes[i].t));
    if (changes.length > 2 && gaps.size === 1) at(changes[0].t, {frame: changes.map(img), every: [...gaps][0]});
    else for (const s of changes) at(s.t, {frame: img(s)});
    for (let i = 0; i < l.length;) {
      let d = 0, {j: best, to} = reach(l, i, 0), one = best === i;
      for (const e of [1, -1, 2, -2, 3, -3]) { const q = reach(l, i, e); if (q.j > best + 8) { best = q.j; to = q.to; d = e; } }
      const p = l[i], put = (t, [x, y], ease) => at(t, {x: near(256 - x), y: near(y), flip: TURN[p.turn], level: p.level, row: p.row, tremble: -d, ease, hide: false});
      put(p.t, one && !d ? [p.x, p.y] : to[0], best === i ? 'hold' : 'linear');
      if (best > i) put(l[best].t, to[1], 'hold');
      const next = l[best + 1];
      if (next ? next.t > l[best].t + 1 : l[best].t < r.ticks.length - 1) at(l[best].t + 1, {hide: true});
      i = best + 1;
    }
    keys.sort((a, b) => a.t - b.t);
    let last = {flip: '', hide: false, tremble: 0, level: 2};
    for (const k of keys) { for (const n of ['flip', 'hide', 'tremble', 'level', 'row']) if (k[n] === last[n]) delete k[n]; else if (n in k) last = {...last, [n]: k[n]}; }
    actors.push({who: l[0].whose ? 'target' : 'self', ...(before >= 0 && +o < before ? {front: true} : {}), keys});
  }
  let t = 0;
  let now = 0;                                              // a text lasts one tick more than its record says: the game reads the next one in it
  const message = r.messages.flatMap(([ticks, id], i) => { const m = {t, ticks, message: id}; now += ticks + 1; t = id ? now : now - 1; return id || i === r.messages.length - 1 ? [m] : []; });   // 0: no text from here on
  const here = `${name}/${code}${part === 'strike' ? '' : '/' + part}`, n = +(/\d+$/.exec(part)?.[0] ?? 1);
  return {length: r.length, background: here, effects: 'all', ...(r.next ? {then: `${name}/${code}/${part.replace(/\d+$/, '')}${n + 1}`} : {}), ...(message.length ? {message} : {}), images, actors, events: []};
}
