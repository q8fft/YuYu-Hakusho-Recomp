// music.js - songs: notes for up to 32 tracks in the engine's own format, recordings with a loop, instruments, and where a
// song is used. The game's songs open as references to its tracks, and only what is changed is written as notes; every edit
// is heard at once through a pack of the studio's own ("studio_try"). Holds no game data.
import {S, t, el, page, edit, api, raw, locked, ready, on, emit, go, card, note, button, select, field, textField, entryTools, label, nameOf, choices, freeId, dialog, ask, pickFile, bytesOf, getFile, fileList, toast} from './core.js';
import {live, play, ticks} from './live.js';
import {readWav, decode, writeWav, seconds, pitchOf, hzOf, keyOf, waveform, simpleWave, WAVES} from './wav.js';

if (!document.querySelector('link[href$="music.css"]')) document.head.append(el('link', {rel: 'stylesheet', href: 'css/music.css'}));
const BEAT = 48, TRACKS = 32, SONGS = 30, TRY = 'studio_try';
export const bpmOf = v => v * 500 / 256 * 60 / BEAT;         // the music clock: 500 steps a second, "tempo" in 256ths of a tick
const tempoOf = b => Math.max(1, Math.min(255, Math.round(b * BEAT * 256 / 30000)));
const NOTE = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
export const keyName = k => k >= 100 ? t('طبل ', 'Drum ') + (k - 100) : NOTE[k % 12] + (Math.floor(k / 12) + 1);
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

// ---- tracks: the format's events as notes and commands with their times, and back --------------------------------------------
export function build(events) {
  const m = {notes: [], cmds: [], rests: [], len: 0};
  let last = null;
  for (const e of events) {
    if (typeof e[0] === 'string') { m.cmds.push({t: m.len, c: [...e]}); continue; }
    const [d, k = -1, v, g] = e, at = m.len;
    if (k === -1) { m.rests.push({t: at, d, v, g}); last = null; }
    else if (k === -2 && last) { last.parts.push({at: at - last.t, v, g}); last.len += d; }
    else m.notes.push(last = {t: at, len: d, key: k, v, g, parts: []});
    m.len += d;
  }
  return m;
}
export function print(m) {
  const o = [], cs = [...m.cmds].sort((a, b) => a.t - b.t);
  let c = 0, at = 0;
  const flush = to => { while (c < cs.length && cs[c].t <= to) o.push(cs[c++].c); };
  const put = (d, k, v, g) => o.push(v == null ? [d, k] : g == null ? [d, k, v] : [d, k, v, g]);
  const span = (a, b, cuts, fn) => { for (let p = a; p < b;) { flush(p); let q = b; for (const x of cuts) if (x > p && x < q) q = x; if (c < cs.length && cs[c].t < q) q = cs[c].t; fn(p, q); p = q; } };
  const gap = to => {
    if (to <= at) return;
    const rs = m.rests.filter(r => r.t < to && r.t + r.d > at);
    span(at, to, rs.flatMap(r => [r.t, r.t + r.d]), (p, q) => { const r = rs.find(x => x.t <= p && p < x.t + x.d); put(q - p, -1, r?.v, r?.g); });
    at = to;
  };
  for (const n of [...m.notes].sort((a, b) => a.t - b.t)) {
    gap(n.t);
    span(n.t, n.t + n.len, n.parts.map(q => n.t + q.at), (p, q) => { const x = p === n.t ? n : n.parts.findLast(y => n.t + y.at <= p) || n; put(q - p, p === n.t ? n.key : -2, x.v, x.g); });
    at = n.t + n.len;
  }
  gap(m.len);
  flush(Infinity);
  return o;
}
function explicit(m, st) {                                   // a note without a loudness goes on with the one before it: written out
  let {v, g} = st;
  for (const x of [...m.notes, ...m.rests].sort((a, b) => a.t - b.t)) { x.v = v = x.v ?? v; x.g = g = x.g ?? g; for (const q of x.parts || []) { q.v = v = q.v ?? v; q.g = g = q.g ?? g; } }
  m.rests = [];
  return m;
}
const copyNote = n => ({...n, parts: n.parts.map(q => ({...q}))});
const cutNote = (n, len) => { n.len = len; n.parts = n.parts.filter(q => q.at < len); };
function place(m, add) {                                     // a track sounds one note at a time: what is new takes the place of what was there
  for (const n of add) m.notes = m.notes.filter(o => { if (o.t < n.t && o.t + o.len > n.t) cutNote(o, n.t - o.t); return o.t < n.t || o.t >= n.t + n.len; });
  m.notes = [...m.notes, ...add].sort((a, b) => a.t - b.t);
}

// ---- songs ------------------------------------------------------------------------------------------------------------------
const ORIG = {};                                             // the game's songs, in memory only
export const orig = async n => ORIG[n] ||= (await api('song', {number: n})).song;
const numberRef = v => /^@(\d+)/.test(v || '') ? +v.slice(1).split('/')[0] : -1;
async function need(s) {
  const all = new Set([Math.max(0, numberRef(s.from))]);
  for (const p of Object.values(s.patterns || {})) for (const x of p) if (typeof x === 'string') all.add(numberRef(x));
  for (const x of s.edited_from || []) all.add(numberRef(x));
  for (const n of all) if (n >= 0 && n < SONGS) await orig(n);
}
export const refsOf = n => ({order: structuredClone(ORIG[n].order), patterns: Object.fromEntries(Object.entries(ORIG[n].patterns).map(([k, p], i) => [k, p.map((e, c) => e.length ? `@${n}/${i}/${c}` : [])]))});
export const events = x => { if (typeof x !== 'string') return x || []; const [n, p, c] = x.slice(1).split('/'); return Object.values(ORIG[n]?.patterns || {})[p]?.[c] || []; };
const opened = s => s.patterns ? {...s, order: s.order || Object.keys(s.patterns)} : {...s, ...refsOf(Math.max(0, numberRef(s.from)))};
const lengthOf = x => events(x).reduce((n, e) => n + (typeof e[0] === 'number' ? e[0] : 0), 0);
const patternLength = p => Math.max(0, ...p.map(lengthOf));
const trackCount = s => Math.max(1, ...Object.values(s.patterns).map(p => p.length));
const GLOBAL = ['tempo', 'tempofade', 'mvol', 'mvolfade', 'gtrans', 'percbase', 'echo', 'echooff', 'echoset', 'echofade'];
function before(s, name) {                                   // what earlier patterns have set when this one begins
  const st = Array.from({length: TRACKS}, () => ({instr: 0, vol: 255, pan: 10, v: 15, g: 7, key: 36})), all = {tempo: 32, mvol: 192, percbase: 0};
  if (s.order.includes(name)) for (const e of s.order) {
    if (e === name) break;
    if (typeof e === 'string') s.patterns[e]?.forEach((x, c) => after(events(x), st[c], all));
  }
  return {st, all};
}
function after(ev, st, all, to = Infinity) {
  let at = 0;
  for (const e of ev) {
    if (typeof e[0] === 'number') { if (at >= to) break; at += e[0]; if (e[2] != null) st.v = e[2]; if (e[3] != null) st.g = e[3]; if (e[1] >= 0) st.key = e[1]; continue; }
    const [c, a, b] = e, k = c.replace('fade', '');
    if (k in all) all[k] = c.endsWith('fade') ? b : a; else if (k in st) st[k] = c.endsWith('fade') ? b : a;
  }
}
const likeness = (a, b) => { const set = x => build(events(x)).notes.map(n => n.t + ':' + n.key), p = set(a), q = new Set(set(b)); return p.length && q.size ? p.filter(x => q.has(x)).length / Math.max(p.length, q.size) : 0; };
function originOf(s, name, c) {                              // the game's track an edited one comes from
  const x = s.patterns[name]?.[c];
  if (typeof x === 'string') return x;
  let best = null, most = 0.15;
  for (const r of s.edited_from || []) { const [, p, k] = r.split('/'), q = likeness(x, r) + ('p' + p === name && +k === c ? 0.2 : 0); if (q > most) { most = q; best = r; } }
  return best;
}
const mark = (s, refs) => { const l = [...new Set([...(s.edited_from || []), ...refs])]; if (l.length) s.edited_from = l; };

// ---- what is being looked at ---------------------------------------------------------------------------------------------------
const views = {};
let id = null, V = null, clip = null, P = null;              // P: what is being heard, {k, cut, alone, start, line}
const view = key => views[S.dir + '/' + key] ||= {p: null, tr: 0, sel: new Set(), zoom: 0.6, rh: 12, snap: 12, len: 24, v: 13, g: 6, cursor: 0, x: 0, y: null, mute: new Set(), solo: new Set(), tool: 'draw', lane: 'v', ghosts: true, alone: false, beep: true, ins: 0};
const song = () => opened(S.doc.songs[id]);
const refresh = () => emit('refresh');
function change(what, fn, opt) {                             // fn gets the song with its patterns and order written out
  return edit(what, d => { const s = d.songs[id], o = opened(s); s.order = structuredClone(o.order); s.patterns = structuredClone(o.patterns); fn(s); }, opt);
}
function setTrack(s, name, c, m) { const p = s.patterns[name], x = p[c]; while (p.length <= c) p.push([]); if (typeof x === 'string') mark(s, [x]); p[c] = print(m); }
const model = (s, name, c) => explicit(build(events(s.patterns[name]?.[c])), before(s, name).st[c]);
const onTrack = (what, fn, opt) => change(what, s => { const m = model(s, V.p, V.tr); fn(m, s); setTrack(s, V.p, V.tr, m); }, opt);
function setFirst(m, name, v) {                              // the command a track begins with
  const c = m.cmds.findLast(x => x.t === 0 && x.c[0] === name);
  if (c) c.c = [name, ...[v].flat()]; else m.cmds.unshift({t: 0, c: [name, ...[v].flat()]});
}
function setGlobal(s, name, cmd, v) {                        // beside the game's tracks, not in them, so that these stay references
  const p = s.patterns[name], last = p.findLastIndex(x => build(events(x)).cmds.some(q => q.t === 0 && q.c[0] === cmd));   // of several at once the last track's counts
  let c = last >= 0 && Array.isArray(p[last]) ? last : p.findIndex((x, i) => i > Math.max(0, last) && Array.isArray(x) && !x.some(e => typeof e[0] === 'number' && e[1] !== -1));
  if (c < 0) c = last < 0 && Array.isArray(p[0]) ? 0 : p.length;
  if (c >= TRACKS) throw Error(t('لا مسار فارغًا لهذا الأمر.', 'There is no free track for this command.'));
  const m = build(p[c] || []);
  setFirst(m, cmd, v);
  while (p.length <= c) p.push([]);
  p[c] = print(m);
}

// ---- hearing -------------------------------------------------------------------------------------------------------------------
export async function quiet() {                              // a screen of the game that waits and starts no song of its own
  live.auto = null;
  if (live.main === 4 && !live.fault) return;
  live.on = false;
  await api('reset');
  for (let i = 0; i < 80; i++) { await ticks(20, 0x1000); await ticks(20); if (live.main === 4) { await ticks(60); return; } }
  throw Error(t('لم تصل اللعبة إلى شاشة هادئة.', 'The game did not reach a quiet screen.'));
}
export async function hearTry(doc, what) {                   // a song from nowhere: files by "folder/name"
  const extra = {yyh_pack: 2, id: TRY, name: TRY, songs: {now: doc}};
  S.trying = extra;
  await quiet();
  await ready(extra);
  const start = await locked(async () => { if (!(await raw('play', {song: TRY + ':now', pack: TRY})).ok) throw Error(t('لا يمكن سماع اللحن؛ راجع رسائل الحزمة.', 'The song cannot be heard; see the messages.')); return live.tick; });
  live.what = what;
  play();
  return start;
}
const mine = () => S.trying?.id === TRY, done = () => { P = null; if (mine()) S.trying = null; };
export async function hush() { done(); line(); await api('play', {}); drawChips(); }
const soundFile = v => { const f = typeof v === 'string' ? v : v?.file; return !f ? null : /\.wav$/i.test(f) ? f : S.doc.sounds?.[f]?.file || f; };
const outside = s => ({from: s.from || '@0', ...(s.echo ? {echo: s.echo} : {}), ...(s.instruments ? {instruments: Object.fromEntries(Object.entries(s.instruments).map(([k, v]) => [k, v.sound ? {...v, sound: S.dir + '/' + soundFile(v.sound)} : v]))} : {})});
const silenced = c => V.solo.size ? !V.solo.has(c) : V.mute.has(c);
export function tryOrder(order, k, cut, alone) {             // entry k first; what comes before it runs past unheard, so that it sets what it sets
  if (!k && !cut && !alone) return {order, map: order.map((_, i) => i), first: 0};
  const o = [['fast', 1]], map = [null], place = {};
  order.slice(0, k).forEach((e, i) => { place[i] = o.length; if (typeof e === 'string') { o.push(e); map.push(i); } });
  if (cut) { place[k] = o.length; o.push('_head'); map.push(k); }
  o.push(['fast', 0]); map.push(null);
  const first = o.length;
  if (!cut) place[k] = first;
  o.push(cut ? '_tail' : order[k]); map.push(k);
  if (alone) { o.push(['loop', place[k], 0]); map.push(null); return {order: o, map, first}; }
  order.slice(k + 1).forEach((e, i) => { place[k + 1 + i] = o.length; o.push(e[0] === 'loop' ? ['loop', place[e[1]] ?? 0, e[2]] : e); map.push(k + 1 + i); });
  return {order: o, map, first};
}
function tryDoc(s, at) {
  const patterns = {};
  for (const [n, p] of Object.entries(s.patterns)) patterns[n] = p.map((x, c) => silenced(c) ? print({...build(events(x)), notes: [], rests: []}) : x);
  const list = at.k < 0 ? [at.p] : s.order, o = tryOrder(list, Math.max(0, at.k), at.cut, at.alone || at.k < 0);
  if (at.cut) {
    const ms = patterns[at.p].map(x => build(events(x)));
    patterns._head = ms.map(m => print({notes: m.notes.filter(n => n.t < at.cut).map(n => { const q = copyNote(n); if (q.t + q.len > at.cut) cutNote(q, at.cut - q.t); return q; }), cmds: m.cmds.filter(c => c.t < at.cut), rests: [], len: Math.min(m.len, at.cut)}));
    patterns._tail = ms.map(m => m.len <= at.cut ? [] : print({notes: m.notes.filter(n => n.t >= at.cut).map(n => ({...n, t: n.t - at.cut})), cmds: m.cmds.filter(c => c.t >= at.cut).map(c => ({...c, t: c.t - at.cut})), rests: [], len: m.len - at.cut}));
  }
  return {doc: {...outside(s), ...(s.loop === false ? {loop: false} : {}), order: o.order, patterns}, o};
}
export function* timeline(doc, first = 0) {                  // {i, t0, t1, at, per}: entry i plays its ticks t0-t1 from second `at`
  let at = 0, tempo = 32, goal = 0, left = 0, step = 0;
  const times = {}, n = doc.order.length;
  for (let i = 0, guard = 0; guard < 4000; i++, guard++) {
    if (i >= n) { if (doc.loop === false || doc.order.at(-1)?.[0] === 'loop' && !doc.order.at(-1)[2]) return; i = 0; }
    const e = doc.order[i];
    if (typeof e !== 'string') {
      if (e[0] === 'end') return;
      if (e[0] === 'loop') { if (!e[2]) i = e[1] - 1; else { times[i] = (times[i] ?? e[2]) - 1; if (times[i] >= 0) i = e[1] - 1; else delete times[i]; } }
      continue;
    }
    const p = doc.patterns[e] || [], len = patternLength(p), cs = p.flatMap((x, c) => build(events(x)).cmds.filter(q => q.c[0].startsWith('tempo')).map(q => [q.t, c, q.c])).sort((a, b) => a[0] - b[0] || a[1] - b[1]);
    for (let q = 0, k = 0; q < len;) {
      for (; k < cs.length && cs[k][0] <= q; k++) { const [c, a, b] = cs[k][2]; if (c === 'tempo') { tempo = a; left = 0; } else { left = a; goal = b; step = (b - tempo) / Math.max(1, a); } }
      const to = left ? q + 1 : Math.min(len, cs[k]?.[0] ?? len), per = 256 / Math.max(1, tempo) / 500;
      if (i >= first) { yield {i, t0: q, t1: to, at, per}; at += (to - q) * per; }
      if (left && !--left) tempo = goal; else if (left) tempo += step;
      q = to;
    }
  }
}
// at = {k: entry of the order, p: its pattern, cut: tick in it, alone: that pattern again and again}
export async function hearSong(at) {
  const s = S.doc.songs[id];
  if (s.file) { const start = await hearTry({...s, file: S.dir + '/' + soundFile(s.file)}, label('songs', id)); P = {id, file: true, start}; return; }
  const {doc, o} = tryDoc(song(), at), next = {...at, id, map: o.map, doc, line: [], gen: timeline(doc, o.first), lead: 0.165 + o.order.slice(0, o.first).reduce((n, e) => n + (typeof e === 'string' ? patternLength(doc.patterns[e]) : 0), 0) / 32000};   // the start, what runs past unheard, the browser
  P = null;
  next.start = await hearTry(doc, label('songs', id));
  P = next;
  drawChips();
}
const entryOf = name => song().order.indexOf(name);
const hearPattern = cut => hearSong({k: V.k != null && song().order[V.k] === V.p ? V.k : entryOf(V.p), p: V.p, cut, alone: V.alone});
function nowAt() {                                           // {k, p, t}: where the song is
  if (!P || P.file) return null;
  const s = (live.tick - P.start) / 60.0988 - P.lead;
  while (!P.over && (P.line.at(-1)?.end ?? -1) <= s) { const n = P.gen.next(); if (n.done) P.over = true; else P.line.push({...n.value, end: n.value.at + (n.value.t1 - n.value.t0) * n.value.per}); }
  while (P.line.length > 2 && P.line[1].end <= s) P.line.shift();
  const x = P.line.find(q => q.end > s);
  if (!x) return null;
  return {k: P.map[x.i], p: P.k < 0 ? P.p : song().order[P.map[x.i]], t: x.t0 + Math.max(0, (s - x.at) / x.per) + (P.doc.order[x.i] === '_tail' ? P.cut : 0)};
}
export async function hearKey(ins, key, st = {}) {           // one note with an instrument of the song
  P = null;
  const s = S.doc.songs[id], drum = key >= 100;
  await hearTry({...outside(s), loop: false, order: ['a'], patterns: {a: [[['tempo', 50], ['mvol', st.mvol ?? 200], ['percbase', st.percbase ?? 0], ...(drum ? [] : [['instr', ins]]), ['vol', st.vol ?? 220], ['pan', 10], ['tune', 0], [60, key, st.v ?? 14, st.g ?? 7], [96, -1]]]}}, keyName(key));
}
let again = 0;
on('change', () => {                                         // an edit, an undo: heard at once, from the pattern that is on
  if (!P) return;
  clearTimeout(again);
  if (!S.doc?.songs?.[P.id] || P.id !== id) { hush(); return; }
  const now = nowAt(), at = {k: P.k, p: P.p, cut: 0, alone: P.alone}, file = P.file;
  S.trying = null;
  again = setTimeout(async () => {
    try {
      if (!file) {
        const o = song().order;
        if (!at.alone && now) at.k = now.k;
        if (V.p && o[at.k] !== V.p && o.includes(V.p)) at.k = o.indexOf(V.p);
        at.p = at.k >= 0 && typeof o[at.k] === 'string' ? o[at.k] : V.p;
        if (o[at.k] !== at.p) at.k = o.indexOf(at.p);
      }
      await hearSong(at);
    } catch (e) { toast(e.message, 'bad'); }
  }, 60);
});

// ---- the notes on the screen --------------------------------------------------------------------------------------------------------
const KW = 52, TOP = 20, LANE = 66, COLORS = ['#4fb3a5', '#e8a04c', '#7aa5ff', '#d97ad0', '#9ccc65', '#ff8a80', '#4dd0e1', '#c5a3ff'];
let R = null;                                                // the piano roll: {box, size, c, m, len, rows, others, bar}
const rowOf = k => k >= 100 ? 72 + k - 100 : 71 - k, keyOfRow = r => r >= 72 ? 100 + r - 72 : 71 - r;
const snapTo = (x, how = Math.round) => V.snap > 1 ? how(x / V.snap) * V.snap : Math.round(x);
function roll(s) {
  const p = s.patterns[V.p], len = patternLength(p) || BEAT * 4, m = model(s, V.p, V.tr), drums = V.drums || p.some(x => events(x).some(e => e[1] >= 100 && typeof e[0] === 'number'));
  const c = el('canvas.notes', {tabIndex: 0, data: {act: 'roll', key: 'roll'}}), bar = el('div.playline', {style: 'display: none'}), size = el('div.size', {}, c, bar), box = el('div.roll', {dir: 'ltr', data: {act: 'rollbox'}}, size);
  R = {box, size, c, bar, m, len, rows: drums ? 94 : 72, bars: (s.beats || 4) * BEAT, st: before(s, V.p), others: p.map((x, i) => i === V.tr ? [] : build(events(x)).notes), was: JSON.stringify(m)};
  box.roll = R;
  box.addEventListener('scroll', () => { if (!box.isConnected) return; V.x = box.scrollLeft; V.y = box.scrollTop; draw(); });
  new ResizeObserver(draw).observe(box);
  c.addEventListener('pointerdown', down);
  c.addEventListener('contextmenu', e => e.preventDefault());
  c.addEventListener('pointermove', hover);
  c.addEventListener('keydown', keys);
  box.addEventListener('wheel', e => { if (!e.ctrlKey) return; e.preventDefault(); zoomTo(V.zoom * (e.deltaY > 0 ? 0.8 : 1.25), e.offsetX); }, {passive: false});
  return box;
}
function zoomTo(z, x = KW) { const at = (x - KW + V.x) / V.zoom; V.zoom = Math.max(0.05, Math.min(6, z)); sizes(); R.box.scrollLeft = V.x = Math.max(0, at * V.zoom - (x - KW)); draw(); }
const sizes = () => { R.size.style.width = KW + R.len * V.zoom + 60 + 'px'; R.size.style.height = TOP + R.rows * V.rh + LANE + 'px'; };
on('rendered', () => {
  R = document.querySelector('.roll')?.roll || null;          // two renders may have run side by side
  if (!R) return;
  sizes();
  if (V.y == null) { const k = R.m.notes.length ? R.m.notes : R.others.flat(); V.y = Math.max(0, (k.length ? k.reduce((a, n) => a + rowOf(n.key < 0 ? 36 : n.key), 0) / k.length : 35) * V.rh - 140); }
  R.box.scrollTop = V.y;
  R.box.scrollLeft = V.x;
  draw();
  drawChips();
});
function draw() {
  if (!R?.box.isConnected) return;
  const W = R.box.clientWidth, H = R.box.clientHeight, {c, m} = R, g = c.getContext('2d'), z = V.zoom, rh = V.rh, X = q => KW + q * z - V.x, Y = k => TOP + rowOf(k) * rh - (V.y || 0), low = H - LANE;
  if (c.width !== W || c.height !== H) { c.width = W; c.height = H; }
  g.fillStyle = '#171a22'; g.fillRect(0, 0, W, H);
  g.font = '11px "Segoe UI", sans-serif';
  for (let r = 0; r < R.rows; r++) { const k = keyOfRow(r), y = Y(k); if (y > low || y < TOP - rh) continue; if (k >= 100 || [1, 3, 6, 8, 10].includes(k % 12)) { g.fillStyle = k >= 100 ? '#201c22' : '#12141a'; g.fillRect(KW, y, W, rh); } if (k < 100 && k % 12 === 0 || k === 100) { g.fillStyle = '#343a4a'; g.fillRect(KW, k === 100 ? y : y + rh - 1, W, 1); } }
  const a = V.x / z, b = a + (W - KW) / z, unit = Math.max(1, V.snap);
  for (const [u, col] of [[unit * z >= 6 ? unit : 0, '#22262f'], [BEAT * z >= 5 ? BEAT : 0, '#2c313d'], [R.bars, '#48506a']]) if (u) { g.fillStyle = col; for (let q = Math.ceil(a / u) * u; q <= Math.min(b, R.len); q += u) g.fillRect(X(q), TOP, 1, H); }
  g.fillStyle = '#0008'; g.fillRect(X(R.len), TOP, W, H);
  const note = (n, col, dim) => { const x = X(n.t), y = Y(n.key === -2 ? R.st.st[V.tr].key : n.key), w = Math.max(2, n.len * z - 1); if (x > W || x + w < KW || y > low || y < TOP - rh) return; g.globalAlpha = dim ? 0.28 : n.key === -2 ? 0.4 : 0.45 + 0.55 * (n.v ?? 12) / 15; g.fillStyle = col; g.fillRect(x, y + 1, w, rh - 2); g.globalAlpha = 1; return [x, y, w]; };
  if (V.ghosts) R.others.forEach((l, i) => { if (!silenced(i)) l.forEach(n => note(n, COLORS[i % 8], true)); });
  for (const n of m.notes) { const q = note(n, COLORS[V.tr % 8]), on = V.sel.has(n.t); if (!q) continue; g.strokeStyle = on ? '#fff' : '#0006'; g.lineWidth = on ? 2 : 1; g.strokeRect(q[0] + .5, q[1] + 1.5, q[2] - 1, rh - 3); if (q[2] > 26 && rh > 10) { g.fillStyle = '#08201c'; g.fillText(keyName(Math.max(0, n.key)), Math.max(KW, q[0]) + 4, q[1] + rh - 2.5); } }
  if (R.box2) { const [x0, y0, x1, y1] = R.box2; g.strokeStyle = '#e8a04c'; g.strokeRect(Math.min(x0, x1), Math.min(y0, y1), Math.abs(x1 - x0), Math.abs(y1 - y0)); }
  g.fillStyle = '#1c1f28'; g.fillRect(0, low, W, LANE); g.fillStyle = '#343a4a'; g.fillRect(0, low, W, 1);
  const most = V.lane === 'v' ? 15 : 7;
  for (const n of m.notes) { const x = X(n.t); if (x < KW - 4 || x > W) continue; const h = (V.lane === 'v' ? n.v : n.g) / most * (LANE - 8); g.fillStyle = V.sel.has(n.t) ? '#fff' : COLORS[V.tr % 8]; g.fillRect(x, H - h, Math.max(3, Math.min(9, n.len * z - 1)), h); }
  for (const q of m.cmds) { const x = X(q.t); if (x >= KW && x < W) { g.fillStyle = '#e8a04c'; g.fillRect(x, low - 5, 4, 5); } }
  g.fillStyle = '#1c1f28'; g.fillRect(0, 0, KW, H); g.fillRect(0, 0, W, TOP);
  for (let r = 0; r < R.rows; r++) { const k = keyOfRow(r), y = Y(k); if (y > low - 4 || y < TOP - rh) continue; const black = k < 100 && [1, 3, 6, 8, 10].includes(k % 12); g.fillStyle = k >= 100 ? '#3a3340' : black ? '#20242e' : '#c9cfdd'; g.fillRect(0, y, black ? 32 : KW - 2, rh - 1); if (k >= 100 || k % 12 === 0 || k === R.over) { g.fillStyle = black || k >= 100 ? '#eceef4' : '#14161c'; g.fillText(k >= 100 ? keyName(k) : keyName(k), 3, y + rh - 2); } }
  g.fillStyle = '#1c1f28'; g.fillRect(0, 0, W, TOP); g.fillRect(0, low, KW, LANE);
  g.fillStyle = '#9aa3b8'; g.fillText(V.lane === 'v' ? t('الشدة', 'Loud') : t('الطول', 'Gate'), 4, low + 16);
  for (let q = Math.ceil(a / R.bars) * R.bars, i = 0; q <= Math.min(b, R.len); q += R.bars, i++) if (R.bars * z > 26 || !(q / R.bars % 4)) { g.fillRect(X(q), 4, 1, TOP); g.fillText(q / R.bars + 1, X(q) + 4, 14); }
  const x = X(V.cursor); if (x >= KW) { g.fillStyle = '#e8a04c'; g.beginPath(); g.moveTo(x - 6, 0); g.lineTo(x + 6, 0); g.lineTo(x, 10); g.fill(); g.fillRect(x, 0, 1, low); }
}
function line() {                                            // where the sound is
  const n = P && nowAt(), ok = R?.box.isConnected && n && n.p === V.p;
  if (R) { const x = ok ? KW + n.t * V.zoom : 0; R.bar.style.display = ok && x >= V.x + KW ? '' : 'none'; R.bar.style.left = x + 'px'; if (ok && V.follow && (x > V.x + R.box.clientWidth - 30 || x < V.x + KW)) R.box.scrollLeft = x - KW - 20; }
  if (P?.shown !== n?.k) { if (P) P.shown = n?.k; drawChips(); }
  if (P?.over && !n) { done(); drawChips(); }
}
on('tick', () => { if (!P) return; if (live.main !== 4) done(); line(); });
const drawChips = () => document.querySelectorAll('.chip[data-k]').forEach(e => e.classList.toggle('playing', !!P && String(P.shown) === e.dataset.k));
const where = e => { const r = R.c.getBoundingClientRect(), x = e.clientX - r.left, y = e.clientY - r.top; return {x, y, t: (x - KW + V.x) / V.zoom, key: keyOfRow(Math.max(0, Math.min(R.rows - 1, Math.floor((y - TOP + (V.y || 0)) / V.rh)))), low: y > R.box.clientHeight - LANE}; };
const under = q => R.m.notes.findLast(n => (n.key === -2 ? R.st.st[V.tr].key : n.key) === q.key && q.t >= n.t && q.t < n.t + Math.max(n.len, 3 / V.zoom));
const atEnd = (n, q) => (n.t + n.len - q.t) * V.zoom < Math.min(8, n.len * V.zoom / 3);
function hover(e) {
  if (R.drag) return;
  const q = where(e), n = q.x > KW && q.y > TOP && !q.low && under(q);
  R.c.style.cursor = q.low ? 'ns-resize' : q.y < TOP ? 'col-resize' : n ? (atEnd(n, q) ? 'ew-resize' : 'move') : V.tool === 'draw' ? 'crosshair' : 'default';
  if (R.over !== q.key) { R.over = q.key; draw(); }
}
const beep = key => { if (!V.beep || P) return; const st = {...R.st.st[V.tr]}, all = {...R.st.all}; after(print(R.m), st, all, V.cursor || 1); hearKey(st.instr, Math.max(0, key), {vol: Math.max(90, st.vol), percbase: all.percbase}).catch(e => toast(e.message, 'bad')); };
function commit(what) {                                      // the notes on the screen become the pack's
  if (JSON.stringify(R.m) === R.was) { draw(); return; }
  const m = R.m, name = V.p, tr = V.tr;
  return change(what, s => setTrack(s, name, tr, m));
}
function down(e) {
  R.c.focus({preventScroll: true});
  const q = where(e), base = structuredClone(R.m), L = R.len;
  if (q.y < TOP) { const set = f => { V.cursor = Math.max(0, Math.min(L - 1, snapTo(where(f).t))); draw(); }; set(e); drag(e, set); return; }
  if (q.x < KW) { if (!q.low) { P = null; beep(q.key); } return; }
  if (q.low) {
    const set = f => { const w = where(f), n = R.m.notes.findLast(x => x.t <= w.t + 2 / V.zoom && w.t < x.t + x.len); if (!n) return; const v = Math.max(0, Math.min(V.lane === 'v' ? 15 : 7, Math.round((R.box.clientHeight - w.y) / (LANE - 8) * (V.lane === 'v' ? 15 : 7)))); for (const x of V.sel.has(n.t) ? R.m.notes.filter(y => V.sel.has(y.t)) : [n]) { x[V.lane] = v; x.parts.forEach(y => { y[V.lane] = v; }); } draw(); };
    set(e); drag(e, set, () => commit(V.lane === 'v' ? t('شدة النغمات', 'Loudness of notes') : t('طول صوت النغمات', 'Gate of notes')));
    return;
  }
  const hit = under(q);
  if (e.button === 2) { if (hit) { R.m.notes = R.m.notes.filter(n => n !== hit); V.sel.clear(); commit(t('حذف نغمة', 'Delete a note')); } return; }
  if (!hit && (V.tool === 'select' || e.shiftKey)) {
    const keep = e.ctrlKey ? new Set(V.sel) : new Set();
    drag(e, f => { const w = where(f), a = Math.min(q.t, w.t), b = Math.max(q.t, w.t), hi = Math.min(rowOf(q.key), rowOf(w.key)), lo = Math.max(rowOf(q.key), rowOf(w.key)); R.box2 = [q.x, q.y, w.x, w.y]; V.sel = new Set([...keep, ...R.m.notes.filter(n => n.t < b && n.t + n.len > a && rowOf(n.key) >= hi && rowOf(n.key) <= lo).map(n => n.t)]); draw(); }, () => { if (!R.box2) V.sel.clear(); R.box2 = null; refresh(); });
    return;
  }
  if (!hit) {                                                // a new note; dragging on gives its length
    const at = Math.max(0, Math.min(L - 1, snapTo(q.t, Math.floor))), next = Math.min(L, ...base.notes.filter(n => n.t > at).map(n => n.t)), n = {t: at, len: Math.min(V.len, next - at), key: q.key, v: V.v, g: V.g, parts: []};
    const put = () => { R.m = structuredClone(base); place(R.m, [copyNote(n)]); V.sel = new Set([at]); draw(); };
    put();
    drag(e, f => { const w = where(f); if (w.x > q.x + 4) n.len = Math.max(1, Math.min(next - at, snapTo(w.t, Math.ceil) - at)); put(); }, () => { V.len = n.len; commit(t('نغمة جديدة', 'A new note')); beep(n.key); });
    return;
  }
  if (e.ctrlKey) { V.sel.has(hit.t) ? V.sel.delete(hit.t) : V.sel.add(hit.t); draw(); return; }
  if (!V.sel.has(hit.t)) V.sel = new Set([hit.t]);
  const mine = base.notes.filter(n => V.sel.has(n.t)), rest = base.notes.filter(n => !V.sel.has(n.t)), end = atEnd(hit, q);
  let moved = false;
  draw();
  drag(e, f => {
    const w = where(f), dt = snapTo(w.t - q.t), dk = rowOf(q.key) - rowOf(w.key);
    if (Math.abs(w.x - q.x) < 3 && Math.abs(w.y - q.y) < 3 && !moved) return;
    moved = true;
    R.m = structuredClone({...base, notes: rest});
    const to = Math.max(-Math.min(...mine.map(n => n.t)), Math.min(dt, L - Math.max(...mine.map(n => n.t + n.len))));
    const add = mine.map(n => { const c = copyNote(n); if (end) { const next = Math.min(L, ...base.notes.filter(o => o.t > n.t).map(o => o.t)); cutNote(c, Math.max(1, Math.min(next - n.t, n.len + dt))); } else { c.t += to; c.key = shift(c.key, dk); } return c; });
    place(R.m, add);
    V.sel = new Set(add.map(n => n.t));
    draw();
  }, () => { if (!moved) { refresh(); beep(hit.key); return; } const n = R.m.notes.find(x => V.sel.has(x.t)); if (end) V.len = n.len; commit(end ? t('مد النغمات', 'Stretch notes') : t('نقل النغمات', 'Move notes')); if (!end) beep(n.key); });
}
function drag(e, move, up) { R.drag = true; const c = R.c; c.setPointerCapture(e.pointerId); c.onpointermove = move; c.onpointerup = c.onpointercancel = () => { c.onpointermove = c.onpointerup = c.onpointercancel = null; R.drag = false; up?.(); }; }
const shift = (k, by) => k === -2 ? k : k >= 100 ? Math.max(100, Math.min(121, k - by)) : Math.max(0, Math.min(71, k + by));
const chosen = () => R.m.notes.filter(n => V.sel.has(n.t));
const tools = {
  async transpose(by) { const l = V.sel.size ? chosen() : R.m.notes; l.forEach(n => { n.key = shift(n.key, by); }); await commit(t('رفع أو خفض النغمات', 'Transpose')); },
  async move(by) { const l = chosen(), to = Math.max(-Math.min(...l.map(n => n.t)), Math.min(by, R.len - Math.max(...l.map(n => n.t + n.len)))); if (!l.length || !to) return; R.m.notes = R.m.notes.filter(n => !V.sel.has(n.t)); l.forEach(n => { n.t += to; }); place(R.m, l); V.sel = new Set(l.map(n => n.t)); await commit(t('نقل النغمات', 'Move notes')); },
  async remove() { R.m.notes = R.m.notes.filter(n => !V.sel.has(n.t)); V.sel.clear(); await commit(t('حذف نغمات', 'Delete notes')); },
  copy() { const l = chosen(), s = song(), x = s.patterns[V.p][V.tr]; if (!l.length) { toast(t('حدد نغمات أولًا.', 'Select notes first.')); return; } const a = snapTo(l[0].t, Math.floor); clip = {notes: l.map(n => ({...copyNote(n), t: n.t - a})), len: l.at(-1).t + l.at(-1).len - a, from: typeof x === 'string' ? [x] : s.edited_from || []}; },
  async cut() { tools.copy(); if (clip && V.sel.size) await tools.remove(); },
  async paste() {
    if (!clip) return;
    const add = clip.notes.map(n => ({...copyNote(n), t: n.t + V.cursor})).filter(n => n.t < R.len), refs = clip.from;
    add.forEach(n => { if (n.t + n.len > R.len) cutNote(n, R.len - n.t); });
    place(R.m, add);
    V.sel = new Set(add.map(n => n.t));
    const at = V.cursor, m = R.m, name = V.p, tr = V.tr;
    V.cursor = Math.min(R.len - 1, at + Math.max(V.snap, snapTo(clip.len, Math.ceil)));
    await change(t('لصق نغمات', 'Paste notes'), s => { setTrack(s, name, tr, m); mark(s, refs); });
  },
  all() { V.sel = new Set(R.m.notes.map(n => n.t)); refresh(); },
  async value(k, v) { V[k] = v; const l = chosen(); if (!l.length) return; l.forEach(n => { n[k] = v; n.parts.forEach(q => { q[k] = v; }); }); await commit(k === 'v' ? t('شدة النغمات', 'Loudness of notes') : t('طول صوت النغمات', 'Gate of notes')); },
};
function keys(e) {
  const c = e.ctrlKey || e.metaKey, k = e.code;
  const f = c ? {KeyC: tools.copy, KeyX: tools.cut, KeyV: tools.paste, KeyA: tools.all}[k] : {Delete: tools.remove, Backspace: tools.remove, ArrowUp: () => tools.transpose(e.shiftKey ? 12 : 1), ArrowDown: () => tools.transpose(e.shiftKey ? -12 : -1), ArrowLeft: () => tools.move(-Math.max(1, V.snap)), ArrowRight: () => tools.move(Math.max(1, V.snap)), Space: () => P ? hush() : hearPattern(V.cursor)}[k];
  if (f) { e.preventDefault(); e.stopPropagation(); Promise.resolve(f()).catch(x => toast(x.message, 'bad')); }
}

// ---- parts of the page --------------------------------------------------------------------------------------------------------------
const num = (value, set, {min = 0, max = 255, step = 1, act, title, w = 70} = {}) => el('input', {type: 'number', min, max, step, value: String(value), title, data: {act, key: act}, style: {width: w + 'px'}, onchange: e => set(Math.max(min, Math.min(max, +e.target.value || 0)))});
const bar = (name, value, set, {min = 0, max = 255, act, title, dir, show = x => x} = {}) => { const out = el('output', {}, show(value)); return el('label.bar2', {title: title || name}, name && el('span', {}, name), el('input', {type: 'range', dir, min, max, value: String(value), data: {act, key: act}, oninput: e => { out.textContent = show(+e.target.value); }, onchange: e => set(+e.target.value)}), out); };
const toggle = (text, v, set, act, title) => el('button', {class: v ? 'on' : '', title, 'aria-pressed': String(!!v), data: {act}, onclick: () => set(!v)}, text);
const tick = (text, v, set, act) => el('label.check', {}, el('input', {type: 'checkbox', checked: !!v, data: {act, key: act}, onchange: e => set(e.target.checked)}), text);
const actSelect = (act, ...a) => { const s = select(...a); s.dataset.act = act; s.dataset.key = act; return s; };
const panText = v => (v & 31) === 10 ? t('وسط', 'middle') : (v & 31) < 10 ? t('يمين ', 'right ') + (10 - (v & 31)) : t('يسار ', 'left ') + ((v & 31) - 10);
export function instruments(s) {                             // [value, label]: its own, then the game's numbers with the tracks that use them
  const used = {};
  for (const p of Object.values(s.patterns || {})) p.forEach((x, c) => { for (const e of events(x)) if (e[0] === 'instr') (used[e[1]] ||= new Set()).add(c + 1); });
  const rec = ORIG[Math.max(0, numberRef(s.from))]?.instruments || [], in_ = k => used[k] ? t(' — المسارات ', ' — tracks ') + [...used[k]].join('، ') : '';
  return [...Object.keys(s.instruments || {}).map(k => [k, '★ ' + k + in_(k)]), ...rec.map((r, i) => [i, t('صوت اللعبة ', 'Game sound ') + i + in_(i), r]).filter(x => x[2].some(v => v)).map(x => x.slice(0, 2)), ...Object.keys(used).filter(k => +k > 63).map(k => [+k, t('رقم ', 'Number ') + k + in_(k)])];
}
const insValue = v => /^\d+$/.test(v) ? +v : v;

// changing the order keeps every loop on the entry it goes back to
function reorder(order, fn) {
  let l = order.map(e => typeof e === 'string' ? {p: e} : {c: [...e]});
  l.forEach((e, i) => { if (e.c?.[0] === 'loop') e.to = l[Math.min(e.c[1], l.length - 1)] || l[i - 1]; });
  l = fn(l) || l;
  return l.flatMap((e, i) => { if (e.p != null) return [e.p]; if (e.c[0] !== 'loop') return [e.c]; const to = l.indexOf(e.to); return i ? [['loop', to < 0 ? 0 : Math.min(to, i - 1), e.c[2] || 0]] : []; });
}
const setOrder = (what, fn) => change(what, s => { s.order = reorder(s.order, l => fn(l, s)); });
function orderCard(s) {
  const k = V.k != null && V.k < s.order.length ? V.k : null, e = k == null ? null : s.order[k], names = Object.keys(s.patterns);
  const chips = s.order.map((x, i) => el('button.chip', {class: (i === k ? 'on ' : '') + (typeof x === 'string' ? '' : 'sign'), data: {act: 'order' + i, k: i}, onclick: () => { V.k = i; if (typeof x === 'string' && x !== V.p) { V.p = x; V.sel.clear(); } refresh(); }, ondblclick: () => typeof x === 'string' && hearSong({k: i, p: x, cut: 0})},
    el('small', {}, i + 1), typeof x === 'string' ? x : x[0] === 'loop' ? '↻ ' + (x[1] + 1) + ' ' + (x[2] ? '×' + x[2] : '∞') : x[0] === 'end' ? '■' : x[0] + ' ' + x[1]));
  const put = x => setOrder(t('إضافة إلى الترتيب', 'Add to the order'), l => { l.splice(k == null ? l.length : k + 1, 0, x(l)); V.k = k == null ? l.length - 1 : k + 1; });
  return card(t('المقاطع وترتيبها', 'Patterns and their order'),
    note(t('يتكون اللحن من مقاطع تُعزف بهذا الترتيب. سهم الدوران يعيد العزف من بطاقة سابقة.', 'A song is made of patterns played in this order. The round arrow goes back to an earlier one.')),
    el('div.chips', {dir: 'ltr'}, chips),
    el('div.row', {}, names.map(n => button('+ ' + n, () => put(() => ({p: n})), '', 'order-add-' + n)), button('+ ↻', () => put(l => ({c: ['loop', 0, 0], to: l[0]})), '', 'order-loop'), button('+ ■', () => put(() => ({c: ['end']})), '', 'order-end')),
    e != null && el('div.row', {}, el('b', {}, t('البطاقة ', 'Entry ') + (k + 1)),
      typeof e === 'string' && button(t('▶ من هنا', '▶ From here'), () => hearSong({k, p: e, cut: 0}), 'main', 'play-entry'),
      button('◀', () => setOrder(t('ترتيب المقاطع', 'Order of patterns'), l => { if (k) { l.splice(k - 1, 0, l.splice(k, 1)[0]); V.k = k - 1; } }), '', 'order-left'), button('▶', () => setOrder(t('ترتيب المقاطع', 'Order of patterns'), l => { if (k < l.length - 1) { l.splice(k + 1, 0, l.splice(k, 1)[0]); V.k = k + 1; } }), '', 'order-right'),
      button(t('إخراج', 'Take out'), () => setOrder(t('إخراج من الترتيب', 'Take out of the order'), l => { l.splice(k, 1); V.k = null; }), 'danger', 'order-remove'),
      e[0] === 'loop' && typeof e !== 'string' && [t('يعود إلى', 'Back to'), actSelect('loop-to', s.order.slice(0, k).map((x, i) => [i, (i + 1) + ': ' + (typeof x === 'string' ? x : x[0])]), e[1], v => setOrder(t('التكرار', 'The loop'), l => { l[k].to = l[+v]; })), t('عدد المرات (٠: دائمًا)', 'Times (0: for ever)'), num(e[2], v => setOrder(t('التكرار', 'The loop'), l => { l[k].c[2] = v; }), {max: 127, act: 'loop-times'})]));
}
const cleanName = (s, want) => { let n = want.trim().replace(/[^\p{L}\p{N}_ -]+/gu, '').slice(0, 24) || 'a', i = 2; if (/^\d+$/.test(n) || n[0] === '_') n = 'p' + n; const b = n; while (s.patterns[n]) n = b + '_' + i++; return n; };
function patternBar(s) {
  const L = patternLength(s.patterns[V.p]), names = Object.keys(s.patterns);
  return el('div.row', {}, names.map(n => el('button', {class: n === V.p ? 'main' : s.order.includes(n) ? '' : 'off', title: s.order.includes(n) ? '' : t('ليس في الترتيب', 'Not in the order'), data: {act: 'pattern-' + n}, onclick: () => { V.p = n; V.k = null; V.sel.clear(); refresh(); }}, n)),
    button('+', () => change(t('مقطع جديد', 'A new pattern'), q => { const n = cleanName(q, String.fromCharCode(97 + names.length % 26)); q.patterns[n] = Array.from({length: trackCount(q)}, (_, c) => c ? [] : [[L || BEAT * 16, -1]]); q.order = reorder(q.order, l => { l.splice(l.findLastIndex(x => x.p != null) + 1, 0, {p: n}); }); V.p = n; V.k = null; }), '', 'pattern-new'),
    button(t('نسخ', 'Duplicate'), () => change(t('نسخ مقطع', 'Duplicate a pattern'), q => { const n = cleanName(q, V.p); q.patterns[n] = structuredClone(q.patterns[V.p]); V.p = n; V.k = null; }), '', 'pattern-copy'),
    button(t('تسمية', 'Rename'), async () => { const w = await ask(t('اسم المقطع', 'Name of the pattern'), t('الاسم', 'Name'), V.p); if (w && w !== V.p) await change(t('تسمية مقطع', 'Rename a pattern'), q => { const n = cleanName(q, w), old = V.p; q.patterns = Object.fromEntries(Object.entries(q.patterns).map(([k, v]) => [k === old ? n : k, v])); q.order = q.order.map(x => x === old ? n : x); V.p = n; }); }, '', 'pattern-rename'),
    names.length > 1 && button(t('حذف', 'Delete'), () => change(t('حذف مقطع', 'Delete a pattern'), q => { const old = V.p; delete q.patterns[old]; q.order = reorder(q.order, l => l.filter(x => x.p !== old)); if (!q.order.some(x => typeof x === 'string')) q.order = [Object.keys(q.patterns)[0]]; V.p = null; V.k = null; }), 'danger', 'pattern-delete'),
    el('label', {}, t('طوله بالنبضات ', 'Length in beats '), num(+(L / BEAT).toFixed(3), v => change(t('طول المقطع', 'Length of the pattern'), q => setLength(q, V.p, Math.round(v * BEAT))), {min: 0.25, max: 2000, step: 1, act: 'pattern-beats', w: 84})));
}
function setLength(s, name, L) {
  const p = s.patterns[name];
  p.forEach((x, c) => { if (lengthOf(x) <= L) return; const m = model(s, name, c); m.notes = m.notes.filter(n => n.t < L); m.notes.forEach(n => { if (n.t + n.len > L) cutNote(n, L - n.t); }); m.cmds = m.cmds.filter(q => q.t < L); m.len = L; setTrack(s, name, c, m); });
  if (patternLength(p) >= L) return;
  let c = p.findIndex(Array.isArray);
  if (c < 0) { if (p.length < TRACKS) p.push([]); c = p.length < TRACKS ? p.length - 1 : 0; }
  const m = build(events(p[c]));
  m.len = L;
  setTrack(s, name, c, m);
}
function trackList(s) {
  const p = s.patterns[V.p], st = before(s, V.p), n = trackCount(s), list = instruments(s);
  const rows = Array.from({length: n}, (_, c) => {
    const x = p[c], now = {...st.st[c]}, ev = events(x), m = build(ev), own = typeof x !== 'string', from = own && s.edited_from ? originOf(s, V.p, c) : null;
    after(ev, now, {...st.all}, 0);
    const set = (name, v) => change(t('المسار ', 'Track ') + (c + 1), q => { for (const pn of V.everywhere ? Object.keys(q.patterns) : [V.p]) { if (pn !== V.p && !build(events(q.patterns[pn][c])).notes.length) continue; const k = model(q, pn, c); setFirst(k, name, v); setTrack(q, pn, c, k); } }, {merge: 'track' + c + name});
    return el('div.track', {class: (c === V.tr ? 'on ' : '') + (silenced(c) ? 'still' : ''), data: {act: 'track' + c}, onclick: e => { if (e.target.closest('select, input, button') || c === V.tr) return; V.tr = c; V.sel.clear(); refresh(); }},
      el('b.no', {style: {color: COLORS[c % 8]}, data: {act: 'track-pick' + c}}, c + 1),
      actSelect('instr' + c, list, now.instr, v => set('instr', insValue(v))),
      bar('🔊', now.vol, v => set('vol', v), {act: 'vol' + c, title: t('قوة المسار', 'Volume')}),
      bar('⇄', 20 - (now.pan & 31), v => set('pan', 20 - v), {max: 20, dir: 'ltr', act: 'pan' + c, title: t('يسار ويمين', 'Left and right'), show: v => panText(20 - v)}),
      toggle('M', V.mute.has(c), v => { v ? V.mute.add(c) : V.mute.delete(c); listen(); }, 'mute' + c, t('إسكات عند السماع فقط', 'Mute, for listening only')), toggle('S', V.solo.has(c), v => { v ? V.solo.add(c) : V.solo.delete(c); listen(); }, 'solo' + c, t('سماعه وحده', 'Hear only this one')),
      c >= 8 && toggle('E', s.echo?.includes(c), v => change(t('صدى المسار', 'Echo of a track'), q => { q.echo = (q.echo || []).filter(y => y !== c).concat(v ? [c] : []); if (!q.echo.length) delete q.echo; }), 'echo' + c, t('صدى', 'Echo')),
      el('span.kind', {class: own ? (from ? 'mixed' : 'own') : 'game'}, !own ? t('مسار اللعبة', "the game's") : from ? t('معدّل من ', 'edited from ') + from : m.notes.length ? t('من صنعك', 'yours') : t('فارغ', 'empty')),
      own && from && button('↺', () => change(t('إعادة مسار اللعبة', "Back to the game's track"), q => { q.patterns[V.p][c] = from; if (!Object.values(q.patterns).some(y => y.some(z => Array.isArray(z) && likeness(z, from) > 0.15))) { q.edited_from = q.edited_from.filter(y => y !== from); if (!q.edited_from.length) delete q.edited_from; } }), '', 'restore' + c),
      button('✕', () => change(t('إفراغ مسار', 'Empty a track'), q => { const L = patternLength(q.patterns[V.p]); q.patterns[V.p][c] = []; setLength(q, V.p, L); }), '', 'clear' + c));
  });
  const game = Object.values(s.patterns).flat().filter(x => typeof x === 'string').length, edited = (s.edited_from || []).length;
  return el('div', {}, (game || edited) ? note(t(`${game} من المسارات ما زالت للعبة: تُحفظ في الحزمة كإشارة إليها فقط. `, `${game} tracks are still the game's: the pack only points to them. `), edited ? t(`عُدّل عن اللعبة: ${s.edited_from.join('، ')}؛ ينبّه الاختبار إلى ذلك قبل المشاركة.`, `Edited from the game: ${s.edited_from.join(', ')}; the test before sharing tells of it.`) : '') : null,
    el('div.tracks', {}, rows),
    el('div.row', {}, button('+ ' + t('مسار', 'Track'), () => { if (n >= TRACKS) throw Error(t('٣٢ مسارًا على الأكثر', '32 tracks at most')); return change(t('مسار جديد', 'A new track'), q => { for (const x of Object.values(q.patterns)) while (x.length <= n) x.push([]); V.tr = n; }); }, '', 'track-new'),
      n > 1 && button(t('حذف المسار ', 'Delete track ') + (V.tr + 1), () => change(t('حذف مسار', 'Delete a track'), q => { const c = V.tr; for (const [k, x] of Object.entries(q.patterns)) { const L = patternLength(x); x.splice(c, 1); setLength(q, k, L); } if (q.echo) q.echo = q.echo.filter(y => y !== c).map(y => y > c ? y - 1 : y); V.tr = Math.max(0, c - 1); V.sel.clear(); }), 'danger', 'track-delete'),
      tick(t('الصوت والقوة والجهة في كل المقاطع', 'Instrument, volume and side in every pattern'), V.everywhere, v => { V.everywhere = v; }, 'everywhere')));
}
const listen = () => { refresh(); if (P && !P.file) { const n = nowAt(); hearSong({k: n?.k ?? P.k, p: n?.p ?? P.p, cut: 0, alone: P.alone}).catch(e => toast(e.message, 'bad')); } };
function rollTools() {
  const one = chosenNow();
  return el('div.row', {}, toggle('✎', V.tool === 'draw', () => { V.tool = 'draw'; refresh(); }, 'tool-draw', t('رسم النغمات', 'Draw notes')), toggle('⬚', V.tool === 'select', () => { V.tool = 'select'; refresh(); }, 'tool-select', t('تحديد عدة نغمات', 'Select several')),
    actSelect('snap', [[1, t('حر', 'Free')], [3, '1/64'], [6, '1/32'], [8, '1/16 ³'], [12, '1/16'], [16, '1/8 ³'], [24, '1/8'], [48, '1/4'], [96, '1/2']], V.snap, v => { V.snap = +v; V.len = Math.max(V.len, 1); refresh(); }),
    button('−', () => zoomTo(V.zoom * 0.7), '', 'zoom-out'), button('+', () => zoomTo(V.zoom * 1.4), '', 'zoom-in'), button('⇕', () => { V.rh = V.rh === 12 ? 17 : V.rh === 17 ? 8 : 12; refresh(); }, '', 'row-height'),
    button(t('نسخ', 'Copy'), tools.copy, '', 'copy'), button(t('قص', 'Cut'), tools.cut, '', 'cut'), button(t('لصق', 'Paste'), tools.paste, '', 'paste'), button(t('حذف', 'Delete'), tools.remove, '', 'notes-delete'), button(t('الكل', 'All'), tools.all, '', 'select-all'),
    button('\u200e♯ +1', () => tools.transpose(1), '', 'up1'), button('\u200e♭ −1', () => tools.transpose(-1), '', 'down1'), button('\u200e+12', () => tools.transpose(12), '', 'up12'), button('\u200e−12', () => tools.transpose(-12), '', 'down12'),
    bar(t('الشدة', 'Loudness'), one?.v ?? V.v, v => tools.value('v', v), {max: 15, act: 'note-v'}), bar(t('الطول المسموع', 'Gate'), one?.g ?? V.g, v => tools.value('g', v), {max: 7, act: 'note-g'}),
    actSelect('lane', [['v', t('الشدة أسفل النغمات', 'Loudness below')], ['g', t('الطول أسفل النغمات', 'Gate below')]], V.lane, v => { V.lane = v; draw(); }),
    tick(t('ظل المسارات الأخرى', 'Other tracks faintly'), V.ghosts, v => { V.ghosts = v; draw(); }, 'ghosts'), tick(t('الطبول', 'Drums'), V.drums, v => { V.drums = v; refresh(); }, 'drums'), tick(t('سماع النغمة عند وضعها', 'Hear notes as they are put'), V.beep, v => { V.beep = v; }, 'beep'), tick(t('تتبع الخط', 'Follow the line'), V.follow, v => { V.follow = v; }, 'follow'));
}
const chosenNow = () => V.sel.size && R ? R.m.notes.find(n => V.sel.has(n.t)) : null;

// ---- the other commands -----------------------------------------------------------------------------------------------------------------
const T = ['المدة', 'Ticks'], W8 = ['الانتظار', 'Delay'], SEMI = ['أنصاف النغمة', 'Semitones', -60, 60], KEY = ['النغمة', 'Key', 0, 71], LV = ['القوة', 'Level'], LR = [['يسار', 'Left', -128, 127], ['يمين', 'Right', -128, 127]];
const COMMANDS = {                                           // what they are called, their values [ar, en, min, max], what a new one has
  instr: ['الآلة', 'Instrument', [['الصوت', 'Sound']], [0]], vol: ['قوة المسار', 'Volume', [LV], [200]], volfade: ['تدرج القوة', 'Volume fades', [T, ['إلى', 'To']], [48, 0]],
  pan: ['الجهة (٠ يمين، ٢٠ يسار)', 'Side (0 right, 20 left)', [['الجهة', 'Side', 0, 20]], [10]], panfade: ['تدرج الجهة', 'Side moves', [T, ['إلى', 'To', 0, 20]], [48, 10]],
  tempo: ['السرعة', 'Tempo', [['السرعة', 'Tempo', 1, 255]], [49]], tempofade: ['تدرج السرعة', 'Tempo changes', [T, ['إلى', 'To', 1, 255]], [96, 49]], mvol: ['قوة اللحن كله', 'Volume of the song', [LV], [200]], mvolfade: ['تدرج قوة اللحن', 'The song fades', [T, ['إلى', 'To']], [96, 0]],
  vib: ['اهتزاز', 'Vibrato', [W8, ['سرعته', 'Rate'], ['عمقه', 'Depth']], [24, 30, 30]], vibfade: ['دخول الاهتزاز بالتدرج', 'Vibrato grows', [T], [24]], viboff: ['إيقاف الاهتزاز', 'Vibrato off', [], []], trem: ['ارتعاش القوة', 'Tremolo', [W8, ['سرعته', 'Rate'], ['عمقه', 'Depth']], [0, 22, 50]], tremoff: ['إيقاف الارتعاش', 'Tremolo off', [], []],
  trans: ['رفع المسار', 'Transpose the track', [SEMI], [0]], gtrans: ['رفع اللحن كله', 'Transpose the song', [SEMI], [0]], tune: ['ضبط دقيق', 'Fine tuning', [['جزء من ٢٥٦', '256ths']], [0]],
  slide: ['انزلاق إلى نغمة', 'Slide to a key', [W8, T, KEY], [0, 24, 40]], penvto: ['كل نغمة تنزلق بعيدًا', 'Every note slides away', [W8, T, SEMI], [0, 6, 2]], penvfrom: ['كل نغمة تبدأ من بعيد', 'Every note slides in', [W8, T, SEMI], [0, 6, 2]], penvoff: ['إيقاف الانزلاق الدائم', 'Sliding off', [], []],
  echo: ['صدى للمسارات', 'Echo for tracks', [['المسارات ١-٨', 'Tracks 1-8'], ...LR], [1, 30, 30]], echoset: ['غرفة الصدى', 'The echo room', [['البعد', 'Distance', 0, 5], ['الارتداد', 'Feedback', -128, 127], ['المرشح', 'Filter', 0, 3]], [3, 60, 0]], echofade: ['تدرج الصدى', 'Echo fades', [T, ...LR], [96, 0, 0]], echooff: ['إيقاف الصدى', 'Echo off', [], []],
  percbase: ['الصوت الأول للطبول', 'First drum sound', [['الصوت', 'Sound']], [0]], keyoff: ['إسكات بدايات النغمات', 'Starts no more notes', [], []], chanmask: ['قناع', 'Mask', [['', ''], ['', '']], null], flag1: ['علم ١', 'Flag 1', [], null], flag0: ['علم ٠', 'Flag 0', [], null]};
const COMMAND = c => t(...(COMMANDS[c] || [c, c]).slice(0, 2));
function commandCard(s) {
  const m = model(s, V.p, V.tr), list = instruments(s), ref = typeof s.patterns[V.p][V.tr] === 'string';
  const set = (i, fn, merge) => onTrack(t('أمر في المسار ', 'A command in track ') + (V.tr + 1), q => fn(q.cmds[i], q), {merge});
  const value = (x, i, k) => {
    const [ar, en, min = 0, max = 255] = COMMANDS[x.c[0]]?.[2][k - 1] || ['', ''], v = x.c[k], act = `cmd${i}-${k}`, put = y => set(i, q => { q.c[k] = y; }, act), name = t(ar, en);
    if (x.c[0] === 'instr' || x.c[0] === 'percbase') return actSelect(act, list, v, y => put(insValue(y)));
    if (x.c[0] === 'slide' && k === 3) return el('label', {}, name, ' ', actSelect(act, Array.from({length: 72}, (_, q) => [q, keyName(q)]), v & 127, y => put(128 + +y)));
    if (x.c[0] === 'echo' && k === 1) return el('span', {dir: 'ltr'}, Array.from({length: 8}, (_, b) => el('label.bit', {}, el('input', {type: 'checkbox', checked: !!(v >> b & 1), data: {act: act + 'b' + b}, onchange: () => put(v ^ 1 << b)}), b + 1)));
    return el('label', {}, name, ' ', num(min < 0 && v > 127 ? v - 256 : v, put, {min, max, act, w: 64}), x.c[0].startsWith('tempo') && (x.c[0] === 'tempo' || k === 2) ? el('small', {}, ' ' + Math.round(bpmOf(v)) + t(' نبضة/د', ' bpm')) : null);
  };
  return card(t('أوامر المسار ', 'Commands of track ') + (V.tr + 1),
    note(t('أشياء تحدث بين النغمات: اهتزاز، صدى، انزلاق، تدرج... الوقت بالنبضات من بداية المقطع. الانزلاق يخص النغمة التي تنتهي عند وقته.', 'What happens between the notes: vibrato, echo, slides, fades... The time is in beats from the start of the pattern. A slide belongs to the note that ends at its time.'), ref ? ' ' + t('تعديل هذا المسار ينسخ نغمات اللعبة إلى الحزمة ويضع عليه علامة.', "A change here copies the game's notes into the pack and marks the track.") : ''),
    el('table.cmds', {}, m.cmds.map((x, i) => el('tr', {data: {act: 'cmd' + i}}, el('td', {}, num(+(x.t / BEAT).toFixed(3), v => set(i, (q, w) => { q.t = Math.min(Math.round(v * BEAT), Math.max(w.len, R?.len || 0)); w.cmds.sort((a, b) => a.t - b.t); }), {max: 5000, step: 0.25, act: `cmd${i}-t`, w: 78})), el('td', {}, COMMAND(x.c[0])), el('td.vals', {}, x.c.slice(1).map((_, k) => value(x, i, k + 1))), el('td', {}, button('✕', () => onTrack(t('حذف أمر', 'Delete a command'), q => { q.cmds.splice(i, 1); }), '', `cmd${i}-delete`))))),
    el('div.row', {}, actSelect('cmd-add', Object.entries(COMMANDS).filter(([, v]) => v[3]).map(([k]) => [k, COMMAND(k)]), '', async c => { if (!c) return; const at = Math.min(V.cursor, R?.len ?? 0), v = [c, ...COMMANDS[c][3]]; if (c === 'instr') v[1] = before(s, V.p).st[V.tr].instr; if (c === 'slide') v[3] += 128;
      if (GLOBAL.includes(c) && ref) await change(t('إضافة أمر', 'Add a command'), q => setGlobal(q, V.p, c, v.slice(1))); else await onTrack(t('إضافة أمر', 'Add a command'), q => { const n = c === 'slide' && q.notes.find(x => x.t <= at && at < x.t + x.len); q.cmds.push({t: n ? n.t + n.len : at, c: v}); q.cmds.sort((a, b) => a.t - b.t); }); }, {none: t('+ أمر عند المؤشر…', '+ a command at the cursor…')})));
}

// ---- instruments -------------------------------------------------------------------------------------------------------------------------
const wavs = {};
export async function wavOf(file) { const k = S.dir + '/' + file + '?' + (S.stamp[file] || 0); if (!wavs[k]) { const w = readWav(await getFile(S.dir + '/' + file)); if (!w) throw Error(t('لا يمكن قراءة ', 'Cannot read ') + file); wavs[k] = w; for (const old of Object.keys(wavs).slice(0, -12)) delete wavs[old]; } return wavs[k]; }
export const freeFile = (want, plus = []) => { const b = want.replace(/\.[^.]*$/, '').toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '') || 'sound'; let n = b + '.wav', i = 2; while (fileList(/\.wav$/i).includes(n) || plus.includes(n)) n = b + '_' + i++ + '.wav'; return n; };
async function addInstrument(want, v, files) {
  const s = S.doc.songs[id];
  let n = want.toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '') || 'sound', i = 2;
  if (/^\d+$/.test(n)) n = 's' + n;
  const b = n;
  while (s.instruments?.[n]) n = b + '_' + i++;
  if (Object.keys(s.instruments || {}).length >= 64) throw Error(t('٦٤ آلة على الأكثر في اللحن', 'A song holds 64 instruments of its own'));
  V.ins = n;
  await edit(t('آلة جديدة: ', 'A new instrument: ') + n, d => { (d.songs[id].instruments ||= {})[n] = v; }, {files});
}
function tuned(w) { const hz = pitchOf(w), key = hz ? Math.max(0, Math.min(71, Math.round(keyOf(hz)))) : 36; return {key, ...(hz ? {tune: +(hzOf(key) / hz).toFixed(4)} : {})}; }
const ADSR = [[['سرعة البداية', 'Attack'], 15], [['سرعة الهبوط الأول', 'Decay'], 7], [['مستوى الثبات', 'Sustain level'], 7], [['سرعة الخفوت', 'Fade while held'], 31]];
async function instrumentCard(s) {
  const own = s.instruments || {}, list = instruments(s), q = own[V.ins], path = n => d => d.songs[id].instruments[n], set = (what, fn, merge) => edit(what, d => fn(path(V.ins)(d)), {merge});
  if (typeof V.ins === 'string' && !q) V.ins = Object.keys(own)[0] ?? 0;
  const black = k => [1, 3, 6, 8, 10].includes(k % 12);
  const keyboard = el('div.keyboard', {dir: 'ltr'}, Array.from({length: 49}, (_, i) => i + 12).map(k => el('button', {class: black(k) ? 'black' : 'white', title: keyName(k), data: {act: 'key' + k}, onclick: e => hearKey(V.ins, k).catch(x => toast(x.message, 'bad')) && e.preventDefault()}, k % 12 ? '' : keyName(k))));
  let more = null;
  if (q) {
    const file = soundFile(q.sound), w = file ? await wavOf(file).catch(() => null) : null, v = V.waves ||= {}, loop = q.loop === true ? 0 : typeof q.loop === 'number' ? q.loop : null, adsr = q.adsr || [15, 7, 7, 0];
    more = el('div', {},
      q.sound ? field(t('الملف', 'File'), actSelect('ins-file', fileList(/\.wav$/i).map(f => [f, f]), file, async f => { const x = tuned(await wavOf(f)); await set(t('ملف الآلة', 'File of the instrument'), y => { y.sound = f; Object.assign(y, x); delete y.loop; }); })) : field(t('صوت اللعبة', 'Game sound'), actSelect('ins-base', list.filter(x => typeof x[0] === 'number' && x[0] < 64), q.base ?? 0, x => set(t('صوت الآلة', 'Sound of the instrument'), y => { y.base = +x; }))),
      w ? [waveform(w, {view: v[file] ||= {}, act: 'ins-wave', height: 110, handles: loop == null ? [] : [{at: loop, label: t('يعود إلى هنا', 'back to here'), set: x => set(t('نقطة التكرار', 'Loop point'), y => { y.loop = +x.toFixed(5); })}]}),
        el('div.row', {}, tick(t('الصوت يستمر (يتكرر)', 'It holds on (loops)'), loop != null, x => set(t('التكرار', 'The loop'), y => { if (x) y.loop = 0; else delete y.loop; }), 'ins-loops'), loop != null && num(loop, x => set(t('نقطة التكرار', 'Loop point'), y => { y.loop = x; }), {max: seconds(w), step: 0.001, act: 'ins-loop', w: 90}), loop != null && t('ث', 's'),
          loop != null && button(t('أقرب نقطة ناعمة', 'Nearest smooth point'), () => set(t('نقطة التكرار', 'Loop point'), y => { y.loop = smooth(w, loop); }), '', 'ins-smooth'),
          button(t('قِس طبقته', 'Measure its pitch'), () => { const x = tuned(w); if (x.tune == null) throw Error(t('لا طبقة واضحة في هذا الصوت.', 'This sound has no clear pitch.')); return set(t('طبقة الآلة', 'Pitch of the instrument'), y => Object.assign(y, x)); }, '', 'ins-measure'))] : null,
      el('div.row', {}, q.sound && el('label', {}, t('نغمة التسجيل ', 'Recorded at '), actSelect('ins-key', Array.from({length: 72}, (_, k) => [k, keyName(k)]), q.key ?? 36, k => set(t('نغمة التسجيل', 'Recorded key'), y => { y.key = +k; }))),
        el('label', {}, t('ضبط دقيق ', 'Tuning '), num(q.tune ?? 1, x => set(t('ضبط الآلة', 'Tuning'), y => { if (x === 1) delete y.tune; else y.tune = x; }), {min: 0.1, max: 8, step: 0.001, act: 'ins-tune', w: 90}))),
      el('div.cols', {}, ADSR.map(([name, max], i) => bar(t(...name), adsr[i], x => set(t('شكل الصوت', 'Shape of the sound'), y => { y.adsr = adsr.with(i, x); }, 'adsr' + i), {max, act: 'adsr' + i}))),
      el('div.row', {}, button(t('تسمية', 'Rename'), async () => { const n0 = V.ins, w2 = await ask(t('اسم الآلة', 'Name of the instrument'), t('الاسم', 'Name'), n0), n = (w2 || '').trim().replace(/[^\p{L}\p{N}_-]+/gu, '_'); if (!n || n === n0) return; if (own[n] || /^\d+$/.test(n)) throw Error(t('اختر اسمًا آخر.', 'Choose another name.')); V.ins = n; await edit(t('تسمية آلة', 'Rename an instrument'), d => { const z = d.songs[id]; z.instruments = Object.fromEntries(Object.entries(z.instruments).map(([k, x]) => [k === n0 ? n : k, x])); swapInstrument(z, n0, n); }); }, '', 'ins-rename'),
        button(t('حذف', 'Delete'), () => { const n0 = V.ins; V.ins = 0; return edit(t('حذف آلة', 'Delete an instrument'), d => { const z = d.songs[id]; delete z.instruments[n0]; if (!Object.keys(z.instruments).length) delete z.instruments; swapInstrument(z, n0, 0); }); }, 'danger', 'ins-delete')));
  }
  return card(t('الآلات', 'Instruments'),
    el('div.row', {}, el('label', {}, t('يُسمع على لوحة المفاتيح: ', 'On the keyboard: '), actSelect('ins', list, V.ins, v => { V.ins = insValue(v); refresh(); })), button(t('▶ اسمعه', '▶ Hear it'), () => hearKey(V.ins, q?.key ?? 36), '', 'ins-hear'), button(t('للمسار ', 'For track ') + (V.tr + 1), () => onTrack(t('آلة المسار', 'Instrument of the track'), m => setFirst(m, 'instr', V.ins)), '', 'ins-use')),
    keyboard, more,
    el('div.row', {}, button('+ ' + t('من ملف صوتي', 'From a sound file'), async () => { const f = await pickFile('audio/*,.wav,.ogg,.mp3'); if (!f) return; const w = await decode(await bytesOf(f)), n = freeFile(f.name); await addInstrument(n.replace('.wav', ''), {sound: n, ...tuned(w)}, {[n]: writeWav(w)}); }, '', 'ins-import'),
      fileList(/\.wav$/i).length > 0 && actSelect('ins-from-pack', fileList(/\.wav$/i).map(f => [f, f]), '', async f => { if (f) await addInstrument(f.replace(/.*\//, '').replace(/\.wav$/i, ''), {sound: f, ...tuned(await wavOf(f))}); }, {none: t('+ من أصوات الحزمة…', '+ from the sounds of the pack…')}),
      actSelect('ins-simple', WAVES.map(([k, ar, en]) => [k, t(ar, en)]), '', async k => { if (!k) return; const {wav, ...x} = simpleWave(k), n = freeFile(k); await addInstrument(k, {sound: n, ...x}, {[n]: writeWav(wav)}); }, {none: t('+ آلة بسيطة جاهزة…', '+ a simple instrument…')}),
      button('+ ' + t('تعديل صوت من اللعبة', 'Change a game sound'), () => addInstrument('game', {base: typeof V.ins === 'number' && V.ins < 64 ? V.ins : 0, adsr: [15, 7, 7, 0]}), '', 'ins-game')),
    el('label', {}, t('أصوات اللعبة مأخوذة من لحنها رقم ', "The game's sounds are those of its song "), actSelect('from', Array.from({length: SONGS}, (_, i) => ['@' + i, i]), s.from || '@0', v => edit(t('أصوات اللحن', 'Sounds of the song'), d => { const z = d.songs[id], o = opened(z); z.order = o.order; z.patterns = o.patterns; z.from = v; }))));
}
function swapInstrument(s, a, b) { for (const p of Object.values(s.patterns || {})) for (const x of p) if (Array.isArray(x)) for (const e of x) if (e[0] === 'instr' && e[1] === a) e[1] = b; }
export function smooth(w, at) {                              // where the sound goes on best after its last sample
  const x = w.ch[0], n = Math.min(256, x.length >> 2), c = Math.round(at * w.rate), far = Math.round(w.rate * 0.05);
  let best = Infinity, hit = c;
  for (let p = Math.max(n, c - far); p < Math.min(x.length - n * 2, c + far); p++) { let s = 0; for (let i = 1; i <= n; i++) { const d = x[p - i] - x[x.length - i]; s += d * d; } if (s < best) { best = s; hit = p; } }
  return +(hit / w.rate).toFixed(6);
}

// ---- where it is heard -----------------------------------------------------------------------------------------------------------------------
function useCard() {
  const is = v => v === id, steps = Object.entries(S.doc.chapters || {}).flatMap(([c, v]) => (v.steps || (v.say ? [{say: v.say}] : [])).map((x, i) => ({c, i, x, plain: !v.steps}))).filter(o => o.x.say != null);
  const pageOf = x => Array.isArray(x.say) ? x.say[0] : x.say, textOf = x => { const p = pageOf(x); return nameOf(typeof p === 'object' && p && 'text' in p ? p.text : p, '').slice(0, 60); }, songOf = x => { const p = pageOf(x); return typeof p === 'object' ? p?.song : undefined; };
  const battles = Object.keys(S.doc.battles || {}), changed = Object.entries(S.doc.songs).filter(([k, v]) => k[0] === '@' && (v.base === id || k === id)).map(([k]) => k);
  const setBattle = (b, v) => edit(t('موسيقى المعركة', 'Music of a battle'), d => { const x = (d.battles ||= {})[b] ||= {}; if (v) x.song = id; else { delete x.song; if (b[0] === '@' && !Object.keys(x).length) delete d.battles[b]; } });
  return card(t('أين يُسمع', 'Where it is heard'),
    el('h4', {}, t('في معركة', 'In a battle')),
    el('div.row', {}, battles.map(b => tick(label('battles', b) === t('الأصل ', 'Original ') + b.slice(1) ? t('معركة القصة الأصلية ', 'Battle of the original story ') + (+b.slice(1) + 1) : label('battles', b), is(S.doc.battles[b].song), v => setBattle(b, v), 'use-battle-' + b)), !battles.length && note(t('لا معارك في الحزمة بعد.', 'The pack has no battles yet.')),
      actSelect('use-story-battle', Array.from({length: 48}, (_, i) => ['@' + i, i + 1]).filter(([b]) => !S.doc.battles?.[b]), '', b => b && setBattle(b, true), {none: t('+ معركة من القصة الأصلية…', '+ a battle of the original story…')})),
    el('h4', {}, t('في خطوة من فصل', 'In a step of a chapter')),
    steps.length ? steps.map(({c, i, x, plain}) => el('div', {}, tick(label('chapters', c) + ' · ' + (i + 1) + ': ' + textOf(x), is(songOf(x)), v => edit(t('موسيقى خطوة', 'Music of a step'), d => {
      const o = plain ? d.chapters[c] : d.chapters[c].steps[i], bil = p => typeof p === 'object' && p && 'text' in p;
      if (!Array.isArray(o.say)) o.say = bil(o.say) && Array.isArray(o.say.text) ? o.say.text : [o.say];
      const p = o.say[0];
      if (v) o.say[0] = {...(bil(p) ? p : {text: p}), song: id}; else { delete p.song; if (Object.keys(p).length === 1 && typeof p.text === 'string') o.say[0] = p.text; }
    }), `use-step-${c}-${i}`))) : note(t('لا فصول في الحزمة بعد.', 'The pack has no chapters yet.')),
    el('h4', {}, t('بدل لحن من ألحان اللعبة', "Instead of one of the game's songs")),
    el('div.row', {}, changed.map(k => el('span.chip', {}, label('songs', k) === id ? k : t('لحن اللعبة ', 'Game song ') + k.slice(1), k !== id && button('✕', () => edit(t('إعادة لحن اللعبة', "The game's song again"), d => { delete d.songs[k]; }), '', 'unreplace-' + k))),
      id[0] !== '@' && actSelect('use-instead', Array.from({length: SONGS}, (_, i) => ['@' + i, t('لحن اللعبة ', 'Game song ') + i]).filter(([k]) => !S.doc.songs[k]), '', k => k && edit(t('بدل لحن اللعبة ', "Instead of the game's song ") + k.slice(1), d => { d.songs[k] = {base: id}; }), {none: t('+ اختر لحنًا…', '+ choose a song…')})));
}

// ---- new songs ----------------------------------------------------------------------------------------------------------------------------------
const addSong = async (name, v, files) => { const n = freeId('songs', /[a-z]/i.test(name) ? name : 'song'); await edit(t('لحن جديد: ', 'A new song: ') + name, d => { (d.songs ||= {})[n] = {name, ...v}; }, {files}); go('music', n); return n; };
async function newSong() {
  await orig(0);
  const v = {name: t('لحني', 'My song'), bpm: 120, beats: 4, bars: 4, patterns: 2, ins: ['saw', 'square', 'kick', 'snare', 'hat']};
  const inp = (k, o = {}) => el('input', {value: String(v[k]), ...o, data: {act: 'new-' + k}, oninput: e => { v[k] = o.type ? +e.target.value : e.target.value; }}), rows = el('div');
  const opts = [...WAVES.map(([k, ar, en]) => [k, '★ ' + t(ar, en)]), ...instruments({from: '@0'})];
  const list = () => rows.replaceChildren(...v.ins.map((x, i) => el('div.row', {}, i + 1, actSelect('new-ins' + i, opts, x, y => { v.ins[i] = y; }), button('✕', () => { v.ins.splice(i, 1); list(); }, '', 'new-ins-remove' + i))), button('+ ' + t('مسار', 'Track'), () => { if (v.ins.length < TRACKS) v.ins.push('sine'); list(); }, '', 'new-ins-add'));
  list();
  const ok = await dialog(t('لحن جديد فارغ', 'A new empty song'), [field(t('الاسم', 'Name'), inp('name')), el('div.cols', {}, field(t('السرعة (نبضة في الدقيقة)', 'Speed (beats a minute)'), inp('bpm', {type: 'number', min: 20, max: 600})), field(t('نبضات المازورة', 'Beats per bar'), inp('beats', {type: 'number', min: 1, max: 16})), field(t('مازورات المقطع', 'Bars in a pattern'), inp('bars', {type: 'number', min: 1, max: 64})), field(t('عدد المقاطع', 'Patterns'), inp('patterns', {type: 'number', min: 1, max: 26}))), el('h4', {}, t('الآلات (★ تُصنع داخل الحزمة)', 'Instruments (★ are made inside the pack)')), rows],
    [[t('أنشئ', 'Make it'), true], [t('إلغاء', 'Cancel'), null]]);
  if (!ok) return;
  const ins = {}, files = {}, patterns = {}, L = Math.max(1, v.beats) * Math.max(1, v.bars) * BEAT;
  for (const x of new Set(v.ins)) if (WAVES.some(w => w[0] === x)) { const {wav, ...y} = simpleWave(x), f = freeFile(x, Object.keys(files)); files[f] = writeWav(wav); ins[x] = {sound: f, ...y}; }
  for (let i = 0; i < Math.max(1, Math.min(26, v.patterns)); i++) patterns[String.fromCharCode(97 + i)] = (v.ins.length ? v.ins : [0]).map((x, c) => [...(c ? [] : [['tempo', tempoOf(v.bpm)], ['mvol', 200]]), ['instr', insValue(x)], ['vol', 200], ['pan', 10], [L, -1]]);
  await addSong(v.name || 'song', {from: '@0', ...(v.beats !== 4 ? {beats: v.beats} : {}), order: [...Object.keys(patterns), ['loop', 0, 0]], ...(Object.keys(ins).length ? {instruments: ins} : {}), patterns}, files);
}
async function fromRecording() {
  const f = await pickFile('audio/*,.wav,.ogg,.mp3');
  if (f) await recording(f.name, await bytesOf(f));
}
export async function recording(name, bytes) { const w = await decode(bytes), n = freeFile(name); return addSong(name.replace(/\.[^.]*$/, ''), {file: n, volume: 1}, {[n]: writeWav(w)}); }
export async function workshop(n, key) {                     // one of the game's songs, as references until something is changed
  await orig(n);
  const v = {from: '@' + n, ...refsOf(n)};
  if (key) { await edit(t('تعديل لحن اللعبة ', "Change the game's song ") + n, d => { (d.songs ||= {})[key] = v; }); go('music', key); return key; }
  return addSong(t('من لحن اللعبة ', 'From game song ') + n, v);
}
const hearGame = n => { P = null; return hearTry({from: '@' + n}, t('لحن اللعبة ', 'Game song ') + n); };
const stop = () => button('⏹ ' + t('أوقف', 'Stop'), hush, '', 'stop');

function listPage(root) {
  const own = Object.keys(S.doc.songs || {});
  root.append(el('h1', {}, t('الموسيقى', 'Music')),
    card(t('لحن جديد', 'A new song'), el('div.row', {}, button(t('فارغ', 'Empty'), newSong, 'main', 'new-empty'), button(t('من تسجيل (WAV أو OGG أو MP3)', 'From a recording (WAV, OGG, MP3)'), fromRecording, '', 'new-recording'), el('span.note', {}, t('أو افتح لحنًا من اللعبة أدناه في الورشة.', "or open one of the game's songs below in the workshop.")))),
    card(t('ألحان الحزمة', 'Songs of the pack'), own.length ? own.map(k => el('div.row', {data: {act: 'song-' + k}}, button('▶', async () => { id = k; V = view(k); await need(S.doc.songs[k]); const s = S.doc.songs[k]; if (s.file) await hearSong({}); else { const o = song(); await hearSong({k: 0, p: o.order[0], cut: 0}); } }, '', 'hear-' + k), el('a.entry', {href: '#/music/' + encodeURIComponent(k), data: {act: 'open-' + k}}, k[0] === '@' ? t('بدل لحن اللعبة ', "Instead of the game's song ") + k.slice(1) : label('songs', k)), el('i.tag', {}, S.doc.songs[k].file ? t('تسجيل', 'recording') : S.doc.songs[k].edited_from ? t('فيه نغمات من اللعبة', "has notes of the game's") : ''))) : note(t('لا ألحان بعد.', 'No songs yet.')), stop()),
    card(t('ألحان اللعبة', "The game's songs"), note(t('اسمعها، أو افتح أيًا منها في الورشة: تبقى مساراته إشارات إلى اللعبة حتى تغيّرها.', 'Hear them, or open one in the workshop: its tracks stay pointers to the game until you change them.')),
      el('div.games', {}, Array.from({length: SONGS}, (_, n) => el('div.game', {}, el('b', {}, n), button('▶', () => hearGame(n), '', 'hear@' + n), button(t('الورشة', 'Workshop'), () => workshop(n), '', 'workshop@' + n), S.doc.songs?.['@' + n] ? el('a', {href: '#/music/@' + n}, '✎') : button(t('غيّره', 'Change it'), () => workshop(n, '@' + n), '', 'change@' + n)))), stop()));
}
async function recordingPage(root, s) {
  const file = soundFile(s.file), w = await wavOf(file), len = seconds(w), v = V.wave ||= {}, loop = Array.isArray(s.loop) ? s.loop : null, mode = s.loop === false ? 'once' : loop ? 'part' : 'all';
  const set = (x, merge) => edit(t('تكرار التسجيل', 'Loop of the recording'), d => { if (x === undefined) delete d.songs[id].loop; else d.songs[id].loop = x; }, {merge});
  const fix = (i, x) => { const l = [...(loop || [0, len])]; l[i] = +x.toFixed(4); if (l[1] - l[0] < 0.05) l[i] = i ? Math.min(len, l[0] + 0.05) : Math.max(0, l[1] - 0.05); return set(l); };
  root.append(card(t('التسجيل', 'The recording'),
    waveform(w, {view: v, act: 'rec-wave', height: 170, handles: loop ? [{at: loop[0], label: t('بداية التكرار', 'loop start'), color: '#6fbf73', set: x => fix(0, x)}, {at: loop[1], label: t('نهاية التكرار', 'loop end'), color: '#e0605e', set: x => fix(1, x)}] : []}),
    el('div.row', {}, actSelect('rec-loop', [['all', t('يتكرر كله', 'All of it, again and again')], ['part', t('يتكرر جزء منه', 'A part of it again and again')], ['once', t('مرة واحدة', 'Once')]], mode, x => set(x === 'all' ? undefined : x === 'once' ? false : v.b > v.a ? [+v.a.toFixed(4), +v.b.toFixed(4)] : [0, +len.toFixed(4)])),
      loop && [num(loop[0], x => fix(0, x), {max: len, step: 0.01, act: 'loop-a', w: 90}), '–', num(loop[1], x => fix(1, x), {max: len, step: 0.01, act: 'loop-b', w: 90}), t('ث', 's'), button(t('اسمع موضع الوصل', 'Hear the seam'), () => seam(w, loop), '', 'seam')]),
    bar(t('القوة', 'Volume'), Math.round((s.volume ?? 1) * 100), x => edit(t('قوة اللحن', 'Volume of the song'), d => { d.songs[id].volume = x / 100; }, {merge: 'recvol'}), {max: 200, act: 'rec-volume', show: x => x + '%'}),
    el('div.row', {}, button('▶ ' + t('اسمعه', 'Hear it'), () => hearSong({}), 'main', 'play-song'), stop(), el('a', {href: '#/sounds/' + encodeURIComponent(file)}, t('قصّه أو عدّله في صفحة الأصوات', 'Cut or change it on the sounds page')))));
}
let ctx = null, seamNode = null;
function seam(w, [a, b]) {                                   // the two seconds before the end, then on from the start, in the browser
  ctx ||= new AudioContext();
  ctx.resume();
  seamNode?.stop();
  const buf = ctx.createBuffer(w.ch.length, w.ch[0].length, w.rate), s = seamNode = ctx.createBufferSource();
  w.ch.forEach((x, i) => buf.copyToChannel(x, i));
  Object.assign(s, {buffer: buf, loop: true, loopStart: a, loopEnd: b});
  s.connect(ctx.destination);
  s.start(0, Math.max(a, b - 2));
  s.stop(ctx.currentTime + 4);
}
page({id: 'music', order: 60, icon: '♪', ar: 'الموسيقى', en: 'Music',
  leave() { clearTimeout(again); if (P || mine()) { hush(); play(false); } R = null; },
  async render(root, arg) {
    if (!S.doc) { root.append(note(t('اختر حزمة أولًا.', 'Choose a pack first.'))); return; }
    let s = arg && S.doc.songs?.[arg];
    if (P && P.id !== arg && id !== P.id) P = null;
    if (!s) { R = null; listPage(root); return; }
    id = arg;
    V = view(id);
    await need(s);
    root.append(el('div.row', {}, el('a', {href: '#/music', data: {act: 'all-songs'}}, '☰ ' + t('كل الألحان', 'All songs')), actSelect('song', Object.keys(S.doc.songs).map(k => [k, label('songs', k)]), id, k => go('music', k))), el('h1', {}, id[0] === '@' ? t('بدل لحن اللعبة ', "Instead of the game's song ") + id.slice(1) : label('songs', id)));
    if (s.base && !s.file && !s.patterns) { R = null; root.append(card(null, note(t('هذا اللحن هو نفسه: ', 'This song is the same as: '), el('a', {href: '#/music/' + encodeURIComponent(s.base)}, label('songs', s.base))), entryTools('songs', id, 'music'))); return; }
    if (s.file) { R = null; root.append(card(null, textField(t('الاسم', 'Name'), ['songs', id, 'name'], {bilingual: true}))); await recordingPage(root, s); root.append(useCard(), entryTools('songs', id, 'music')); return; }
    s = opened(s);
    if (!s.patterns[V.p]) { V.p = s.order.find(x => typeof x === 'string') || Object.keys(s.patterns)[0]; V.sel.clear(); }
    if (V.tr >= trackCount(s)) V.tr = 0;
    const st = before(s, V.p), box = roll(s);
    V.sel = new Set([...V.sel].filter(x => R.m.notes.some(n => n.t === x)));
    V.cursor = Math.min(V.cursor, R.len - 1);
    s.patterns[V.p].forEach((x, c) => after(events(x), {...st.st[c]}, st.all, 0));
    root.append(
      card(null, textField(t('الاسم', 'Name'), ['songs', id, 'name'], {bilingual: true}),
        el('div.row', {}, el('label', {}, t('السرعة ', 'Speed '), num(Math.round(bpmOf(st.all.tempo)), v => change(t('السرعة', 'Speed'), q => setGlobal(q, V.p, 'tempo', tempoOf(v))), {min: 3, max: 600, act: 'bpm'}), t(' نبضة في الدقيقة في هذا المقطع', ' beats a minute in this pattern'), s.patterns[V.p].some(x => build(events(x)).cmds.some(q => q.t && q.c[0].startsWith('tempo'))) && el('small.note', {}, t(' (وتتغير داخله)', ' (it changes on the way)'))), el('label', {}, t('نبضات المازورة ', 'Beats per bar '), num(s.beats || 4, v => edit(t('المازورة', 'Bars'), d => { d.songs[id].beats = v; }), {min: 1, max: 32, act: 'beats', w: 60})),
          bar(t('قوة اللحن', 'Volume'), st.all.mvol, v => change(t('قوة اللحن', 'Volume of the song'), q => setGlobal(q, V.p, 'mvol', v)), {act: 'mvol'})),
        el('div.row', {}, button('▶ ' + t('من البداية', 'From the start'), () => hearSong({k: 0, p: s.order[0], cut: 0}), 'main', 'play-song'), button('▶ ' + t('من هذا المقطع', 'From this pattern'), () => hearPattern(0), '', 'play-pattern'), button('▶ ' + t('من المؤشر', 'From the cursor'), () => hearPattern(V.cursor), '', 'play-cursor'), stop(), tick(t('كرر هذا المقطع وحده', 'Only this pattern, again and again'), V.alone, v => { V.alone = v; if (P) hearPattern(0).catch(e => toast(e.message, 'bad')); }, 'alone'))),
      orderCard(s),
      card(t('النغمات', 'Notes'), patternBar(s), trackList(s), rollTools(), box, note(t('انقر لوضع نغمة واسحب لمدها. اسحب النغمة لنقلها وطرفها لتغيير طولها. الزر الأيمن يحذفها. Shift مع السحب يحدد عدة نغمات. انقر المسطرة العليا لوضع المؤشر. المسار يعزف نغمة واحدة في كل لحظة.', 'Click to put a note, drag on for its length. Drag a note to move it, its end to stretch it. The right button deletes. Shift and drag selects several. Click the ruler for the cursor. A track plays one note at a time.'))),
      commandCard(s), await instrumentCard(s), useCard(), entryTools('songs', id, 'music'));
  }});
export const test = {build, print, explicit, orig, refsOf, events, opened, tryDoc, timeline, reorder, likeness, now: () => nowAt(), playing: () => P, view: () => V, roll: () => R, at: (q, k) => { const r = R.c.getBoundingClientRect(); return [r.left + KW + q * V.zoom - V.x, r.top + TOP + (rowOf(k) + .5) * V.rh - V.y]; }};
