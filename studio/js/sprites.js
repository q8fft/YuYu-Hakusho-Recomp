// sprites.js - the page of a fighter's sprites: all of them by stance, move and use, the original beside what stands there now,
// moving as the game moves them, and everything that can be done to one, to chosen ones or to a whole fighter: bringing in,
// size and anchor, shared or for one move, sending out, the game's own again, a look in the game. Holds no game data.
//
// For other pages: catalogue current pixels look replace restore place rescope fitting drawings takeBack
// bundle cutSheets, and selection(): {ref, ids, group} as chosen here.
import {S, t, el, page, api, go, on, emit, button, select, card, note, toast, dialog, choices, label, origin, full, codeName, numberOf, fileList, ready} from './core.js';
import {PAD, live, duel, command, seek, moment, layer, play, awake, ticks} from './live.js';
import {row, box, tick} from './parts.js';
import {catalogue, standing, idsOf, timesOf, filmOf, look, pixels, replace, restore, place, rescope, drawings, takeBack, single, fitting} from './sprite_data.js';
import {exportSprites, importSprites, filesOf, groupName, ACCEPT} from './sprite_files.js';

export {catalogue, standing, current, idsOf, timesOf, filmOf, look, pixels, replace, restore, place, rescope, fitting, drawings, takeBack, resample, same, placing} from './sprite_data.js';
export {bundle, cutSheets, exportSprites, importSprites} from './sprite_files.js';

// what the page is looking at; stays while it is made afresh
const V = {ref: '@0', view: '', part: '', changed: false, shared: false, find: '', zoom: 1, sel: [], at: '', from: '', onion: 'before', lock: true, strip: true};
const P = {group: '', t: 0, on: false, speed: 1, left: 0, drawn: -1};                // the moving strip
let U = null, C = null;                                     // the parts of the page that stands, and its catalogue
const key = (id, g) => g + '|' + id, idOf = k => k.slice(k.indexOf('|') + 1), groupOf = k => k.slice(0, k.indexOf('|'));
const round = x => Math.round(x * 100) / 100;
const target = k => ({id: idOf(k), group: groupOf(k)});
const unique = list => { const o = new Map(); for (const k of list) if (!o.has(idOf(k))) o.set(idOf(k), target(k)); return [...o.values()]; };
export const selection = () => { const l = unique(V.sel), g = new Set(l.map(x => x.group)); return {ref: V.ref, ids: l.map(x => x.id), group: g.size === 1 && single([...g][0]) ? [...g][0] : ''}; };
const byWhom = m => { const [a, c] = m.split('/'); return label('fighters', a) + ' ' + codeName(c); };
function titleOf(g) {
  if (g.by) return t('حين يُصاب بحركة ', 'When hit by ') + byWhom(g.by);
  if (g.id === 'own:stance') return t('وقفات من رسوم الحزمة', 'Stances of the pack’s own drawings');
  if (g.kind === 'own') return t('مشهد من الحزمة: ', 'A scene of the pack: ') + label('moves', g.move) + ' — ' + g.commands.map(codeName).join('، ');
  return groupName(g) || (/^[a-z0-9]+\.[abxylr]$/.test(g.id) ? codeName(g.id) + (g.entry && g.entry[0] !== '@' ? ' — ' + label('moves', g.entry) : g.move && g.move !== '@' + (C.origin >> 1) + '/' + g.id ? ' — ' + byWhom(g.move) : '') : {enter: t('الدخول', 'Entering'), win: t('الفوز', 'Winning'), lose: t('الخسارة', 'Losing')}[g.id] || g.name || g.id);
}

// ---- which are shown --------------------------------------------------------------------------------------------------------------------
const changedIn = (id, g) => { const s = C.by.get(id), c = standing(C, id, g); return s.own ? s.own.value : c; };
function shown() {                                          // [[group, [id, ...]], ...] after the filters
  const find = V.find.trim().toLowerCase(), o = [];
  for (const g of /^hurt:/.test(V.view) && C.group(V.view) ? [C.group(V.view)] : C.groups) {
    if (V.view && g.id !== V.view) continue;
    const name = titleOf(g).toLowerCase(), l = idsOf(g).filter(id => {
      const s = C.by.get(id);
      if (!s || V.part && s.part !== V.part && !(V.part === 'body' && s.own)) return false;
      if (V.changed && !(s.own || Object.keys(C.art.get(id) || {}).length)) return false;
      if (V.shared && s.uses.length < 2) return false;
      return !find || s.keys.some(k => k.toLowerCase().includes(find)) || name.includes(find) || g.id.includes(find);
    });
    if (l.length) o.push([g, l]);
  }
  return o;
}

// ---- choosing ----------------------------------------------------------------------------------------------------------------------------
function choose(k, e = {}) {
  const all = U.cells.map(c => c.dataset.k);
  if (e.shiftKey && V.from && all.includes(V.from)) { const [a, b] = [all.indexOf(V.from), all.indexOf(k)].sort((x, y) => x - y), l = all.slice(a, b + 1); V.sel = e.ctrlKey || e.metaKey ? [...new Set([...V.sel, ...l])] : l; }
  else if (e.ctrlKey || e.metaKey || e.more) { V.sel = V.sel.includes(k) ? V.sel.filter(x => x !== k) : [...V.sel, k]; V.from = k; }
  else { V.sel = [k]; V.from = k; }
  V.at = k;
  paintChoice();
  if (groupOf(k) !== P.group) openStrip(groupOf(k)); else showIn(idOf(k));
  detail();
}
function paintChoice() {
  if (!U) return;
  const s = new Set(V.sel);
  for (const c of U.cells) { c.classList.toggle('on', s.has(c.dataset.k)); c.classList.toggle('at', c.dataset.k === V.at); c.querySelector('input').checked = s.has(c.dataset.k); }
  bar();
}
const chosen = () => unique(V.sel);
const visible = () => unique(U.cells.map(c => c.dataset.k));
/* what a button works on: the chosen ones, or everything shown */
const scope = () => V.sel.length ? chosen() : visible();

// ---- doing ---------------------------------------------------------------------------------------------------------------------------------
async function bring(files, targets) { if (!files.length) return; play(false); await importSprites(V.ref, files, targets); }
const fileButton = (text, fn, act, more = {}) => el('label.art-file', {}, text, el('input', {type: 'file', multiple: true, accept: ACCEPT, ...more, data: {act}, onchange: e => { const f = [...e.target.files]; e.target.value = ''; fn(f).catch(x => { console.error(x); toast(x.message, 'bad'); }); }}));
async function giveBack(list, group) {
  const r = await restore(V.ref, list.map(x => x.id), group);
  if (r.left.length) toast(t(`${r.left.length} من حزمة أخرى أو من الأصل الذي ينطلق منه المقاتل، وتُعاد هناك.`, `${r.left.length} come from another pack or from the fighter's base, and are given back there.`), 'info', 7000);
  else if (!r.done) toast(t('لا شيء مستبدل هنا.', 'Nothing here is replaced.'));
}
function sets() {
  const l = [], g = C.group(V.sel.length ? groupOf(V.at || V.sel[0]) : P.group || V.view), own = x => !C.by.get(x.id).own || C.by.get(x.id).own.mine, put = (k, n, list) => { if (list.length) l.push([k, n, list.filter(own)]); };
  if (V.sel.length) put('chosen', t('المختارة', 'The chosen ones'), chosen());
  if (visible().length < C.sprites.length) put('shown', t('المعروضة', 'Those shown'), visible());
  if (g) put('move', titleOf(g), idsOf(g).map(id => ({id, group: g.id})));
  put('all', t('المقاتل كله', 'The whole fighter'), C.sprites.map(s => ({id: s.id, group: ''})));
  return l;
}
async function draw1(id, group) {                            // on the art page: the file that stands there, or a copy of the game's picture
  const c = standing(C, id, group), s = C.by.get(id), f = c && c.mine !== false && (typeof c.value === 'string' ? c.value : c.value.file);
  if (f && /\.png$/i.test(f) && fileList(/./).includes(f)) return go('art', f);
  const p = await pixels(V.ref, id, {group}), from = origin('fighters', V.ref) + '/' + s.key;
  const r = await replace(V.ref, [{id, group: s.own ? '' : group, picture: p, size: p.size, origin: p.origin}], t('نسخة للرسم: ', 'A copy to draw on: ') + s.key, {more: d => { const v = latest(d, s, group); if (v?.file && !s.own) (d.art_from ||= {})[v.file] = from; }});
  if (r[0]?.value.file) go('art', r[0].value.file);
}
const latest = (d, s, group) => { const f = d.fighters?.[V.ref], g = single(group) ? f?.art_in?.[group]?.[s.key] : null; return g || f?.art?.[s.key]; };

// ---- in the game ------------------------------------------------------------------------------------------------------------------------------
const enemy = ref => localStorage.enemy && localStorage.enemy !== ref ? localStorage.enemy : ref === '@3' ? '@0' : '@3';
const LONG = 2600;                                           // ticks: no command with all that follows it takes longer
const opponentOf = n => { const f = S.fighters.find(x => x.number === n); return n < 40 ? '@' + (n >> 1) : f ? f.id : '@3'; };
/* the game plays what shows the sprite and stands still where it is seen; false: it did not come up. more: what a pack would say on
 * top, as duel() of live.js takes it */
export async function see(ref, id, group, {more = null} = {}) {
  const cat = await catalogue(ref), g = cat.group(group), s = cat.by.get(id), still = {idle: true, seen: false, more}, ready1 = {...still, full: true};
  await awake();
  if (s.own && g.ticks) {                                    // a scene of the pack: its ticks are known
    await duel(ref, enemy(ref), ready1);
    await command(g.commands[0]);
    const at0 = await begun(), when = timesOf(g).get(id) || [[at0, at0]], hit = when.find(([, b]) => b >= at0) || when[0];
    await seek(Math.max(at0, Math.min(hit[1], Math.max(hit[0], at0) + 1)));      // a tick later: the picture is one behind the logic
    return true;
  }
  if (s.own) {                                               // a pose of the pack: he is put in it; several pictures of it take turns by the clock
    const l = g.frames.filter(([x]) => cat.by.get(x).own.pose === s.own.pose), k = l.findIndex(([x]) => x === id), every = l[k]?.[1] || 8;
    await duel(ref, enemy(ref), still);
    await api('show', {pose: [+s.own.pose, -1]});
    await api('run', {ticks: 60});
    const [a, b] = (await api('read', {at: 0x7E000A, n: 2})).bytes, now = (a | b << 8) % (every * l.length);
    await api('run', {ticks: (Math.max(k, 0) * every + (every >> 1) - now + every * l.length) % (every * l.length) + 1});
    play(false);
    await ticks(1);
    await api('show', {});
    return true;
  }
  const w = await api('where', {who: numberOf(ref), id, group: group === 'other' ? '' : group});
  if (w.part === 'stance') return await posed(ref, s, w.pose, ready1) || missed();
  if (w.part === 'versus') { toast(t('يظهر هذا السبريت على شاشة المواجهة قبل المعركة: اختر المقاتل من شاشة الاختيار في اللعبة لتراه.', 'This sprite stands on the versus screen before a battle: pick the fighter on the select screen of the game to see it.'), 'info', 7000); return false; }
  if (w.story != null) return await told(s, w.story, more) || missed(w.shown === 0);
  if (!w.scene) return missed();
  // the command is played as it is first: one scene goes on from where the one before it stood. What that does not bring up (a miss, an
  // answer, how a fight ends) the engine then puts in the place of the command
  const a = w.rec ? opponentOf(w.attacker) : ref, b = w.rec ? ref : opponentOf(w.target), code = w.move.split('/')[1], own1 = !w.rec && g?.kind === 'move', ways = [];
  if (w.part !== 'outcome' && w.by !== 'target') for (const x of own1 ? new Set([enemy(ref), b]) : [b]) ways.push([a, x, own1 ? group : code]);
  for (const [one, two, how, scene] of [...ways, [a, b, code, w.scene]]) {
    await duel(one, two, ready1);
    live.what = label('fighters', one) + ' × ' + label('fighters', two);
    if (scene) await api('show', {scene});
    await command(how);
    const at0 = await begun();
    let found = 0;
    for (const view of [0, 1]) {                             // where it first stands; if nothing of it is seen there, where its anchor is in the picture
      const r = await api('run', {ticks: LONG, seen: 1, stop: {sprite: id, view, ...(s.part === 'effect' ? {} : {rec: w.rec})}}), in1 = r.ticks < LONG && await inView(s);
      if (in1 && (in1.part > .05 || scene)) found = at0 + r.ticks + in1.at;
      await api('restore', {file: 'moment.sav'});
      if (!in1 || in1.part > .05) break;
    }
    if (found) { await seek(found); await unveiled(s, () => seek(found)); return true; }
  }
  return missed();
}
/* a flash or a curtain that fades over the whole stage: on to where light and dark are apart again, as long as the sprite stands there */
async function unveiled(s, back) {
  const c = layer.parentElement.querySelector('canvas'), x = c.getContext('2d');
  for (let k = 0; k < 60; k++) {
    const d = x.getImageData(0, c.height * .15 | 0, c.width, c.height * .3 | 0).data;
    let low = 255, high = 0;
    for (let i = 1; i < d.length; i += 4) { if (d[i] < low) low = d[i]; if (d[i] > high) high = d[i]; }
    if (high - low > 150) return;
    if (k && !(await api('where', {rec: -1})).sprites.some(q => q.id === s.id)) break;
    await ticks(1);
  }
  await back?.();
}
async function begun() {                                     // the scene of the move has begun: from here any moment of it is there at once
  await api('run', {ticks: 600, stop: {scene: true}});
  const z = await api('state'), at0 = z.part >= 0 ? z.clock : z.records[0].scene_tick;
  if (!at0 && z.part < 0) throw Error(t('لم يبدأ مشهد الحركة', 'the scene of the move did not begin'));
  await api('save', {file: 'moment.sav'});
  Object.assign(moment, {at: at0, key: ''});
  return at0;
}
/* on the screens of the story: the scene that shows it is played as the game has it, which can take some seconds */
async function told(s, scene, more) {
  play(false);
  S.trying = {yyh_pack: 2, id: 'preview', name: 'preview', order: 9999, ...more, chapters: {now: {name: 'Preview', menu: false, fighter: '@0', steps: [{original: scene}]}}};
  await ready(S.trying);
  await awake();
  await api('start', {what: 'preview:now'});
  live.what = t('مشهد القصة ', 'Story scene ') + (scene + 1);
  for (let k = 0; k < 10; k++) if (await caught(s, undefined, 1200, 128)) return true;
  return false;
}
/* a sprite can begin outside the picture: on to where most of it is inside, or as much as there will be -> {at: the ticks to there, part: how much} */
async function inView(s, low = 110) {                       // below that line the panel covers the stage
  const BLINK = 8;                                           // an effect can be drawn every few ticks only
  let best = 0, at = 0;
  for (let k = 0, last = 0; k < 120 && k - last < BLINK; k++) {
    const l = (await api('where', {rec: -1})).sprites.filter(x => x.id === s.id);
    if (l.length) last = k;
    const in1 = Math.max(0, ...l.map(x => {
      const a = x.x - (x.flip & 1 ? s.w - s.ox : s.ox), b = x.y - (x.flip & 2 ? s.h - s.oy : s.oy);
      return Math.max(0, Math.min(256, a + s.w) - Math.max(0, a)) * Math.max(0, Math.min(low, b + s.h) - Math.max(0, b)) / (s.w * Math.min(s.h, low));
    }));
    if (in1 > best + .02) { best = in1; at = k; }
    if (in1 > .6) break;
    await api('run', {ticks: 1});
  }
  return {at, part: best};
}
/* he is put in the pose until the game goes on; the lines around a leap have none, so he leaps (up and X) */
async function posed(ref, s, pose, how) {
  await duel(ref, enemy(ref), how);
  await api('run', {ticks: 60, ...(pose == null ? {pads: [[0, PAD.up, 0], [20, PAD.up | PAD.x, 0], [30, PAD.up, 0]]} : {})});      // the curtain is up
  if (pose != null) await api('show', {pose: [pose, -1]});
  const ok = await caught(s, pose == null ? undefined : 0, 600);
  await api('show', {});
  return ok;
}
async function caught(s, rec, most, low) {
  const r = await api('run', {ticks: most, seen: 1, stop: {sprite: s.id, rec}});
  if (r.ticks < most) await inView(s, low);
  play(false);
  await ticks(1);
  if (r.ticks < most) await unveiled(s);
  return r.ticks < most;
}
function missed(never) { toast(never ? t('هذا السبريت بين رسوم أحد مشاهد القصة، لكن اللعبة لم تُظهره في أي فصل عند فحصها؛ قد لا يظهر أبدًا.', 'This sprite is among the pictures of a scene of the story, but the game showed it in no chapter when that was looked into; it may never come.') : t('لم يظهر هذا السبريت في هذه التجربة؛ اضغط ▶ وتابع.', 'This sprite did not come up in this try; press ▶ and go on.')); return false; }
const seeNow = async () => { const k = V.at || V.sel[0]; if (!k) return toast(t('اختر سبريتًا أولًا', 'Choose a sprite first')); P.on = false; controls(); await see(V.ref, idOf(k), groupOf(k)); };

// ---- the moving strip ---------------------------------------------------------------------------------------------------------------------------
/* every tick of a group: [[id, x, y, flip, sx, sy, turn, alpha, flipped up], ...] */
const PART = {scene: ['الحركة', 'The move'], air: ['في الهواء', 'In the air'], scene_arrive: ['وصول الضربة', 'The blow arrives'], arrive_air: ['وصولها في الهواء', 'It arrives in the air'], scene_hit: ['الإصابة', 'The hit'], scene_miss: ['الإخفاق', 'The miss'], answered: ['حين يُردّ عليها', 'When it is answered'], outcome: ['النهاية', 'The end']};
const partName = p => PART[p] ? t(...PART[p]) : p;
async function openStrip(id) {
  const g = C.group(id);
  if (!g) return;
  Object.assign(P, {group: id, t: 0, left: 0});
  const {ticks: f, marks} = filmOf(g), ids = idsOf(g), both = await Promise.all(ids.map(async i => [i, {was: await look(C, i, id, true), now: await look(C, i, id)}]));
  if (P.group !== id || !U) return;
  P.film = f;
  P.marks = marks;
  P.pics = new Map(both);
  let b = null;
  for (const l of f) for (const [i, x, y, flip, sx = 1, sy = 1] of l) for (const p of Object.values(P.pics.get(i) || {})) if (p) {
    const x0 = x - (flip ? p.w - p.ox : p.ox) * sx, y0 = y - p.oy * sy, q = [x0, y0, x0 + p.w * sx, y0 + p.h * sy];
    b = b ? [Math.min(b[0], q[0]), Math.min(b[1], q[1]), Math.max(b[2], q[2]), Math.max(b[3], q[3])] : q;
  }
  b ||= [0, 0, 64, 64];
  if (g.ticks?.length || g.parts) b = [Math.max(0, b[0]), Math.max(0, b[1]), Math.min(256, b[2]), Math.min(224, b[3])];        // no more than the screen
  P.view = [b[0] - 4, b[1] - 4, Math.max(32, b[2] - b[0] + 8), Math.max(32, b[3] - b[1] + 8)];
  P.times = timesOf({ticks: f});
  const first1 = f.findIndex(l => l.length);
  P.t = Math.max(0, first1);
  if (V.at && groupOf(V.at) === id) showIn(idOf(V.at), true);
  P.drawn = -1;
  strip();
}
function showIn(id, quiet) { const w = P.times?.get(id); if (w && !w.some(([a, b]) => P.t >= a && P.t <= b)) { P.t = w[0][0]; P.left = 0; } if (!quiet) paintStrip(); }
function paintStrip() {
  if (!U?.was || !P.film) return;
  P.t = Math.min(Math.max(0, P.t), P.film.length - 1);
  P.drawn = P.t;
  const [X, Y, W, H] = P.view, list = P.film[P.t] || [], at = V.at && groupOf(V.at) === P.group ? idOf(V.at) : '';
  for (const which of ['was', 'now']) {
    const c = U[which], k = devicePixelRatio || 1, cw = c.parentElement.clientWidth, z = Math.min(cw / W, 220 / H, 6);
    if (!cw) continue;
    const w = Math.round(W * z * k), h = Math.round(H * z * k);
    if (c.width !== w || c.height !== h) { c.width = w; c.height = h; c.style.width = w / k + 'px'; c.style.height = h / k + 'px'; }
    const g = c.getContext('2d');
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.clearRect(0, 0, w, h);
    for (const [id, x, y, flip, sx = 1, sy = 1, turn = 0, alpha = 1, up = 0] of [...list].reverse()) {          // the first one is in front
      const p = P.pics.get(id)?.[which];
      if (!p) continue;
      g.setTransform(z * k, 0, 0, z * k, (x - X) * z * k, (y - Y) * z * k);
      g.rotate(turn * Math.PI / 180);
      g.scale(flip ? -sx : sx, up ? -sy : sy);
      g.globalAlpha = alpha;
      g.imageSmoothingEnabled = p.fine > 1.01;
      g.imageSmoothingQuality = 'high';
      g.drawImage(p.img, -p.ox, -p.oy, p.w, p.h);
      if (id === at) { g.globalAlpha = .9; g.strokeStyle = '#e8a04c'; g.lineWidth = 1 / z; g.strokeRect(-p.ox, -p.oy, p.w, p.h); }
    }
    g.globalAlpha = 1;
  }
  U.time.value = String(P.t);
  const part = P.marks.findLast(m => m[0] <= P.t);
  U.tick.textContent = part ? `${partName(part[1])} ${P.t - part[0]}` : `${P.t} / ${P.film.length - 1}`;
  if (U.parts) U.parts.value = String(part[0]);
  const now = new Set(list.map(x => x[0]));
  for (const c of U.cells) c.classList.toggle('now', groupOf(c.dataset.k) === P.group && now.has(idOf(c.dataset.k)));
}
function controls() {
  if (!U?.controls) return;
  const move = n => { P.on = false; P.t = (P.t + n + P.film.length) % P.film.length; P.left = 0; controls(); paintStrip(); };
  U.parts = P.marks.length > 1 ? select(P.marks.map(([from, p]) => [from, partName(p)]), P.marks.findLast(m => m[0] <= P.t)[0], v => { P.t = +v; P.left = 0; paintStrip(); }, {key: 'strip-part'}) : null;
  U.controls.replaceChildren(...[el('span.row', {dir: 'ltr', style: 'margin: 0'}, button('⏮', () => move(-1), '', 'strip-back'), button(P.on ? '⏸' : '▶', () => { P.on = !P.on; controls(); }, 'main', 'strip-play'), button('⏭', () => move(1), '', 'strip-next')), U.parts, U.time, U.tick,
    select([[.1, '⅒×'], [.25, '¼×'], [.5, '½×'], [1, '1×'], [2, '2×']], P.speed, v => { P.speed = +v; }, {key: 'strip-speed'}),
    button('▶ ' + t('في اللعبة', 'In the game'), seeNow, '', 'see'), button(t('معركة سريعة', 'A quick battle'), () => duel(V.ref, enemy(ref)), '', 'battle')].filter(Boolean));
}
function strip() {
  if (!U) return;
  const g = C.group(P.group);
  U.strip.replaceChildren();
  if (!g || !P.film) return;
  const head = el('h3', {}, button(V.strip ? '▾' : '▸', () => { V.strip = !V.strip; P.on = false; strip(); }, 'small', 'strip-fold'), ' ', t('الحركة: ', 'In motion: '), titleOf(g));
  if (!V.strip) { U.was = U.now = U.controls = null; return U.strip.append(el('section.card.sp-strip', {}, head)); }
  const view = text => el('figure', {}, el('div.sp-screen', {}, el('canvas.checks', {onpointerdown: hitStrip})), el('figcaption', {}, text)), a = view(t('الأصل', 'Original')), b = view(t('الآن', 'Now'));
  U.was = a.querySelector('canvas'); U.now = b.querySelector('canvas');
  U.time = el('input', {type: 'range', min: 0, max: Math.max(1, P.film.length - 1), value: String(P.t), dir: 'ltr', data: {act: 'strip-time'}, 'aria-label': t('اللحظة', 'The moment'), oninput: e => { P.on = false; P.t = +e.target.value; P.left = 0; controls(); paintStrip(); }});
  U.tick = el('span.art-size', {data: {act: 'strip-tick'}});
  U.controls = el('div.row');
  U.strip.append(el('section.card.sp-strip', {}, head, el('div.sp-two', {}, a, b), U.controls));
  controls();
  paintStrip();
}
function hitStrip(e) {                                      // a click on a figure chooses its sprite
  const c = e.currentTarget, r = c.getBoundingClientRect(), [X, Y, W, H] = P.view, x = X + (e.clientX - r.left) / r.width * W, y = Y + (e.clientY - r.top) / r.height * H, which = c === U.was ? 'was' : 'now';
  for (const [id, px, py, flip, sx = 1, sy = 1] of P.film[P.t] || []) {
    const p = P.pics.get(id)?.[which], x0 = px - (flip ? p?.w - p?.ox : p?.ox) * sx;
    if (p && x >= x0 && x <= x0 + p.w * sx && y >= py - p.oy * sy && y <= py + (p.h - p.oy) * sy) { const k = key(id, P.group); if (U.cells.some(q => q.dataset.k === k)) { P.on = false; controls(); choose(k, e); U.cells.find(q => q.dataset.k === k).scrollIntoView({block: 'nearest'}); } return; }
  }
}
let clock = performance.now();
setInterval(() => {
  const now = performance.now(), gone = (now - clock) * .0600988 * P.speed;
  clock = now;
  if (!P.on || !P.film || !U?.was?.isConnected) return;
  P.left += gone;
  const n = Math.floor(P.left);
  if (n) { P.left -= n; P.t = (P.t + n) % P.film.length; paintStrip(); }
}, 16);

// ---- one sprite -----------------------------------------------------------------------------------------------------------------------------------
let D = null;                                               // the picture being placed: {was, now, next, size, origin, drag}
async function detail() {
  if (!U) return;
  const k = V.at;
  if (!k || !C.by.has(idOf(k))) { D = null; U.detail.replaceChildren(card(t('السبريت', 'The sprite'), note(t('انقر سبريتًا لتراه هنا. اضغط مع Ctrl أو Shift لاختيار عدة سبريتات.', 'Click a sprite to see it here. Hold Ctrl or Shift to choose several.')))); return; }
  const id = idOf(k), group = groupOf(k), s = C.by.get(id), c = standing(C, id, group), g = C.group(group), order = g ? idsOf(g) : [id], i = order.indexOf(id);
  const [was, now, before, after, old] = await Promise.all([look(C, id, group, true), look(C, id, group), look(C, order[(i + order.length - 1) % order.length], group), look(C, order[(i + 1) % order.length], group), drawings(V.ref, id, group)]);
  if (V.at !== k || !U) return;
  if (!now) { D = null; U.detail.replaceChildren(card(s.key, note(t('صورته لا تُقرأ: ملفها ناقص أو تالف.', 'Its picture cannot be read: the file is missing or damaged.')), button(t('أعد الأصلي', "The game's own"), () => giveBack([{id}]), 'danger'))); return; }
  D = {id, group, was, now, before, after, size: [now.w, now.h], origin: [now.ox, now.oy], view: null};
  const ours = s.own ? s.own.mine : !c || c.mine, kept = !s.own && c, uses = s.uses.map(u => C.group(u)).filter(Boolean), fixed = {step: 'any', disabled: !ours};
  const save = more => place(V.ref, id, group, {size: D.size, origin: D.origin, ...more});
  const side = j => box('sp-size' + j, round(D.size[j]), v => { if (!(v > 0)) return; const f = v / D.size[j]; if (V.lock) { D.size = D.size.map(x => x * f); D.origin = D.origin.map(x => x * f); } else { D.size[j] = v; D.origin[j] *= f; } return save(); }, {...fixed, min: .01});
  const point = j => box('sp-at' + j, round(D.origin[j]), v => { D.origin[j] = v ?? 0; return save(); }, fixed);
  const canvas = el('canvas.checks.sp-stage', {tabIndex: 0, data: {act: 'stage', key: 'sp-stage'}, 'aria-label': t('موضع السبريت ومرتكزه', 'The place of the sprite and its anchor'), onpointerdown: e => grab(e, save, ours), onkeydown: e => { const a = {ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1]}[e.key]; if (!a || !ours) return; e.preventDefault(); const f = e.shiftKey ? .25 : 1; D.origin = [D.origin[0] - a[0] * f, D.origin[1] - a[1] * f]; stage(); save(); }});
  U.stage = canvas;
  const fine = now.fine, value = c?.value;
  const parts = [el('h3', {dir: 'ltr', style: 'text-align: start'}, s.own ? s.id.replace(/^\w+:/, '') : s.key, s.key[0] !== '#' && !s.own && el('small.note', {}, ' ' + s.id)), canvas,
    row(select([['', t('بلا جار', 'No neighbour')], ['before', t('الصورة السابقة خلفه', 'The frame before behind it')], ['after', t('الصورة التالية خلفه', 'The frame after behind it')], ['was', t('الأصل خلفه', 'The original behind it')]], V.onion, v => { V.onion = v; stage(); }, {key: 'sp-onion'})),
    el('div.sp-numbers', {}, el('span', {}, t('الحجم', 'Size')), side(0), '×', side(1), tick(t('بالتناسب', 'in proportion'), V.lock, v => { V.lock = v; }, 'sp-lock'), el('span', {}, t('المرتكز', 'Anchor')), point(0), '،', point(1), el('span')),
    ours && row(button(t('بحجم الأصل ومرتكزه', 'Size and anchor of the original'), async () => { const p = await pixels(V.ref, id, {group}), f = kept || s.own ? await fitting({...p}, V.ref, id, group) : null; if (!was) return; const same1 = Math.abs(p.w / p.h / (was.w / was.h) - 1) < .02; D.size = same1 ? [was.w, was.h] : f?.size || D.size; D.origin = same1 ? [was.ox, was.oy] : f?.origin || D.origin; await save(); }, 'small', 'sp-fit'),
      (kept || s.own) && select([['', t('قراءة تلقائية', 'Read automatically')], ['1', t('ناعمة', 'Smooth')], ['0', t('حادة', 'Sharp')]], value?.smooth == null ? '' : value.smooth ? '1' : '0', v => place(V.ref, id, group, {smooth: v === '' ? null : v === '1'}), {key: 'sp-smooth'}),
      (kept || s.own) && select([['', t('تتبع ألوان المقاتل', "Follows the fighter's colours")], ['own', t('ألوانها ثابتة', 'Keeps its own colours')], ...(value?.colors === 'fighter' ? [['fighter', t('بألوان المقاتل الستة عشر', "In the fighter's 16 colours")]] : [])], value?.colors || '', v => place(V.ref, id, group, {colors: v || null}), {key: 'sp-colors'})),
    el('p.note', {data: {act: 'sp-info'}}, t(`في اللعبة ${round(now.w)} × ${round(now.h)}، الملف ${now.img.naturalWidth} × ${now.img.naturalHeight} (${round(fine)}× دقة اللعبة)`, `${round(now.w)} × ${round(now.h)} in the game, the file has ${now.img.naturalWidth} × ${now.img.naturalHeight} (${round(fine)}× the game's)`), !s.own && t(`. الأصل: ${s.colors} لونًا، ${s.clear} نقطة شفافة، ${s.part === 'body' ? 'بألوان المقاتل' : 'مؤثر بألوان مستقلة'}.`, `. The original: ${s.colors} colours, ${s.clear} clear pixels, ${s.part === 'body' ? "in the fighter's colours" : 'an effect in colours of its own'}.`)),
    el('div.sp-uses', {}, el('b', {}, uses.length > 1 ? t(`مشترك بين ${uses.length}:`, `Shared by ${uses.length}:`) : t('يظهر في:', 'Stands in:')), uses.map(u => button(titleOf(u) + whenText(u, id), () => { V.at = key(id, u.id); if (!U.cells.some(x => x.dataset.k === V.at)) V.view = ''; openStrip(u.id); emit('refresh'); }, u.id === group ? 'small on' : 'small', 'use:' + u.id))),
    !s.own && stateOf(s, c, group, uses),
    row(fileButton(t('استبدله…', 'Replace it…'), f => bring(f, [{id, group}]), 'replace-one'), button(t('ارسمه', 'Draw it'), () => draw1(id, group), '', 'draw'), button('▶ ' + t('في اللعبة', 'In the game'), () => see(V.ref, id, group), '', 'see-one'), (kept && c.mine || s.own) && button(t('أعد الأصلي', "The game's own"), () => giveBack([{id}], s.own ? undefined : c.group), 'danger', 'restore-one')),
    old.length > 0 && el('details', {open: V.old, ontoggle: e => { V.old = e.target.open; }}, el('summary', {}, t(`رسومه السابقة (${old.length})`, `Its drawings so far (${old.length})`)), el('div.pics', {}, old.map(e => el('button.pic', {class: e.now ? 'on' : '', title: new Date(e.when).toLocaleString() + (e.group ? ' — ' + e.group : ''), data: {act: 'earlier'}, onclick: () => takeBack(V.ref, e).catch(x => toast(x.message, 'bad'))}, e.url ? el('img', {src: e.url, alt: ''}) : el('small', {dir: 'ltr'}, typeof e.value === 'string' ? e.value : e.value.ref || '—'))))),
  ];
  U.detail.replaceChildren(el('section.card', {ondragover: over, ondragleave: out1, ondrop: e => drop(e, [{id, group}])}, parts.filter(Boolean)));
  stage();
}
const whenText = (g, id) => { const w = timesOf(g).get(id), p = !w && g.parts?.filter(q => q.ticks.some(l => l.some(x => x[0] === id))); return p?.length ? ' (' + p.map(q => partName(q.part)).join('، ') + ')' : w && g.ticks ? ' (' + w.slice(0, 3).map(([a, b]) => a === b ? a : a + '–' + b).join('، ') + (w.length > 3 ? '…' : '') + ')' : ''; };
function stateOf(s, c, group, uses) {                        // whose it is now: shared, or of one move; and one made of the other
  if (!c) return note(t('ما يظهر الآن هو رسم اللعبة.', "What stands now is the game's drawing."));
  if (!c.mine) return note(t('يستبدله الآن ', 'Now replaced by ') + c.doc.id + '.');
  const many = uses.length > 1 || s.uses.includes('hurt'), text = c.group ? t('مستبدل في هذه الحركة فقط: ', 'Replaced only in ') + (C.group(c.group) ? titleOf(C.group(c.group)) : c.group) : many ? t('مستبدل في كل الحركات التي تستعمله.', 'Replaced in every move that uses it.') : t('مستبدل.', 'Replaced.');
  return el('div', {data: {act: 'sp-state', state: c.group || 'all'}}, note(text), many && row(c.group ? button(t('اجعله في كل الحركات', 'Make it so in every move'), () => rescope(V.ref, [s.id], c.group, 'all'), 'small', 'to-all') : single(group) && [
    button(t('في هذه الحركة فقط', 'Only in this move'), () => rescope(V.ref, [s.id], group, 'only'), 'small', 'to-one'), button(t('نسخة مستقلة لهذه الحركة', 'A copy of its own for this move'), () => rescope(V.ref, [s.id], group, 'copy'), 'small', 'to-copy')]));
}
function stage() {                                          // the sprite on its anchor, what stands behind it half clear
  const c = U?.stage, k = devicePixelRatio || 1;
  if (!D || !c?.clientWidth) return;
  const z = {img: D.now.img, w: D.size[0], h: D.size[1], ox: D.origin[0], oy: D.origin[1], fine: D.now.img.naturalWidth / D.size[0]}, behind = {before: D.before, after: D.after, was: D.was}[V.onion], W = c.clientWidth, H = c.clientHeight;
  if (!D.view) {
    const all = [z, behind, D.was].filter(Boolean), L = Math.max(...all.map(p => p.ox)), T = Math.max(...all.map(p => p.oy)), R = Math.max(...all.map(p => p.w - p.ox)), B = Math.max(...all.map(p => p.h - p.oy));
    const s = Math.min((W - 40) / Math.max(8, L + R), (H - 40) / Math.max(8, T + B), 8);
    D.view = {s, x: (W - (R - L) * s) / 2, y: (H - (B - T) * s) / 2};
  }
  const {s, x, y} = D.view, g = c.getContext('2d');
  if (c.width !== Math.round(W * k)) c.width = Math.round(W * k);
  if (c.height !== Math.round(H * k)) c.height = Math.round(H * k);
  g.setTransform(k, 0, 0, k, 0, 0);
  g.clearRect(0, 0, W, H);
  const put = (p, a) => { g.globalAlpha = a; g.imageSmoothingEnabled = p.fine > 1.01 && p.fine > s; g.imageSmoothingQuality = 'high'; g.drawImage(p.img, x - p.ox * s, y - p.oy * s, p.w * s, p.h * s); g.globalAlpha = 1; };
  if (behind) put(behind, .35);
  put(z, 1);
  g.strokeStyle = '#4fb3a5';
  g.strokeRect(x - z.ox * s + .5, y - z.oy * s + .5, z.w * s, z.h * s);
  g.fillStyle = '#4fb3a5';
  g.fillRect(x + (z.w - z.ox) * s - 5, y + (z.h - z.oy) * s - 5, 10, 10);
  for (const [col, w] of [['#000', 3], ['#e8a04c', 1]]) { g.strokeStyle = col; g.lineWidth = w; g.beginPath(); g.moveTo(x - 10, y); g.lineTo(x + 10, y); g.moveTo(x, y - 10); g.lineTo(x, y + 10); g.stroke(); }
}
function grab(e, save, ours) {                              // the picture is drawn along under its anchor; its corner makes it larger
  if (!D || !ours || e.button) return;
  const c = e.currentTarget, r = c.getBoundingClientRect(), {s, x, y} = D.view, px = e.clientX - r.left, py = e.clientY - r.top, start = {size: [...D.size], origin: [...D.origin]};
  const corner = Math.hypot(px - (x + (D.size[0] - D.origin[0]) * s), py - (y + (D.size[1] - D.origin[1]) * s)) < 12;
  try { c.setPointerCapture(e.pointerId); } catch { /* a pointer made by a script */ }
  c.focus({preventScroll: true});
  const move = q => {
    const dx = (q.clientX - e.clientX) / s, dy = (q.clientY - e.clientY) / s;
    if (!corner) D.origin = [start.origin[0] - dx, start.origin[1] - dy].map(v => q.shiftKey ? round(v) : Math.round(v * 2) / 2);
    else {
      const f = [Math.max(.05, 1 + dx / Math.max(1, start.size[0] - start.origin[0])), Math.max(.05, 1 + dy / Math.max(1, start.size[1] - start.origin[1]))], a = V.lock ? [Math.max(...f), Math.max(...f)] : f;
      D.size = start.size.map((v, i) => round(v * a[i]));
      D.origin = start.origin.map((v, i) => round(v * a[i]));
    }
    stage();
  };
  const end = () => { c.removeEventListener('pointermove', move); c.removeEventListener('pointerup', end); c.removeEventListener('pointercancel', end); if (JSON.stringify([D.size, D.origin]) !== JSON.stringify([start.size, start.origin])) save().catch(x => toast(x.message, 'bad')); };
  c.addEventListener('pointermove', move);
  c.addEventListener('pointerup', end);
  c.addEventListener('pointercancel', end);
}

// ---- the page --------------------------------------------------------------------------------------------------------------------------------------
const over = e => { if (e.dataTransfer.types.includes('Files')) { e.preventDefault(); e.stopPropagation(); e.currentTarget.classList.add('over'); } }, out1 = e => e.currentTarget.classList?.remove('over');
async function drop(e, targets) {
  out1(e);
  if (!e.dataTransfer.types.includes('Files')) return;
  e.preventDefault();
  e.stopPropagation();
  try { await bring(await filesOf(e.dataTransfer), targets); } catch (x) { console.error(x); toast(x.message, 'bad'); }
}
/* let go beside all that takes files: on this page they are for the page; on any other nothing happens, where the browser would leave the
 * studio and show the picture */
const stray = e => !e.defaultPrevented && e.dataTransfer?.types.includes('Files') && !e.target.matches?.('input[type=file]'), here = () => U?.bar.isConnected && !document.querySelector('dialog[open]');
addEventListener('dragover', e => { if (!stray(e)) return; e.preventDefault(); if (!here()) e.dataTransfer.dropEffect = 'none'; });
addEventListener('drop', e => { if (!stray(e)) return; e.preventDefault(); if (here()) drop(e, chosen()); });
function bar() {
  const n = chosen().length, all = U.cells.length, replaced = scope().filter(x => Object.values(C.art.get(x.id) || {}).some(c => c.mine) || C.by.get(x.id).own);
  U.bar.replaceChildren(...[el('b', {data: {act: 'count', count: n}}, n ? t(`المختارة: ${n}`, `${n} chosen`) : t(`المعروضة: ${visible().length}`, `${visible().length} shown`)),
    button(t('اختر الكل', 'Choose all'), () => { V.sel = U.cells.map(c => c.dataset.k); V.at ||= V.sel[0] || ''; paintChoice(); detail(); }, all ? 'small' : 'small off', 'all'), n > 0 && button(t('لا شيء', 'None'), () => { V.sel = []; paintChoice(); }, 'small', 'none'),
    el('span.grow'),
    fileButton(n ? t('استبدل المختارة…', 'Replace the chosen…') : t('استورد…', 'Bring in…'), f => bring(f, chosen()), 'import'), fileButton(t('مجلد…', 'A folder…'), f => bring(f, chosen()), 'import-folder', {webkitdirectory: true}),
    button(t('صدّر…', 'Export…'), () => exportSprites(V.ref, sets()), '', 'export'),
    button(t('أعد الأصلي', "The game's own"), async () => { const l = scope(); if (!n && !await dialog(t('إعادة كل المعروض إلى الأصل؟', 'Give back everything shown?'), t(`يعود ${replaced.length} سبريت إلى رسم اللعبة. يمكن التراجع، وتبقى الرسوم في «رسومه السابقة».`, `${replaced.length} sprites go back to the game's drawings. It can be undone, and the drawings stay under “Its drawings so far”.`), [[t('أعدها', 'Give them back'), true], [t('إلغاء', 'Cancel'), null]])) return; await giveBack(l); }, replaced.length ? 'danger' : 'off', 'restore'),
    U.agent].filter(Boolean));
}
/* the way to the agents; without them there is nothing here */
async function agentSlot(slot) {
  try {
    const m = await import('./agents.js');
    if (typeof m.openTask !== 'function') return;
    slot.replaceChildren(button(t('طوّر بوكيل…', 'Develop with an agent…'), () => { const s = selection(); return m.openTask('sprites', s.ids.length ? s : {ref: V.ref, ids: scope().map(x => x.id), group: ''}); }, '', 'agent'));
  } catch { /* the studio has no agents */ }
}
function cell(id, g) {
  const s = C.by.get(id), c = standing(C, id, g), k = key(id, g), shot = el('span.sp-shot.checks'), z = V.zoom;
  const put = p => { if (!p) return shot.replaceChildren('✖'); const i = el('img', {src: p.url, alt: '', loading: 'lazy', decoding: 'async', style: {width: round(p.w * z) + 'px', height: round(p.h * z) + 'px', imageRendering: p.fine > z * 1.01 ? 'auto' : 'pixelated'}}); shot.replaceChildren(i); e.dataset.fine = round(p.fine); if (p.fine > 1.01) e.append(el('i.sp-fine', {title: t('دقتها إلى دقة اللعبة', "Its resolution to the game's")}, round(p.fine) + '×')); };
  const e = el('div.sp-cell', {class: [c && !s.own ? 'own' : '', c?.group ? 'alone' : ''].join(' '), role: 'button', tabIndex: 0, title: s.key + (s.uses.length > 1 ? '\n' + t('مشترك: ', 'Shared: ') + s.uses.join('، ') : ''), data: {k, act: 'sprite:' + k}, onclick: q => { if (q.target.tagName !== 'INPUT') choose(k, q); }, onkeydown: q => { if (q.key === 'Enter' || q.key === ' ') { q.preventDefault(); choose(k, q); } }, ondragover: over, ondragleave: out1, ondrop: q => drop(q, [{id, group: g}])},
    el('input', {type: 'checkbox', tabIndex: -1, 'aria-label': t('اختر ', 'Choose ') + s.key, onclick: q => choose(k, {more: !q.shiftKey, shiftKey: q.shiftKey, ctrlKey: q.shiftKey})}), s.uses.length > 1 && el('i.sp-shared', {title: t('مشترك بين حركات', 'Shared by moves')}, '⧉' + s.uses.length), shot, el('small', {dir: 'ltr'}, s.own ? s.id.split('/').at(-1).replace('stance:', '') : round(s.w) + '×' + round(s.h)));
  if (!c) put({url: s.url, w: s.w, h: s.h, fine: 1}); else look(C, id, g).then(put);
  return e;
}
page({id: 'sprites', order: 11, icon: '▦', ar: 'سبريتات المقاتل', en: "Fighter's sprites", leave() { P.on = false; U = null; D = null; }, async render(root, arg) {
  if (!S.doc) return void root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  const refs = choices('fighters');
  if (arg && refs.some(([r]) => r === arg)) { if (arg !== V.ref) Object.assign(V, {ref: arg, sel: [], at: '', from: '', view: ''}), Object.assign(P, {group: '', film: null, on: false}); } else if (!refs.some(([r]) => r === V.ref)) Object.assign(V, {ref: '@0', sel: [], at: ''});
  const cat = await catalogue(V.ref);
  C = cat;
  const u = {cells: [], strip: el('div'), bar: el('div.sp-bar', {data: {act: 'bar'}}), detail: el('div.sp-detail'), agent: el('span', {data: {act: 'agent-slot'}})}, list = shown(), has = {has: id => !!C.group(id)};
  V.sel = V.sel.filter(k => C.by.has(idOf(k)) && has.has(groupOf(k)));
  if (V.at && !(C.by.has(idOf(V.at)) && has.has(groupOf(V.at)))) V.at = '';
  const again = () => emit('refresh'), filter = (k, ar, en) => tick(t(ar, en), V[k], v => { V[k] = v; again(); }, 'sp-' + k);
  const sections = list.map(([g, ids]) => {
    const cells = ids.map(id => cell(id, g.id));
    u.cells.push(...cells);
    return el('section.card.sp-group', {data: {group: g.id}}, el('h3', {}, titleOf(g), el('small.note', {}, ' ' + ids.length)), el('div.row', {}, button('▶ ' + t('حرّكها', 'Move it'), () => { V.strip = true; openStrip(g.id).then(() => { P.on = true; controls(); U.strip.scrollIntoView({block: 'nearest'}); }); }, 'small', 'move:' + g.id), button(t('اختر الكل', 'Choose all'), () => { const l = cells.map(c => c.dataset.k), full1 = l.every(k => V.sel.includes(k)); V.sel = full1 ? V.sel.filter(k => !l.includes(k)) : [...new Set([...V.sel, ...l])]; V.at = l[0]; V.from = l[0]; paintChoice(); if (P.group !== g.id) openStrip(g.id); detail(); }, 'small', 'group:' + g.id)), el('div.sp-grid', {}, cells));
  });
  root.append(el('div.row.sp-head', {}, el('h1', {}, t('سبريتات المقاتل', "Fighter's sprites")), select(refs, V.ref, v => go('sprites', v), {key: 'sp-who'}), S.doc.fighters?.[V.ref] && el('a', {href: '#/fighters/' + encodeURIComponent(V.ref)}, t('صفحة المقاتل', "The fighter's page"))),
    row(select([['', t('كل الحركات والوقفات', 'All moves and stances')], ...C.groups.map(g => [g.id, titleOf(g)])], V.view.startsWith('hurt:') ? 'hurt' : V.view, v => { V.view = v; if (v) openStrip(v); again(); }, {key: 'sp-view'}),
      V.view.startsWith('hurt') && C.group('hurt')?.of && select([['hurt', t('بأي حركة', 'By any move')], ...Object.keys(C.group('hurt').of).map(m => ['hurt:' + m, byWhom(m)])], V.view, v => { V.view = v; openStrip(v); again(); }, {key: 'sp-by'}), select([['', t('الجسم والمؤثرات', 'Body and effects')], ['body', t('الجسم', 'The body')], ['effect', t('المؤثرات', 'Effects')]], V.part, v => { V.part = v; again(); }, {key: 'sp-part'}),
      filter('changed', 'المستبدلة', 'Replaced'), filter('shared', 'المشتركة', 'Shared'), el('input', {type: 'search', value: V.find, placeholder: t('بحث: رقم أو حركة', 'Search: number or move'), data: {key: 'sp-find'}, style: {width: '150px'}, oninput: e => { V.find = e.target.value; again(); }}), select([[.5, '½×'], [1, '1×'], [2, '2×'], [3, '3×']], V.zoom, v => { V.zoom = +v; again(); }, {key: 'sp-zoom'})),
    u.strip, u.bar,
    el('div.sp-split', {ondragover: over, ondragleave: out1, ondrop: e => drop(e, chosen())}, el('div', {}, sections, !sections.length && note(t('لا سبريت يطابق هذا.', 'No sprite is like that.')), note(t('اسحب الملفات إلى سبريت لاستبداله، أو إلى الصفحة لعدة سبريتات أو للمقاتل كله: صور من أي نوع، أو ملف ZIP صدّرته من هنا.', 'Drop files on a sprite to replace it, or on the page for several or for the whole fighter: pictures of any kind, or a ZIP that was exported here.'))), u.detail));
  U = u;
  bar();
  paintChoice();
  agentSlot(u.agent);
  detail();
  const stay = P.group && has.has(P.group) ? P.group : list[0]?.[0].id, t0 = P.t, was = P.group;
  if (stay) openStrip(stay).then(() => { if (was === stay && P.film) { P.t = Math.min(t0, P.film.length - 1); paintStrip(); } });
}});
new ResizeObserver(() => { if (U?.was?.isConnected) paintStrip(); if (D && U?.stage?.isConnected) { D.view = null; stage(); } }).observe(document.getElementById('page') || document.body);
on('rendered', () => { if (U?.was?.isConnected) paintStrip(); stage(); });
