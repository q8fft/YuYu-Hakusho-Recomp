// sprites.js - the task "sprites of a fighter" for an agent: one sprite, a group, a move or the whole fighter go out together on
// sheets with everything needed to keep the figure the same person; what comes back is cut, fitted, measured against the original and
// against its neighbours, shown before and after, tried in the running game, and goes into the pack only when it is accepted.
// Knows no agent (js/agents.js does) and holds no game data. What a task has to export: README.md.
import {S, t, el, api, edit, put, select, button, field, full, label, packId, ready, codeName, fileList} from '../js/core.js';
import {catalogue, pixels, replace, see} from '../js/sprites.js';
import {groupName as nameOf} from '../js/sprite_files.js';
import {colorsOf, quantise, findSprites, freeName} from '../js/art.js';
import {readPng, writePng} from '../js/png.js';
import {duel, command, play, awake} from '../js/live.js';
import {lab} from '../js/style_check.js';
import * as sh from './sheets.js';
import {brief} from './sprites_brief.js';

/* like: how much of the outline stays the same; colours: how far the colours may leave the fighter's (0: they are meant to) */
const KINDS = {
  raise: {ar: 'رفع الدقة', en: 'Raise the resolution', like: .82, colours: .07, factor: 4},
  detail: {ar: 'تحسين التفاصيل', en: 'Improve the detail', like: .78, colours: .09, factor: 4},
  redraw: {ar: 'إعادة الرسم', en: 'Redraw', like: .66, colours: .16, factor: 4},
  clothes: {ar: 'تغيير الثياب والألوان', en: 'Change clothes and colours', like: .6, colours: 0, factor: 1, must: true},
  style: {ar: 'تطوير النمط', en: 'Develop the style', like: .62, colours: 0, factor: 4},
  poses: {ar: 'وضعيات وصور أكثر', en: 'More poses and frames', like: .78, colours: .12, factor: 1},
  free: {ar: 'تعليمات حرة', en: 'Free instructions', like: .55, colours: 0, factor: 1, must: true},
};
const num = (x, d = 3) => +(+x).toFixed(d), hex = c => '#' + c.slice(0, 3).map(x => x.toString(16).padStart(2, '0')).join('').toUpperCase(), text = s => new TextEncoder().encode(s);
const png = p => writePng({w: p.w, h: p.h, rgba: new Uint8Array(p.d.buffer, p.d.byteOffset, p.d.byteLength)});
const canvasOf = p => { const c = el('canvas', {width: p.w, height: p.h}), x = c.getContext('2d'), m = x.createImageData(p.w, p.h); new Uint32Array(m.data.buffer).set(p.d); x.putImageData(m, 0, 0); return c; };
const groupName = g => g.kind === 'move' ? (g.name && typeof g.name === 'string' ? g.name : codeName(g.id)) : g.kind === 'own' ? (g.id === 'own:stance' ? t('وقفاته في الحزمة', "The pack's own stances") : t('مشهد ', 'Scene ') + g.id.slice(4)) : nameOf(g) || (typeof g.name === 'string' ? g.name : g.id);
const safe = (s, none = 'x') => s.replace(/[^\w.-]+/g, '-').replace(/^[-.]+|[-.]+$/g, '') || none;

// ---- what is chosen --------------------------------------------------------------------------------------------------------------
const idsOf = (g, all) => { const o = new Set(), add = id => { if (all.has(id)) o.add(id); }; if (!g) return []; for (const f of g.frames || []) add(f[0]); for (const l of g.ticks || []) for (const f of l) add(f[0]); for (const id of g.ids || []) add(id); return [...o]; };
async function chosen(what) {                                // in the order the animation shows them
  const c = await catalogue(what.ref), by = new Map(c.sprites.map(s => [s.id, s])), want = new Set(what.ids.filter(id => by.has(id))), order = new Set(), groups = c.groups || [], group = groups.find(g => g.id === what.group) || null;
  for (const g of [group, ...groups]) for (const id of idsOf(g, want)) order.add(id);
  for (const id of want) order.add(id);
  return {c, by, groups, group, order: [...order]};
}
/* a sprite as it stands there now: {w, h, d, ox, oy} in its own pixels, kx by ky of them one game pixel; size, origin in the game's */
async function shot(ref, id, group) {
  const p = await pixels(ref, id, {group: group || ''}), kx = p.w / p.size[0], ky = p.h / p.size[1];
  return {w: p.w, h: p.h, d: p.d, kx, ky, ox: p.origin[0] * kx, oy: p.origin[1] * ky, size: p.size, origin: p.origin};
}
const inGame = q => ({w: q.w / q.kx, h: q.h / q.ky, ox: q.ox / q.kx, oy: q.oy / q.ky});

// ---- the form ----------------------------------------------------------------------------------------------------------------------
const start = () => ({kind: 'raise', factor: 4, text: '', colours: 'free', per: 0, count: 2, poses: '', name: '', keep: false});
function form(what, wish, again) {
  const k = KINDS[wish.kind], set = (key, v) => { wish[key] = v; again(); };
  const n = (key, min, max, step = 1) => el('input', {type: 'number', min, max, step, value: String(wish[key]), data: {act: 'wish-' + key, key: 'wish-' + key}, onchange: e => { const v = +e.target.value; if (v >= min && v <= max) set(key, v); }});
  const words = (key, hint, rows = 3) => el('textarea', {rows, dir: 'auto', placeholder: hint, data: {act: 'wish-' + key, key: 'wish-' + key}, oninput: e => { wish[key] = e.target.value; }}, wish[key]);
  const hints = {clothes: t('مثلًا: معطف أسود طويل بحواف ذهبية بدل الأخضر', 'for example: a long black coat with golden edges in place of the green one'), style: t('مثلًا: خطوط أنظف وتظليل أقرب إلى الرسوم المتحركة', 'for example: cleaner lines, shading closer to an animated film'), free: t('اكتب ما تريد', 'Write what you want')};
  return [
    field(t('المطلوب', 'What to do'), select(Object.entries(KINDS).map(([id, x]) => [id, t(x.ar, x.en)]), wish.kind, v => { wish.kind = v; wish.factor = KINDS[v].factor; again(); }, {key: 'wish-kind'})),
    wish.kind === 'poses' && [field(t('كم صورة جديدة', 'How many new pictures'), n('count', 1, 64)), field(t('صف كل واحدة في سطر', 'Describe each on a line of its own'), words('poses', t('مثلًا: يرفع ذراعه اليمنى\nيقفز وركبتاه مثنيتان', 'for example: raises the right arm\njumps with bent knees'))),
      field(t('اسم التتابع الذي يجمعها', 'Name of the run that holds them'), el('input', {value: wish.name, dir: 'auto', data: {act: 'wish-name', key: 'wish-name'}, oninput: e => { wish.name = e.target.value; }}))],
    field(k.must ? t('صف ما تريد', 'Describe what you want') : t('ملاحظات أخرى (اختياري)', 'Anything else (optional)'), words('text', hints[wish.kind] || '')),
    el('div.cols', {}, field(t('الدقة', 'Resolution'), el('div.row', {}, [1, 2, 4, 8].map(f => button('×' + f, () => set('factor', f), wish.factor === f ? 'on' : '', 'factor-' + f)), n('factor', .5, 64, .5)), {hint: t('كم نقطة لكل نقطة من الأصل؛ الحجم الظاهر في اللعبة لا يتغير', 'Pixels for one pixel of the original; the size in the game stays')}),
      wish.factor === 1 && field(t('الألوان', 'Colours'), select([['free', t('ألوان حرة', 'Any colours')], ['fighter', t('ألوان المقاتل الخمسة عشر', "The fighter's fifteen colours")]], wish.colours, v => set('colours', v), {key: 'wish-colours'})),
      field(t('أشكال في الورقة الواحدة', 'Figures on one sheet'), select([[0, t('تلقائي', 'automatic')], ...[1, 2, 3, 4, 6, 8, 12, 16, 24].map(x => [x, String(x)])], wish.per, v => set('per', +v), {key: 'wish-per'}), {hint: t('أقل: تفاصيل أكثر لكل شكل. أكثر: أوراق أقل.', 'Fewer: more detail for each. More: fewer sheets.')})),
    wish.factor > 1 && el('label.check', {}, el('input', {type: 'checkbox', checked: !!wish.keep, data: {act: 'wish-keep'}, onchange: e => { wish.keep = e.target.checked; }}), t('إن جاءت بدقة أعلى من المطلوب فأبقها كما جاءت', 'If they come finer than asked, keep them as they came'))];
}
const missing = (what, wish) => !what.ids?.length ? t('لم يُختر سبريت.', 'No sprite is chosen.') : KINDS[wish.kind].must && !wish.text.trim() ? t('صف ما تريد أولًا.', 'Describe what you want first.') : null;
async function thumbs(what) {
  const {order, by} = await chosen(what), list = order.slice(0, 40), o = [];
  for (const id of list) { const p = await shot(what.ref, id, what.group), c = canvasOf(p), z = Math.min(1.5, 96 / p.size[1], 110 / p.size[0]); c.style.cssText = `width:${p.size[0] * z}px;height:${p.size[1] * z}px;image-rendering:${fine(p)}`; o.push(el('span.pic', {title: by.get(id).key || id}, c)); }
  return [...o, order.length > list.length && el('span.note', {}, `+ ${order.length - list.length}`)];
}
async function title(what, wish) {
  const {order, group} = await chosen(what), k = KINDS[wish.kind];
  return t(k.ar, k.en) + ' · ' + label('fighters', what.ref) + (group ? ' · ' + groupName(group) : '') + ' · ' + (wish.kind === 'poses' ? t(`${wish.count} جديدة`, `${wish.count} new`) : order.length === 1 ? t('سبريت واحد', 'one sprite') : t(`${order.length} سبريتات`, `${order.length} sprites`));
}

// ---- going out ------------------------------------------------------------------------------------------------------------------------
/* the jobs, one after the other: [{title, files, brief, data, pictures}]. earlier: {items, remark}, the round before this one */
async function prepare(what, wish, {can = {}, earlier = null} = {}) {
  const {c, by, groups, group, order} = await chosen(what), colors = (await colorsOf(what.ref)).first.slice(1, 16), all = new Set(c.sprites.map(s => s.id)), poses = wish.kind === 'poses';
  let list = [];
  for (const [i, id] of order.entries()) {
    const s = by.get(id), key = s.key || id;
    list.push({n: i + 1, id, key, part: s.part, q: await shot(what.ref, id, what.group), name: String(i + 1).padStart(order.length > 99 ? 3 : 2, '0') + '_' + safe(key), old: earlier?.items.find(x => x.id === id)?.after || null});
  }
  const stand = await shot(what.ref, idsOf(groups.find(g => g.kind === 'stance'), all)[0] || order[0], ''), used = new Set();
  for (const q of [...list.map(x => x.q), stand]) for (const v of q.d) if (v >>> 24 > 127) used.add((v & 0xF8F8F8) >>> 0);
  const ground = sh.groundFor([...colors, ...[...used].slice(0, 600).map(sh.rgb)]);
  const game = x => x.game || inGame(x.q), mid = l => l.sort((a, b) => a - b)[l.length >> 1], sheets = [], factor = wish.factor;
  const how = {scale: wish.per ? 1 : Math.max(4, factor), sizes: can.sheets?.length ? can.sheets : undefined, fixed: can.makePictures ? 'hard' : false}, per = wish.per || (can.makePictures ? 6 : 12);
  if (poses) {                                                // the new ones stand in empty cells of their own beside a few that are there already
    const lines = wish.poses.split('\n').map(x => x.trim()).filter(Boolean), g = [inGame(stand), ...list.map(x => inGame(x.q))], most = f => Math.max(...g.map(f));
    const room = {ox: most(q => q.ox) + 8, oy: most(q => q.oy) + 8}, cell = {...room, w: room.ox + most(q => q.w - q.ox) + 8, h: room.oy + most(q => q.h - q.oy)}, show = list.slice(0, 3).map(x => ({...x, ref: true, old: null}));
    list = Array.from({length: wish.count}, (_, i) => ({n: i + 1, new: i + 1, key: t('جديدة ', 'new ') + (i + 1), text: lines[i] || (lines.length ? lines.at(-1) + ' (the next moment of it)' : ''), q: null, game: cell, name: 'new_' + String(i + 1).padStart(2, '0'), old: earlier?.items.find(x => x.new === i + 1)?.after || null}));
    const all = [...show, ...list].slice(0, Math.max(2, per)), y = sh.layout(all.map(game), {...how, per: all.length}), beside = show.slice(0, Math.max(0, y.count - 1)), each = Math.max(1, y.count - beside.length);
    for (let i = 0; i < list.length; i += each) sheets.push({y, items: [...beside, ...list.slice(i, i + each)]});
  } else {                                                    // very large ones (lying, with an effect) get sheets of their own: one scale, but no wasted room
    const w = mid(list.map(x => game(x).w)), h = mid(list.map(x => game(x).h)), big = x => game(x).w > 1.8 * w || game(x).h > 1.8 * h;
    for (const set of [list.filter(x => !big(x)), list.filter(big)]) if (set.length) { const y = sh.layout(set.map(game), {...how, per}); for (let i = 0; i < set.length; i += y.count) sheets.push({y, items: set.slice(i, i + y.count)}); }
  }
  const K = Math.max(1, ...sheets.flatMap(s => s.items).filter(x => x.q).map(x => Math.round(x.q.kx)));      // pixels of the single files for a game pixel
  sheets.forEach((s, i) => { const f = v => Math.ceil(v / s.y.scale); Object.assign(s, {n: i + 1, file: `sheet-${i + 1}.png`, canvas: {w: f(s.y.cell[0]), h: f(s.y.cell[1]), ax: Math.floor(s.y.anchor[0] / s.y.scale), ay: Math.floor(s.y.anchor[1] / s.y.scale), k: K}}); });
  const refs = await around(what, stand, sheets[0].y, ground, {c, group, order}), parts = [], palette = colors.map(hex), shown = timing(group), out = [];
  const once = can.makePictures ? 2 : 3;                      // so many sheets in one job; of a longer row the first is one sheet alone, which the others then follow
  for (let i = 0; i < sheets.length;) { const n = !i && sheets.length > once ? 1 : once; parts.push(sheets.slice(i, i + n)); i += n; }
  for (const [i, part] of parts.entries()) {
    const files = {}, rows = [];
    for (const [name, p] of Object.entries(refs)) files['input/' + name] = await png(p);
    for (const s of part) {
      const C = s.canvas;
      files['input/' + s.file] = await png(sh.sheet(s.y, s.items.map(x => x.q), ground));
      if (s.items.some(x => x.old)) files[`input/earlier-${s.n}.png`] = await png(sh.sheet(s.y, s.items.map(x => x.old || x.ref && x.q), ground));
      for (const [cell, x] of s.items.entries()) {
        if (x.q) { const p = {w: C.w * K, h: C.h * K, d: new Uint32Array(C.w * C.h * K * K)}, a = K / x.q.kx, b = K / x.q.ky; sh.place(p, x.q, C.ax * K - x.q.ox * a, C.ay * K - x.q.oy * b, a, b); files[`input/frames/${x.name}.png`] = await png(p); }
        rows.push({n: x.n, name: x.name, id: x.id, key: x.key, part: x.part, new: x.new, ref: x.ref, text: x.text, sheet: s.n, cell, time: shown.get(x.id)});
      }
    }
    const data = {ground, palette, factor, sheets: part.map(s => ({n: s.n, file: s.file, layout: s.y, canvas: s.canvas})), items: rows}, of = [i + 1, parts.length], sheetOf = r => data.sheets.find(s => s.n === r.sheet);
    files['job.json'] = text(JSON.stringify({yyh_job: 1, task: 'sprites', kind: wish.kind, wish: wish.text, factor, ground: hex(ground), palette, part: of,
      sheets: data.sheets.map(s => ({in: 'input/' + s.file, out: 'output/' + s.file, size: [s.layout.w, s.layout.h], cell: s.layout.cell, anchor: s.layout.anchor, pixels_per_game_pixel: num(s.layout.scale)})),
      figures: rows.map(r => { const {layout: y, canvas: C} = sheetOf(r); return {n: r.n, name: r.name, key: r.key, new: !!r.new, only_to_look_at: !!r.ref, text: r.text, sheet: r.sheet, cell: [...sh.cellAt(y, r.cell), ...y.cell], in: r.new ? null : `input/frames/${r.name}.png`, out: r.ref ? null : `output/frames/${r.name}.png`,
        in_canvas: [C.w * K, C.h * K], in_anchor: [C.ax * K, C.ay * K], out_canvas: [Math.round(C.w * factor), Math.round(C.h * factor)], out_anchor: [num(C.ax * factor), num(C.ay * factor)], shown: r.time}; })}, null, 1));
    const words = brief({wish, can, rows, data, ground: hex(ground), palette, group, part: of, remark: earlier?.remark, neighbours: !!refs['neighbours.png'], K});
    files['brief.md'] = text(words);
    out.push({title: await title(what, wish) + (parts.length > 1 ? ` (${i + 1}/${parts.length})` : ''), files, brief: words, data, pictures: [...part.map(s => 'input/' + s.file), ...part.map(s => `input/earlier-${s.n}.png`).filter(n => files[n]), ...Object.keys(refs).map(n => 'input/' + n)]});
  }
  return out;
}
function timing(g) {                                         // when each is shown, in words: "4-9, 22-25"
  const o = new Map();
  let at = 0;
  for (const [id, n] of g?.frames || []) { o.set(id, [...(o.get(id) || []), [at, at + n - 1]]); at += n; }
  (g?.ticks || []).forEach((l, k) => { for (const [id] of l) { const r = o.get(id) || []; if (r.length && r.at(-1)[1] >= k - 1) r.at(-1)[1] = k; else r.push([k, k]); o.set(id, r); } });
  for (const [id, l] of o) o.set(id, l.slice(0, 6).map(([a, b]) => a === b ? String(a) : a + '-' + b).join(', ') + (l.length > 6 ? ', ...' : ''));
  return o;
}
async function around(what, stand, y, ground, {c, group, order}) {       // the standing fighter, and what plays beside the chosen ones
  const g = inGame(stand), cell = [Math.ceil((g.w + 16) * y.scale), Math.ceil((g.h + 12) * y.scale)], alone = {scale: y.scale, cols: 1, rows: 1, w: cell[0], h: cell[1], cell, anchor: [Math.round((g.ox + 8) * y.scale), Math.round((g.oy + 6) * y.scale)]}, o = {'reference.png': sh.sheet(alone, [stand], ground)};
  const run = idsOf(group, new Set(c.sprites.filter(s => s.part !== 'effect').map(s => s.id))), others = run.filter((id, i) => !order.includes(id) && [run[i - 1], run[i + 1]].some(x => order.includes(x))).slice(0, 6);
  if (others.length) { const q = await Promise.all(others.map(id => shot(what.ref, id, what.group))); o['neighbours.png'] = sh.sheet(sh.layout(q.map(inGame), {scale: 4, per: 6, fixed: false}), q, ground); }
  return o;
}
/* for the second job and those after it: the first one's figures as a further reference. items: those accepted, or all that can be used */
async function follow(data, items) {
  const good = items.filter(x => x.after && x.state !== 'bad').slice(0, 8), y0 = data.sheets[0].layout;
  if (!good.length) return {files: {}, pictures: []};
  const y = sh.layout(good.map(x => inGame(x.after)), {scale: y0.scale, per: 8, sizes: [[y0.w, y0.h]], fixed: 'hard'});
  return {files: {'input/made.png': await png(sh.sheet(y, good.map(x => x.after), data.ground))}, pictures: ['input/made.png']};
}

// ---- coming back ---------------------------------------------------------------------------------------------------------------------------
async function decode(bytes) {
  if (bytes[0] === 0x89 && bytes[1] === 0x50) { const p = await readPng(bytes), d = new Uint32Array(p.rgba.slice().buffer); for (let i = 0; i < d.length; i++) if (!(d[i] >>> 24)) d[i] = 0; return {w: p.w, h: p.h, d}; }
  const b = await createImageBitmap(new Blob([bytes])), c = new OffscreenCanvas(b.width, b.height).getContext('2d');
  c.drawImage(b, 0, 0);
  return {w: b.width, h: b.height, d: new Uint32Array(c.getImageData(0, 0, b.width, b.height).data.buffer)};
}
const PIC = /\.(png|jpe?g|webp|gif|bmp)$/i;
/* single files, each the cell of its figure (or the bare figure), side by side on one sheet: they are fitted together like any other */
async function together(ones, {C, before, read, ground, palette}) {
  const ps = [];
  for (const n of ones) ps.push(n ? await read(n) : null);
  const got = ps.filter(Boolean);
  if (!got.length) return null;
  const cells = got.filter(p => Math.abs(p.w / p.h / (C.w / C.h) - 1) < .03).length * 2 >= got.length, k = Math.max(1, Math.ceil(Math.max(...got.map(p => cells ? p.w / C.w : 1)) - .02));
  const y = {scale: k, cell: [C.w * k, C.h * k], anchor: [C.ax * k, C.ay * k], cols: ones.length, rows: 1, w: C.w * k * ones.length, h: C.h * k};
  const on = ps.map((p, i) => {
    if (!p) return null;
    const q = sh.dust(sh.unground(p, sh.findGround(p, ground), null, palette), cells ? .6 * p.w * p.h / C.w / C.h : 2), b = sh.bounds(q), g = before[i] && inGame(before[i]);
    if (cells) return {...q, kx: q.w / C.w, ky: q.h / C.h, ox: C.ax * q.w / C.w, oy: C.ay * q.h / C.h};
    if (!b) return null;
    const z = g ? b.h / g.h : q.h / C.h;                       // only the figure: one scale both ways, its feet and its middle where the original has them
    return {...sh.clip(q, b), kx: z, ky: z, ox: (g ? g.ox - g.w / 2 : 0) * z + b.w / 2, oy: (g ? g.oy - g.h : 0) * z + b.h};
  });
  return {y, p: sh.sheet(y, on), how: 'frames'};
}
/* the figures did not stay in their cells: each is looked for, and stands where its original stood, all of them in one scale */
function found({y, p}, before) {
  const px = y.scale * p.w / y.w, boxes = findSprites(p, Math.round(px * 1.5)).filter(b => b.w * b.h > 60 * px * px);
  if (boxes.length !== before.length || !before.every(Boolean)) return null;
  const k = boxes.map((b, i) => b.h / inGame(before[i]).h).sort((a, b) => a - b)[boxes.length >> 1], z = {...y, scale: k, cell: y.cell.map(v => Math.ceil(v / y.scale * k)), anchor: y.anchor.map(v => Math.round(v / y.scale * k))};
  z.w = z.cell[0] * z.cols; z.h = z.cell[1] * z.rows;
  return {y: z, how: 'found', p: sh.sheet(z, boxes.map((b, i) => { const g = inGame(before[i]); return {...sh.clip(p, b), kx: k, ky: k, ox: (g.ox - g.w / 2) * k + b.w / 2, oy: (g.oy - g.h) * k + b.h}; }))};
}
/* job: {data, what, wish, files: [[name, size, time]], read(name) -> bytes} -> {items, notes}. An item: {n, name, id, key, new,
 * before, after: {w, h, d, ox, oy, kx, ky} or null, fit, state: 'ok' | 'warn' | 'bad', why: [[code, words]]} */
async function collect(job) {
  const {data, wish, what} = job, kind = KINDS[wish.kind], notes = [], items = [], there = job.files.map(f => f[0]).filter(n => n.startsWith('output/') && PIC.test(n)), bare = n => n.toLowerCase().replace(PIC, '');
  const palette = data.palette.map(c => [1, 3, 5].map(i => parseInt(c.slice(i, i + 2), 16)));
  const own = kind.colours ? palette : [];                     // what may get other clothes tells its colours itself
  const single = r => there.find(n => bare(n) === 'output/frames/' + r.name.toLowerCase()) || there.find(n => bare(n).split('/').at(-1) === r.name.toLowerCase()) || there.find(n => !/sheet/i.test(n) && new RegExp('(^|/)' + (r.new ? 'new[_-]?0*' + r.new : '0*' + r.n) + '([^0-9/][^/]*)?$').test(bare(n).slice(7)));
  const read = async n => { try { return await decode(await job.read(n)); } catch { notes.push(['unreadable', t('لا يُقرأ الملف ', 'This file cannot be read: ') + n]); return null; } };
  for (const s of data.sheets) {
    const rows = data.items.filter(r => r.sheet === s.n), y = s.layout, C = s.canvas, before = [];
    for (const r of rows) { if (r.new) { before.push(null); continue; } const p = await decode(await job.read(`input/frames/${r.name}.png`)), b = sh.bounds(p) || {x: 0, y: 0, w: 1, h: 1}; before.push({...sh.clip(p, b), ox: C.ax * C.k - b.x, oy: C.ay * C.k - b.y, kx: C.k, ky: C.k}); }
    const ones = rows.map(r => r.ref ? null : single(r)), need = rows.filter(r => !r.ref).length, count = ones.filter(Boolean).length;
    const sheet = there.find(n => bare(n) === 'output/sheet-' + s.n) || (data.sheets.length === 1 && !count ? there.length === 1 ? there[0] : there.find(n => /sheet|result|output|final/i.test(n.slice(7))) : null);
    let from = null, like = before;
    if (count && (!sheet || count === need)) { like = before.map((b, i) => rows[i].ref ? null : b); from = await together(ones, {C, before: like, read, ground: data.ground, palette: own}); }
    else if (sheet) {
      const raw = await read(sheet);
      if (raw) {
        const g = sh.findGround(raw, data.ground), O = sh.sheet(y, before), kx = raw.w / y.w, ky = raw.h / y.h;
        if (!g) notes.push(['ground', t(`لم تأت الورقة ${s.n} على أرضية سادة، فقد يبقى منها شيء حول الأشكال.`, `Sheet ${s.n} did not come on a plain ground; some of it may stay around the figures.`)]);
        from = {y, how: 'sheet', p: sh.dust(sh.unground(raw, g, (a, b) => !(O.d[Math.min(O.h - 1, b / ky | 0) * O.w + Math.min(O.w - 1, a / kx | 0)] >>> 24), own), .6 * kx * ky * y.scale ** 2)};
      }
    }
    let after = rows.map(() => null), fits = after;
    if (from) {
      let fit = sh.fitSheet(from.y, like, from.p);
      if (from.how === 'sheet' && fit.mark < kind.like * .6) {
        const other = found(from, like), again = other && sh.fitSheet(other.y, like, other.p);
        if (again && again.mark > fit.mark + .1) { from = other; fit = again; notes.push(['found', t('لم تبق الأشكال في خاناتها، فأُعيد كل منها إلى موضع أصله.', 'The figures did not stay in their cells; each was put back where its original stood.')]); }
      }
      if (fit.moved) notes.push(['fitted', t(`عُدّلت الورقة ${s.n} كلها معًا: أزيحت ${num(-fit.shift[0], 1)}، ${num(-fit.shift[1], 1)} نقطة من نقاط اللعبة، وصار قياسها ${num(100 / fit.grown[1], 1)}%.`, `Sheet ${s.n} was put right as a whole: moved by ${num(-fit.shift[0], 1)}, ${num(-fit.shift[1], 1)} game pixels, scaled to ${num(100 / fit.grown[1], 1)}%.`)]);
      after = rows.map((r, i) => r.ref ? null : sh.cut(from.y, from.p, fit.T, i, {factor: wish.keep ? 0 : wish.factor, game: wish.factor === 1}));
      fits = rows.map((r, i) => like[i] && after[i] ? sh.fitOne(from.y, like, from.p, fit.T, i) : null);
    }
    if (wish.factor === 1 && wish.colours === 'fighter') { const c = (await colorsOf(what.ref)).first; for (const q of after) if (q) { q.numbers = quantise(q, c); q.d = Uint32Array.from(q.numbers, v => v ? sh.abgr(...c[v]) : 0); } }
    rows.forEach((r, i) => { if (!r.ref) items.push({...r, tall: Math.max(0, ...before.filter(Boolean).map(b => inGame(b).oy)), before: before[i], after: after[i], fit: fits[i], why: [], state: 'ok', came: !!from && (from.how !== 'frames' || !!ones[i])}); });
  }
  judge(items, {kind, wish, palette, order: await pairs(what, items)});
  if (!there.length) notes.push(['none', t('لم تأت أي صورة.', 'No picture came.')]);
  else if (!items.some(x => x.after)) notes.push(['nothing', t('جاءت ملفات، لكن لا شيء منها يصلح لهذه الرسوم.', 'Files came, but none of them fits these sprites.')]);
  return {items, notes};
}
async function pairs(what, items) {                         // which of them follow each other in the animation
  const {group} = await chosen(what).catch(() => ({})), at = new Map(items.filter(x => x.id).map(x => [x.id, x])), o = new Map(), add = (a, b) => { if (a !== b && at.has(a) && at.has(b)) o.set(a + b, [at.get(a), at.get(b)]); };
  const l = group?.frames?.map(f => f[0]);
  if (l) l.forEach((id, i) => add(id, l[(i + 1) % l.length]));
  else (group?.ticks || []).forEach((f, k, all) => { if (k) for (const [a] of all[k - 1]) if (!f.some(x => x[0] === a)) for (const [b] of f) if (!all[k - 1].some(x => x[0] === b)) add(a, b); });
  return [...o.values()];
}
/* what can be said of each with certainty; "bad" cannot be used, about "warn" the owner decides */
function judge(items, {kind, wish, palette, order}) {
  const say = (x, code, ar, en, state = 'warn') => { x.why.push([code, t(ar, en)]); if (state === 'bad' || x.state === 'ok') x.state = state; }, near = 1.6 - kind.like * .7, pc = v => Math.round(100 * v);
  for (const x of items) {
    if (!x.came) { say(x, 'missing', 'لم تأت.', 'It did not come.', 'bad'); continue; }
    if (!x.after || sh.area(x.after) < (x.before ? Math.max(4, sh.area(x.before) * .08) : 40)) { say(x, 'empty', 'جاءت فارغة.', 'It came empty.', 'bad'); x.after = null; continue; }
    const f = x.fit, q = inGame(x.after);
    if (f) {
      if (f.best < .3) { say(x, 'other', 'ليست هذه الوضعية: لا يكاد شيء منها يقع حيث كان الأصل.', 'It is another pose: hardly anything of it lies where the original was.', 'bad'); continue; }
      const away = num(Math.hypot(f.dx, f.dy), 1), at = `(${num(f.dx, 1)}, ${num(f.dy, 1)})`;
      if (away > near) say(x, 'shift', `منزاحة ${away} نقطة عن موضع الأصل ‎${at}.`, `It stands ${away} pixels off the original's place ${at}.`);
      if (f.size > 1.07) say(x, 'size', `أكبر من الأصل بنحو ${pc(f.size - 1)}%.`, `About ${pc(f.size - 1)}% larger than the original.`);
      if (f.size < .93) say(x, 'size', `أصغر من الأصل بنحو ${pc(1 - f.size)}%.`, `About ${pc(1 - f.size)}% smaller than the original.`);
      if (f.best < kind.like) say(x, 'outline', `حدودها غير حدود الأصل (تتطابق ${pc(f.best)}%).`, `Its outline is not the original's (${pc(f.best)}% the same).`);
      // an agent without a picture generator may only smooth the edges and call it a finer drawing
      if ((x.kept = sh.kept(x.before, x.after, f)) > (wish.factor > 1 ? .93 : .995)) say(x, 'same', wish.factor > 1 ? `لم تُرسم من جديد: تكاد تكون الأصل مكبَّرًا (${pc(x.kept)}% من نقاطها كما كانت).` : 'لم يتغير فيها شيء.', wish.factor > 1 ? `It was not drawn anew: it is hardly more than the original enlarged (${pc(x.kept)}% of it is as it was).` : 'Nothing in it has changed.');
    } else if (x.new) {
      if (q.h < x.tall * .3) say(x, 'size', 'صغيرة بالنسبة إلى جسم المقاتل.', "It is small for the fighter's body.");
      if (q.h - q.oy > 6) say(x, 'shift', 'تنزل تحت خط الأرض.', 'It reaches below the floor.');
    }
    if (x.after.edge) say(x, 'cut', 'تلامس حافة خانتها، فقد يكون جزء منها مقطوعًا.', 'It touches the border of its cell; a part of it may be cut off.');
    const k = Math.min(x.after.kx, x.after.ky);
    if (wish.factor > 1 && k < wish.factor * .9) say(x, 'coarse', `جاءت بدقة ×${num(k, 1)} والمطلوب ×${wish.factor}.`, `It came at ×${num(k, 1)}; ×${wish.factor} was wanted.`);
  }
  const use = items.filter(x => x.after && x.fit && x.part !== 'effect' && x.state !== 'bad'), want = palette.map(c => [1, ...lab(...c)]);
  for (const x of use) x.tones = sh.colourOf(x.before, x.after, palette, x.fit);
  if (kind.colours) for (const x of use) if ((x.gap = sh.colourGap(x.tones, want)) > kind.colours) say(x, 'colours', 'ألوانها ابتعدت عن ألوان المقاتل.', "Its colours have left the fighter's.");
  if (use.length > 2) { const mid = sh.middle(use.map(x => x.tones)); for (const x of use) if ((x.among = sh.colourGap(x.tones, mid)) > .055) say(x, 'differs', 'ألوانها تختلف عن بقية الصور.', 'Its colours differ from those of the other pictures.'); }
  for (const [a, b] of order) {                                // from one to the next: movement the original does not have
    if (!a.fit || !b.fit || !a.after || !b.after) continue;
    const off = x => Math.hypot(x.fit.dx, x.fit.dy) + 20 * Math.abs(x.fit.size - 1), [x, y] = off(a) > off(b) ? [a, b] : [b, a];
    if ((Math.hypot(a.fit.dx - b.fit.dx, a.fit.dy - b.fit.dy) > 1.5 || Math.abs(a.fit.size / b.fit.size - 1) > .07) && !x.why.some(w => w[0] === 'jump')) say(x, 'jump', `تقفز في الحركة بينها وبين الصورة ${y.n}.`, `It jumps in the animation between it and picture ${y.n}.`);
  }
}
/* for this wish and an agent without a picture generator: what is to be expected of it. The owner chooses */
function advice(wish) {
  return ['raise', 'detail', 'redraw', 'style', 'poses'].includes(wish.kind)
    ? t(`ليس لدى هذا الوكيل مولّد صور، و«${KINDS[wish.kind].ar}» رسم جديد: يعمل ببرامج يكتبها، وغالبًا ما يعود الأصل مكبَّرًا بحواف أنعم. المراجعة تبيّن ما لم يُرسم من جديد. هو أنسب لتغيير الألوان.`, `This agent has no picture generator, and "${KINDS[wish.kind].en}" means new drawing: it works with programs it writes, and mostly the original comes back enlarged with smoother edges. The review shows what was not drawn anew. It is better at changing colours.`)
    : t('ليس لدى هذا الوكيل مولّد صور؛ يعمل على النقاط ببرامج يكتبها. يصلح لتغيير الألوان أكثر من رسم ثياب جديدة.', 'This agent has no picture generator; it works on the pixels with programs it writes. It is better at changing colours than at drawing new clothes.');
}
/* each of these by itself onto the place of its original: only when the owner asks for it, and seen in the animation at once */
function align(items) {
  let n = 0;
  for (const x of items) {
    const f = x.fit, a = x.after;
    if (!a || !f || !f.dx && !f.dy && f.size === 1) continue;
    if (a.kx === 1) { a.ox += Math.round(f.dx); a.oy += Math.round(f.dy); } else { a.ox += f.dx * a.kx; a.oy += f.dy * a.ky; a.kx *= f.size; a.ky *= f.size; }
    x.why = x.why.filter(w => !['shift', 'jump', ...(a.kx === 1 ? [] : ['size'])].includes(w[0]));
    x.fit = {...f, dx: 0, dy: 0, size: 1};
    if (x.state === 'warn' && !x.why.length) x.state = 'ok';
    n++;
  }
  return n;
}

// ---- before and after ------------------------------------------------------------------------------------------------------------------------------
const fine = q => q.kx > 1.5 ? 'auto' : 'pixelated';
/* both with their standing points together, side by side, and one over the other with a slider */
function compare(x) {
  const a = x.before && inGame(x.before), b = x.after && inGame(x.after), all = [a, b].filter(Boolean);
  if (!all.length) return el('div.ag-pair', {}, '✖');
  const L = Math.max(...all.map(g => g.ox)), U = Math.max(...all.map(g => g.oy)), W = L + Math.max(...all.map(g => g.w - g.ox)), H = U + Math.max(...all.map(g => g.h - g.oy)), z = Math.min(3, (b && a ? 128 : 200) / W, 200 / H);
  const one = (q, g) => { const c = canvasOf(q); c.style.cssText = `left:${(L - g.ox) * z}px;top:${(U - g.oy) * z}px;width:${g.w * z}px;height:${g.h * z}px;image-rendering:${fine(q)}`; return c; };
  const box = (...k) => el('div.ag-box', {style: {width: W * z + 'px', height: H * z + 'px'}}, k), side = el('div.ag-pair', {dir: 'ltr'}, a && box(one(x.before, a)), b ? box(one(x.after, b)) : box(el('span', {}, '✖')));
  if (!a || !b) return side;
  const under = el('div.ag-over', {}, one(x.before, a)), over = el('div.ag-over', {}, one(x.after, b)), line = el('i.ag-line'), set = v => { over.style.clipPath = `inset(0 0 0 ${v}%)`; under.style.clipPath = `inset(0 ${100 - v}% 0 0)`; line.style.left = v + '%'; };
  set(50);
  return el('div', {}, side, el('details', {}, el('summary', {data: {act: 'over-' + x.n}}, t('واحدة فوق الأخرى', 'One over the other')), el('div', {dir: 'ltr'}, box(under, over, line),
    el('input', {type: 'range', min: 0, max: 100, value: '50', 'aria-label': t('قبل وبعد', 'Before and after'), data: {act: 'slide-' + x.n}, oninput: e => set(+e.target.value)}))));
}
const A = {group: null, speed: 1, on: true};
const alive = e => { if (e.isConnected) e.dataset.seen = 1; return e.isConnected || !e.dataset.seen; };      // until it has left the page
/* the whole animation twice: as it was, and with the chosen ones in it. now(): the numbers of those; again(): draw this part afresh */
async function whole(items, {what, now, again}) {
  const {c, groups, group} = await chosen(what), mine = new Set(items.filter(x => x.after && x.id).map(x => x.id)), fits = groups.filter(g => idsOf(g, mine).length);
  if (!fits.length) return items.some(x => x.new && x.after) ? strip(items, now) : null;
  const g = fits.find(x => x.id === A.group) || fits.find(x => x === group) || fits[0], list = idsOf(g, new Set(c.sprites.map(s => s.id))).slice(0, 200), was = new Map(), next = new Map();
  for (const x of items) if (x.id) { if (x.before) was.set(x.id, {g: inGame(x.before), c: canvasOf(x.before)}); if (x.after) next.set(x.id, {n: x.n, g: inGame(x.after), c: canvasOf(x.after)}); }
  for (const id of list) if (!was.has(id)) { const q = await shot(what.ref, id, g.id).catch(() => null); if (q) was.set(id, {g: inGame(q), c: canvasOf(q)}); }
  const steps = g.ticks?.length ? g.ticks : (g.frames || list.map(id => [id, 10])).flatMap(([id, n]) => Array.from({length: Math.max(1, n)}, () => [[id, 0, 0, 0]]));
  let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
  for (const s of steps) for (const [id, x, y, flip] of s) for (const p of [was.get(id), next.get(id)]) if (p) { const l = flip & 1 ? p.g.w - p.g.ox : p.g.ox; x0 = Math.min(x0, x - l); x1 = Math.max(x1, x - l + p.g.w); y0 = Math.min(y0, y - p.g.oy); y1 = Math.max(y1, y - p.g.oy + p.g.h); }
  x0 = Math.max(x0, -200); y0 = Math.max(y0, -200); x1 = Math.min(x1, 460); y1 = Math.min(y1, 430);
  const k = Math.max(1, Math.min(4, 360 / (x1 - x0), 360 / (y1 - y0))), make = act => el('canvas.ag-move', {width: Math.ceil((x1 - x0) * k), height: Math.ceil((y1 - y0) * k), data: {act}}), one = make('move-before'), two = make('move-after');
  let tick = 0, last = performance.now(), owed = 0;
  const at = el('input', {type: 'range', min: 0, max: steps.length - 1, value: '0', dir: 'ltr', 'aria-label': t('اللحظة', 'The moment'), data: {act: 'move-at'}, oninput: e => { A.on = false; tick = +e.target.value; draw(); }});
  const draw = () => {
    const use = now();
    for (const [cv, after] of [[one, false], [two, true]]) {
      const x = cv.getContext('2d');
      x.setTransform(1, 0, 0, 1, 0, 0); x.clearRect(0, 0, cv.width, cv.height);
      for (const [id, X, Y, flip, , , , , down] of [...steps[tick]].reverse()) {       // the first in the list stands in front
        const n = after && next.get(id), p = n && use.has(n.n) ? n : was.get(id);
        if (!p) continue;
        x.setTransform(flip & 1 ? -k : k, 0, 0, flip & 2 || down ? -k : k, (X - x0) * k, (Y - y0) * k);
        x.imageSmoothingEnabled = p.c.width > p.g.w * 1.5;
        x.drawImage(p.c, -p.g.ox, -p.g.oy, p.g.w, p.g.h);
      }
    }
    at.value = String(tick);
    two.dataset.tick = tick;
  };
  const go = time => { if (!alive(two)) return; if (A.on) { owed += Math.min(6, (time - last) * .06 * A.speed); if (owed >= 1) { tick = (tick + Math.floor(owed)) % steps.length; owed %= 1; draw(); } } last = time; requestAnimationFrame(go); };
  draw();
  requestAnimationFrame(go);
  return el('div.ag-whole', {}, el('div.row', {}, button('⏯', () => { A.on = !A.on; }, 'main', 'move-play'), select([[.25, '¼×'], [.5, '½×'], [1, '1×']], A.speed, v => { A.speed = +v; }, {key: 'move-speed'}), at, fits.length > 1 && select(fits.map(x => [x.id, groupName(x)]), g.id, v => { A.group = v; again(); }, {key: 'move-group'})),
    el('div.ag-moves', {dir: 'ltr'}, el('figure', {}, one, el('figcaption', {}, t('قبل', 'Before'))), el('figure', {}, two, el('figcaption', {}, t('بعد، بما اختير منها', 'After, with the chosen ones')))));
}
function strip(items, now) {                                 // new pictures have no animation yet: one after the other on one floor
  const l = items.filter(x => x.after), all = l.map(x => inGame(x.after)), L = Math.max(...all.map(g => g.ox)), U = Math.max(...all.map(g => g.oy)), W = L + Math.max(...all.map(g => g.w - g.ox)), H = U + Math.max(...all.map(g => g.h - g.oy)), k = Math.min(4, 300 / H), cv = el('canvas.ag-move', {width: Math.ceil(W * k), height: Math.ceil(H * k), data: {act: 'move-after'}}), x = cv.getContext('2d'), pics = l.map(i => canvasOf(i.after));
  let at = 0;
  const timer = setInterval(() => { if (alive(cv)) step(); else clearInterval(timer); }, 160), step = () => { const use = l.map((_, n) => n).filter(n => now().has(l[n].n)); x.clearRect(0, 0, cv.width, cv.height); if (!use.length) return; const n = use[at++ % use.length], g = all[n]; x.drawImage(pics[n], (L - g.ox) * k, (U - g.oy) * k, g.w * k, g.h * k); };
  step();
  return el('div.ag-whole', {dir: 'ltr'}, cv);
}

// ---- in the game -------------------------------------------------------------------------------------------------------------------------------------
const place = x => { const g = inGame(x.after); return {size: [num(g.w), num(g.h)], origin: [num(g.ox), num(g.oy)]}; };
const trying = () => !!S.trying?.trial;
/* the pack stays as it is: the pictures stand in a folder no pack reads, and one more pack in the engine's memory names them */
async function trial(items, {what, way}) {
  const list = items.filter(x => x.after && x.id), {group, groups, by} = await chosen(what), art = {}, more = {trial: 1, requires: [packId()]}, g = way === 'only' && group ? group.id : '';
  if (!list.length) throw Error(t('الصور الجديدة لا مكان لها في اللعبة بعد: اقبلها ثم ضعها في وقفة أو مشهد.', 'New pictures have no place in the game yet: accept them, then put them into a stance or a scene.'));
  for (const x of list) {
    const file = `.trial/${x.n}.png`, r = await fetch('/packs/' + file, {method: 'PUT', headers: {'X-Studio': '1'}, body: await png(x.after)});
    if (!r.ok) throw Error(await r.text());
    const s = by.get(x.id), v = {file, ...place(x)};
    if (s.own) ownToo(more, s.own, v, x.n); else art[s.key || x.id] = v;
  }
  if (Object.keys(art).length) Object.assign((more.fighters ||= {})[full(what.ref)] ||= {}, g ? {art_in: {[g]: art}} : {art});
  const holds = (q, l) => q && idsOf(q, new Set(l.map(x => x.id))).length, shown = holds(group, list) ? group : groups.find(q => holds(q, list));
  await awake();
  if (shown?.kind === 'move') {
    await duel(what.ref, what.ref === '@3' ? '@0' : '@3', {idle: true, full: true, seen: false, more});
    await command(shown.id);
    play();
    return '';
  }
  // anywhere else the game is led to where the picture is seen: one at a time, the next one with the next press
  const key = [what.ref, ...list.map(x => x.id)].join(), n = turn.key === key ? (turn.n + 1) % list.length : 0, x = list[n], at = holds(group, [x]) ? group : groups.find(q => holds(q, [x]));
  turn = {key, n};
  const ok = await see(what.ref, x.id, at?.id || '', {more}), which = list.length > 1 ? t(`الصورة ${n + 1} من ${list.length}`, `Picture ${n + 1} of ${list.length}`) : t('الصورة', 'The picture'), next = list.length > 1 ? ' ' + t('اضغط مرة أخرى لترى التالية.', 'Press once more for the next one.') : '';
  return ok ? which + ': ' + t('تقف اللعبة حيث تظهر (', 'the game stands still where it is seen (') + groupName(at || {id: ''}) + t('). زر التشغيل يكملها.', '). The play button goes on.') + next
    : {bad: which + ': ' + t('لم تصل إليها التجربة، فما تعرضه اللعبة الآن ليس معاينة لها. قارنها هنا بالأصل، وإن قبلتها ظهرت في موضعها حين تصل إليه في اللعب.', 'the trial did not get to it, so what the game shows now is no preview of it. Compare it with the original here; once accepted it stands in its place when you get there in play.') + next};
}
let turn = {key: '', n: 0};
/* a picture of the pack's own scene or stance: that entry once more as it is, with the new picture in it */
function ownToo(more, {path: [kind, key, ...path], doc, frame}, v, n) {
  const id = /[@:]/.test(key) ? key : doc.id + ':' + key, dir = Object.keys(S.docs).find(d => S.docs[d] === doc), part = kind === 'scenes' ? null : path[0], e = (more[kind] ||= {})[id] ||= {};
  const copy = x => JSON.parse(JSON.stringify(x), (k, y) => typeof y === 'string' && /\.(png|wav)$/i.test(y) ? dir + '/' + y : y);      // its files seen from outside its folder
  if (part) e[part] ||= copy(doc[kind][key][part]); else if (!Object.keys(e).length) Object.assign(e, copy(doc[kind][key]));
  if (frame === undefined) return put(e, path, v);
  const scene = part ? e[part] : e, was = JSON.stringify(copy([frame])[0]), now = f => JSON.stringify(f) === was ? 'trial' + n : f;
  (scene.images ||= {})['trial' + n] = v;
  for (const a of scene.actors || []) for (const k of a.keys || []) if (k.frame != null) k.frame = Array.isArray(k.frame) ? k.frame.map(now) : now(k.frame);
}
async function endTrial() { if (!trying()) return; S.trying = null; await ready(); }

/* one change for all of them, undone as one. way: 'shared' wherever the game shows them, 'only' in this move. -> words about where they are */
async function apply(items, {what, wish, way, agent}) {
  const list = items.filter(x => x.after), old = list.filter(x => x.id), fresh = list.filter(x => x.new), {group} = await chosen(what), colors = (await colorsOf(what.ref)).first;
  const made = {agent, wish: (KINDS[wish.kind].en + (wish.text ? ': ' + wish.text : '')).slice(0, 300)}, files = {}, add = [], taken = new Set(fileList(PIC)), says = t('من وكيل: ', 'From an agent: ') + await title(old.length ? {...what, ids: old.map(x => x.id)} : what, {...wish, count: fresh.length});
  for (const x of fresh) { const name = freeName(safe(what.ref) + '_' + safe(wish.name || '', 'pose') + '_' + x.new, taken); taken.add(name); add.push([name, x]); files[name] = x.after.numbers ? await writePng({w: x.after.w, h: x.after.h, index: x.after.numbers, colors: colors.slice(0, 16)}) : await png(x.after); }
  const base = wish.name?.trim() || label('fighters', what.ref) + ' — ' + t('صور جديدة', 'new pictures');
  let run = base;
  for (let i = 2; S.doc.sequences?.[run]; i++) run = base + ' ' + i;
  const more = d => { for (const [n, x] of add) (d.pictures ||= {})[n] = {...(x.after.numbers ? {colors: 'fighter'} : {}), ...(x.after.kx === 1 ? {} : {size: place(x).size}), origin: place(x).origin, for: what.ref, made}; (d.sequences ||= {})[run] = add.map(([n]) => ({image: n, ticks: 8})); };
  if (old.length) await replace(what.ref, old.map(x => ({id: x.id, group: way === 'only' && group ? group.id : '', picture: {w: x.after.w, h: x.after.h, d: x.after.d}, ...place(x), ...(x.after.numbers ? {colors: 'fighter'} : {})})), says, add.length ? {files, more} : {});
  else if (add.length) await edit(says, more, {files});
  return add.length ? t(`وهي في التتابع «${run}» في صفحة الرسوم.`, `They are in the run "${run}" on the Art page.`) : '';
}

const uniq = l => [...new Set(l)];
export default {id: 'sprites', ar: 'سبريتات المقاتلين', en: "Fighters' sprites", minutes: 30, kinds: KINDS, start, form, advice, missing, thumbs, title, prepare, follow, collect, compare, whole, trial, trying, endTrial, apply, align,
  ways: async what => { const {group} = await chosen(what); return [['shared', t('حيث تظهر في اللعبة كلها', 'Wherever the game shows them')], ...(group ? [['only', t('هنا وحده: ', 'Only here: ') + groupName(group)]] : [])]; },
  again: (what, wish, items) => { const fresh = items.filter(x => x.new); return {what: fresh.length ? what : {...what, ids: uniq(items.map(x => x.id))}, wish: fresh.length ? {...wish, count: fresh.length, poses: fresh.map(x => x.text || '').join('\n')} : {...wish}, items: fresh.length ? fresh.map((x, i) => ({...x, new: i + 1})) : items}; }};
