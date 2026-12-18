// check.js - is the pack sound? What the engine says of it, files nobody uses, letters nobody has, whether anything of the
// original game has come into it, and a play through everything in it by the engine itself. Holds no game data.
import {S, t, el, page, api, button, card, note, ready, packId, label, dialog, emit, origin, full, KINDS, nameOf, ENTRY, entry, numberOf} from './core.js';
import {row} from './parts.js';
import {chainOf} from './scene.js';
import {prepare, duel, live, ticks, awake, PAD, PARTS} from './live.js';

const R = {list: null, doing: '', done: 0, of: 0, dir: null, stop: false};
const PICTURE = 10, TILES = 6, TRACK = 10;                       // percent of a picture, its shapes; notes in a row

// ---- what can be seen without playing -------------------------------------------------------------------------------------------
function strings(v, out = new Set()) { if (typeof v === 'string') out.add(v); else if (v && typeof v === 'object') { for (const [k, x] of Object.entries(v)) if (k !== 'edited_from' && k !== 'art_from') strings(x, out); } return out; }
const files = () => S.files.filter(([n]) => n.startsWith(S.dir + '/')).map(([n]) => n.slice(S.dir.length + 1));
export function unused() { const used = strings(S.doc); return files().filter(n => /\.(png|wav)$/i.test(n) && !used.has(n)); }
export function texts(doc = S.doc) {                              // [text, where] of everything the game writes
  const o = [], add = (v, at) => { if (typeof v === 'string') { if (v) o.push([v, at]); } else if (v && typeof v === 'object') for (const x of Object.values(v)) add(x, at); };
  for (const k of ['fighters', 'moves', 'battles', 'chapters']) for (const [id, e] of Object.entries(doc[k] || {})) {
    const at = [k, id];
    add(e.name, at);
    add(e.message, at);
    for (const say of [e.say, ...(e.steps || []).map(s => s.say)]) for (const p of Array.isArray(say) ? say : say == null ? [] : [say]) add(typeof p === 'object' ? p.text : p, at);
  }
  for (const [id, s] of Object.entries(doc.scenes || {})) for (const e of s.events || []) add(e.message ?? e.text, ['scenes', id]);
  return o;
}
const PAGE = {scenes: 'moves', stages: 'battles', chapters: 'story', songs: 'music', rules: 'battles'};
const link = ([k, id]) => k === 'scenes' ? Object.keys(S.doc.moves || {}).filter(m => PARTS.some(p => chainOf(S.doc, m, p).some(c => c.path?.[1] === id))).map(m => '#/moves/' + encodeURIComponent(m))[0] || '#/moves' : '#/' + (PAGE[k] || k) + '/' + encodeURIComponent(id);
const what = ([k, id]) => t(...ENTRY[k]) + ' ' + label(k, id);

// names that lead nowhere
export function lost(doc = S.doc) {
  const o = [], need = (kind, v, at) => { if (typeof v !== 'string' || !v || v[0] === '@' || v === 'select' || v === 'self' || v === 'target' || entry(kind, v)) return; o.push([at, kind, v]); };
  for (const [id, f] of Object.entries(doc.fighters || {})) { const at = ['fighters', id]; need('fighters', f.base, at); for (const m of Object.values(f.moves || {})) for (const x of Array.isArray(m) ? m.map(y => y.use) : [m]) need('moves', x, at); }
  for (const [id, m] of Object.entries(doc.moves || {})) { const at = ['moves', id]; need('moves', m.base, at); for (const k of PARTS) need('scenes', m[k], at); }
  for (const [id, s] of Object.entries(doc.scenes || {})) need('scenes', s.then, ['scenes', id]);
  for (const [id, b] of Object.entries(doc.battles || {})) { const at = ['battles', id]; need('fighters', b.fighter, at); need('fighters', b.opponent, at); need('stages', b.stage, at); need('songs', b.song, at); }
  for (const [id, c] of Object.entries(doc.chapters || {})) {
    const at = ['chapters', id], marks = (c.steps || []).map(s => s.label);
    need('fighters', c.fighter, at);
    for (const s of c.steps || []) { if ('battle' in s) s.battle ? need('battles', s.battle, at) : o.push([at, 'battles', '—']); for (const g of [s.goto, s.win, s.lose]) if (g != null && !['next', 'again', 'end', ...marks].includes(g)) o.push([at, null, g || '—']); for (const p of Array.isArray(s.say) ? s.say : []) need('songs', p.song, at); }
  }
  return o;
}
export async function look(say) {
  const self = {};                                             // whose pictures "self/..." means in a scene
  for (const [id, m] of Object.entries(S.doc.moves || {})) {
    const user = Object.entries(S.doc.fighters || {}).find(([, f]) => Object.values(f.moves || {}).flatMap(x => Array.isArray(x) ? x.map(y => y.use) : [x]).includes(id))?.[0] || (origin('moves', id) || '@0').split('/')[0];
    for (const k of PARTS) for (const {path} of chainOf(S.doc, id, k)) if (path?.[0] === 'scenes') self[path[1]] ??= numberOf(user);
  }
  const {messages} = await api('verify', {pack: packId(), self});
  S.messages = [...new Set([...S.messages.map(m => JSON.stringify(m)), ...messages.split('\n').filter(Boolean)])].map(m => JSON.parse(m));
  for (const [at, kind, v] of lost()) say('bad', what(at) + ': ' + (kind ? t(`لا ${t(...ENTRY[kind])} باسم «${v}»`, `there is no ${ENTRY[kind][1]} “${v}”`) : t(`لا علامة باسم «${v}»`, `there is no mark “${v}”`)), link(at));
  const mine = S.messages.filter(m => m.pack === packId());
  for (const m of mine) say(m.level === 'error' ? 'bad' : 'warn', t('المحرك: ', 'The engine: ') + m.text + (m.line ? t(` (سطر ${m.line})`, ` (line ${m.line})`) : ''));
  for (const f of unused()) say('warn', t(`الملف ${f} لا يستعمله شيء`, `The file ${f} is used by nothing`), '#/' + (/png$/i.test(f) ? 'art/' : 'sounds/') + encodeURIComponent(f));
  for (const [text, at] of texts()) { const r = await api('text', {text, pack: packId()}); if (r.missing) say('bad', what(at) + ': ' + t(`الحرف «${String.fromCodePoint(r.missing)}» ليس في أي خط`, `no font has the letter “${String.fromCodePoint(r.missing)}”`), link(at)); }
}

// ---- nothing of the game goes out --------------------------------------------------------------------------------------------------
const ORIG = {songs: null, words: null};
// a run of notes as what it sounds like: steps from note to note and their lengths, so another key or instrument changes nothing
function runs(events) {
  const n = [], o = [];
  for (const e of events || []) if (typeof e[0] === 'number') { if (e[1] >= 0) n.push([e[1], e[0]]); else if (n.length) n.at(-1)[1] += e[0]; }
  for (let i = 0; i + TRACK <= n.length; i++) { const w = n.slice(i, i + TRACK), low = Math.min(...w.map(x => x[1])) || 1; if (new Set(w.map(x => x[0])).size > 2) o.push(w.map((x, k) => (k ? x[0] - w[k - 1][0] : 0) + ':' + Math.round(x[1] / low * 4)).join(' ')); }
  return o;
}
async function songsOfGame() {
  if (ORIG.songs) return ORIG.songs;
  const all = new Map();
  for (let n = 0; n < 64; n++) { const s = (await api('song', {number: n})).song; if (!s) break; for (const p of Object.values(s.patterns)) for (const x of p) for (const r of runs(x)) if (!all.has(r)) all.set(r, n); }
  return ORIG.songs = all;
}
async function wordsOfGame() {
  if (ORIG.words) return ORIG.words;
  const all = new Set(), clean = s => s.replace(/\s+/g, '');
  for (let n = 0; n < 64; n++) { const s = (await api('story', {scene: n})).story; if (!s) break; for (const p of s.say) if (clean(p.text).length >= 6) all.add(clean(p.text)); }
  return ORIG.words = all;
}
export async function rights(say) {
  const r = await api('rights', {pack: packId(), files: files()});
  for (const f of r.files) {
    const from = S.doc.art_from?.[f.file];
    if (f.bytes >= 32) say('rights', t(`${f.file}: فيه ${f.bytes} بايتًا من ملف اللعبة`, `${f.file} has ${f.bytes} bytes of the game's file`));
    else if (f.percent >= PICTURE && f.tiles >= TILES) say('rights', t(`${f.file}: ${Math.round(f.percent)}٪ من الصورة رسم اللعبة الأصلية`, `${f.file}: ${Math.round(f.percent)}% of the picture is the game's own drawing`) + (from ? ` (${from})` : ''), '#/art/' + encodeURIComponent(f.file));
  }
  const songs = await songsOfGame();
  for (const [id, s] of Object.entries(S.doc.songs || {})) {
    const like = new Map();
    let all = 0;
    for (const p of Object.values(s.patterns || {})) for (const x of p) if (Array.isArray(x)) for (const q of runs(x)) { all++; if (songs.has(q)) like.set(songs.get(q), (like.get(songs.get(q)) || 0) + 1); }
    const [n, k] = [...like].sort((a, b) => b[1] - a[1])[0] || [];
    if (k && k / all > 0.02) say('rights', t(`اللحن ${label('songs', id)}: فيه نغمات متتابعة من لحن اللعبة رقم ${n}`, `The song ${label('songs', id)} has runs of notes of the game's song ${n}`), link(['songs', id]));
  }
  const words = await wordsOfGame();
  for (const [text, at] of texts()) if (words.has(text.replace(/\s+/g, ''))) say('rights', what(at) + ': ' + t('فيه كلام من قصة اللعبة كما هو', 'it holds words of the game’s story as they are'), link(at));
}

// ---- the engine plays everything -----------------------------------------------------------------------------------------------------
const pads = n => Array.from({length: Math.ceil(n / 9)}, (_, i) => [9 * i, [PAD.left, PAD.right, PAD.up, PAD.down][i * 7 % 4] | (i & 1 ? [PAD.a, PAD.b, PAD.x, PAD.y, PAD.l, PAD.r][i * 5 % 6] : 0), 0]);
const run = async (n, more) => { const r = await api('run', {ticks: n, ...more}); if (r.fault) { await api('reset'); throw Error(t('توقفت اللعبة بعطل: ', 'the game stopped with a fault: ') + r.fault); } return r; };
async function oneMove(id) {
  const o = origin('moves', id);
  if (!o) throw Error(t('لا يُعرف من أي حركة أصلية تأتي', 'it comes from no original move'));
  const f = Object.entries(S.doc.fighters || {}).find(([k, v]) => k[0] !== '@' && Object.values(v.moves || {}).includes(id))?.[0] || o.split('/')[0];
  await prepare(id, o.split('/')[1], f);
  const len = S.moves.find(m => m.id === full(id))?.length || 0;
  for (let k = 0; k < Math.min(len, 900) + 1500; k += 60) {
    await run(60);
    const s = await api('state');
    if (s.part < 0 && s.records[0].state < 0xA && s.records[1].state < 0xA || s.main !== 8) return;
  }
  throw Error(t('الحركة لا تنتهي: لم تعد المعركة إلى حالها', 'the move does not end: the battle did not go on after it'));
}
async function oneFighter(id) { for (const side of [0, 1]) { if (side) await duel('@0', id, {seen: false}); else await duel(id, '@3', {seen: false}); await run(900, {pads: pads(900)}); } }
async function oneRun(id, kind) {
  await ready();
  await awake();
  const r = await api('start', {what: full(id)});
  if (!r.ok) throw Error(t('لا يبدأ', 'it does not start'));
  for (let k = 0; k < 40; k++) {
    await run(60, {pads: Array.from({length: 6}, (_, i) => [10 * i, i & 1 ? PAD.a : 0, i & 1 ? PAD.a : 0])});
    const s = await api('state');
    if (s.main === 8 && s.sub === 2 || kind === 'chapters' && s.main === 12 && s.sub >= 6) return run(300, {pads: pads(300)});
  }
  throw Error(kind === 'battles' ? t('لم تبدأ المعركة', 'the battle did not begin') : t('لم يبدأ الفصل', 'the chapter did not begin'));
}
export async function playAll(say, tell = () => {}) {
  const mine = k => Object.keys(S.doc[k] || {}).filter(x => x[0] !== '@'), jobs = [...mine('fighters').map(x => ['fighters', x, oneFighter]), ...mine('moves').map(x => ['moves', x, oneMove]), ...mine('battles').map(x => ['battles', x, oneRun]), ...mine('chapters').map(x => ['chapters', x, oneRun])];
  for (const [i, [k, id, fn]] of jobs.entries()) {
    if (R.stop) return i;
    tell(i, jobs.length, what([k, id]));
    try { await fn(id, k); } catch (e) { say('bad', what([k, id]) + ': ' + e.message, link([k, id])); }
  }
  tell(jobs.length, jobs.length, '');
  S.trying = null;
  await ready();
  return jobs.length;
}
export async function testPack(tell) {                              // everything; [[level, text, link]]
  const list = [], say = (...x) => list.push(x);
  live.on = false;
  await ready();
  await look(say);
  await rights(say);
  const n = await playAll(say, tell);
  return {list, played: n};
}

// ---- before a pack goes out -------------------------------------------------------------------------------------------------------------
const line = ([lv, text, to]) => el('p', {class: lv === 'bad' || lv === 'rights' ? 'error' : lv}, lv === 'rights' ? '⛔ ' : lv === 'bad' ? '✖ ' : '⚠ ', text, to && [' ', el('a', {href: to, onclick: e => e.target.closest('dialog')?.close()}, t('افتحه', 'Open it'))]);
export async function beforeSharing() {                             // true: it may go out
  const bar = el('progress', {max: 1, value: 0}), name = el('p', {}, '…'), wait = dialog(t('تُختبر الحزمة', 'The pack is being tested'), [name, bar], [[t('أوقف', 'Stop'), 'stop']]), box = bar.closest('dialog');
  R.stop = false;
  wait.then(v => { if (v === 'stop') R.stop = true; });
  const {list} = await testPack((i, n, w) => { bar.max = n || 1; bar.value = i; name.textContent = w; });
  if (R.stop) return false;
  box.close();
  R.list = list;
  R.dir = S.dir;
  const held = list.filter(x => x[0] === 'rights'), bad = list.filter(x => x[0] === 'bad');
  if (held.length) { await dialog(t('لا يمكن مشاركتها هكذا', 'It cannot be shared like this'), [note(t('فيها ما هو من اللعبة الأصلية. يمكنك استعماله على جهازك، لكن لا يخرج في ملف مشاركة. أشر إلى رسم اللعبة بالاسم («@0/…») وارسم فوقه، فتبقى إضافتك وحدها في الحزمة.', 'It holds things of the original game. You can use them on this computer, but they do not go out in a file. Name the game’s picture (“@0/…”) and paint over it, then only your own part is in the pack.')), held.map(line)]); return false; }
  return !list.length || !!await dialog(bad.length ? t('فيها أخطاء', 'It has errors') : t('تنبيهات', 'Warnings'), list.map(line), [[bad.length ? t('صدّرها مع ذلك', 'Export it all the same') : t('صدّر', 'Export'), true], [t('أصلحها أولًا', 'Mend it first'), null]]);
}

page({id: 'check', order: 90, icon: '✔', ar: 'الاختبار', en: 'Test', async render(root) {
  if (!S.doc) return root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  if (R.dir !== S.dir) R.list = null;
  const bar = el('progress', {max: R.of || 1, value: R.done}), name = el('span', {data: {act: 'doing'}}, R.doing);
  const go = async () => {
    R.stop = false;
    const r = await testPack((i, n, w) => { R.done = i; R.of = n; R.doing = w; bar.max = n || 1; bar.value = i; name.textContent = w; });
    Object.assign(R, {list: r.list, played: r.played, dir: S.dir, doing: ''});
    emit('refresh');
  };
  root.append(el('h1', {}, t('اختبار الحزمة', 'Testing the pack')),
    card(nameOf(S.doc.name, S.doc.id), note(t('يلعب المحرك نفسه كل مقاتل وحركة ومعركة وفصل حتى النهاية، ويبحث عن الملفات الناقصة والحروف المفقودة وأي شيء من اللعبة الأصلية.', 'The engine itself plays every fighter, move, battle and chapter, and looks for missing files, missing letters and anything of the original game.')),
      row(button('▶ ' + t('اختبر كل شيء', 'Test everything'), go, 'main', 'test-all'), button(t('أوقف', 'Stop'), () => { R.stop = true; }, '', 'test-stop')), row(bar, name)),
    R.list && card(R.list.length ? t('ما وُجد', 'What was found') : t('كل شيء سليم', 'All is well'), el('div', {data: {act: 'findings'}}, R.list.map(line)), note(t(`جُرّب ${R.played} عنصرًا في المحرك.`, `${R.played} things were played in the engine.`))),
    card(t('ما في الحزمة', 'What the pack holds'), KINDS.filter(k => S.doc[k]).map(k => el('p', {}, t(...ENTRY[k]) + ': ' + Object.keys(S.doc[k]).length))));
}});
