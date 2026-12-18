// fighters.js - a fighter: where he comes from, his values, colours, moves, pictures, rules, and how the computer plays him.
// Holds no game data.
import {S, t, el, page, api, edit, button, card, note, go, entryList, entryTools, textField, numberField, field, select, choices, label, origin, numberOf, freeId, at, put, entry, emit, dialog, ready, DIRS, BUTTONS, codeName, dirName, FIGHTERS, full} from './core.js';
import {thumb, pickPicture, rules, computer, fighterSelect, moveSelect, newFrom, set, row, box, colour, conditions, tabs, STATS, soundSelect} from './parts.js';
import {duel} from './live.js';

let tab = 'main';
const W = (k, ar, en) => ['a', 'b', 'x', 'y'].map((b, i) => [`weight.${k}.${i}`, `الميل إلى ${ar} + ${b.toUpperCase()}`, `Liking for ${en} + ${b.toUpperCase()}`]);
const COM = [['wait', 'الانتظار قبل الضغط', 'Wait before pressing'], ['press', 'الإقدام على الضغط', 'Readiness to press'], ['pool', 'قدر الشحن قبل الحركة', 'Charge wanted before a move'], ['low_hp', 'تُعد الصحة منخفضة تحت', 'Health counts as low below'],
  ['target.forward', 'الشحن المطلوب أمام', 'Charge wanted, forward'], ['target.down', 'الشحن المطلوب تحت', 'Charge wanted, down'], ['target.back', 'الشحن المطلوب للرد', 'Charge wanted, answering'], ...W('forward', 'أمام', 'forward'), ...W('down', 'تحت', 'down'), ...W('up', 'فوق', 'up')];

async function add() {
  const r = await newFrom('fighters', t('مقاتل جديد', 'A new fighter'));
  if (!r) return;
  const id = freeId('fighters', /[a-z]/i.test(r.name) ? r.name : 'fighter');
  await edit(t('مقاتل جديد: ', 'New fighter: ') + r.name, d => { (d.fighters ||= {})[id] = {base: r.base, name: r.name}; });
  tab = 'main';
  go('fighters', id);
}
async function change() {                                      // an original fighter himself
  const s = select(FIGHTERS.map((x, i) => ['@' + i, t(...x)]), '@0', () => {});
  const v = await dialog(t('تعديل مقاتل أصلي', 'Change an original fighter'), s, [[t('افتح', 'Open'), () => s.value], [t('إلغاء', 'Cancel'), null]]);
  if (!v) return;
  if (!S.doc.fighters?.[v]) await edit(t('تعديل ', 'Change ') + label('fighters', v), d => { (d.fighters ||= {})[v] = {}; });
  go('fighters', v);
}
function main(id, f) {
  const p = ['fighters', id], o = origin('fighters', id);
  const pic = (k, what) => field(what, row(f[k] ? thumb(f[k], id) : note(t('كما في الأصل', 'as the original')), button(t('اختر', 'Choose'), async () => { const v = await pickPicture({self: id}); if (v) set(what, [...p, k], v); }, '', k), f[k] && button('↺', () => set(what, [...p, k], undefined))));
  return [card(t('التعريف', 'Who it is'), textField(t('الاسم', 'Name'), [...p, 'name'], {bilingual: true, hint: t('يظهر داخل اللعبة حيث تكتب اللعبة اسم المقاتل', 'Shown where the game writes a fighter’s name')}),
      id[0] !== '@' && field(t('ينطلق من', 'Starts from'), fighterSelect(f.base, v => set(t('الأصل', 'Base'), [...p, 'base'], v), {key: 'base'})),
      id[0] !== '@' && field(t('الخانة في شاشة الاختيار', 'Cell on the select screen'), row(select(FIGHTERS.slice(0, 18).map((x, i) => ['@' + i, t(...x)]), f.cell || '@' + Math.min(17, +(o || '@0').slice(1)), v => set(t('الخانة', 'Cell'), [...p, 'cell'], v), {key: 'cell'}), note(t('يُختار بالزرين L و R على تلك الخانة، بآلية التبديل الموجودة في اللعبة.', 'Picked with L and R on that cell, the game’s own way of changing fighters.'))))),
    card(t('الصورة ولوحة الاسم في شاشتي الاختيار والمواجهة', 'Portrait and name plate on the select and versus screens'), note(t('تحلان في موضعيهما الأصليين في اللعبة، ولا يضاف موضع جديد.', 'They stand in the places the game has for them; no place is added.')), el('div.cols', {}, pic('portrait', t('الصورة الكبيرة', 'Portrait')), pic('plate', t('لوحة الاسم', 'Name plate'))))];
}
async function stats(id, f) {
  const p = ['fighters', id, 'stats'], b = await api('values', {who: id[0] === '@' ? numberOf(id) : numberOf(f.base)});
  return card(t('الصفات', 'Qualities'), note(t('الخط البرتقالي قيمة الأصل، والسهم يعيد القيمة إليها.', 'The orange line is the value of the base; the arrow gives it back.')), el('div.cols', {}, STATS.map(([k, ar, en]) => numberField(t(ar, en), [...p, k], {base: b.stats[k]}))));
}
async function colours(id, f) {
  const v = await api('values', {who: numberOf(id)}), p = ['fighters', id, 'palette'], of = second => [...p, ...(second ? ['second'] : [])];
  const one = (second, i) => { const path = [...of(second), String(i)], own = at(S.doc, path), what = t('لون ', 'Colour ') + i; return el('span', {class: own ? 'own' : ''}, colour('c' + second + i, v.palette[(second ? 16 : 0) + i], x => set(what, path, x)), own && button('↺', () => set(what, path, undefined), 'reset')); };
  const swap = second => select(['rgb', 'rbg', 'grb', 'gbr', 'brg', 'bgr'].map(x => [x, x.toUpperCase()]), at(S.doc, [...of(second), 'swap']) || 'rgb', x => set(t('تبديل القنوات', 'Swap channels'), [...of(second), 'swap'], x === 'rgb' ? undefined : x), {key: 'swap' + second});
  const line = second => el('div', {}, el('h4', {}, second ? t('الألوان الثانية (حين يختار الاثنان المقاتل نفسه)', 'Second colours (when both chose the same fighter)') : t('الألوان الأولى', 'First colours')), el('div.swatches', {}, Array.from({length: 15}, (_, k) => one(second, k + 1))),
    row(t('بدّل القنوات كلها', 'Swap all channels'), swap(second), button(t('ألوان الأصل', "The base's colours"), () => set(t('ألوان الأصل', "The base's colours"), of(second), second || !f.palette?.second ? undefined : {second: f.palette.second}))));
  return card(t('الألوان', 'Colours'), el('div.row', {}, Array.from({length: 6}, (_, i) => thumb('self/stance/' + i, id))), line(false), line(true));
}
function moves(id, f) {
  const o = origin('fighters', id), p = ['fighters', id, 'moves'];
  const base = c => { for (let r = f.base, seen = new Set(); r && r[0] !== '@' && !seen.has(r);) { seen.add(r); const e = entry('fighters', r); if (e?.moves?.[c] !== undefined) return e.moves[c]; r = e?.base; } return 'lr'.includes(c.at(-1)) ? null : o + '/' + c; };
  const cell = c => {
    const v = f.moves?.[c], b = base(c), many = Array.isArray(v);
    const pick = x => x === '=' ? null : set(codeName(c), [...p, c], x === '' ? undefined : x === '-' ? '' : x === '?' ? [{use: !many && v || (typeof b === 'string' && b) || '', if: {hp_below: 50}}, {use: typeof b === 'string' ? b : ''}] : x);
    return el('td', {class: v === undefined ? '' : 'own'}, moveSelect(many ? '=' : v === '' ? '-' : v, pick, {key: 'mv' + c, none: b ? t('كالأصل', 'as the base') : '—', extra: [many && ['=', t('بشروط: ', 'by conditions: ') + v.length], ['-', t('لا حركة', 'no move')], ['?', t('حسب الشروط…', 'by conditions…')]].filter(Boolean)}),
      !many && v && entry('moves', v) && el('a', {href: '#/moves/' + encodeURIComponent(v)}, '✎'));
  };
  const lists = Object.entries(f.moves || {}).filter(([, v]) => Array.isArray(v));
  return [card(t('الحركات', 'Moves'), note(t('الزران L و R بلا حركات في اللعبة الأصلية، فهما حُرّان لحركات جديدة تمامًا.', 'L and R have no moves in the original game: they are free for wholly new ones.')),
      el('div.wide', {}, el('table.moves', {dir: 'ltr'}, el('tr', {}, el('th'), BUTTONS.map(b => el('th', {}, b.toUpperCase()))), DIRS.map(([d]) => el('tr', {}, el('th', {}, dirName(d)), BUTTONS.map(b => cell(d + '.' + b)))))),
      button('+ ' + t('حركة جديدة لهذا المقاتل', 'A new move for this fighter'), async () => (await import('./moves.js')).newMove(id), 'main', 'new-move')),
    lists.map(([c, l]) => card(codeName(c) + ' — ' + t('حسب الشروط', 'by conditions'), note(t('تُستعمل أول حركة يصح شرطها؛ ومع الوزن تصير قرعة.', 'The first whose condition holds is used; with weights it is a draw.')),
      l.map((x, i) => el('div.rule', {}, row(moveSelect(x.use, v => set(codeName(c), [...p, c, i, 'use'], v), {key: 'l' + c + i, none: t('لا حركة', 'no move')}), t('الوزن', 'weight'), box('w' + c + i, x.weight, v => set(codeName(c), [...p, c, i, 'weight'], v)), el('span.grow'), button('✕', () => edit(codeName(c), d => { const q = at(d, [...p, c]); q.splice(i, 1); if (!q.length) put(d, [...p, c], undefined); }), 'danger')), conditions([...p, c, i, 'if']))),
      button('+', () => set(codeName(c), [...p, c], [...l, {use: typeof base(c) === 'string' ? base(c) : ''}]))))];
}
function stances(id, f) {
  const p = ['fighters', id, 'stance'], s = f.stance || {}, list = i => s[i] == null ? null : Array.isArray(s[i]) ? s[i] : [s[i]], name = i => t('وقفة ', 'Pose ') + i;
  const swapped = [...Object.entries(f.art || {}).map(([k, v]) => [k, v, ['art', k], '']), ...Object.entries(f.art_in || {}).flatMap(([g, l]) => Object.entries(l).map(([k, v]) => [k, v, ['art_in', g, k], g]))];
  return [card(t('سبريتات المقاتل', "Fighter's sprites"), note(t('كل سبريتات المقاتل في وقفاته وحركاته: ترى الأصل وما يحل محله، وتستبدل واحدًا أو مجموعة أو المقاتل كله بصور من جهازك وبأي دقة.', 'All of the fighter’s sprites, standing and in every move: the original beside what takes its place; replace one, several or the whole fighter with pictures from your computer, in any resolution.')), button('▦ ' + t('افتح سبريتات المقاتل', "Open the fighter's sprites"), () => go('sprites', id), 'main', 'sprites')),
    card(t('الوقفات بين الحركات', 'Standing between moves'), note(t('عشر وقفات تعرضها اللعبة بحسب حال المقاتل. ضع لكل وقفة صورة أو عدة صور متتابعة؛ وهي تعمل داخل نظام التحريك الأصلي.', 'Ten poses the game shows by the fighter’s state. Give each a picture, or several in turn; they work inside the game’s own animation.')),
      numberField(t('مدة كل صورة (٦٠ = ثانية)', 'Ticks per picture (60 = a second)'), [...p, 'every'], {def: 8, min: 1, max: 60}),
      el('div.poses', {}, Array.from({length: 10}, (_, i) => { const l = list(i); return el('div.pose', {}, el('b', {}, i), el('div.row', {}, l ? l.map((v, k) => el('span', {}, thumb(v, id), button('✕', () => { const n = l.filter((_, q) => q !== k); set(name(i), [...p, String(i)], n.length ? n.length === 1 ? n[0] : n : undefined); }, 'reset'))) : thumb(`self/stance/${i}`, id)),
        button('+', async () => { const v = await pickPicture({self: id}); if (v) set(name(i), [...p, String(i)], l ? [...l, v] : v); }, '', 'pose' + i)); }))),
    card(t('صور بديلة في الحركات الأصلية', 'Single pictures replaced in the original moves'), el('div.swapped', {}, swapped.map(([k, v, path, g]) => row(el('code', {dir: 'ltr'}, k), g && el('small.note', {}, t('في هذه الحركة فقط: ', 'only in ') + (/^[a-z0-9]+\.[abxylr]$/.test(g) ? codeName(g) : g)), thumb('self/' + k, id), t('←', '→'), thumb(v, id), button('✕', () => edit(t('صورة بديلة', 'Replaced picture'), d => { const q = d.fighters[id]; delete at(q, path.slice(0, -1))[k]; if (g && !Object.keys(q.art_in[g]).length) delete q.art_in[g]; for (const n of ['art', 'art_in']) if (q[n] && !Object.keys(q[n]).length) delete q[n]; }), 'danger')))),
      button('+ ' + t('استبدل صورة', 'Replace a picture'), async () => { const a = await pickPicture({self: id}); if (typeof a !== 'string' || !a.startsWith('self/')) return; const b = await pickPicture({self: id}); if (b) edit(t('صورة بديلة', 'Replaced picture'), d => { (d.fighters[id].art ||= {})[a.slice(5)] = b; }); }, '', 'art'), note(t('اختر أولًا صورة من حركات المقاتل، ثم الصورة التي تحل محلها.', 'First choose a picture of the fighter’s moves, then the one that takes its place.')))];
}
async function com(id, f) {
  const b = await api('values', {who: id[0] === '@' ? numberOf(id) : numberOf(f.base)}), p = ['fighters', id, 'com'], known = new Set(COM.map(x => x[0]));
  const flat = Object.entries(b.com).flatMap(([k, v]) => Array.isArray(v) ? v.map((x, i) => [k + '.' + i, x]) : [[k, v]]), one = (k, text) => numberField(text, [...p, k], {base: flat.find(x => x[0] === k)?.[1] ?? 0});
  return [computer(['fighters', id, 'ai']), card(t('الطبع في لاعب اللعبة الأصلي', 'Temper in the game’s own player'), el('div.cols', {}, COM.map(([k, ar, en]) => one(k, t(ar, en)))), el('details', {}, el('summary', {}, t('كل القيم الباقية', 'All the other values')), el('div.cols', {}, flat.filter(x => !known.has(x[0])).map(([k]) => one(k, k)))))];
}
function voices(id) {
  return card(t('الأصوات', 'Voices'), note(t('ستة عشر صوتًا تطلبها الحركات بالرقم. ضع ملفًا بدل أي منها.', 'Sixteen sounds the moves ask for by number; put a file in place of any.')), el('div.cols', {}, Array.from({length: 16}, (_, i) => field(t('صوت ', 'Voice ') + i, soundSelect(at(S.doc, ['fighters', id, 'voice', String(i)]), v => set(t('صوت ', 'Voice ') + i, ['fighters', id, 'voice', String(i)], v || undefined), {key: 'vo' + i, voices: false})))));
}
const TABS = () => [['main', t('التعريف', 'Who')], ['moves', t('الحركات', 'Moves')], ['stats', t('الصفات', 'Qualities')], ['colours', t('الألوان', 'Colours')], ['stance', t('الصور', 'Pictures')], ['rules', t('القواعد', 'Rules')], ['com', t('الحاسوب', 'Computer')], ['voice', t('الأصوات', 'Voices')]];

page({id: 'fighters', order: 10, icon: '☗', ar: 'المقاتلون', en: 'Fighters', async render(root, arg) {
  if (!S.doc) return root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  const list = S.doc.fighters || {}, id = list[arg] ? arg : Object.keys(list)[0], f = list[id], enemy = localStorage.enemy || '@3';
  if (!S.loaded) await ready(S.trying);
  const side = el('div', {}, entryList('fighters', id, 'fighters', {add, icon: x => thumb('self/stance/0', x, '@3', 'face')}), button(t('تعديل مقاتل أصلي', 'Change an original'), change, 'small', 'original'));
  if (!f) { root.append(el('h1', {}, t('المقاتلون', 'Fighters')), el('div.split', {}, side, note(t('المقاتل الجديد ينطلق من مقاتل أصلي ويصير كيانًا مستقلًا: له رقمه وقيمه وحركاته وألوانه وصوره.', 'A new fighter starts from an original one and is an entity of its own: number, values, moves, colours and pictures.')))); return; }
  const body = {main: () => main(id, f), stats: () => stats(id, f), colours: () => colours(id, f), moves: () => moves(id, f), stance: () => stances(id, f), rules: () => rules(['fighters', id, 'rules']), com: () => com(id, f), voice: () => voices(id)}[tab];
  root.append(el('h1', {}, label('fighters', id)), el('div.split', {}, side, el('div', {},
    row(button('▶ ' + t('قاتل به', 'Fight with it'), () => duel(id, enemy), 'main', 'fight'), button(t('تدرّب (خصم ساكن)', 'Practise (the other stands still)'), () => duel(id, enemy, {idle: true, full: true}), '', 'practise'), button(t('واجهه', 'Fight against it'), () => duel(enemy, id), '', 'against'), t('الخصم', 'opponent'), select(choices('fighters').filter(([v]) => v !== id), enemy, v => { localStorage.enemy = v; emit('refresh'); }, {key: 'enemy'})),
    tabs(TABS(), tab, v => { tab = v; emit('refresh'); }), await body(), entryTools('fighters', id, 'fighters'))));
}});
void full;
