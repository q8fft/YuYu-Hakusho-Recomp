// sprite_files.js - sprites going out of the studio and coming in: single pictures, sheets and zip files with a sprites.json that
// says what each is, pictures of any kind from the computer put in the place of one sprite, of chosen ones or of a whole
// fighter, with a look at every one before it counts. js/sprites.js hands these functions on. Holds no game data.
import {t, el, dialog, toast, select, field, note, label, download, bytesOf, parse} from './core.js';
import {row} from './parts.js';
import {zip, unzip} from './zip.js';
import {PICTURES} from './png.js';
import {readFiles, colorsOf, quantise, unground, findSprites, clip, bounds, sized} from './art.js';
import {catalogue, standing, pixels, resample, look, fitting, numbers, same, encode, replace, fileName, single, timesOf, idsOf, stay} from './sprite_data.js';

const exact = x => Math.round(x * 1000) / 1000;
const MOST = 8192;                                           // a side of a sheet: every program opens one so large
export const groupName = g => g.kind === 'stance' || g.id === 'stance' ? t('الوقفات', 'Standing') : g.id === 'hurt' ? t('حين يُصاب', 'When hit') : g.id === 'outcome' ? t('بعد الحركات وفي النهايات', 'After the moves and at the end') : g.id === 'screen' ? t('شاشات اللعبة', 'The screens of the game') : g.id === 'other' ? t('غير ذلك', 'Others') : '';

// ---- out --------------------------------------------------------------------------------------------------------------------------
/* every picture that stands for these sprites: the shared one, and one for each move that has its own */
export const standingOf = (cat, ids) => ids.flatMap(i => { const id = i.id || i; return [{id, group: ''}, ...Object.keys(cat.art.get(id) || {}).filter(Boolean).map(group => ({id, group}))]; });
/* {json, files: {name: bytes}, sheets: [{name, w, h, d, items}]}. ids: ids or {id, group}. scale: pixels for one of the game's, 0: as they are.
 * On a sheet all have one scale, those of a row stand on one floor, and each has some room around it (`cell`) to be drawn into */
export async function bundle(ref, ids, {scale = 0, sheet = false, original = false, group = '', room = 4, side = MOST} = {}) {
  const cat = await catalogue(ref), files = {}, sheets = [], list = [], seen = new Set(), colors = (await colorsOf(ref)).first;
  for (const x of ids) {
    const id = x.id || x, s = cat.by.get(id);
    if (!s) continue;
    const g = original ? '' : standing(cat, id, x.id ? x.group || '' : group)?.group || '', k = id + '|' + g;
    if (seen.has(k)) continue;
    seen.add(k);
    list.push({s, g, p: await pixels(ref, id, {group: g, original, scale: sheet ? 0 : scale})});
  }
  const k = sheet ? scale || Math.max(1, Math.ceil(Math.max(1, ...list.map(x => x.p.w / x.p.size[0])) - .01)) : scale;
  const chosen = new Set(list.map(x => x.s.id)), times = new Map(cat.groups.map(g => [g.id, timesOf(g)]));
  const reads = v => ({...(v?.smooth == null ? {} : {smooth: v.smooth}), ...(v?.colors === 'own' ? {fixed: true} : {})});      // how the pack has it read
  const said = x => ({id: x.s.id, key: x.s.key, ...(x.g ? {group: x.g} : {}), size: x.p.size, origin: x.p.origin, ...(original ? {} : reads(x.s.own ? x.s.own.value : standing(cat, x.s.id, x.g)?.value)), part: x.s.part, ...(x.s.colors ? {colors: x.s.colors} : {}), uses: x.s.uses, ticks: Object.fromEntries(x.s.uses.map(u => [u, times.get(u)?.get(x.s.id)]).filter(q => q[1]))});
  const json = {yyh_sprites: 1, fighter: ref, origin: cat.origin != null ? '@' + (cat.origin >> 1) : ref, name: label('fighters', ref), of: original ? 'original' : 'now', scale: k, sprites: [],
    groups: cat.groups.filter(g => idsOf(g).some(i => chosen.has(i))).map(g => ({id: g.id, kind: g.kind, ...(g.move ? {move: g.move} : {}), ...(g.length ? {length: g.length} : {}), ...(g.lead ? {lead: g.lead} : {}), ...(g.parts ? {parts: g.parts} : {}), ...(g.ticks ? {ticks: g.ticks} : g.frames ? {frames: g.frames} : {ids: g.ids})}))};
  const bytes = p => { const n = numbers(p, colors); return encode(p, n, colors); };
  if (!sheet) {
    for (const x of list) { const name = fileName(x.s, x.g) + '.png'; files[name] = await bytes(x.p); json.sprites.push({...said(x), file: name}); }
  } else {
    // first the figures, then the effects: long beams would leave the figures' rows half empty
    const of = list.map(x => { const p = resample(x.p, x.p.size[0] * k, x.p.size[1] * k), q = {...x, p: {...p, size: x.p.size, origin: x.p.origin}, r: Math.round(room * k)}; q.ox = Math.round(x.p.origin[0] * k); q.oy = Math.round(x.p.origin[1] * k); return q; }).sort((a, b) => (a.s.part === 'effect') - (b.s.part === 'effect'));
    const wide = Math.min(side, Math.max(...of.map(x => x.p.w + 2 * x.r), Math.ceil(Math.sqrt(of.reduce((a, x) => a + (x.p.w + 2 * x.r) * (x.p.h + 2 * x.r), 0)) * 1.15))), rows = [];
    for (const x of of) { const w = x.p.w + 2 * x.r; let r = rows.at(-1); if (!r || r.w + w > wide || r.part !== x.s.part) rows.push(r = {w: 0, up: 0, down: 0, l: [], part: x.s.part}); x.x = r.w; r.w += w; r.up = Math.max(r.up, x.oy + x.r); r.down = Math.max(r.down, x.p.h - x.oy + x.r); r.l.push(x); }
    const pages = [];
    for (const r of rows) { const h = r.up + r.down; let p = pages.at(-1); if (!p || p.h + h > side && p.h) pages.push(p = {w: 0, h: 0, rows: []}); p.rows.push([p.h, r]); p.h += h; p.w = Math.max(p.w, r.w); }
    json.sheets = [];
    for (const [i, g] of pages.entries()) {
      const name = `sheet_${i + 1}.png`, d = new Uint32Array(g.w * g.h), items = [];
      for (const [top, r] of g.rows) for (const x of r.l) {
        const X = x.x + x.r, Y = top + r.up - x.oy;
        for (let y = 0; y < x.p.h; y++) d.set(x.p.d.subarray(y * x.p.w, (y + 1) * x.p.w), (Y + y) * g.w + X);
        const it = {...said(x), sheet: name, rect: [X, Y, x.p.w, x.p.h], cell: [x.x, top, x.p.w + 2 * x.r, r.up + r.down], anchor: [X + x.ox, top + r.up]};
        items.push(it);
        json.sprites.push(it);
      }
      json.sheets.push({name, w: g.w, h: g.h});
      sheets.push({name, w: g.w, h: g.h, d, items});
      files[name] = await bytes({w: g.w, h: g.h, d});
    }
  }
  files['sprites.json'] = new TextEncoder().encode(JSON.stringify(json));
  return {json, files, sheets};
}
/* the sprites on sheets that came back, as replace() takes them: {name: {w, h, d}} may have another resolution than went out. What
 * was drawn beyond a sprite's own edges, within its cell, comes along */
export function cutSheets(json, pics) {
  const o = [];
  for (const x of json.sprites || []) {
    const p = x.sheet && (pics[x.sheet] || pics[x.sheet.replace(/\.png$/i, '')]), z = p && json.sheets.find(q => q.name === x.sheet);
    if (!p || !z) continue;
    const a = p.w / z.w, b = p.h / z.h, big = (r, f) => { const X = Math.round(r[0] * a), Y = Math.round(r[1] * b); return f(X, Y, Math.round((r[0] + r[2]) * a) - X, Math.round((r[1] + r[3]) * b) - Y); };
    const cell = big(x.cell || x.rect, (x, y, w, h) => ({x, y, w, h})), rect = big(x.rect, (x, y, w, h) => ({x: x - cell.x, y: y - cell.y, w, h})), whole = clip(p, cell), c = bounds(whole);
    const l = Math.min(rect.x, c ? c.x : rect.x), t0 = Math.min(rect.y, c ? c.y : rect.y), r = Math.max(rect.x + rect.w, c ? c.x + c.w : 0), e = Math.max(rect.y + rect.h, c ? c.y + c.h : 0), as = l === rect.x && t0 === rect.y && r === rect.x + rect.w && e === rect.y + rect.h;
    const box = {x: l, y: t0, w: r - l, h: e - t0}, kx = rect.w / x.size[0], ky = rect.h / x.size[1];
    o.push({id: x.id, key: x.key, group: x.group || '', name: x.key, empty: !c, picture: clip(whole, box), ...(x.smooth == null ? {} : {smooth: x.smooth}), ...(x.fixed ? {fixed: true} : {}), size: as ? x.size : [exact(box.w / kx), exact(box.h / ky)], origin: as ? x.origin : [exact(x.origin[0] + (rect.x - l) / kx), exact(x.origin[1] + (rect.y - t0) / ky)]});
  }
  return o;
}
const number = (o, k, min, done, more) => el('input', {type: 'number', min, step: 'any', value: String(o[k]), data: {act: 'sf-' + k}, style: {width: '90px'}, ...more, onchange: e => { o[k] = Math.max(min, +e.target.value || 0); done?.(); }});
const listed = (o, k, list, done) => { const s = select(list, o[k], v => { o[k] = v; done?.(); }); s.dataset.act = 'sf-' + k; return s; };
const flag = (o, k, text, done) => el('label.check', {}, el('input', {type: 'checkbox', checked: !!o[k], data: {act: 'sf-' + k}, onchange: e => { o[k] = e.target.checked; done?.(); }}), text);
const out = {form: 'png', of: 'now', scale: 1, as: true};
/* asks how, and saves. sets: [[what, its name, [{id, group}]], ...], the first is proposed */
export async function exportSprites(ref, sets) {
  const o = {...out, set: sets[0][0]}, body = el('div.art-opt');
  const draw = () => body.replaceChildren(
    field(t('ماذا', 'What'), listed(o, 'set', sets.map(([k, n, l]) => [k, n + ' (' + l.length + ')']), draw)),
    field(t('أي رسوم', 'Which drawings'), listed(o, 'of', [['now', t('ما يظهر الآن', 'What stands now')], ['original', t('الأصلية', 'The original ones')]])),
    field(t('كيف', 'How'), listed(o, 'form', [['png', t('ملف لكل سبريت، في ZIP', 'A file for each, in a ZIP')], ['sheet', t('ورقة واحدة بمقياس وأرضية واحدة، في ZIP', 'On a sheet: one scale, one floor, in a ZIP')], ...(sets.find(s => s[0] === o.set)[2].length === 1 ? [['one', t('ملف PNG وحده', 'The PNG alone')]] : [])], draw)),
    field(t('المقياس', 'Scale'), el('div', {}, flag(o, 'as', t('بدقتها كما هي', 'In their own resolution'), draw), !o.as && row(number(o, 'scale', .01), t('نقطة لكل نقطة من اللعبة', 'pixels for one of the game’s')))),
    el('p.note.wide-row', {}, t('النقاط تتكرر عند التكبير ولا يضاف شيء إلى الرسم. ملف sprites.json يحفظ اسم كل سبريت وقياسه ومرتكزه وحركاته، فيعرفها الاستيراد كلها.', 'Larger means repeated pixels, nothing is added to the drawing. sprites.json keeps the name, size, anchor and moves of each, so bringing them in again knows them all.')));
  draw();
  if (!await dialog(t('تصدير السبريتات', 'Export sprites'), body, [[t('صدّر', 'Export'), true], [t('إلغاء', 'Cancel'), null]])) return;
  Object.assign(out, {of: o.of, as: o.as, scale: o.scale, form: o.form === 'one' ? out.form : o.form});
  const list = sets.find(s => s[0] === o.set)[2], cat = await catalogue(ref), name = (label('fighters', ref) + (list.length === 1 ? '_' + cat.by.get(list[0].id || list[0]).key : '')).replace(/[^\p{L}\p{N}]+/gu, '_').replace(/^_|_$/g, '');
  const r = await bundle(ref, o.of === 'now' && o.set === 'all' ? standingOf(cat, list) : list, {scale: o.as ? 0 : o.scale, sheet: o.form === 'sheet', original: o.of === 'original'});
  if (o.form === 'one') download(name + '.png', Object.values(r.files)[0], 'image/png'); else download(name + '_sprites.zip', await zip(r.files), 'application/zip');
  toast(t(`صُدّر ${r.json.sprites.length} سبريت`, `${r.json.sprites.length} sprites exported`), 'good');
}

// ---- in ----------------------------------------------------------------------------------------------------------------------------------
export const ACCEPT = 'image/*,.ase,.aseprite,.zip,.json';
/* the files of a drop, also those in folders */
export async function filesOf(data) {
  const walk = async e => e.isFile ? [await new Promise((yes, no) => e.file(yes, no))] : await (async () => { const r = e.createReader(), o = []; for (;;) { const l = await new Promise((yes, no) => r.readEntries(yes, no)); if (!l.length) break; for (const x of l) o.push(...await walk(x)); } return o; })();
  const list = [...data.items].map(i => i.webkitGetAsEntry?.()).filter(Boolean);
  return list.length ? (await Promise.all(list.map(walk))).flat() : [...data.files];
}
async function sources(files) {                             // -> {json, shots, said}: every picture in them, and a sprites.json
  const all = [], said = [], o = {json: null, shots: [], said};
  for (const f of files) {
    if (!/\.zip$/i.test(f.name)) { all.push(f); continue; }
    for (const [name, b] of Object.entries(await unzip(await bytesOf(f)))) all.push({name, arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.length)});
  }
  for (const f of all) {
    try {
      if (/\.json$/i.test(f.name)) { const j = parse(new TextDecoder().decode(await bytesOf(f))); if (j.yyh_sprites) o.json = j; continue; }
      if (!PICTURES.test(f.name)) { said.push(f.name); continue; }
      const r = await readFiles([f]);
      o.shots.push(...r.shots.map(s => ({...s, file: f.name.split('/').at(-1).toLowerCase()})));
    } catch (e) { said.push(e.message.startsWith(f.name) ? e.message : f.name + ': ' + e.message); }
  }
  o.shots.sort((a, b) => a.name.localeCompare(b.name, undefined, {numeric: true}));
  return o;
}
const plainName = x => x.toLowerCase().split('/').at(-1).replace(/\.[a-z]+$/, '').replace(/[@_ -]?\d+x$/, '').replace(/[^a-z0-9_]+/g, '_');
function namesIn(cat) {                                      // what a file may be called to mean a sprite
  const o = new Map();
  for (const s of cat.sprites) for (const n of [fileName(s), s.id[0] === '#' ? s.id.slice(1) : '', ...s.keys].filter(Boolean)) { const k = plainName(n.replace(/[./]/g, '_')); if (!o.has(k)) o.set(k, s.id); }
  return o;
}
function byName(cat, names, name) {
  const p = plainName(name), parts = p.split('__'), g = parts.length > 2 ? cat.groups.find(g => single(g.id) && plainName(g.id.replace(/\W/g, '_')) === parts.at(-1))?.id : '';
  for (const k of [p, parts.slice(0, 2).join('__'), parts[1], parts[0]]) if (k && names.has(k)) return {id: names.get(k), group: g || ''};
  return null;
}
/* asks and puts them in. targets: [{id, group}] the chosen sprites, or none: the names decide. Answers with what was put in */
export async function importSprites(ref, files, targets = []) {
  const src = await sources(files), cat = await catalogue(ref), names = namesIn(cat), colors = (await colorsOf(ref)).first;
  if (!src.shots.length) return void toast(t('لا صور فيها تُقرأ. ', 'No pictures in there that can be read. ') + src.said.join('، '), 'bad', 8000);
  const json = src.json, solid = src.shots.filter(s => !s.d.some(v => v >>> 24 < 255)).length, named = src.shots.filter(s => byName(cat, names, s.name)).length, one = src.shots.length === 1;
  const o = {match: json ? 'file' : named === src.shots.length || named && !targets.length ? 'name' : one && targets.length > 1 ? 'cut' : 'order', fit: 'auto', by: 1, colors: 'auto', dither: false, smooth: 'auto', ground: 'none', colour: '#ffffff', off: 8, outer: true, soft: 0, skip: true, find: 'find', cols: Math.max(1, targets.length), rows: 1,
    scope: json ? 'file' : 'all', group: targets.map(x => x.group).find(single) || ''};
  let rows = [], round = 0, shared = new Set();
  const opts = el('div.art-opt'), says = note(''), list = el('div.sf-rows'), known = el('datalist', {id: 'sf-names'}, cat.sprites.filter(s => !s.own || s.own.mine).map(s => el('option', {value: s.key})));
  const unhex = s => [1, 3, 5].map(i => parseInt(s.slice(i, i + 2), 16));
  const clear = p => o.ground === 'none' ? p : {w: p.w, h: p.h, d: unground(p, o.ground, unhex(o.colour), o.off, o)};
  function pieces(p) {                                       // the drawings of one picture, in reading order
    if (o.find === 'grid') return Array.from({length: o.cols * o.rows}, (_, i) => ({x: Math.round(i % o.cols * p.w / o.cols), y: Math.round((i / o.cols | 0) * p.h / o.rows), w: Math.round(p.w / o.cols), h: Math.round(p.h / o.rows)}));
    let best = [];
    for (const gap of [1, 2, 4, 8, 16, 32].map(g => Math.round(g * Math.max(1, p.w / 1024)))) { const l = findSprites(p, gap); if (l.length === targets.length) return l; if (!best.length || l.length > targets.length) best = l; if (l.length < targets.length) break; }
    return best;
  }
  function pairs() {                                         // [{name, picture, id, group, size, origin}]
    if (json && o.match === 'file') {
      const pics = Object.fromEntries(src.shots.map(s => [s.file, clear(s)])), low = {...json, sheets: (json.sheets || []).map(s => ({...s, name: s.name.toLowerCase()})), sprites: (json.sprites || []).map(s => s.sheet ? {...s, sheet: s.sheet.toLowerCase()} : s)};
      const single1 = low.sprites.filter(x => x.file && pics[x.file.split('/').at(-1).toLowerCase()]).map(x => ({...x, group: x.group || '', name: x.file, picture: pics[x.file.split('/').at(-1).toLowerCase()]}));
      const found = [...cutSheets(low, pics).filter(x => !x.empty), ...single1];
      const here = targets.length ? new Set(targets.map(x => x.id)) : null;       // a whole fighter's file, but only some chosen: those
      return found.map(x => ({...x, id: cat.by.has(x.id) && (json.origin || ref) === (cat.origin != null ? '@' + (cat.origin >> 1) : ref) ? x.id : cat.names.get(x.key) || (cat.by.has(x.id) ? x.id : '')})).filter(x => !here || here.has(x.id));
    }
    if (o.match === 'cut') { const p = clear(src.shots[0]); return pieces(p).map((r, i) => ({name: '#' + (i + 1), picture: clip(p, r), ...(targets[i] || {id: '', group: ''})})); }
    const free = targets.filter(x => o.match === 'order' || !src.shots.some(s => byName(cat, names, s.name)?.id === x.id));
    return src.shots.map(s => { const n = o.match === 'name' && byName(cat, names, s.name), at = n ? {...n, group: n.group || targets.find(x => x.id === n.id)?.group || ''} : free.shift() || {id: '', group: ''}; return {name: s.name, picture: clear(s), ...at}; });
  }
  const groupOf = x => { const s = cat.by.get(x.id); return !s || s.own || o.scope === 'all' ? '' : o.scope === 'file' ? x.group : single(x.group) && (s.uses.includes(x.group) || /^hurt:/.test(x.group) && s.uses.includes('hurt')) ? x.group : s.uses.includes(o.group) || /^hurt:/.test(o.group) && s.uses.includes('hurt') ? o.group : s.uses.find(single) || ''; };
  let last = null;                                           // the newest reckoning; the button waits for it, or it would take what was asked before
  const work = () => last = reckon();
  async function reckon() {
    const me = ++round;
    for (const k of ['count', 'old', 'lost']) delete says.dataset[k];
    says.textContent = t('لحظة…', 'One moment…');
    const l = pairs();
    for (const x of l) {
      x.use = x.use ?? true;
      await measure(x);
      if (me !== round) return;
    }
    rows = l;
    shared = new Set(rows.filter(x => cat.by.get(x.id)?.uses.filter(single).length > 1).map(x => x.id));
    layout();
    draw();
  }
  async function measure(x) {
    const s = cat.by.get(x.id);
    x.to = groupOf(x);
    x.at = null;
    x.old = false;
    if (!s) return;
    x.at = o.fit === 'auto' && x.size && x.origin && Math.abs(x.picture.w / x.picture.h / (x.size[0] / x.size[1]) - 1) < .05 ? {size: x.size, origin: x.origin} : await fitting(x.picture, ref, x.id, x.to, o.fit === 'by' ? 1 / (o.by || 1) : o.fit);
    const was = await pixels(ref, x.id, {group: x.to});
    x.old = JSON.stringify([x.at.size, x.at.origin]) === JSON.stringify([was.size, was.origin]) && same(x.picture, was.w <= x.picture.w && was.h <= x.picture.h ? {...sized(was, x.picture.w, x.picture.h)} : resample(was, x.picture.w, x.picture.h));
  }
  const taken = () => rows.filter(x => x.use && x.at && !(o.skip && x.old));
  function draw() {
    const n = taken().length, old = rows.filter(x => x.old).length, lost = rows.filter(x => !x.at).length;
    says.textContent = t(`سيُستبدل ${n}`, `${n} will be replaced`) + (old ? t(`، ${old} بلا تغيير`, `, ${old} unchanged`) : '') + (lost ? t(`، ${lost} لا يُعرف مكانها: اكتب اسم السبريت`, `, ${lost} have no place: name the sprite`) : '') + (src.said.length ? ' — ' + t('لم يُقرأ: ', 'Not read: ') + src.said.join('، ') : '');
    Object.assign(says.dataset, {count: n, old, lost});
    list.replaceChildren(...rows.filter(x => !(o.skip && x.old)).slice(0, 400).map(x => {
      const s = cat.by.get(x.id), views = el('span.sf-pair');
      if (x.at) pairView(views, cat, x, o.colors === 'fighter' ? {...x.picture, d: shade(x.picture, o.dither)} : x.picture);
      return el('div.sf-row', {class: x.use && x.at ? '' : 'dim'}, el('input', {type: 'checkbox', checked: x.use, 'aria-label': x.name, onchange: e => { x.use = e.target.checked; draw(); }}), views,
        el('span.sf-text', {}, el('bdi', {dir: 'ltr'}, x.name), el('input', {value: s?.key || '', list: 'sf-names', dir: 'ltr', placeholder: t('السبريت…', 'sprite…'), onchange: async e => { const v = e.target.value.trim(), id = cat.names.get(v) || cat.names.get(v.toUpperCase()) || ''; x.id = id; await measure(x); draw(); }}),
          el('small', {dir: 'ltr'}, `${x.picture.w} × ${x.picture.h}` + (x.at ? ` → ${x.at.size.map(q => Math.round(q * 10) / 10).join(' × ')}` : '')), x.to && el('small', {}, t('في هذه الحركة فقط: ', 'only in ') + x.to)));
    }));
  }
  const shade = (p, dither) => { const n = quantise(p, colors, dither), v = Uint32Array.from(colors, c => (c[3] << 24 | c[2] << 16 | c[1] << 8 | c[0]) >>> 0); return Uint32Array.from(n, i => i ? v[i] : 0); };
  function layout() {
    const groups = [...new Set(rows.flatMap(x => cat.by.get(x.id)?.uses || []))].filter(single);
    opts.replaceChildren(...[
      field(t('أي صورة لأي سبريت', 'Which picture for which sprite'), listed(o, 'match', [json && ['file', t('كما في sprites.json', 'As sprites.json says')], ['name', t('بحسب اسم الملف', 'By the name of the file')], targets.length && ['order', t('بترتيب المختارة', 'In the order chosen')], one && targets.length > 1 && ['cut', t('ورقة واحدة تُقطَّع على المختارة', 'One sheet, cut for the chosen ones')]].filter(Boolean), work)),
      o.match === 'cut' && field(t('التقطيع', 'Cutting'), listed(o, 'find', [['find', t('كل رسم منفصل وحده', 'Each separate drawing')], ['grid', t('شبكة متساوية', 'An even grid')]], work)),
      o.match === 'cut' && o.find === 'grid' && field(t('الأعمدة والصفوف', 'Columns and rows'), row(number(o, 'cols', 1, work, {step: 1}), number(o, 'rows', 1, work, {step: 1}))),
      field(t('الحجم في اللعبة', 'Size in the game'), listed(o, 'fit', [['auto', t('بحجم ما قبلها تمامًا', 'As large as the one before')], ['height', t('بالارتفاع نفسه', 'The same height')], ['width', t('بالعرض نفسه', 'The same width')], ['inside', t('داخل إطار السابقة', 'Inside the one before')], ['by', t('بعدد من النقاط…', 'So many pixels to one…')]], work)),
      o.fit === 'by' && field(t('نقاط الصورة لكل نقطة من اللعبة', 'Pixels of the picture for one of the game’s'), number(o, 'by', .01, work)),
      shared.size > 0 && field(t('المشتركة بين الحركات', 'Those that several moves share'), el('div', {}, listed(o, 'scope', [json && ['file', t('كما في الملف', 'As in the file')], ['all', t('في كل الحركات', 'In every move')], ['here', t('في هذه الحركة فقط', 'Only in this move')]].filter(Boolean), work), o.scope === 'here' && groups.length > 1 && listed(o, 'group', groups.map(g => [g, g]), work))),
      field(t('الألوان', 'Colours'), listed(o, 'colors', [['auto', t('كما هي (ألوان كاملة)', 'As they are (true colours)')], ['own', t('كاملة وثابتة (لا تتبع ألوان اللاعب الثاني والومضات)', 'True and fixed (they do not follow the second player’s colours and flashes)')], ['fighter', t('ألوان المقاتل الستة عشر', 'The fighter’s 16 colours')]], () => { layout(); draw(); })),
      o.colors === 'fighter' && flag(o, 'dither', t('تنقيط منتظم', 'Regular dithering'), draw),
      field(t('قراءة النقاط', 'Reading of the pixels'), listed(o, 'smooth', [['auto', t('تلقائي', 'Automatic')], ['yes', t('ناعمة', 'Smooth')], ['no', t('حادة', 'Sharp')]])),
      field(t('الخلفية', 'Background'), listed(o, 'ground', [['none', t('كما هي', 'As it is')], ['corner', t('أزل لون الزاوية', 'Remove the colour of the corner')], ['colour', t('أزل هذا اللون', 'Remove this colour')]], work)),
      o.ground === 'colour' && field(t('اللون', 'The colour'), el('input', {type: 'color', value: o.colour, data: {act: 'sf-colour'}, onchange: e => { o.colour = e.target.value; work(); }})),
      o.ground !== 'none' && field(t('التسامح في اللون، ونعومة الحافة', 'How near a colour may be, and a soft edge'), row(number(o, 'off', 0, work), number(o, 'soft', 0, work))),
      o.ground !== 'none' && flag(o, 'outer', t('من الأطراف فقط، وما بداخل الرسم يبقى', 'Only from the edges; what is inside the drawing stays'), work),
      rows.some(x => x.old) && flag(o, 'skip', t('تجاوز ما لم يتغير', 'Leave out what did not change'), draw),
    ].filter(Boolean));
    if (solid && o.ground === 'none') opts.append(el('p.note.sf-solid', {data: {act: 'sf-solid'}}, t(`${solid} من الصور بلا شفافية: خلفيتها ستظهر في اللعبة. يمكن إزالتها من خيار «الخلفية».`, `${solid} of the pictures have no clear pixels: their background will show in the game. “Background” can remove it.`)));
  }
  await work();
  const yes = await dialog(t('استيراد السبريتات', 'Bring in sprites'), [opts, says, known, list], [[t('ضعها', 'Put them in'), () => taken().length ? true : undefined], [t('إلغاء', 'Cancel'), null]]);
  if (!yes) return null;
  const same1 = stay();
  for (let w = null; w !== last;) { w = last; await w; }
  same1();
  const put = taken();
  if (!put.length) return toast(t('لم يبق ما يُستبدل بهذه الخيارات.', 'With these choices nothing is left to replace.')), null;
  const done = await replace(ref, put.map(x => ({id: x.id, group: x.to, picture: x.picture, ...x.at, colors: o.colors === 'auto' ? x.fixed ? 'own' : undefined : o.colors, dither: o.dither, smooth: o.smooth === 'auto' ? x.smooth : o.smooth === 'yes'})), t('استبدال ', 'Replace ') + (put.length === 1 ? cat.by.get(put[0].id).key : put.length + ' ' + t('سبريت', 'sprites')));
  toast(t(`استُبدل ${done.length} سبريت`, `${done.length} sprites replaced`), 'good');
  return done;
}
/* what stood there and the new one on one floor, at one scale, the anchor marked */
async function pairView(box, cat, x, p) {
  const was = await look(cat, x.id, x.to), z = {w: x.at.size[0], h: x.at.size[1], ox: x.at.origin[0], oy: x.at.origin[1]}, all = [was, z].filter(Boolean);
  const L = Math.max(...all.map(q => q.ox)), U = Math.max(...all.map(q => q.oy)), R = Math.max(...all.map(q => q.w - q.ox)), D = Math.max(...all.map(q => q.h - q.oy)), k = Math.min(2, 96 / (U + D), 110 / (L + R)), dpr = devicePixelRatio || 1;
  const now = new OffscreenCanvas(p.w, p.h);
  now.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(p.d.buffer, p.d.byteOffset, p.d.byteLength), p.w, p.h), 0, 0);
  for (const [q, img] of [[was, was?.img], [z, now]]) {
    const c = el('canvas.checks', {width: Math.ceil((L + R) * k * dpr), height: Math.ceil((U + D) * k * dpr), style: {width: Math.ceil((L + R) * k) + 'px'}}), g = c.getContext('2d');
    if (q) { g.imageSmoothingEnabled = (img.width / q.w) > k * dpr; g.imageSmoothingQuality = 'high'; g.drawImage(img, (L - q.ox) * k * dpr, (U - q.oy) * k * dpr, q.w * k * dpr, q.h * k * dpr); }
    g.strokeStyle = '#e8a04c';
    g.beginPath(); g.moveTo((L - 3) * k * dpr, U * k * dpr); g.lineTo((L + 3) * k * dpr, U * k * dpr); g.moveTo(L * k * dpr, (U - 3) * k * dpr); g.lineTo(L * k * dpr, (U + 3) * k * dpr); g.stroke();
    box.append(c);
  }
}
