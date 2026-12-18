// story.js - chapters: what is said over which picture, which battle follows, where it goes on; the scenes of the original story
// opened as text in the game's own letters; and letters of the pack's own. Holds no game data.
import {S, t, el, page, api, edit, button, card, note, go, entryList, entryTools, textField, field, select, choices, label, freeId, put, emit, ask, packId, pickFile, bytesOf, fileList, full, ready} from './core.js';
import {set, row, box, words, tabs, soundSelect, tick} from './parts.js';
import {chapter, play, live, awake} from './live.js';
import {gameFont, LETTERS} from './font.js';
import {freeFile} from './battles.js';

let tab = 'own', shown = 0;
const ORIGINAL = 59, EDITABLE = 48;                             // scenes of the game; those that are chapters of its story

// plays a chapter from any of its steps
const whole = s => ({...s, ...(s.battle ? {battle: full(s.battle)} : {})});
async function playFrom(id, i) {
  const c = S.doc.chapters[id];
  S.trying = {yyh_pack: 2, id: 'preview', name: 'preview', order: 9999, chapters: {now: {name: 'Preview', fighter: c.fighter ? full(c.fighter) : '@0', steps: [...c.steps.slice(i), {end: true}].map(s => fileless(whole(s)))}}};
  await begin(label('chapters', id));
}
// sounds and songs named without a pack would be looked for in the preview's: the pack's own are named in full
const fileless = s => Array.isArray(s.say) ? {...s, say: s.say.map(p => typeof p === 'object' ? {...p, ...(p.song && p.song[0] !== '@' ? {song: full(p.song)} : {}), ...(p.sound && typeof p.sound === 'string' && !/^@|^voice/.test(p.sound) ? {sound: undefined} : {})} : p)} : s;
async function begin(title) {
  await ready(S.trying);
  live.on = false;
  await awake();
  if (!(await api('start', {what: 'preview:now'})).ok) throw Error(t('لا يمكن تشغيله؛ راجع رسائل الحزمة.', 'It cannot be started; see the messages of the pack.'));
  live.what = title;
  play();
}

// ---- pages of text -------------------------------------------------------------------------------------------------------------
const pageOf = p => typeof p === 'string' ? {text: p} : p;
const slim = p => Object.keys(p).length === 1 && 'text' in p ? p.text : p;
function measure(text) {                                          // how the game breaks it, and letters nobody has
  const e = el('small.measure', {}, '…');
  api('text', {text, pack: packId()}).then(r => {
    const n = r.lines.length, miss = r.missing ? String.fromCodePoint(r.missing) : '';
    e.textContent = t(`${n} سطر`, `${n} line${n === 1 ? '' : 's'}`) + (n > 4 ? t(' — أكثر من أربعة: يكملها في نافذة تالية', ' — more than four: it goes on in a next window') : '') + (miss ? t(` — الحرف «${miss}» غير موجود؛ أضفه في تبويب الحروف`, ` — the letter “${miss}” is in no font; add it under Letters`) : '');
    e.classList.toggle('error', !!miss);
  });
  return e;
}
function pages(path, say) {
  const list = (Array.isArray(say) ? say : [say ?? '']).map(pageOf), what = t('نص', 'Text');
  const save = (l, merge) => edit(what, d => put(d, path, l.map(slim)), merge ? {merge} : {});
  const one = (i, k, v) => save(list.map((p, j) => j === i ? Object.fromEntries(Object.entries({...p, [k]: v}).filter(([, x]) => x !== undefined)) : p), path.join('/') + i + k);
  const open = k => list.some(p => p[k] != null);
  return el('div', {}, list.map((p, i) => el('div.say', {}, el('div', {}, el('textarea.written', {value: p.text || '', rows: 4, dir: 'auto', data: {key: path.join('/') + i, act: 'say' + i}, onchange: e => one(i, 'text', e.target.value)}), measure(p.text || '')),
      el('details', {open: ['sound', 'song', 'before', 'speed'].some(open)}, el('summary', {}, t('التوقيت والصوت', 'Timing and sound')), row(t('يبقى بعد كتابته (٦٠ = ثانية)', 'stays after writing (60 = a second)'), box('tk' + path + i, p.ticks, v => one(i, 'ticks', v)), t('بطء الكتابة', 'slowness of writing'), box('sp' + path + i, p.speed, v => one(i, 'speed', v)), t('صمت قبله', 'silence before'), box('bf' + path + i, p.before, v => one(i, 'before', v))),
        row(t('صوت', 'sound'), soundSelect(p.sound, v => one(i, 'sound', v || undefined), {key: 'sd' + path + i, voices: false}), t('لحن', 'song'), select(choices('songs'), p.song, v => one(i, 'song', v || undefined), {key: 'sg' + path + i, none: '—'}))),
      el('div.row', {}, i > 0 && button('↑', () => { const l = [...list]; [l[i - 1], l[i]] = [l[i], l[i - 1]]; return save(l); }), button('✕', () => save(list.filter((_, j) => j !== i)), 'danger')))),
    button('+ ' + t('صفحة نص', 'page of text'), () => save([...list, {text: ''}]), 'small', 'add-page'));
}

// ---- a chapter --------------------------------------------------------------------------------------------------------------------
const KIND = () => [['say', t('كلام فوق مشهد', 'Words over a scene')], ['battle', t('معركة', 'A battle')], ['original', t('مشهد أصلي كما هو', 'An original scene as it is')], ['goto', t('اذهب إلى علامة', 'Go to a mark')], ['end', t('النهاية', 'The end')]];
const kindOf = s => KIND().find(([k]) => k in s)?.[0] || 'label';
const NEW = {say: () => ({say: [''], scene: 1}), battle: () => ({battle: Object.keys(S.doc.battles || {}).find(b => b[0] !== '@') || '', win: 'next', lose: 'again'}), original: () => ({original: 1}), goto: () => ({goto: ''}), end: () => ({end: true})};
function scenePick(key, v, fn) { return el('span.row', {}, box(key, v, n => fn(Math.max(0, Math.min(EDITABLE - 1, Math.round(n || 0)))), {min: 0, max: EDITABLE - 1}), button(t('شاهده', 'See it'), () => playOriginal(v ?? 1), 'small')); }
async function playOriginal(n) {
  S.trying = {yyh_pack: 2, id: 'preview', name: 'preview', order: 9999, chapters: {now: {name: 'Preview', steps: [{original: n}, {end: true}]}}};
  await begin(t('مشهد القصة ', 'Story scene ') + n);
}
function chapterForm(id, c) {
  const p = ['chapters', id], steps = c.steps || [], marks = steps.map(s => s.label).filter(Boolean), where = [['next', t('الخطوة التالية', 'the next step')], ['again', t('أعد المعركة', 'the battle again')], ['end', t('نهاية الفصل', 'the end of the chapter')], ...marks.map(m => [m, m])];
  const change = (what, fn) => edit(what, d => fn(d.chapters[id].steps ||= [])), one = (i, k, v) => change(t('خطوة', 'Step'), l => { if (v === undefined) delete l[i][k]; else l[i][k] = v; });
  const body = (s, i) => ({say: () => [row(t('فوق صورة المشهد رقم', 'over the picture of scene'), scenePick('sc' + i, s.scene ?? 1, v => one(i, 'scene', v))), pages([...p, 'steps', i, 'say'], s.say), row(t('لحن المشهد', 'Song of the scene'), select(choices('songs'), s.song, v => one(i, 'song', v || undefined), {key: 'ss' + i, none: t('كما في اللعبة', 'the game’s own')}))],
    battle: () => row(select(choices('battles', {originals: false}), s.battle, v => one(i, 'battle', v), {key: 'bt' + i, none: s.battle ? undefined : '—'}), t('عند الفوز', 'after a win'), select(where, s.win || 'next', v => one(i, 'win', v), {key: 'wi' + i}), t('عند الخسارة', 'after a loss'), select(where, s.lose || 'end', v => one(i, 'lose', v), {key: 'lo' + i})),
    original: () => row(t('المشهد رقم', 'scene number'), scenePick('or' + i, s.original, v => one(i, 'original', v))), goto: () => row(select(marks.map(m => [m, m]), s.goto, v => one(i, 'goto', v), {key: 'go' + i, none: '—'})), end: () => null, label: () => null})[kindOf(s)]();
  return [card(t('الفصل', 'The chapter'), textField(t('الاسم', 'Name'), [...p, 'name'], {bilingual: true}), field(t('بطله', 'Its fighter'), select([['select', t('يختاره اللاعب', 'chosen by the player')], ...choices('fighters')], c.fighter || 'select', v => set(t('البطل', 'Fighter'), [...p, 'fighter'], v === 'select' ? undefined : v), {key: 'hero'})),
      tick(t('يظهر في قسم المعارك الجديدة في قائمة اللعبة', 'Stands in the game menu’s section of new battles'), c.menu !== false, v => set(t('الظهور في القائمة', 'In the menu'), [...p, 'menu'], v ? undefined : false), 'menu')),
    steps.map((s, i) => card(null, row(el('b', {}, i + 1), select(KIND(), kindOf(s), k => change(t('نوع الخطوة', 'Kind of step'), l => { l[i] = {...(s.label ? {label: s.label} : {}), ...NEW[k]()}; }), {key: 'kd' + i}), t('علامة', 'mark'), words('lb' + i, s.label, v => one(i, 'label', v), {placeholder: t('اختياري', 'optional'), style: {width: '120px'}}), el('span.grow'), button('▶ ' + t('من هنا', 'from here'), () => playFrom(id, i), 'small', 'from' + i),
        i > 0 && button('↑', () => change(t('ترتيب الخطوات', 'Order of steps'), l => { [l[i - 1], l[i]] = [l[i], l[i - 1]]; })), button('✕', () => change(t('حذف خطوة', 'Remove a step'), l => l.splice(i, 1)), 'danger')), body(s, i))),
    row(KIND().map(([k, n]) => button('+ ' + n, () => change(t('خطوة جديدة', 'New step'), l => l.push(NEW[k]())), '', 'step-' + k)))];
}
async function addChapter() {
  const n = await ask(t('فصل جديد', 'A new chapter'), t('الاسم', 'Name'));
  if (!n) return;
  const id = freeId('chapters', /[a-z]/i.test(n) ? n : 'chapter');
  await edit(t('فصل جديد: ', 'New chapter: ') + n, d => { (d.chapters ||= {})[id] = {name: n, steps: [NEW.say(), {end: true}]}; });
  tab = 'own';
  go('story', id);
}

// ---- the original story --------------------------------------------------------------------------------------------------------------
async function library() {
  await gameFont();
  const r = (await api('story', {scene: shown})).story, own = S.doc.chapters?.['@' + shown];
  const list = el('div.scenes', {}, Array.from({length: ORIGINAL}, (_, i) => el('button', {class: (i === shown ? 'on ' : '') + (S.doc.chapters?.['@' + i] ? 'own' : ''), data: {act: 'scene' + i}, onclick: () => { shown = i; emit('refresh'); }}, i)));
  return [card(t('مشاهد القصة الأصلية', 'Scenes of the original story'), note(t('افتح أي مشهد وبدّل كلامه، أو خذ نصه إلى فصل من فصولك. لا يُحفظ في الحزمة إلا ما تبدّله.', 'Open any scene and change its words, or take its text into a chapter of yours. Only what you change goes into the pack.')), list),
    card(t('المشهد ', 'Scene ') + shown, row(shown < EDITABLE && button('▶ ' + t('شاهده', 'See it'), () => playOriginal(shown), 'main', 'see'), shown < EDITABLE && !own && button(t('بدّل كلامه', 'Change its words'), () => edit(t('تبديل كلام المشهد ', 'Change the words of scene ') + shown, d => put(d, ['chapters', '@' + shown], {say: r?.say || ['']})), '', 'edit-scene'), own && button(t('أعد كلام الأصل', 'Back to the original words'), () => edit(t('كلام الأصل', 'Original words'), d => put(d, ['chapters', '@' + shown], undefined)), 'danger', 'drop-words')),
      own ? pages(['chapters', '@' + shown, 'say'], own.say) : r ? el('div.reader', {dir: 'ltr'}, r.say.map(p => el('p.written', {}, p.text))) : note(t('لا نص في هذا المشهد.', 'This scene has no text.')))];
}

// ---- letters ----------------------------------------------------------------------------------------------------------------------------
function letters() {
  const list = S.doc.fonts || [];
  const bring = async () => { const f = await pickFile('image/png'); if (!f) return; const n = freeFile(f.name.replace(/\.\w+$/, '')), b = await bytesOf(f); await edit(t('خط جديد', 'New font'), d => { (d.fonts ||= []).push({file: n, cell: [8, 16], chars: ''}); }, {files: {[n]: b}}); };
  return [card(t('حروف الحزمة', 'Letters of the pack'), note(t('الحروف اللاتينية والعربية والأرقام موجودة. لأي حرف آخر ضع صورة PNG فيها الحروف مصفوفة في خلايا متساوية، واكتبها هنا بالترتيب نفسه.', 'Latin, Arabic and figures are there. For any other letter give a PNG with the letters in equal cells, and write them here in the same order.')),
      list.map((f, i) => el('div.rule', {}, row(select(fileList(/\.png$/i).map(x => [x, x]), f.file, v => set(t('خط', 'Font'), ['fonts', i, 'file'], v), {key: 'ff' + i}), t('الخلية', 'cell'), box('fw' + i, f.cell?.[0] ?? 8, v => set(t('خط', 'Font'), ['fonts', i, 'cell'], [v || 8, f.cell?.[1] ?? 16])), '×', box('fh' + i, f.cell?.[1] ?? 16, v => set(t('خط', 'Font'), ['fonts', i, 'cell'], [f.cell?.[0] ?? 8, v || 16])), tick(t('عرض ثابت', 'fixed width'), f.fixed, v => set(t('خط', 'Font'), ['fonts', i, 'fixed'], v || undefined), 'fx' + i), button('✕', () => edit(t('حذف خط', 'Remove a font'), d => { d.fonts.splice(i, 1); if (!d.fonts.length) delete d.fonts; }), 'danger')), words('fc' + i, f.chars, v => set(t('حروف', 'Letters'), ['fonts', i, 'chars'], v || ''), {class: 'long', placeholder: 'абвгд…'}))),
      button('+ ' + t('خط من صورة', 'a font from a picture'), bring, '', 'add-font')),
    card(t('حروف اللعبة', 'The game’s letters'), note(t('انقر حرفًا لنسخه، ثم الصقه في النص.', 'Click a letter to copy it, then paste it into a text.')), el('div.letters', {dir: 'ltr'}, LETTERS.map(([c]) => el('button.written', {onclick: () => navigator.clipboard?.writeText(String.fromCodePoint(c))}, String.fromCodePoint(c)))))];
}

page({id: 'story', order: 50, icon: '❝', ar: 'القصة', en: 'Story', async render(root, arg) {
  if (!S.doc) return root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  await gameFont();
  root.append(el('h1', {}, t('القصة والحوار', 'Story and dialogue')), tabs([['own', t('فصولك', 'Your chapters')], ['library', t('القصة الأصلية', 'The original story')], ['letters', t('الحروف', 'Letters')]], tab, v => { tab = v; emit('refresh'); }));
  if (tab === 'library') return root.append(...await library());
  if (tab === 'letters') return root.append(...letters());
  const list = S.doc.chapters || {}, own = Object.keys(list).filter(k => k[0] !== '@'), id = own.includes(arg) ? arg : own[0], c = list[id];
  if (arg?.[0] === '@') { tab = 'library'; shown = +arg.slice(1) || 0; return root.append(...await library()); }
  root.append(el('div.split', {}, entryList('chapters', id, 'story', {add: addChapter}), c ? el('div', {}, el('h2', {}, label('chapters', id)), row(button('▶ ' + t('العب الفصل', 'Play the chapter'), () => chapter(id), 'main', 'play-chapter')), chapterForm(id, c), entryTools('chapters', id, 'story')) : note(t('الفصل كلام ومشاهد ومعارك بالترتيب الذي تريده، وله تفرعات بحسب الفوز والخسارة.', 'A chapter is words, scenes and battles in the order you like, with ways that part after a win or a loss.'))));
}});
