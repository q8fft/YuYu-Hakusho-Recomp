// main.js - the frame around the pages: the pack, the history, the messages, the languages. Holds no game data.
import {S, t, el, on, emit, pages, route, go, lang, setLang, readPacks, choose, step, history, button, select, ready, toast, nameOf, ask, dialog, putFile, write, note, raw} from './core.js';
import {mount, live} from './live.js';

const PAGES = ['home', 'fighters', 'sprites', 'moves', 'art', 'battles', 'story', 'music', 'sounds', 'inspect', 'check', 'agents', 'helper'];
const $ = id => document.getElementById(id);
let saving = false;

function top() {
  const h = history(), errors = S.messages.filter(m => m.level === 'error').length, warns = S.messages.length - errors;
  $('top').replaceChildren(
    el('b.logo', {}, t('الاستوديو', 'Studio')),
    select(Object.keys(S.docs).map(d => [d, nameOf(S.docs[d].name, d)]), S.dir, choose, {key: 'pack'}),
    button('+ ' + t('حزمة', 'Pack'), newPack, '', 'new-pack'),
    button('↶ ' + t('تراجع', 'Undo'), () => step(-1), h.at ? '' : 'off', 'undo'),
    button('↷ ' + t('إعادة', 'Redo'), () => step(1), h.at < h.list.length ? '' : 'off', 'redo'),
    button('☰', log, '', 'history'),
    el('span.saved', {}, saving ? t('يحفظ…', 'Saving…') : t('محفوظ', 'Saved')),
    el('span.grow'),
    button(errors ? '✖ ' + errors : warns ? '⚠ ' + warns : '✔', messages, errors ? 'danger' : warns ? 'warn' : 'good', 'messages'),
    el('a.help', {href: 'guide.html', target: '_blank', title: t('دليل الاستخدام', 'Guide'), data: {act: 'guide'}}, '؟'),
    button(lang === 'ar' ? 'English' : 'العربية', () => setLang(lang === 'ar' ? 'en' : 'ar'), '', 'lang'));
}
async function newPack() {
  const name = await ask(t('حزمة جديدة', 'A new pack'), t('الاسم', 'Name'));
  if (!name) return;
  let id = name.toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '') || 'pack', n = 2;
  const base = id;
  while (S.docs[id]) id = base + '_' + n++;
  await putFile(id + '/pack.json', new TextEncoder().encode(write({yyh_pack: 2, id, name}) + '\n'));
  await readPacks();
  choose(id);
  go('home');
}
function log() {
  const h = history();
  const list = el('div.log', {}, h.list.map((e, i) => el('button', {class: i < h.at ? '' : 'undone', onclick: async () => { await step(i + 1 - h.at); list.closest('dialog').close(); }}, el('time', {}, new Date(e.when).toLocaleTimeString()), e.label)).reverse(),
    el('button', {class: h.at ? '' : 'on', onclick: async () => { await step(-h.at); list.closest('dialog').close(); }}, t('كما فُتحت', 'As it was opened')));
  dialog(t('سجل التغييرات', 'History'), list, [[t('إغلاق', 'Close'), null]]);
}
function messages() {
  dialog(t('رسائل المحرك عن الحزم', 'What the engine says of the packs'), S.messages.length ? el('div.messages', {}, S.messages.map(m => el('p', {class: m.level}, el('b', {}, m.pack + (m.line ? ':' + m.line : '')), ' ', m.text))) : note(t('لا أخطاء ولا تنبيهات.', 'No errors, no warnings.')));
}
function nav() {
  const r = route();
  $('nav').replaceChildren(...pages.map(p => el('a', {href: '#/' + p.id, class: p.id === r.id ? 'on' : '', data: {act: 'page-' + p.id}}, el('i', {}, p.icon), el('span', {}, t(p.ar, p.en)))));
}
// a page is made afresh after every change; the field being used keeps the cursor, the page its place
let shown = null, turn = 0;
export async function render() {
  const mine = ++turn;
  const r = route(), p = pages.find(q => q.id === r.id) || pages[0], root = $('page'), a = document.activeElement;
  if (!p) return;
  const key = root.contains(a) ? a?.dataset?.key : null, sel = key && 'selectionStart' in a ? [a.selectionStart, a.selectionEnd] : null, at = root.scrollTop;
  document.title = t(p.ar, p.en) + ' — ' + t('الاستوديو', 'Studio');
  document.body.dataset.page = p.id;
  if (shown && shown !== p) shown.leave?.();
  const same = shown === p && root.dataset.arg === String(r.arg);
  shown = p;
  const box = el('div.page');
  try { await p.render(box, r.arg); } catch (e) { console.error(e); box.replaceChildren(note(e.message)); }
  if (mine !== turn || route().id !== r.id || route().arg !== r.arg) return;   // a later one is on its way: this one is old
  root.dataset.arg = r.arg;
  root.replaceChildren(box);
  root.scrollTop = same ? at : 0;
  if (key) { const f = root.querySelector(`[data-key="${CSS.escape(key)}"]`); f?.focus({preventScroll: true}); try { if (sel) f.setSelectionRange(...sel); } catch { /* not a text */ } }
  emit('rendered');
}
let queued = false;
const again = () => { if (queued) return; queued = true; queueMicrotask(async () => { queued = false; top(); nav(); await render(); }); };

addEventListener('hashchange', again);
addEventListener('keydown', e => {
  if (!(e.ctrlKey || e.metaKey) || e.target.closest('input, textarea')) return;
  if (e.code === 'KeyZ') { e.preventDefault(); step(e.shiftKey ? 1 : -1); }
  if (e.code === 'KeyY') { e.preventDefault(); step(1); }
});
on('route', again);
on('lang', again);
on('refresh', again);
on('saving', v => { saving = v; top(); });
on('loaded', top);
let sync = 0;
on('change', ({quiet} = {}) => {                             // the engine follows what is on the screen
  again();
  clearTimeout(sync);
  if (!quiet) sync = setTimeout(() => ready(S.trying).catch(e => toast(e.message, 'bad')), 350);
});

setLang(lang);
mount($('side'));
for (const p of PAGES) await import(`./${p}.js`).catch(e => console.error(p, e));      // one that is missing or broken is left out
// pages of your own: studio/extensions/list.json names them
try { for (const f of await (await fetch('extensions/list.json')).json()) await import('../extensions/' + f).catch(e => toast(f + ': ' + e.message, 'bad')); } catch { /* none */ }
await readPacks();
await ready().catch(e => toast(e.message, 'bad'));
again();
Object.assign(window, {studio: {S, live, raw, go, step, ready, render}});
document.body.dataset.ready = 1;
const test = new URLSearchParams(location.search).get('test');       // tools/studio_check.py
if (/^\w+$/.test(test || '')) import(`../test/${test}.js`).catch(e => putFile(test + '.json', new TextEncoder().encode(JSON.stringify({error: 'the test does not start: ' + e.message, found: [], clicks: 0, log: []}))));
