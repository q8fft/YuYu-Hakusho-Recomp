// sounds.js - the sounds of a pack: their files (cut, fades, volume, pitch), a maker of effects, the game's own effects and
// the fighters' voices with what stands in their place, and sounds in the scenes of moves. Holds no game data.
import {S, t, el, page, edit, api, ready, go, card, note, button, select, field, emit, label, choices, dialog, ask, pickFile, bytesOf, getFile, fileList, toast, entry} from './core.js';
import {live, duel, hear, ticks} from './live.js';
import {decode, writeWav, seconds, peak, keep, takeOut, gain, normalise, reverse, mono, fade, speed, stretch, waveform, shape, listen} from './wav.js';
import {wavOf, freeFile, quiet} from './music.js';

const files = () => fileList(/\.wav$/i), refresh = () => emit('refresh'), V = {views: {}, who: '@0', scene: null, at: 0, sound: ''};
const actSelect = (act, ...a) => { const s = select(...a); s.dataset.act = act; s.dataset.key = act; return s; };
const num = (value, set, {min, max, step = 1, act, w = 80}) => el('input', {type: 'number', min, max, step, value: String(value), data: {act, key: act}, style: {width: w + 'px'}, onchange: e => set(Math.max(min, Math.min(max, +e.target.value || 0)))});

// ---- hearing in the game --------------------------------------------------------------------------------------------------
export async function hearFile(v) {                          // a file on a quiet screen, "@N" in a battle: other screens have no room for effects
  if (live.main !== 8 || live.fault) { if (v[0] === '@') await arena(); else { S.trying = null; await quiet(); await api('play', {}); } }
  await ready(S.trying);
  if (v[0] === '@') { await api('sound', {value: '@0', pack: S.doc.id}); await ticks(2); }   // the same number twice is heard twice
  await hear(v);
}
let there = {};
async function arena() {                                     // a still battle of the chosen fighter, without music
  await duel(V.who, V.who === '@3' ? '@0' : '@3', {idle: true, seen: false});
  there = {who: V.who, dir: S.dir, what: live.what};
  await ticks(60);
  await api('play', {});
  await ticks(4);
}
async function hearVoice(n) {                                // his voices are in the sound memory only in a battle of his
  if (there.who !== V.who || there.dir !== S.dir || there.what !== live.what || live.main !== 8 || live.fault) await arena();
  await hearFile('@' + (32 + n));
}

// ---- files -------------------------------------------------------------------------------------------------------------------
export function places(doc, name) {                          // where the pack names a file
  const o = [], walk = (v, path) => { if (v === name) o.push(path); else if (v && typeof v === 'object') for (const [k, x] of Object.entries(v)) walk(x, [...path, k]); };
  for (const k of Object.keys(doc)) if (typeof doc[k] === 'object') walk(doc[k], [k]);
  return o;
}
const renameIn = (v, a, b) => { for (const k of Object.keys(v)) if (v[k] === a) v[k] = b; else if (v[k] && typeof v[k] === 'object') renameIn(v[k], a, b); };
async function bring() {
  const l = await pickFile('audio/*,.wav,.ogg,.mp3', true), out = {};
  for (const f of l) out[freeFile(f.name, Object.keys(out))] = writeWav(await decode(await bytesOf(f)));
  if (!l.length) return;
  await edit(t('استيراد أصوات', 'Bring in sounds'), null, {files: out});
  go('sounds', Object.keys(out)[0]);
}
async function change(name, what, fn) {
  const w = await wavOf(name), v = V.views[name] || {}, r = await fn(w, v.b > v.a ? v.a : 0, v.b > v.a ? v.b : seconds(w), v.b > v.a);
  if (r === w) return;
  Object.assign(v, {a: null, b: null, to: null});
  await edit(what + ': ' + name, null, {files: {[name]: writeWav(r)}});
}
async function fileCard(name) {
  const w = await wavOf(name), v = V.views[name] ||= {}, used = places(S.doc, name), do_ = (text, act, what, fn, title) => { const b = button(text, () => change(name, what, fn), '', act); b.title = title || ''; return b; };
  const ask2 = {vol: V.vol ?? 100, speed: V.speed ?? 0, len: V.len ?? 100};
  return card(name,
    waveform(w, {view: v, act: 'file-wave', height: 150}),
    el('div.row', {}, button('▶ ' + t('في اللعبة', 'In the game'), () => hearFile(name), 'main', 'hear-file'), button('▶ ' + t('الجزء المحدد', 'The marked part'), () => listen(w, v.a || 0, v.b || seconds(w)), '', 'hear-part'), el('span.note', {}, t('اسحب على الموجة لتحديد جزء؛ ما يلي يعمل على المحدد أو على الصوت كله. الذروة ', 'Drag over the wave to mark a part; what follows works on it, or on the whole sound. Peak ') + Math.round(peak(w) * 100) + '%')),
    el('div.row', {}, do_('✂ ' + t('أبقِ المحدد فقط', 'Keep only the part'), 'trim', t('قص', 'Cut'), (x, a, b) => keep(x, a, b)), do_(t('احذف المحدد', 'Take the part out'), 'cut-out', t('حذف جزء', 'Take a part out'), (x, a, b, on) => { if (!on) throw Error(t('حدد جزءًا أولًا.', 'Mark a part first.')); return takeOut(x, a, b); }),
      do_(t('دخول متدرج', 'Fade in'), 'fade-in', t('دخول متدرج', 'Fade in'), (x, a, b, on) => fade(x, on ? a : 0, on ? b : Math.min(0.5, b / 4), false), t('يصمت ما قبله', 'What is before it falls silent')), do_(t('خروج متدرج', 'Fade out'), 'fade-out', t('خروج متدرج', 'Fade out'), (x, a, b, on) => fade(x, on ? a : Math.max(b - 0.5, b * 0.75), b, true), t('يصمت ما بعده', 'What is after it falls silent')),
      do_(t('أعلى قوة سليمة', 'Normalise'), 'normalise', t('ضبط القوة', 'Normalise'), x => normalise(x)), do_(t('اعكس', 'Reverse'), 'reverse', t('عكس', 'Reverse'), x => reverse(x)), w.ch.length > 1 && do_(t('أحادي', 'Mono'), 'mono', t('أحادي', 'Mono'), x => mono(x))),
    el('div.row', {}, t('القوة ٪', 'Volume %'), num(ask2.vol, x => { V.vol = x; }, {min: 0, max: 1000, act: 'vol'}), do_(t('طبّق', 'Apply'), 'vol-apply', t('القوة', 'Volume'), (x, a, b) => gain(x, (V.vol ?? 100) / 100, a, b)),
      t('الطبقة والسرعة معًا (أنصاف نغمة)', 'Pitch and speed together (semitones)'), num(ask2.speed, x => { V.speed = x; }, {min: -36, max: 36, step: 0.5, act: 'speed'}), do_(t('طبّق', 'Apply'), 'speed-apply', t('الطبقة والسرعة', 'Pitch and speed'), x => speed(x, 2 ** ((V.speed || 0) / 12))), do_(t('الطبقة وحدها', 'Pitch alone'), 'pitch-apply', t('الطبقة', 'Pitch'), x => { const k = 2 ** ((V.speed || 0) / 12); return k === 1 ? x : speed(stretch(x, k), k); }),
      t('المدة ٪', 'Length %'), num(ask2.len, x => { V.len = x; }, {min: 20, max: 500, act: 'len'}), do_(t('طبّق', 'Apply'), 'len-apply', t('المدة', 'Length'), x => (V.len ?? 100) === 100 ? x : stretch(x, V.len / 100))),
    used.length ? note(t('يُستعمل في: ', 'Used in: '), el('span', {dir: 'ltr'}, used.map(p => p.join(' › ')).join('، '))) : note(t('لا يستعمله شيء في الحزمة بعد.', 'Nothing in the pack uses it yet.')),
    el('div.row', {}, button(t('تسمية', 'Rename'), async () => { const x = await ask(t('اسم الصوت', 'Name of the sound'), t('الاسم', 'Name'), name.replace(/\.wav$/i, '')); if (!x) return; const n = freeFile(x); if (n === name || x.toLowerCase() + '.wav' === name) return; const b = await getFile(S.dir + '/' + name); await edit(t('تسمية ', 'Rename ') + name, d => renameIn(d, name, n), {files: {[name]: null, [n]: b}}); go('sounds', n); }, '', 'rename'),
      button(t('نسخ', 'Duplicate'), async () => { const n = freeFile(name); await edit(t('نسخ ', 'Copy ') + name, null, {files: {[n]: await getFile(S.dir + '/' + name)}}); go('sounds', n); }, '', 'duplicate'),
      recipe(name) && button(t('افتحه في صانع الأصوات', 'Open it in the sound maker'), () => { V.made = recipe(name); refresh(); }, '', 'to-maker'),
      button(t('حذف', 'Delete'), async () => { if (used.length && !await dialog(t('الصوت مستعمل', 'The sound is in use'), t('يبقى اسمه في المواضع التي تستعمله، ولن تُسمع. أتحذفه؟', 'The places that use it keep its name and fall silent. Delete it?'), [[t('احذف', 'Delete'), 1], [t('إلغاء', 'Cancel'), null]])) return; await edit(t('حذف ', 'Delete ') + name, null, {files: {[name]: null}}); go('sounds'); }, 'danger', 'delete')));
}

// ---- the sound maker -------------------------------------------------------------------------------------------------------------
const PLAIN = {wave: 'square', from: 440, to: 440, bend: 1, len: 0.4, attack: 0.005, fall: 3, noise: 0, bright: 1, brightTo: 1, wobble: 0, wobbleRate: 8, times: 1, echo: 0, volume: 0.8};
const PRESETS = {
  hit: ['ضربة', 'Hit', {wave: 'sine', from: 260, to: 55, bend: 3, len: 0.22, fall: 5, noise: 0.65, bright: 0.5, brightTo: 0.08}], heavy: ['ضربة قوية', 'Heavy hit', {wave: 'saw', from: 180, to: 30, bend: 2.5, len: 0.6, fall: 4, noise: 0.7, bright: 0.4, brightTo: 0.03, echo: 0.25}],
  beam: ['شعاع', 'Beam', {wave: 'saw', from: 1400, to: 220, bend: 1.5, len: 0.9, attack: 0.02, fall: 1.4, noise: 0.15, bright: 0.8, brightTo: 0.25, wobble: 0.08, wobbleRate: 34}], charge: ['شحن', 'Charge', {wave: 'triangle', from: 110, to: 900, bend: 0.6, len: 1.3, attack: 0.7, fall: 0.6, wobble: 0.05, wobbleRate: 22, bright: 0.5, brightTo: 1}],
  dodge: ['تفادٍ', 'Dodge', {wave: 'sine', from: 500, to: 1300, len: 0.2, attack: 0.05, fall: 3, noise: 0.85, bright: 0.12, brightTo: 0.6}], blast: ['انفجار', 'Blast', {wave: 'square', from: 90, to: 25, len: 1.4, attack: 0.002, fall: 4, noise: 0.92, bright: 0.5, brightTo: 0.02, echo: 0.35}],
  heal: ['شفاء', 'Heal', {wave: 'sine', from: 520, to: 1040, bend: 1, len: 0.9, attack: 0.02, fall: 2, times: 4, echo: 0.35}], select: ['اختيار', 'Select', {wave: 'square', from: 880, to: 1320, bend: 0.2, len: 0.1, fall: 3, bright: 0.6, brightTo: 0.4}], plain: ['نغمة', 'Plain tone', {}]};
const FIELDS = [['from', 'الطبقة في البداية', 'Pitch at the start', 20, 4000, 1, 'Hz'], ['to', 'الطبقة في النهاية', 'Pitch at the end', 20, 4000, 1, 'Hz'], ['bend', 'سرعة تغير الطبقة', 'How early it moves', 0.2, 5, 0.1, ''], ['len', 'المدة', 'Length', 0.03, 5, 0.01, 's'], ['attack', 'مدة الصعود', 'Time to rise', 0, 2, 0.001, 's'], ['fall', 'سرعة الخفوت', 'How fast it falls', 0, 10, 0.1, ''],
  ['noise', 'الخشخشة', 'Noise', 0, 1, 0.01, ''], ['bright', 'اللمعان في البداية', 'Brightness at the start', 0.01, 1, 0.01, ''], ['brightTo', 'اللمعان في النهاية', 'Brightness at the end', 0.01, 1, 0.01, ''], ['wobble', 'الاهتزاز', 'Wobble', 0, 0.5, 0.01, ''], ['wobbleRate', 'سرعة الاهتزاز', 'Wobble speed', 1, 60, 1, 'Hz'], ['times', 'التكرار', 'Times', 1, 12, 1, '×'], ['echo', 'الصدى', 'Echo', 0, 0.8, 0.01, ''], ['volume', 'القوة', 'Volume', 0.05, 1, 0.01, '']];
export function makeSound(o) {
  const p = {...PLAIN, ...o}, rate = 32000, one = p.len / p.times, tail = p.echo ? 0.6 : 0, n = Math.round((p.len + tail) * rate), x = new Float32Array(n);
  let ph = 0, low = 0, low2 = 0, seed = 12345;
  for (let i = 0; i < p.len * rate; i++) {
    const s = i / rate, u = s % one, k = s / p.len, q = u / one, f = p.from * (p.to / p.from) ** (1 - (1 - Math.min(1, p.times > 1 ? Math.floor(s / one) / Math.max(1, p.times - 1) : k)) ** p.bend) * (1 + p.wobble * Math.sin(2 * Math.PI * p.wobbleRate * s));
    ph += f / rate;
    seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF;
    const raw_ = shape(p.wave, ph) * (1 - p.noise) + (seed / 0x3FFFFFFF - 1) * p.noise, c = Math.min(1, (p.bright * (p.brightTo / p.bright) ** k) ** 1.5), a = Math.min(p.attack, one * 0.9), env = (a ? Math.min(1, u / a) : 1) * (u > a ? Math.exp(-p.fall * (u - a) / Math.max(0.01, one - a)) : 1) * Math.min(1, (1 - q) * one / 0.008);
    low += c * (raw_ - low); low2 += c * (low - low2);
    x[i] = low2 * env;
  }
  if (p.echo) for (let i = Math.round(0.11 * rate), d = i; i < n; i++) x[i] += x[i - d] * p.echo;
  return normalise({rate, ch: [x]}, p.volume);
}
const recipe = name => { try { return JSON.parse(localStorage['maker:' + S.dir + '/' + name] || 'null'); } catch { return null; } };
function makerCard() {
  const p = V.made ||= {...PLAIN, ...PRESETS.hit[2], kind: 'hit'}, box = el('div');
  let w = null;
  const show = heard => { w = makeSound(p); box.replaceChildren(waveform(w, {view: {}, act: 'maker-wave', height: 80})); if (heard) listen(w); };
  const row = ([k, ar, en, min, max, step, unit]) => { const r = el('input', {type: 'range', min, max, step, value: String(p[k]), data: {act: 'maker-' + k + '-bar'}}), b = el('input', {type: 'number', min, max, step, value: String(p[k]), data: {act: 'maker-' + k}}), set = v => { p[k] = Math.max(min, Math.min(max, +v || min)); r.value = b.value = p[k]; show(true); }; r.addEventListener('input', () => { b.value = r.value; }); r.addEventListener('change', () => set(r.value)); b.addEventListener('change', () => set(b.value)); return field(t(ar, en) + (unit ? ' (' + unit + ')' : ''), el('div.number', {}, r, b)); };
  show(false);
  return card(t('صانع الأصوات', 'Sound maker'), note(t('ابدأ بصوت جاهز ثم غيّر ما تشاء. يُسمع بعد كل تغيير.', 'Start from a ready one and change what you like. It is heard after every change.')),
    el('div.row', {}, Object.entries(PRESETS).map(([k, [ar, en, v]]) => button(t(ar, en), () => { V.made = {...PLAIN, ...v, kind: k}; listen(makeSound(V.made)); refresh(); }, k === p.kind ? 'on' : '', 'preset-' + k))),
    el('div.row', {}, t('شكل الموجة', 'Wave'), actSelect('maker-wave-kind', [['square', t('مربع', 'Square')], ['pulse', t('نبضة', 'Pulse')], ['saw', t('منشار', 'Saw')], ['triangle', t('مثلث', 'Triangle')], ['sine', t('ناعم', 'Soft')]], p.wave, v => { p.wave = v; show(true); }), button('🎲 ' + t('نوّع قليلًا', 'Vary a little'), () => { for (const [k, , , min, max, step] of FIELDS) if (!['volume', 'times', 'echo'].includes(k)) p[k] = +Math.max(min, Math.min(max, p[k] * (0.8 + Math.random() * 0.4))).toFixed(step < 0.01 ? 3 : step < 1 ? 2 : 0); listen(makeSound(p)); refresh(); }, '', 'vary')),
    el('div.cols', {}, FIELDS.map(row)), box,
    el('div.row', {}, button('▶', () => listen(w), '', 'maker-hear'), button(t('احفظه في الحزمة', 'Save it in the pack'), async () => { const x = await ask(t('صوت جديد', 'A new sound'), t('الاسم', 'Name'), p.kind || 'effect'); if (!x) return; const n = freeFile(x); await edit(t('صوت جديد: ', 'A new sound: ') + n, null, {files: {[n]: writeWav(w)}}); localStorage['maker:' + S.dir + '/' + n] = JSON.stringify(p); go('sounds', n); }, 'main', 'maker-save')));
}

// ---- the game's sounds ---------------------------------------------------------------------------------------------------------------
const fileOf = v => typeof v === 'string' ? v : v?.file;
const inPlace = (act, now, set) => actSelect(act, files().map(f => [f, f]), now ?? '', set, {none: t('— كما في اللعبة —', '— as in the game —')});
function gameCard() {
  return card(t('مؤثرات اللعبة المشتركة', "The game's common effects"), note(t('اسمع أي رقم، واختر صوتًا من الحزمة ليحل محله في اللعبة كلها.', 'Hear any number, and choose a sound of the pack to stand in its place in the whole game.')),
    el('div.games', {}, Array.from({length: 31}, (_, i) => i + 1).map(n => { const v = S.doc.sounds?.['@' + n]; return el('div.game', {}, el('b', {}, n), button('▶', () => hearFile('@' + n), '', 'hear@' + n), inPlace('replace@' + n, fileOf(v), x => edit(t('بدل المؤثر ', 'Instead of effect ') + n, d => { if (x) (d.sounds ||= {})['@' + n] = {...(typeof v === 'object' ? v : {}), file: x}; else { delete d.sounds['@' + n]; if (!Object.keys(d.sounds).length) delete d.sounds; } }))); })));
}
function voiceCard() {
  const key = V.who, own = S.doc.fighters?.[key]?.voice || {};
  const base = n => { for (let r = S.doc.fighters?.[key]?.base, i = 0; r && i < 32; i++) { const f = entry('fighters', r); if (f?.voice?.[n]) return fileOf(f.voice[n]); r = f?.base; } return null; };
  return card(t('أصوات المقاتلين', "The fighters' voices"), note(t('للمقاتل ١٦ صوتًا على الأكثر، ولبعضهم القليل. سماعها يبدأ معركة له لأنها تُحمّل معه.', 'A fighter has up to 16 sounds; some have few. To hear them a battle of his begins, as they are loaded with him.')),
    el('div.row', {}, actSelect('voice-who', choices('fighters').filter(([r]) => !r.includes(':')), key, v => { V.who = v; refresh(); })),
    el('div.games', {}, Array.from({length: 16}, (_, n) => el('div.game', {}, el('b', {}, n), button('▶', () => hearVoice(n), '', 'voice' + n), inPlace('voice-file' + n, fileOf(own[n]), x => edit(t('صوت مقاتل: ', 'Voice of a fighter: ') + label('fighters', key), d => { const f = (d.fighters ||= {})[key] ||= {}; if (x) (f.voice ||= {})[n] = x; else { delete f.voice?.[n]; if (f.voice && !Object.keys(f.voice).length) delete f.voice; if (key[0] === '@' && !Object.keys(f).length) delete d.fighters[key]; if (!Object.keys(d.fighters).length) delete d.fighters; } })), !own[n] && base(n) && el('i.tag', {}, t('من الأصل: ', 'from its base: ') + base(n))))));
}

// ---- sounds in the scenes of moves -----------------------------------------------------------------------------------------------------------
function sceneCard() {
  const list = Object.keys(S.doc.scenes || {}), id = list.includes(V.scene) ? V.scene : V.scene = list[0] ?? null, z = id && S.doc.scenes[id];
  const all = [...files().map(f => [f, f]), ...Array.from({length: 31}, (_, i) => ['@' + (i + 1), t('مؤثر اللعبة ', 'Game effect ') + (i + 1)]), ...Array.from({length: 16}, (_, i) => ['voice/' + i, t('صوت صاحب الحركة ', "The fighter's own voice ") + i])];
  const say = v => all.find(x => x[0] === fileOf(v))?.[1] || fileOf(v), can = v => !/^voice\//.test(fileOf(v) || '');
  const change_ = (what, fn) => edit(what, d => { const s = d.scenes[id]; s.events ||= []; fn(s.events); if (!s.events.length) delete s.events; });
  return card(t('أصوات في مشاهد الحركات', 'Sounds in the scenes of moves'), !z ? note(t('لا مشاهد في الحزمة بعد؛ تُصنع في صفحة الحركات.', 'The pack has no scenes yet; they are made on the page of moves.')) : [
    el('div.row', {}, t('المشهد', 'Scene'), actSelect('scene', list.map(k => [k, k]), id, v => { V.scene = v; refresh(); }), el('span.note', {}, t('مدته ', 'It lasts ') + (z.length ?? '?') + t(' لحظة (٦٠ في الثانية)', ' ticks (60 a second)'))),
    (z.events || []).map((e, i) => e.sound == null ? null : el('div.row', {}, num(e.t || 0, v => change_(t('وقت الصوت', 'Time of a sound'), l => { l[i].t = v; }), {min: 0, max: 5000, act: 'event-t' + i}), can(e.sound) ? button('▶', () => hearFile(fileOf(e.sound)), '', 'event-hear' + i) : null, el('span', {}, say(e.sound)), button('✕', () => change_(t('حذف صوت من مشهد', 'Take a sound out of a scene'), l => { l.splice(i, 1); }), '', 'event-delete' + i))),
    el('div.row', {}, t('أضف عند اللحظة', 'Add at tick'), num(V.at, v => { V.at = v; }, {min: 0, max: 5000, act: 'event-at'}), actSelect('event-sound', all, V.sound || all[0][0], v => { V.sound = v; }), button('+ ' + t('صوت', 'Sound'), () => change_(t('صوت في مشهد', 'A sound in a scene'), l => { l.push({t: V.at, sound: V.sound || all[0][0]}); l.sort((a, b) => (a.t || 0) - (b.t || 0)); }), 'main', 'event-add'))]);
}

page({id: 'sounds', order: 65, icon: '🔊', ar: 'الأصوات', en: 'Sounds', async render(root, arg) {
  if (!S.doc) { root.append(note(t('اختر حزمة أولًا.', 'Choose a pack first.'))); return; }
  const l = files();
  root.append(el('h1', {}, t('الأصوات', 'Sounds')),
    card(t('أصوات الحزمة', 'Sounds of the pack'), el('div.row', {}, button('+ ' + t('استورد (WAV أو OGG أو MP3)', 'Bring in (WAV, OGG, MP3)'), bring, 'main', 'import'), !l.length && note(t('لا أصوات بعد.', 'No sounds yet.'))),
      el('div.games', {}, l.map(f => el('div.game', {}, button('▶', () => hearFile(f), '', 'hear-' + f), el('a.entry', {class: f === arg ? 'on' : '', href: '#/sounds/' + encodeURIComponent(f), data: {act: 'file-' + f}}, f))))),
    l.includes(arg) ? await fileCard(arg) : '', makerCard(), gameCard(), voiceCard(), sceneCard());
}});
