// parts.js - the larger parts several pages share: pictures and their picker, rules and conditions, amounts, lists of fighters
// and moves. Holds no game data.
import {S, t, el, api, edit, put, at, field, select, button, note, dialog, choices, full, numberOf, outUrl, fileList, getFile, on, card, FIGHTERS, DIRS, CODES, codeName, origin} from './core.js';
import {hear} from './live.js';

// ---- changing by path -----------------------------------------------------------------------------------------------
export const set = (what, path, v, opt) => edit(what, d => put(d, path, v), opt);
export const row = (...x) => el('div.row', {}, x);
export const box = (key, value, fn, opt = {}) => el('input', {type: 'number', step: 'any', value: value == null ? '' : String(value), data: {key}, style: {width: '84px'}, ...opt, onchange: e => fn(e.target.value === '' ? undefined : +e.target.value)});
export const words = (key, value, fn, opt = {}) => el('input', {value: value ?? '', dir: 'auto', data: {key}, ...opt, onchange: e => fn(e.target.value || undefined)});
export const colour = (key, value, fn) => el('input', {type: 'color', value: (value || '#ffffff').toLowerCase(), data: {key}, onchange: e => fn(e.target.value.toUpperCase())});
export const tick = (text, yes, fn, key) => el('label.check', {}, el('input', {type: 'checkbox', checked: !!yes, data: {key}, onchange: e => fn(e.target.checked)}), text);
export const tabs = (list, now, fn) => el('div.tabs', {}, list.map(([id, text]) => el('button', {class: id === now ? 'on' : '', data: {act: 'tab-' + id}, onclick: () => fn(id)}, text)));

// an amount: so much more or less, so many times, or exactly
export function amount(key, v, fn, {times = true, exact = true, def = '+1'} = {}) {
  v ??= def;
  const s = String(v), kind = /^[x*]/.test(s) ? 'x' : s[0] === '=' || typeof v === 'number' ? '=' : '+', n = parseFloat(s.replace(/^[x*=]/, '')) || 0;
  const make = (k, x) => k === 'x' ? 'x' + x : k === '=' ? '=' + x : (x < 0 ? '' : '+') + x;
  return el('span.row', {}, select([['+', t('يزيد', 'add')], times && ['x', t('ضرب', 'times')], exact && ['=', t('يساوي', 'set to')]].filter(Boolean), kind, k => fn(make(k, k === 'x' && !n ? 1 : n)), {key: key + 'k'}), box(key, n, x => fn(make(kind, x ?? 0))));
}

// ---- pictures -----------------------------------------------------------------------------------------------------------
const made = new Map(), waiting = [];
let count = 0, running = false, version = 0;
on('loaded', () => version++);
async function work() {
  running = true;
  while (waiting.length) {
    const [body, done] = waiting.shift(), file = 'pic' + count++ + '.png';
    try { const r = await api('image', {...body, out: file}); done(r.ok ? {...r, url: outUrl(file)} : null); } catch { done(null); }
  }
  running = false;
}
// the picture a value names, as the engine makes it: {url, w, h, ox, oy} or null
export function picture(value, self = '@0', target = '@3', pack = S.doc?.id || '') {
  const body = {pack, value, self: numberOf(self), target: numberOf(target)}, text = JSON.stringify(body);
  const key = text + (self[0] !== '@' || /\.png/i.test(text) ? version : '');
  if (!made.has(key)) made.set(key, new Promise(done => { waiting.push([body, done]); if (!running) work(); }));
  return made.get(key);
}
export function thumb(value, self, target, cls = '') {
  const e = el('span.pic', {class: cls});
  picture(value, self, target).then(p => p ? e.append(el('img', {src: p.url, alt: ''})) : e.append('✖'));
  return e;
}
// a file of the pack as a picture value: one with numbered colours takes the fighter's
export async function fileValue(name) {
  if (S.doc.pictures?.[name]) return (await import('./art.js')).pictureValue(name);
  const b = await getFile(S.dir + '/' + name), v = new DataView(b.buffer, b.byteOffset);
  for (let p = 8; b[25] === 3 && p < b.length - 8; p += 12 + v.getUint32(p))
    if (String.fromCharCode(...b.subarray(p + 4, p + 8)) === 'PLTE') return v.getUint32(p) <= 48 ? {file: name, colors: 'fighter'} : name;
  return name;
}
const scenes = new Map();
export function scenePictures(who, move, part = 'strike') { // a scene of an original move, its pictures made: the answer of "scene"
  const key = who + '/' + move + '/' + part;
  if (!scenes.has(key)) scenes.set(key, api('scene', {who: 2 * who, target: who === 3 ? 0 : 6, move, part, out: 'sc' + who + '_' + move.replace('.', '') + '_' + part}));
  return scenes.get(key);
}
// choose a picture: one of the pack, a standing picture or one of a move of an original fighter. Answers with its value.
export function pickPicture({self = '@0', target = '@3'} = {}) {
  return new Promise(done => {
    const own = +(origin('fighters', self) || '@0').slice(1), grid = el('div.pics.pick'), bar = el('div.row');
    let who = own, move = null;
    const cell = (img, v, act) => el('button.pic', {data: {act}, onclick: async () => { const x = typeof v === 'function' ? await v() : v; done(x); grid.closest('dialog').close(); }}, img);
    async function draw() {
      bar.replaceChildren(
        select([[-1, t('صور الحزمة', 'Pictures of the pack')], ...FIGHTERS.map((f, i) => [i, t(...f)])], who, v => { who = +v; move = null; draw(); }, {key: 'pick-who'}),
        who >= 0 ? select([['', t('وقفاته', 'Standing')], ...CODES.map(c => [c, codeName(c)])], move || '', v => { move = v || null; draw(); }, {key: 'pick-move'}) : '');
      const name = who === own ? 'self' : '@' + who;
      grid.replaceChildren(note(t('لحظة…', 'One moment…')));
      if (who < 0) { const f = fileList(/\.png$/i); grid.replaceChildren(...f.length ? f.map(n => cell(thumb(n, self), () => fileValue(n), 'pic:' + n)) : [note(t('لا صور في الحزمة بعد. ارسم أو استورد في صفحة الرسوم.', 'No pictures in the pack yet: draw or bring in some on the Art page.'))]); }
      else if (!move) grid.replaceChildren(...Array.from({length: 10}, (_, i) => cell(thumb(`${name}/stance/${i}`, self, target), `${name}/stance/${i}`, 'pic:' + i)));
      else { const r = await scenePictures(who, move); grid.replaceChildren(...(r.ok ? r.objects.flatMap(o => o.frames.map(f => cell(thumb(`${name}/${move}/${o.object}/${f.frame}`, self, target), `${name}/${move}/${o.object}/${f.frame}`, `pic:${o.object}/${f.frame}`))) : [note(t('لا صور لهذه الحركة.', 'This move has no pictures.'))])); }
    }
    draw();
    dialog(t('اختر صورة', 'Choose a picture'), [bar, grid], [[t('إلغاء', 'Cancel'), null]]).then(() => done(null));
  });
}

// ---- lists ----------------------------------------------------------------------------------------------------------------
export const fighterSelect = (value, fn, opt = {}) => select(choices('fighters', opt), value, fn, opt);
export function moveSelect(value, fn, opt = {}) {              // the pack's moves, then the originals fighter by fighter
  const s = el('select', {data: opt.key ? {key: opt.key} : {}, onchange: e => fn(e.target.value)},
    opt.none != null && el('option', {value: ''}, opt.none), opt.extra?.map(([v, l]) => el('option', {value: v}, l)),
    el('optgroup', {label: t('حركات الحزم', 'Moves of the packs')}, choices('moves', {originals: false}).map(([v, l]) => el('option', {value: v}, l))),
    opt.originals !== false && FIGHTERS.map((f, i) => el('optgroup', {label: t(...f)}, CODES.filter(c => c !== 'up.x').map(c => el('option', {value: `@${i}/${c}`}, t(...f) + ' ' + codeName(c))))));
  const v = value ?? '';
  s.value = v;
  if (s.value !== v) { s.prepend(el('option', {value: v}, v ? '⚠ ' + v : '—')); s.value = v; }
  return s;
}
export function soundSelect(value, fn, {key, voices = true} = {}) {
  const v = typeof value === 'object' && value ? value.file : value;
  return el('span.row', {}, select([...fileList(/\.wav$/i).map(n => [n, n]), ...Array.from({length: 31}, (_, i) => ['@' + (i + 1), t('مؤثر اللعبة ', "The game's effect ") + (i + 1)]),
    ...(voices ? Array.from({length: 16}, (_, i) => ['voice/' + i, t('صوت المقاتل ', "The fighter's voice ") + i]) : [])], v, fn, {key, none: '—'}), v && button('♪', () => hear(v)));
}
export function newFrom(kind, what, base) {                     // which entry a new one comes from, and its name
  const s = kind === 'moves' ? moveSelect(base || '@0/down.b', () => {}) : select(choices(kind), base || '@0', () => {}), n = el('input', {data: {act: 'name'}, dir: 'auto'});
  s.dataset.act = 'base';
  return dialog(what, [field(t('اسمه', 'Its name'), n), field(t('ينطلق من', 'It starts from'), s)], [[t('أنشئ', 'Make'), () => n.value.trim() ? {name: n.value.trim(), base: s.value} : undefined], [t('إلغاء', 'Cancel'), null]]);
}
export const stageChoices = () => [[0, t('الساحة ١', 'Arena 1')], [1, t('الساحة ٢', 'Arena 2')], [2, t('الساحة ٣', 'Arena 3')], ...choices('stages', {originals: false})];

// ---- conditions --------------------------------------------------------------------------------------------------------------
const PC = {min: 0, max: 100}, G = {min: 0, max: 20};
const COND = [['hp_below', 'صحته أقل من %', 'health below %', PC, 50], ['hp_above', 'صحته أكثر من %', 'health above %', PC, 50], ['target_hp_below', 'صحة الخصم أقل من %', "opponent's health below %", PC, 50],
  ['target_hp_above', 'صحة الخصم أكثر من %', "opponent's health above %", PC, 50], ['power_above', 'مقياس القوة أكثر من', 'power gauge above', G, 10], ['power_below', 'مقياس القوة أقل من', 'power gauge below', G, 10],
  ['spirit_above', 'مقياس الروح أكثر من', 'spirit gauge above', G, 10], ['spirit_below', 'مقياس الروح أقل من', 'spirit gauge below', G, 10], ['charge_above', 'الشحن أكثر من %', 'charge above %', PC, 50],
  ['exchange_above', 'بعد التبادل رقم', 'after exchange number', {min: 0}, 3], ['every', 'كل كذا تبادل', 'every so many exchanges', {min: 1}, 2], ['chance', 'احتمال %', 'by chance, %', PC, 50],
  ['computer', 'يلعبه الحاسوب', 'the computer plays the fighter', 'bool', true], ['attacked', 'يُهاجَم الآن', 'under attack now', 'bool', true], ['side', 'الجهة (1 أو 2)', 'side (1 or 2)', {min: 1, max: 2}, 1],
  ['fighter', 'المقاتل هو', 'the fighter is', 'fighters', '@0'], ['target_fighter', 'الخصم هو', 'the opponent is', 'fighters', '@0'], ['move', 'الحركة هي', 'the move is', 'moves', 'down.b'], ['target_move', 'حركة الخصم', "the opponent's move is", 'moves', 'down.b'],
  ['stage', 'الساحة', 'the stage is', 'stages', 0], ['battle', 'المعركة', 'the battle is', 'battles', ''], ['var', 'متغير لا يقل عن', 'a variable is at least', 'var', {rage: 1}],
  ['not', 'ليس صحيحًا أن', 'it is not so that', 'not', {hp_below: 50}], ['any', 'واحد على الأقل من', 'at least one of', 'list', [{hp_below: 30}, {target_hp_below: 30}]], ['all', 'كل ما يلي', 'all of', 'list', [{hp_below: 30}]]];
function condValue(kind, path, v) {
  const key = path.join('/'), s = x => set(t('شرط', 'Condition'), path, x);
  if (kind === 'bool') return select([['1', t('نعم', 'yes')], ['0', t('لا', 'no')]], v ? '1' : '0', x => s(x === '1'), {key});
  if (kind === 'fighters') return select(choices('fighters').map(([r, l]) => [full(r), l]), v, s, {key});
  if (kind === 'moves') return select([...CODES.map(c => [c, t('الأصلية ', 'original ') + codeName(c)]), ...choices('moves', {originals: false}).map(([r, l]) => [full(r), l])], v, s, {key});
  if (kind === 'stages') return select(stageChoices(), v, x => s(/^\d$/.test(x) ? +x : x), {key});
  if (kind === 'battles') return select(choices('battles', {originals: false}).map(([r, l]) => [full(r), l]), v, s, {key, none: '—'});
  if (kind === 'var') return Object.entries(v).map(([n, x]) => [words(key + n, n, m => s(Object.fromEntries(Object.entries(v).map(([a, b]) => [a === n ? m || 'rage' : a, b])))), box(key + '#' + n, Array.isArray(x) ? x[0] : x, y => s({...v, [n]: Array.isArray(x) ? [y ?? 0, x[1]] : y ?? 0}))]);
  if (kind === 'not') return conditions(path);
  if (kind === 'list') return el('div', {}, v.map((_, i) => conditions([...path, i])), button('+', () => s([...v, {hp_below: 50}]), 'small'));
  return box(key, v, x => s(x ?? 0), kind);
}
export function conditions(path) {
  const c = at(S.doc, path) || {};
  return el('div.conds', {}, Object.entries(c).map(([k, v]) => {
    const d = COND.find(x => x[0] === k);
    const other = n => edit(t('شرط', 'Condition'), doc => put(doc, path, Object.fromEntries(Object.entries(at(doc, path)).map(([a, b]) => a === k ? [n, structuredClone(COND.find(x => x[0] === n)[4])] : [a, b]))));
    return el('div.row', {}, select(COND.filter(x => x[0] === k || !(x[0] in c)).map(x => [x[0], t(x[1], x[2])]), k, other, {key: path.join('/') + '/' + k + '?'}),
      d ? condValue(d[3], [...path, k], v) : JSON.stringify(v), button('✕', () => set(t('حذف شرط', 'Remove a condition'), [...path, k], undefined), 'danger'));
  }), button('+ ' + t('شرط', 'condition'), () => edit(t('شرط جديد', 'New condition'), doc => { const o = {...at(doc, path)}, n = COND.find(x => !(x[0] in o)); o[n[0]] = structuredClone(n[4]); put(doc, path, o); }), 'small', 'add-cond'));
}

// ---- actions -------------------------------------------------------------------------------------------------------------------
export const STATS = [['damage_taken', 'ما يناله من الضرر', 'Damage taken'], ['charge_time', 'زمن الشحن', 'Charge time'], ['fixed_power', 'القوة الثابتة', 'Fixed power'], ['alt_power', 'القوة البديلة', 'Alternative power'], ['stagger', 'الترنح', 'Stagger'], ['knockdown', 'السقوط', 'Knockdown'], ['getup', 'النهوض', 'Getting up']];
export const VALUES = [['cost', 'الثمن', 'Price'], ['power', 'القوة عند الاشتباك', 'Strength in a clash'], ['damage', 'الضرر', 'Damage'], ['stun', 'الدوار', 'Stun']];
const ACT = [['heal', 'يشفي % من الصحة', 'heals % of full health', {heal: 10}], ['hurt', 'يؤذي % من الصحة', 'hurts % of full health', {hurt: 10}], ['drain', 'يسترد % من هذه الضربة', 'takes back % of this hit', {drain: 50}],
  ['power', 'مقياس القوة', 'power gauge', {power: 4}], ['spirit', 'مقياس الروح', 'spirit gauge', {spirit: 4}], ['dealt', 'الضرر الموجَّه', 'the damage dealt', {dealt: 'x1.25', exchanges: 3}], ['taken', 'الضرر المتلقى', 'the damage taken', {taken: 'x0.8', exchanges: 3}],
  ['stat', 'صفة من الصفات', 'one of the qualities', {stat: 'charge_time', by: 'x0.8', exchanges: 3}], ['value', 'قيمة من قيم الحركات', 'a value of the moves', {value: 'damage', by: 'x1.2', exchanges: 3}], ['var', 'متغير من صنعك', 'a variable of your own', {var: {rage: '+1'}}],
  ['transform', 'يتحول إلى', 'turns into', {transform: '@18'}], ['sound', 'صوت', 'a sound', {sound: '@5'}], ['flash', 'وميض', 'a flash', {flash: '#FFFFFF', ticks: 16}], ['shake', 'اهتزاز', 'a shake', {shake: 3, ticks: 20}]];
// one action may hold several effects; each is a row of its own here
const listOf = d => (Array.isArray(d) ? d : d ? [d] : []).flatMap(a => { const m = ACT.filter(x => x[0] in a); if (m.length < 2) return [a]; const rest = Object.fromEntries(Object.entries(a).filter(([k]) => !m.some(x => x[0] === k))); return m.map(x => ({[x[0]]: a[x[0]], ...rest})); });
function actionRow(path, a, i, all) {
  const m = ACT.find(x => x[0] in a), key = path.join('/') + i, save = v => set(t('أثر القاعدة', 'What a rule does'), path, all.map((x, k) => k === i ? v : x).filter(Boolean));
  const put1 = (k, v) => { const o = {...a}; if (v === undefined || v === '') delete o[k]; else o[k] = v; return save(o); };
  const v = m && a[m[0]], lasting = m && ['dealt', 'taken', 'stat', 'value'].includes(m[0]), plus = x => typeof x === 'number' ? (x < 0 ? '' : '+') + x : x;
  const pc = () => box(key, v, x => put1(m[0], x ?? 0)), gauge = () => amount(key, plus(v), x => put1(m[0], x[0] === '=' ? x : +x), {times: false}), much = () => amount(key, plus(v), x => put1(m[0], x), {exact: false});
  const pick = list => [select(list.map(x => [x[0], t(x[1], x[2])]), v, x => put1(m[0], x), {key}), amount(key + 'by', plus(a.by), x => put1('by', x))];
  const body = !m ? [JSON.stringify(a)] : {heal: pc, hurt: pc, drain: pc, power: gauge, spirit: gauge, dealt: much, taken: much, stat: () => pick(STATS), value: () => pick(VALUES),
    var: () => Object.entries(v).map(([n, x]) => [words(key + 'n' + n, n, y => put1('var', Object.fromEntries(Object.entries(v).map(([p, q]) => [p === n ? y || 'rage' : p, q])))), amount(key + n, x, y => put1('var', {...v, [n]: y[0] === '=' ? +y.slice(1) : y}))]),
    transform: () => fighterSelect(v, x => put1('transform', x), {key}), sound: () => soundSelect(v, x => put1('sound', x || '@5'), {key}),
    flash: () => [colour(key, v, x => put1('flash', x)), box(key + 't', a.ticks ?? 16, x => put1('ticks', x)), t('لحظة', 'ticks')], shake: () => [box(key, v, x => put1('shake', x ?? 0)), box(key + 't', a.ticks ?? 20, x => put1('ticks', x)), t('لحظة', 'ticks')]}[m[0]]();
  return el('div.row', {}, select(ACT.map(x => [x[0], t(x[1], x[2])]), m?.[0], k => save({...(a.who ? {who: a.who} : {}), ...structuredClone(ACT.find(x => x[0] === k)[3])}), {key: key + '?'}), body,
    !['flash', 'shake'].includes(m?.[0]) && select([['self', t('لصاحب القاعدة', 'for its owner')], ['target', t('للخصم', 'for the opponent')]], a.who || 'self', x => put1('who', x === 'self' ? undefined : x), {key: key + 'w'}),
    lasting && [t('يدوم', 'lasts'), box(key + 'e', a.exchanges, x => put1('exchanges', x)), t('تبادلًا أو', 'exchanges or'), box(key + 's', a.seconds, x => put1('seconds', x)), t('ثانية', 'seconds')],
    button('✕', () => save(null), 'danger'));
}
const drop = (path, i) => edit(t('حذف قاعدة', 'Remove a rule'), d => { const l = at(d, path); l.splice(i, 1); if (!l.length) put(d, path, undefined); });
const ON = [['enter', 'عند دخول المعركة', 'on entering the battle'], ['exchange', 'كلما عادا إلى الوقوف', 'whenever both stand again'], ['use', 'حين تبدأ الحركة', 'when the move begins'], ['hit', 'حين تصيب الضربة', 'when a hit lands'], ['hurt', 'حين يُصاب', 'when hit'], ['win', 'عند الفوز', 'on winning'], ['down', 'حين تنفد صحته', 'when out of health']];
export function rules(path, title) {
  const list = at(S.doc, path) || [];
  return card(title || t('قواعد', 'Rules'), list.map((r, i) => el('div.rule', {}, row(select(ON.map(x => [x[0], t(x[1], x[2])]), r.on, v => set(t('متى', 'When'), [...path, i, 'on'], v), {key: path.join('/') + i + 'on'}), el('span.grow'), button('✕', () => drop(path, i), 'danger')),
    el('small', {}, t('إذا', 'if')), conditions([...path, i, 'if']), el('small', {}, t('فعندئذ', 'then')), listOf(r.do).map((a, k, all) => actionRow([...path, i, 'do'], a, k, all)),
    button('+ ' + t('أثر', 'effect'), () => set(t('أثر جديد', 'New effect'), [...path, i, 'do'], [...listOf(r.do), {heal: 10}]), 'small', 'add-act'))),
    button('+ ' + t('قاعدة', 'rule'), () => set(t('قاعدة جديدة', 'New rule'), path, [...list, {on: 'exchange', if: {hp_below: 30}, do: [{spirit: 4}]}]), '', 'add-rule'));
}
export function computer(path, title) {                        // "ai": what the computer presses
  const list = at(S.doc, path) || [], key = path.join('/');
  const one = (i, k, v) => set(t('لعب الحاسوب', 'Computer play'), [...path, i, k], v);
  const use = [['original', t('كما في اللعبة', 'as the game does')], ['none', t('لا شيء', 'nothing')], ...DIRS.flatMap(([d]) => ['a', 'b', 'x', 'y', 'l', 'r'].map(b => [d + '.' + b, codeName(d + '.' + b)]))];
  return card(title || t('لعب الحاسوب', 'Computer play'), note(t('حين يوشك الحاسوب أن يضغط تُقرأ القواعد من أعلى، وأول قاعدة تصح هي التي تُطبّق. الوزن يجعلها قرعة.', 'When the computer is about to press, the rules are read from the top and the first that holds counts. A weight makes it a draw.')),
    list.map((r, i) => el('div.rule', {}, row(select(use, r.use || 'original', v => one(i, 'use', v), {key: key + i}), t('الوزن', 'weight'), box(key + i + 'w', r.weight, v => one(i, 'weight', v)), t('مبادرة % في الثانية', 'own start, % a second'), box(key + i + 'a', r.act, v => one(i, 'act', v)), t('الشحن %', 'charge %'), box(key + i + 'c', r.charge, v => one(i, 'charge', v)),
      el('span.grow'), i > 0 && button('↑', () => edit(t('ترتيب', 'Order'), d => { const l = at(d, path); [l[i - 1], l[i]] = [l[i], l[i - 1]]; })), button('✕', () => drop(path, i), 'danger')), conditions([...path, i, 'if']))),
    button('+ ' + t('قاعدة', 'rule'), () => set(t('قاعدة لعب', 'Computer rule'), path, [...list, {if: {hp_below: 40}, use: 'down.b', act: 60}]), '', 'add-ai'));
}
