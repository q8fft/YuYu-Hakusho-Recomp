// home.js - the pack: its name, what it holds, sharing it as one file, and the order packs are loaded in.
import {S, t, el, page, button, card, note, textField, choose, KINDS, ENTRY, go, history, edit, readPacks, ready, putFile, deleteFile, getFile, pickFile, bytesOf, download, toast, dialog, nameOf, write, parse, emit, raw, api, field, label, entry, migrate, origin, full} from './core.js';
import {zip, unzip, sha} from './zip.js';

const FILES = [/\.png$/i, /\.wav$/i, /\.json$/i, /\.txt$/i, /\.md$/i];
export async function packFiles(dir) {
  const o = {};
  for (const [n] of S.files) if (n.startsWith(dir + '/')) o[n.slice(dir.length + 1)] = await getFile(n);
  return o;
}
async function share() {
  const r = await import('./check.js').then(m => m.beforeSharing());
  if (!r) return;
  const f = await packFiles(S.dir), b = await zip(f);
  download(S.doc.id + '.yyhpack', b);
  toast(t('صُدّرت في ملف واحد، بصمتها ', 'Exported as one file, its sum ') + (await sha(b)).slice(0, 12), 'good');
}
export async function bringIn(bytes) {
  const f = await unzip(bytes), j = f['pack.json'];
  if (!j) throw Error(t('ليس ملف حزمة', 'This is no pack'));
  const d = migrate(parse(new TextDecoder().decode(j))), id = d.id;
  if (!/^[A-Za-z0-9_-]{1,60}$/.test(id || '')) throw Error(t('معرّف الحزمة غير صالح', 'The id of the pack is not valid'));
  if (S.docs[id]) { const a = await dialog(t('الحزمة موجودة', 'The pack is there already'), t('هل تستبدل الحزمة الموجودة بهذا الاسم؟', 'Put this one in its place?'), [[t('استبدل', 'Replace'), 1], [t('إلغاء', 'Cancel'), null]]); if (!a) return null; for (const [n] of S.files) if (n.startsWith(id + '/')) await deleteFile(n); }
  for (const [n, b] of Object.entries(f)) if (FILES.some(r => r.test(n)) && !n.includes('..') && n[0] !== '/') await putFile(id + '/' + n, n === 'pack.json' && d.migrated ? new TextEncoder().encode(write({...d, migrated: undefined}) + '\n') : b);
  await readPacks();
  S.loaded = false;
  await ready();
  choose(id);
  return id;
}
async function order() {
  const text = S.files.some(([n]) => n === 'packs.json') ? new TextDecoder().decode(await getFile('packs.json')) : '{}';
  return {off: [], order: [], ...parse(text)};
}
async function setOrder(o) {
  await putFile('packs.json', new TextEncoder().encode(write(o) + '\n'));
  if (!S.files.some(([n]) => n === 'packs.json')) S.files.push(['packs.json', 1]);
  S.loaded = false;
  await ready();
  emit('refresh');
}
// where every value of an entry comes from
function inheritance() {
  const rows = [];
  for (const k of ['fighters', 'moves', 'stages', 'battles']) for (const [id, v] of Object.entries(S.doc[k] || {})) {
    const chain = [];
    for (let r = id, i = 0; r && i < 32; i++) { chain.push(r); r = r[0] === '@' && i ? null : entry(k, r)?.base; }
    rows.push(el('tr', {}, el('td', {}, t(...ENTRY[k])), el('td', {}, label(k, id)), el('td', {dir: 'ltr'}, chain.join(' ← ')), el('td', {}, Object.keys(v).filter(x => x !== 'base').join(', ') || '—')));
  }
  return el('table', {}, el('tr', {}, [t('النوع', 'Kind'), t('الاسم', 'Name'), t('يرث من', 'Comes from'), t('ما يملكه هو', 'Its own values')].map(x => el('th', {}, x))), rows);
}
page({id: 'home', order: 0, icon: '▣', ar: 'الحزمة', en: 'Pack', async render(root) {
  const bring = button(t('استيراد حزمة', 'Bring in a pack'), async () => { const f = await pickFile('.yyhpack,.zip'); if (f) { const id = await bringIn(await bytesOf(f)); if (id) toast(t('استُوردت ', 'Brought in ') + id, 'good'); } }, '', 'import');
  if (!S.doc) { root.append(el('h1', {}, t('ابدأ بحزمة', 'Start with a pack')), note(t('الحزمة مجلد فيه مقاتلوك وحركاتك ومعاركك وقصصك وألحانك. اللعبة الأصلية لا تُمس.', 'A pack holds your fighters, moves, battles, stories and songs. The original game is never touched.')), bring); return; }
  const o = await order(), dirs = Object.keys(S.docs).sort((a, b) => (o.order.indexOf(a) + 1 || 99) - (o.order.indexOf(b) + 1 || 99));
  const move = (d, n) => { const l = [...dirs], i = l.indexOf(d); if (l[i + n] === undefined) return; [l[i], l[i + n]] = [l[i + n], l[i]]; return setOrder({...o, order: l}); };
  root.append(
    el('h1', {}, nameOf(S.doc.name, S.doc.id)),
    card(t('الحزمة', 'The pack'), textField(t('اسمها', 'Its name'), ['name'], {bilingual: true}), textField(t('وصفها', 'What it is'), ['about'], {rows: 2}), textField(t('صاحبها', 'Made by'), ['author']), textField(t('رخصتها', 'Licence'), ['license'], {placeholder: 'CC0-1.0'})),
    el('div.tiles', {}, KINDS.filter(k => S.doc[k]).map(k => el('a.tile', {href: '#/' + ({scenes: 'moves', stages: 'battles', chapters: 'story', songs: 'music', rules: 'battles'}[k] || k)}, el('b', {}, Object.keys(S.doc[k]).length), t(...ENTRY[k])))),
    card(t('مشاركة', 'Sharing'), note(t('ملف واحد فيه كل شيء صنعته. تُختبر الحزمة قبل تصديرها. لا يحمل شيئًا من اللعبة الأصلية.', 'One file with everything you made. The pack is tested before it goes out. Nothing of the original game is in it.')),
      el('div.row', {}, button(t('تصدير في ملف واحد', 'Export as one file'), share, 'main', 'export'), bring,
        button(t('حذف الحزمة', 'Delete the pack'), async () => { if (!await dialog(t('حذف الحزمة؟', 'Delete the pack?'), t('تنتقل ملفاتها إلى مجلد ‎.deleted بجوار الحزم.', 'Its files go to the folder .deleted beside the packs.'), [[t('احذف', 'Delete'), 1], [t('إلغاء', 'Cancel'), null]])) return; const d = S.dir; for (const [n] of S.files.slice()) if (n.startsWith(d + '/')) await deleteFile(n); delete S.history[d]; S.dir = null; await readPacks(); S.loaded = false; await ready(); emit('change'); }, 'danger', 'delete-pack'))),
    card(t('الحزم المثبتة وترتيبها', 'Packs and their order'), note(t('حين تغيّر حزمتان القيمة نفسها تغلب الأخيرة، وينبّهك المحرك إلى ذلك.', 'When two packs set the same value the last one counts, and the engine warns about it.')),
      dirs.map(d => el('div.row', {}, el('label.check', {}, el('input', {type: 'checkbox', checked: !o.off.includes(d), onchange: e => setOrder({...o, off: e.target.checked ? o.off.filter(x => x !== d) : [...o.off, d]})}), nameOf(S.docs[d].name, d)), button('↑', () => move(d, -1)), button('↓', () => move(d, 1)), d !== S.dir && button(t('افتح', 'Open'), () => choose(d)))),
      Object.entries(S.broken || {}).map(([d, m]) => el('p.error', {}, d + ': ' + m))),
    card(t('من أين تأتي كل قيمة', 'Where every value comes from'), inheritance()));
}});
