// core.js - what every page of the studio uses: the pack being edited with its history, the engine's answers, the two
// languages and the small parts pages are made of. Holds no game data.

// ---- languages -------------------------------------------------------------------------------------------------
export let lang = localStorage.lang || (navigator.language.startsWith('ar') ? 'ar' : 'en');
export const t = (ar, en) => lang === 'ar' ? ar : en;
export function setLang(l) { lang = localStorage.lang = l; document.documentElement.lang = l; document.documentElement.dir = l === 'ar' ? 'rtl' : 'ltr'; emit('lang'); }
export const nameOf = (v, id) => !v ? id : typeof v === 'string' ? v : v[lang] || v.en || Object.values(v)[0] || id;

// ---- events ----------------------------------------------------------------------------------------------------
const hear = {};
export const on = (what, fn) => { (hear[what] ||= new Set()).add(fn); return () => hear[what].delete(fn); };
export const emit = (what, x) => { for (const fn of [...(hear[what] || [])]) fn(x); };

// ---- elements --------------------------------------------------------------------------------------------------
export function el(tag, props, ...kids) {
  const [name, ...cls] = tag.split('.');
  const e = document.createElement(name || 'div');
  if (cls.length) e.className = cls.join(' ');
  for (const [k, v] of Object.entries(props || {})) {
    if (v == null || v === false) continue;
    if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
    else if (k === 'class') e.className += ' ' + v;
    else if (k === 'style') typeof v === 'string' ? e.style.cssText = v : Object.assign(e.style, v);
    else if (k === 'data') Object.assign(e.dataset, v);
    else if (k in e && k !== 'list' && typeof v !== 'string') e[k] = v;
    else if (k === 'value') e.value = v;
    else e.setAttribute(k, v === true ? '' : v);
  }
  e.append(...kids.flat(9).filter(x => x != null && x !== false));
  return e;
}
export function toast(text, kind = 'info', ms = 4500) {
  const e = el('div.toast', {class: kind}, text);
  document.getElementById('toasts').append(e);
  setTimeout(() => e.remove(), ms);
}
export function dialog(title, body, buttons) {           // resolves with the value of the button, null when closed
  return new Promise(done => {
    const over = () => { d.remove(); done(d.answer ?? null); }, d = el('dialog', {onclose: over},
      el('h2', {}, title), el('div.body', {}, body),
      el('footer', {}, (buttons || [[t('حسنًا', 'OK'), true]]).map(([label, v], i) =>
        el('button', {class: i ? '' : 'main', data: {act: 'dialog' + i}, onclick: () => { d.answer = typeof v === 'function' ? v() : v; if (d.answer !== undefined) { d.close(); over(); } }}, label))));
    document.body.append(d);
    d.showModal();
  });
}
export const ask = (title, label, value = '') => {
  const i = el('input', {value, data: {act: 'ask'}});
  i.addEventListener('keydown', e => { if (e.key === 'Enter') { e.preventDefault(); i.closest('dialog').querySelector('footer button').click(); } });
  return dialog(title, el('label.field', {}, el('span', {}, label), i), [[t('حسنًا', 'OK'), () => i.value.trim()], [t('إلغاء', 'Cancel'), null]]);
};

// ---- the program ----------------------------------------------------------------------------------------------
let line = Promise.resolve();
async function send(method, url, body) {
  const r = await fetch(url, {method, body, headers: method === 'GET' ? {} : {'X-Studio': '1'}});
  if (!r.ok) throw Error(await r.text() || r.statusText);
  return r;
}
// one after the other: the engine is one game
export function locked(fn) { const p = line.then(fn, fn); line = p.catch(() => {}); return p; }
export const raw = async (cmd, args) => (await send('POST', '/api', JSON.stringify({cmd, ...args}))).json();
export const api = (cmd, args) => locked(() => raw(cmd, args));
export const post = url => send('POST', url).then(r => r.arrayBuffer());
export const getFile = async name => new Uint8Array(await (await send('GET', '/packs/' + name.split('/').map(encodeURIComponent).join('/'))).arrayBuffer());
export const putFile = (name, bytes) => send('PUT', '/packs/' + name.split('/').map(encodeURIComponent).join('/'), bytes);
export const deleteFile = name => send('DELETE', '/packs/' + name.split('/').map(encodeURIComponent).join('/'));
export const outUrl = name => '/out/' + name + '?' + (outUrl.n = (outUrl.n || 0) + 1);
export const fileUrl = name => '/packs/' + S.dir + '/' + name + '?v=' + (S.stamp[name] || 0);

// ---- JSON with comments ---------------------------------------------------------------------------------------
export function parse(text) {
  let o = '', i = 0;
  while (i < text.length) {
    const c = text[i];
    if (c === '"') { const a = i++; while (i < text.length && text[i] !== '"') i += text[i] === '\\' ? 2 : 1; o += text.slice(a, ++i); continue; }
    if (c === '/' && text[i + 1] === '/') { while (i < text.length && text[i] !== '\n') i++; continue; }
    if (c === '/' && text[i + 1] === '*') { i = text.indexOf('*/', i + 2) + 2; if (i < 2) break; continue; }
    if (c === '}' || c === ']') o = o.replace(/,\s*$/, '');
    o += c; i++;
  }
  return JSON.parse(o);
}
export function write(v, pad = '') {
  const flat = JSON.stringify(v);
  if (v === null || typeof v !== 'object' || flat.length + pad.length < 120) return flat;
  const next = pad + '  ', items = Array.isArray(v) ? v.map(x => write(x, next)) : Object.entries(v).map(([k, x]) => JSON.stringify(k) + ': ' + write(x, next));
  const [a, b] = Array.isArray(v) ? '[]' : '{}';
  return a + '\n' + items.map(x => next + x).join(',\n') + '\n' + pad + b;
}

// ---- the pack being edited --------------------------------------------------------------------------------------
export const KINDS = ['fighters', 'moves', 'scenes', 'stages', 'battles', 'chapters', 'songs', 'sounds', 'rules'];
export const S = {docs: {}, dir: null, doc: null, files: [], stamp: {}, fighters: [], moves: [], messages: [], errors: 0, history: {}, loaded: true};
const hist = () => S.history[S.dir] ||= {list: [], at: 0};
export const packId = () => S.doc?.id;
export const full = id => /[@:]/.test(id) ? id : packId() + ':' + id;
export const short = id => id.startsWith(packId() + ':') ? id.slice(packId().length + 1) : id;

export async function readPacks() {
  S.files = await (await send('GET', '/files')).json();
  S.docs = {};
  S.broken = {};
  for (const [name] of S.files) {
    const m = /^([^/]+)\/pack\.json$/.exec(name);
    if (!m) continue;
    try { S.docs[m[1]] = migrate(parse(new TextDecoder().decode(await getFile(name)))); } catch (e) { S.broken[m[1]] = e.message; }
  }
  if (!S.docs[S.dir]) S.dir = S.docs[localStorage.pack] ? localStorage.pack : Object.keys(S.docs)[0] || null;
  S.doc = S.docs[S.dir] || null;
}
export function choose(dir) { S.dir = dir; localStorage.pack = dir; S.doc = S.docs[dir]; emit('change'); }
export const fileList = re => S.files.filter(([n]) => n.startsWith(S.dir + '/') && re.test(n)).map(([n]) => n.slice(S.dir.length + 1)).sort();

// packs of the first format: the same things under their older names
export function migrate(d) {
  if (d.yyh_pack === 2) return d;
  if (d.yyh_pack !== 1) throw Error(t(`إصدار صيغة غير معروف: ${d.yyh_pack}`, `unknown format version: ${d.yyh_pack}`));
  const o = {...d, yyh_pack: 2};
  const moveName = {'down_r': 'down.r', 'down_l': 'down.l'};
  for (const f of Object.values(o.fighters || {})) {
    if (f.colors && !f.palette) { f.palette = f.colors; delete f.colors; }
    if (f.portrait_place) delete f.portrait_place;
    if (f.name_place) delete f.name_place;
    if (f.page) delete f.page;
    for (const [a, b] of Object.entries(moveName)) if (f.moves?.[a]) { f.moves[b] = f.moves[a]; delete f.moves[a]; }
  }
  for (const m of Object.values(o.moves || {})) {
    if (m.overlay && !m.scene) m.scene = m.overlay;                      // what was drawn over a move is its scene now
    delete m.overlay;
    delete m.hide_original;
  }
  o.migrated = 1;
  return o;
}

// edit('what it did', doc => { ... }, {files: {name: bytes or null}, merge: 'key', quiet: true})
// Everything the studio changes goes through here, so everything can be undone.
export async function edit(label, fn, opt = {}) {
  if (!S.doc) return;
  const before = JSON.stringify(S.doc), next = JSON.parse(before);
  fn?.(next);
  delete next.migrated;
  const after = JSON.stringify(next), files = [];
  for (const [name, bytes] of Object.entries(opt.files || {})) {
    const there = S.files.some(([n]) => n === S.dir + '/' + name);
    files.push({name, before: there ? await getFile(S.dir + '/' + name) : null, after: bytes});
  }
  if (after === before && !files.length) return;
  const h = hist(), last = h.list[h.at - 1];
  h.list.length = h.at;
  if (opt.merge && last?.merge === opt.merge && Date.now() - last.when < 1500 && !files.length) { last.after = after; last.when = Date.now(); }
  else { h.list.push({label, before, after, files, merge: opt.merge, when: Date.now()}); h.at++; }
  await apply(after, files.map(f => [f.name, f.after]), opt.quiet);
}
async function apply(text, files, quiet) {
  S.doc = S.docs[S.dir] = JSON.parse(text);
  for (const [name, bytes] of files) {
    const path = S.dir + '/' + name;
    S.files = S.files.filter(([n]) => n !== path);
    if (bytes) { await putFile(path, bytes); S.files.push([path, bytes.length]); } else await deleteFile(path).catch(() => {});
    S.stamp[name] = Date.now();
  }
  S.loaded = false;
  save();
  emit('change', {quiet});
}
export async function step(n) {                             // back (-1) or forward (1), or several
  const h = hist();
  while (n < 0 && h.at) { const e = h.list[--h.at]; await apply(e.before, e.files.map(f => [f.name, f.before])); n++; }
  while (n > 0 && h.at < h.list.length) { const e = h.list[h.at++]; await apply(e.after, e.files.map(f => [f.name, f.after])); n--; }
}
export const history = hist;
let timer = 0, saving = null;
function save() { clearTimeout(timer); emit('saving', true); timer = setTimeout(() => { saving = flush(); }, 200); }
async function flush() {
  clearTimeout(timer);
  timer = 0;
  const dir = S.dir, text = write(S.doc) + '\n';
  await putFile(dir + '/pack.json', new TextEncoder().encode(text));
  if (!S.files.some(([n]) => n === dir + '/pack.json')) S.files.push([dir + '/pack.json', text.length]);
  emit('saving', false);
}
export const saved = async () => { if (timer) saving = flush(); await saving; };
// the engine has what is on the screen; `extra`: a pack of the studio's own for a try
let withPack = null, making = Promise.resolve();
export function ready(extra) { const p = making.then(() => bring(extra)); making = p.catch(() => {}); return p; }
async function bring(extra) {
  await saved();
  const text = extra ? JSON.stringify(extra) : null;
  if (S.loaded && text === withPack) return;
  const r = await api('load', text ? {with: text} : {});
  withPack = text;
  S.loaded = true;
  S.messages = r.messages.split('\n').filter(Boolean).map(x => JSON.parse(x));
  S.errors = r.errors;
  const l = await api('list');
  S.fighters = l.fighters;
  S.moves = l.moves;
  emit('loaded');
}

// ---- names ------------------------------------------------------------------------------------------------------
export const FIGHTERS = [['يوسكي', 'Yusuke'], ['كوابارا', 'Kuwabara'], ['كوراما', 'Kurama'], ['هيي', 'Hiei'], ['جينكاي', 'Genkai'], ['زيرو', 'Zeru'],
  ['رينكو', 'Rinku'], ['ريو', 'Ryo'], ['تشو', 'Chu'], ['تويا', 'Toya'], ['جين', 'Jin'], ['ريشو', 'Risho'], ['شيشيواكامارو', 'Shishiwakamaru'],
  ['سوزوكي', 'Suzuki'], ['كاراسو', 'Karasu'], ['بوي', 'Bui'], ['توغورو الأكبر', 'Elder Toguro'], ['توغورو الأصغر', 'Younger Toguro'],
  ['يوسكي (النهاية)', 'Yusuke (final)'], ['توغورو ١٠٠٪', 'Toguro 100%']];
export const DIRS = [['forward', '←', 'أمام', 'Forward'], ['back', '→', 'خلف (رد)', 'Back (answer)'], ['up', '↑', 'فوق', 'Up'], ['down', '↓', 'تحت', 'Down'], ['down2', '⇊', 'تحت (ثانية)', 'Down (second)']];
export const BUTTONS = ['a', 'b', 'x', 'y', 'l', 'r'];
export const CODES = DIRS.flatMap(([d]) => ['a', 'b', 'x', 'y'].map(b => d + '.' + b));
export const dirName = d => { const q = DIRS.find(x => x[0] === d); return q ? q[1] + ' ' + t(q[2], q[3]) : d; };
export const codeName = c => { const [d, b] = c.split('.'); return dirName(d) + ' + ' + b.toUpperCase() + (c === 'up.x' ? t(' (قفزة)', ' (a jump)') : ''); };
export const ENTRY = {fighters: ['مقاتل', 'fighter'], moves: ['حركة', 'move'], scenes: ['مشهد', 'scene'], stages: ['ساحة', 'stage'], battles: ['معركة', 'battle'],
  chapters: ['فصل', 'chapter'], songs: ['لحن', 'song'], sounds: ['صوت', 'sound'], rules: ['قاعدة', 'rule']};
export function entry(kind, ref) {                          // [value, pack id] of an entry of any pack
  const id = full(ref);
  for (const d of Object.values(S.docs)) {
    const v = d[kind]?.[id.startsWith(d.id + ':') ? id.slice(d.id.length + 1) : id];
    if (v) return v;
  }
  return null;
}
export function label(kind, ref) {
  if (ref == null || ref === '') return '—';
  ref = String(ref);
  if (ref[0] === '@') {
    const [n, c] = ref.slice(1).split('/');
    if (kind === 'fighters') return nameOf({ar: FIGHTERS[n]?.[0], en: FIGHTERS[n]?.[1]}, t('صورة قصة ', 'Story form ') + n);
    if (kind === 'moves') return label('fighters', '@' + n) + ' ' + codeName(c || '');
    return t('الأصل ', 'Original ') + n;
  }
  return nameOf(entry(kind, ref)?.name, short(full(ref)));
}
// everything of a kind a value may name: [ref, label]
export function choices(kind, {originals = true, own = true} = {}) {
  const o = [];
  if (own) for (const d of Object.values(S.docs)) for (const id of Object.keys(d[kind] || {})) if (id[0] !== '@' && !id.includes(':')) { const ref = d === S.doc ? id : d.id + ':' + id; o.push([ref, label(kind, ref)]); }
  const n = !originals ? 0 : kind === 'fighters' ? 20 : kind === 'songs' ? 30 : kind === 'stages' ? 3 : 0;
  for (let i = 0; i < n; i++) o.push(['@' + i, label(kind, '@' + i)]);
  if (kind === 'moves' && originals) for (let i = 0; i < 20; i++) for (const c of CODES) if (c !== 'up.x') o.push([`@${i}/${c}`, label(kind, `@${i}/${c}`)]);
  return o;
}
export function origin(kind, ref) {                         // the original an entry comes from, "@0" or "@0/down.b"
  for (const seen = new Set(); ref && !seen.has(ref); ref = entry(kind, ref)?.base) { if (ref[0] === '@') return ref; seen.add(ref); }   // one that comes from itself has none
  return null;
}
export const numberOf = ref => ref?.[0] === '@' ? 2 * +ref.slice(1) : S.fighters.find(f => f.id === full(ref))?.number ?? 0;
export const freeId = (kind, want) => { const base = want.toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '') || kind.slice(0, -1); let id = base, n = 2; while (S.doc[kind]?.[id]) id = base + '_' + n++; return id; };

// ---- values -------------------------------------------------------------------------------------------------------
export const at = (o, path) => path.reduce((v, k) => v?.[k], o);
export function put(o, path, v) {                           // undefined takes it away, and what is empty then
  const [k, ...rest] = path;
  if (!rest.length) { if (v === undefined) delete o[k]; else o[k] = v; return; }
  if (o[k] == null || typeof o[k] !== 'object') { if (v === undefined) return; o[k] = typeof rest[0] === 'number' ? [] : {}; }
  put(o[k], rest, v);
  if (v === undefined && !Array.isArray(o[k]) && !Object.keys(o[k]).length) delete o[k];
}
export function number(v, base = 0) {                       // "+5" "x1.5" "+10%" "=12" 12
  if (v == null) return base;
  if (typeof v === 'number') return v;
  const c = v[0], n = parseFloat(v.replace(/^[x*=]/, '')), pc = v.endsWith('%');
  if (pc) return c === '+' || c === '-' ? base * (1 + n / 100) : base * n / 100;
  return c === 'x' || c === '*' ? base * n : c === '+' || c === '-' ? base + n : n;
}

// ---- fields ------------------------------------------------------------------------------------------------------
// Every field says where its value comes from: an inherited one is marked, and a set one can be given back.
const doc = path => at(S.doc, path);
export function field(name, control, opt = {}) {
  return el('div.field', {class: opt.inherited ? 'inherited' : '', title: opt.hint || '', data: opt.act ? {act: opt.act} : {}},
    el('span.label', {}, name, opt.inherited && el('i', {title: t('موروث من الأصل', 'From its base')}, t('موروث', 'base')),
      opt.reset && el('button.reset', {title: t('أعده إلى ما كان عليه في الأصل', 'Back to the value of its base'), onclick: opt.reset}, '↺')), control);
}
export function numberField(name, path, {base, min = 0, max = 255, step = 1, hint, def = 0, rel = true} = {}) {
  const v = doc(path), here = base ?? def, now = number(v, here);
  const set = x => edit(name, d => put(d, path, x), {merge: path.join('/')});
  const clamp = x => Math.min(max, Math.max(min, x));
  const box = el('input', {type: 'number', value: String(+now.toFixed(3)), step, min, max, data: {key: path.join('/')}, onchange: e => set(clamp(+e.target.value))});
  const bar = el('input', {type: 'range', min, max, step, value: String(now), data: {key: path.join('/') + '#'}, oninput: e => box.value = e.target.value, onchange: e => set(+e.target.value)});
  const mark = base != null && el('span.mark', {style: {insetInlineStart: (here - min) / (max - min) * 100 + '%'}, title: t('قيمة الأصل: ', 'The base has ') + here});
  return field(name, el('div.number', {}, el('div.bar', {}, bar, mark), box, v !== undefined && base != null && el('small', {}, (now >= here ? '+' : '') + +(now - here).toFixed(2))),
    {inherited: v === undefined, reset: v !== undefined && (() => set(undefined)), hint, act: path.join('/')});
}
export function textField(name, path, {hint, rows, placeholder, bilingual} = {}) {
  const v = doc(path);
  const one = (p, x, tag) => el(rows ? 'textarea' : 'input', {value: x || '', rows, placeholder: tag || placeholder || '', dir: 'auto', data: {key: p.join('/')},
    onchange: e => edit(name, d => put(d, p, e.target.value || undefined), {merge: p.join('/')})});
  if (!bilingual) return field(name, one(path, v), {hint, act: path.join('/')});
  const set = l => e => edit(name, d => { const w = at(d, path), o = typeof w === 'object' && w ? w : w ? {en: w} : {}; if (e.target.value) o[l] = e.target.value; else delete o[l]; put(d, path, Object.keys(o).length ? (Object.keys(o).length === 1 && o.en ? o.en : o) : undefined); });
  const val = l => typeof v === 'string' ? (l === 'en' ? v : '') : v?.[l] || '';
  return field(name, el('div.two', {}, ['ar', 'en'].map(l => el('input', {value: val(l), dir: 'auto', placeholder: l === 'ar' ? 'بالعربية' : 'In English', data: {key: path.join('/') + l}, onchange: set(l)}))), {hint, act: path.join('/')});
}
export function selectField(name, path, options, {hint, none, inherited} = {}) {
  const v = doc(path);
  const s = select(options, v ?? '', x => edit(name, d => put(d, path, x === '' ? undefined : typeof options[0]?.[0] === 'number' ? +x : x)), {none, key: path.join('/')});
  return field(name, s, {hint, inherited: inherited && v === undefined, act: path.join('/')});
}
export function select(options, value, set, {none, key} = {}) {
  const s = el('select', {data: key ? {key} : {}, onchange: e => set(e.target.value)}, none != null && el('option', {value: ''}, none), options.map(([v, l]) => el('option', {value: String(v)}, l)));
  if (value != null && value !== '' && !options.some(([v]) => String(v) === String(value))) s.prepend(el('option', {value: String(value)}, '⚠ ' + value));
  s.value = String(value ?? '');
  return s;
}
export function check(name, path, {hint, def = false} = {}) {
  const v = doc(path);
  return el('label.check', {title: hint || ''}, el('input', {type: 'checkbox', checked: v === undefined ? def : !!v, data: {key: path.join('/')}, onchange: e => edit(name, d => put(d, path, e.target.checked === def ? undefined : e.target.checked))}), name);
}
export const button = (text, fn, cls = '', act) => el('button', {class: cls, data: act ? {act} : {}, onclick: async e => {
  const b = e.currentTarget;
  if (b.disabled) return;
  b.disabled = true;
  try { await fn(e); } catch (x) { console.error(x); toast(x.message, 'bad'); } finally { b.disabled = false; }
}}, text);
export const card = (title, ...body) => el('section.card', {}, title && el('h3', {}, title), body);
export const note = (...x) => el('p.note', {}, x);
export function pickFile(accept, many) {
  return new Promise(done => { const i = el('input', {type: 'file', accept, multiple: many, onchange: () => done(many ? [...i.files] : i.files[0]), oncancel: () => done(many ? [] : null)}); i.click(); });
}
export const bytesOf = async f => new Uint8Array(await f.arrayBuffer());
export function download(name, bytes, type = 'application/octet-stream') {
  const a = el('a', {href: URL.createObjectURL(new Blob([bytes], {type})), download: name});
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 5000);
}

// ---- pages ------------------------------------------------------------------------------------------------------
export const pages = [];
export const page = p => { pages.push(p); pages.sort((a, b) => (a.order ?? 50) - (b.order ?? 50)); };
export const go = (id, arg) => { const h = '#/' + id + (arg != null ? '/' + encodeURIComponent(arg) : ''); if (location.hash === h) emit('route'); else location.hash = h; };
export const route = () => { const [, id, arg] = location.hash.split('/'); return {id: id || 'home', arg: arg != null ? decodeURIComponent(arg) : null}; };

// the list of entries of a kind, with making, copying and removing
export async function make(kind, base, fill, at) {
  const want = await ask(t('جديد: ', 'New ') + t(...ENTRY[kind]), t('الاسم', 'Name'));
  if (!want) return null;
  const id = freeId(kind, /[a-z]/i.test(want) ? want : kind.slice(0, -1));
  await edit(t('إضافة ', 'Add ') + want, d => { (d[kind] ||= {})[id] = {...(base ? {base} : {}), ...(kind === 'scenes' ? {} : {name: want}), ...(fill || {})}; });
  if (at) go(at, id);
  return id;
}
export function entryList(kind, current, at, {add, icon} = {}) {
  const list = Object.keys(S.doc?.[kind] || {});
  return el('div.entries', {},
    add && button('+ ' + t('جديد', 'New'), add, 'main', 'new-' + kind),
    list.map(id => el('a.entry', {class: id === current ? 'on' : '', href: '#/' + at + '/' + encodeURIComponent(id), data: {act: kind + ':' + id}}, icon?.(id), el('span', {}, label(kind, id)),
      id[0] === '@' && el('i.tag', {}, t('تعديل على الأصل', 'changes the original')))),
    !list.length && note(t('لا شيء هنا بعد.', 'Nothing here yet.')));
}
export function entryTools(kind, id, at) {
  return el('div.tools', {},
    button(t('نسخ', 'Duplicate'), async () => { const n = freeId(kind, id.replace(/^@/, 'copy_').replace('/', '_')); await edit(t('نسخ ', 'Copy ') + id, d => { d[kind][n] = {...structuredClone(d[kind][id]), ...(id[0] === '@' ? {base: id} : {})}; }); go(at, n); }, '', 'duplicate'),
    button(t('حذف', 'Delete'), async () => { await edit(t('حذف ', 'Delete ') + id, d => { delete d[kind][id]; if (!Object.keys(d[kind]).length) delete d[kind]; }); go(at); }, 'danger', 'delete'));
}
