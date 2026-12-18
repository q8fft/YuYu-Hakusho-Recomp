// battles.js - battles with their fighters, stage, song, conditions and rules; stages; rules for every battle; and the battles
// of the original story. Holds no game data.
import {S, t, el, page, edit, button, card, note, go, entryList, entryTools, textField, numberField, field, select, choices, label, freeId, put, at, emit, toast, check, fileList, ask, pickFile, bytesOf} from './core.js';
import {fighterSelect, stageChoices, rules, computer, set, row, tabs, thumb, pickPicture, tick} from './parts.js';
import {battle, tryBattle, play, duel} from './live.js';

let tab = 'battles';
const songs = () => choices('songs');
async function addBattle() {
  const n = await ask(t('معركة جديدة', 'A new battle'), t('الاسم', 'Name'));
  if (!n) return;
  const id = freeId('battles', /[a-z]/i.test(n) ? n : 'battle');
  await edit(t('معركة جديدة: ', 'New battle: ') + n, d => { (d.battles ||= {})[id] = {name: n, menu: true, fighter: 'select', opponent: Object.keys(d.fighters || {}).find(f => f[0] !== '@') || '@3', stage: 0}; });
  go('battles', id);
}
const stageValue = v => /^\d$/.test(v) ? +v : v;
function battleForm(id, b) {
  const p = ['battles', id], old = id[0] === '@';
  const side = (who, title) => card(title, numberField(t('الصحة % (أكثر من ١٠٠ يعني تحمّلًا أكبر)', 'Health % (over 100 means tougher)'), [...p, 'hp', who], {def: 100, min: 1, max: 500, rel: false}), numberField(t('مقياس القوة في البداية', 'Power gauge at the start'), [...p, 'power', who], {def: 0, max: 20}), numberField(t('مقياس الروح في البداية', 'Spirit gauge at the start'), [...p, 'spirit', who], {def: 0, max: 20}));
  return [card(t('المعركة', 'The battle'), textField(t('الاسم', 'Name'), [...p, 'name'], {bilingual: true}),
      !old && tick(t('تظهر في قسم المعارك الجديدة في قائمة اللعبة', 'Stands in the game menu’s section of new battles'), b.menu !== false, v => set(t('الظهور في القائمة', 'In the menu'), [...p, 'menu'], v ? undefined : false), 'menu'),
      el('div.cols', {}, field(t('المقاتل', 'Fighter'), select([['select', t('يختاره اللاعب في شاشة الاختيار', 'chosen on the select screen')], ...choices('fighters')], b.fighter ?? (old ? '' : 'select'), v => set(t('المقاتل', 'Fighter'), [...p, 'fighter'], v || undefined), {key: 'fighter', none: old ? t('كالأصل', 'as the original') : undefined})),
        field(t('الخصم', 'Opponent'), fighterSelect(b.opponent, v => set(t('الخصم', 'Opponent'), [...p, 'opponent'], v || undefined), {key: 'opponent', none: old ? t('كالأصل', 'as the original') : undefined})),
        field(t('الساحة', 'Stage'), select(stageChoices(), b.stage, v => set(t('الساحة', 'Stage'), [...p, 'stage'], v === '' ? undefined : stageValue(v)), {key: 'stage', none: old ? t('كالأصل', 'as the original') : undefined})),
        field(t('الموسيقى', 'Music'), select(songs(), b.song, v => set(t('الموسيقى', 'Music'), [...p, 'song'], v || undefined), {key: 'song', none: t('كما تختار اللعبة', 'as the game chooses')})),
        !old && field(t('اللاعبون', 'Players'), select([[1, t('لاعب ضد الحاسوب', 'one against the computer')], [2, t('لاعبان', 'two players')]], b.players ?? 1, v => set(t('اللاعبون', 'Players'), [...p, 'players'], +v === 1 ? undefined : 2), {key: 'players'})))),
    el('div.cols', {}, side('fighter', t('حال المقاتل', 'The fighter’s condition')), side('opponent', t('حال الخصم', 'The opponent’s condition'))),
    rules([...p, 'rules'], t('قواعد هذه المعركة', 'Rules of this battle')), computer([...p, 'ai'], t('لعب الحاسوب في هذه المعركة', 'Computer play in this battle'))];
}
async function addStage() {
  const n = await ask(t('ساحة جديدة', 'A new stage'), t('الاسم', 'Name'));
  if (!n) return;
  const id = freeId('stages', /[a-z]/i.test(n) ? n : 'stage');
  await edit(t('ساحة جديدة: ', 'New stage: ') + n, d => { (d.stages ||= {})[id] = {base: '@0', name: n}; });
  go('battles', 'stage:' + id);
}
function stageForm(id, s) {
  const p = ['stages', id];
  const bring = async k => { const f = await pickFile('image/*'); if (!f) return; const b = await (f.type === 'image/png' ? bytesOf(f) : toPng(f)), name = freeFile(f.name.replace(/\.\w+$/, '')); await edit(t('صورة ساحة', 'Stage picture'), d => { d.stages[id][k] = name; }, {files: {[name]: b}}); };
  const part = (k, title, hint) => field(title, row(s[k] ? thumb(s[k]) : note(t('كالأصل', 'as the original')), button(t('استورد صورة', 'Bring in a picture'), () => bring(k), '', 'bring-' + k), fileList(/\.png$/i).length > 0 && button(t('من الحزمة', 'From the pack'), async () => { const v = await pickPicture({}); if (v) set(title, [...p, k], v); }), s[k] && button('↺', () => set(title, [...p, k], undefined))), {hint});
  return [card(t('الساحة', 'The stage'), textField(t('الاسم', 'Name'), [...p, 'name'], {bilingual: true}), field(t('تنطلق من', 'Starts from'), select([['@0', t('الساحة ١', 'Arena 1')], ['@1', t('الساحة ٢', 'Arena 2')], ['@2', t('الساحة ٣', 'Arena 3')]], s.base || '@0', v => set(t('الأصل', 'Base'), [...p, 'base'], v), {key: 'sbase'})),
      part('view', t('المنظر خلف المقاتلين', 'The view behind the fighters'), t('أي حجم؛ يُضبط على مساحة اللعبة', 'Any size; it is fitted to the game’s')), part('ground', t('الأرض عند السقوط', 'The ground of a fall'), ''), part('sky', t('السماء عند القفز', 'The sky of a jump'), ''), part('image', t('الطبقة كاملة (٢٥٦ × ٥١٢)', 'The whole layer (256 x 512)'), ''),
      note(t('تُختصر الألوان آليًا إلى ما تعرضه اللعبة. وللأجزاء التي لا تضع لها صورة تُلوَّن صورة الأصل بألوان ساحتك.', 'Colours are reduced to what the game shows. Parts without a picture are the original’s in your stage’s colours.')),
      check(t('تظهر أيضًا في المعارك الحرة', 'It also comes up in free battles'), [...p, 'random']))];
}
const freeFile = n => { const b = n.toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '') || 'picture'; let k = b + '.png', i = 2; while (S.files.some(([f]) => f === S.dir + '/' + k)) k = b + '_' + i++ + '.png'; return k; };
async function toPng(file) { const m = await createImageBitmap(file), c = new OffscreenCanvas(m.width, m.height); c.getContext('2d').drawImage(m, 0, 0); return new Uint8Array(await (await c.convertToBlob({type: 'image/png'})).arrayBuffer()); }
export {freeFile, toPng};
function globalRules(list, id) {                                // "rules" of the pack: for every battle or for one
  const r = list[id];
  if (!r) return note(t('قواعد تسري في كل معركة: حالات وموارد وسلوك جديد من غير كتابة كود.', 'Rules that hold in every battle: new states, resources and behaviour without code.'));
  return [card(t('أين تسري', 'Where they hold'), textField(t('الاسم', 'Name'), ['rules', id, 'name']), field(t('المعركة', 'Battle'), select(choices('battles', {originals: false}), r.battle, v => set(t('المعركة', 'Battle'), ['rules', id, 'battle'], v || undefined), {key: 'rb', none: t('كل المعارك', 'every battle')}))), rules(['rules', id, 'rules'])];
}

page({id: 'battles', order: 40, icon: '⚔', ar: 'المعارك', en: 'Battles', async render(root, arg) {
  if (!S.doc) return root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  const m = /^(stage|rule):(.+)$/.exec(arg || '');
  if (m) tab = m[1] === 'stage' ? 'stages' : 'rules'; else if (arg) tab = 'battles';
  const bar = tabs([['battles', t('المعارك', 'Battles')], ['stages', t('الساحات', 'Stages')], ['rules', t('قواعد عامة', 'Rules for all')]], tab, v => { tab = v; go('battles'); emit('refresh'); });
  root.append(el('h1', {}, t('المعارك والساحات', 'Battles and stages')), bar);
  if (tab === 'battles') {
    const list = S.doc.battles || {}, id = list[arg] ? arg : Object.keys(list)[0], b = list[id];
    const old = async () => { const n = await ask(t('معركة من القصة الأصلية', 'A battle of the original story'), t('رقم الفصل (٠-٤٧)', 'Number of its chapter (0-47)'), '6'); if (n == null || !/^\d+$/.test(n) || +n > 47) return; const k = '@' + +n; if (!list[k]) await edit(t('تعديل معركة القصة ', 'Change the story battle ') + n, d => { (d.battles ||= {})[k] = {}; }); go('battles', k); };
    root.append(el('div.split', {}, el('div', {}, entryList('battles', id, 'battles', {add: addBattle}), button(t('تعديل معركة من القصة', 'Change a story battle'), old, 'small', 'original')),
      b ? el('div', {}, el('h2', {}, label('battles', id)), row(button('▶ ' + t('العب المعركة', 'Play the battle'), async () => { if (id[0] === '@') { const {name, ...q} = b; void name; await tryBattle({fighter: '@0', opponent: '@3', ...q}, label('battles', id)); play(); } else await battle(id); }, 'main', 'play-battle'),
        b.fighter === 'select' && button(t('تخطَّ الاختيار', 'Skip the choosing'), async () => { const {name, ...q} = b; void name; await duel(Object.keys(S.doc.fighters || {})[0] || '@0', b.opponent || '@3', q.players === 2 ? {...strip(q), idle: true} : strip(q)); }, '', 'quick-battle')), battleForm(id, b), entryTools('battles', id, 'battles')) : note(t('معركة جديدة تقف بجانب معارك اللعبة ولا تحل محل شيء.', 'A new battle stands beside the game’s own and replaces nothing.'))));
  } else if (tab === 'stages') {
    const list = S.doc.stages || {}, id = m?.[1] === 'stage' && list[m[2]] ? m[2] : Object.keys(list)[0], s = list[id];
    root.append(el('div.split', {}, named('stages', 'stage:', id, addStage), s ? el('div', {}, el('h2', {}, label('stages', id)), row(button('▶ ' + t('جرّب الساحة', 'Try the stage'), () => duel(Object.keys(S.doc.fighters || {})[0] || '@0', '@3', {stage: id}), 'main', 'try-stage')), stageForm(id, s), remove('stages', id)) : note(t('الساحة الجديدة صورة من أي حجم خلف المقاتلين.', 'A new stage is a picture of any size behind the fighters.'))));
  } else {
    const list = S.doc.rules || {}, id = m?.[1] === 'rule' && list[m[2]] ? m[2] : Object.keys(list)[0];
    const add = async () => { const n = await ask(t('مجموعة قواعد', 'A set of rules'), t('الاسم', 'Name')); if (!n) return; const k = freeId('rules', n); await edit(t('قواعد جديدة', 'New rules'), d => { (d.rules ||= {})[k] = {name: n, rules: []}; }); go('battles', 'rule:' + k); };
    root.append(el('div.split', {}, named('rules', 'rule:', id, add), el('div', {}, globalRules(list, id), list[id] && remove('rules', id))));
  }
}});
const strip = ({fighter, opponent, players, menu, ...q}) => { void fighter; void opponent; void players; void menu; return q; };
const named = (kind, pre, id, add) => el('div.entries', {}, button('+ ' + t('جديد', 'New'), add, 'main', 'new-' + kind), Object.keys(S.doc[kind] || {}).map(k => el('a.entry', {class: k === id ? 'on' : '', href: '#/battles/' + encodeURIComponent(pre + k), data: {act: kind + ':' + k}}, label(kind, k))));
const remove = (kind, id) => el('div.tools', {}, button(t('حذف', 'Delete'), async () => { await edit(t('حذف ', 'Delete ') + id, d => put(d, [kind, id], undefined)); toast(t('حُذف؛ التراجع يعيده.', 'Deleted; Undo brings it back.')); go('battles'); }, 'danger', 'delete'));
void at;
