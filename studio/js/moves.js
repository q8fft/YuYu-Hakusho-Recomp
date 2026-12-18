// moves.js - a move and its scene: what it costs and does, and the figures, sounds and flashes of it on a line of time with the
// game itself showing every moment. Holds no game data.
import {S, t, el, page, api, edit, button, card, note, go, entryList, entryTools, textField, numberField, field, select, choices, label, origin, numberOf, freeId, at, put, emit, ready, toast, full, fileList, codeName, on, dialog} from './core.js';
import {thumb, pickPicture, fileValue, rules, moveSelect, fighterSelect, newFrom, set, row, box, tabs, tick, colour, soundSelect, scenePictures, VALUES} from './parts.js';
import {duel, prepare, moment, seek, replay, layer, live, play, since, PARTS} from './live.js';
import {chainOf, EASES, tracks, stateAt, setAt, sortKeys, isMove, fromOriginal, lastTick} from './scene.js';

const V = {tab: 'main', t: 1, actor: 0, key: null, event: null, zoom: 5, scroll: 0, link: 0, opponent: '@3', skip: new Set(), of: ''};   // what the page is looking at
const KIND = () => [['scene', t('الحركة نفسها', 'The move itself')], ['scene_hit', t('بعد الإصابة', 'When it has hit')], ['scene_miss', t('بعد الإخفاق', 'When it has missed')], ['scene_arrive', t('عند الوصول', 'When it arrives')]];
const PART = {scene: 'strike', scene_arrive: 'arrive', scene_hit: 'hit', scene_miss: 'miss'};          // what the engine calls them
const chain = (m, k) => chainOf(S.doc, Object.keys(S.doc.moves || {}).find(id => S.doc.moves[id] === m) ?? V.of, k);
const here = m => { const c = chain(m, V.kind || 'scene'); return c[Math.min(V.link, c.length - 1)]; };
const named = m => { const p = here(m)?.path; return p?.[0] === 'scenes' ? [p[1], at(S.doc, p)] : null; };   // what the engine can be shown while it is edited
const gameScene = s => { const [, who, code, part] = /^@(\d+)\/([^/]+)(?:\/(.+))?$/.exec(s) || []; return code && {who: +who, code, part: part || 'strike'}; };

// ---- making one ------------------------------------------------------------------------------------------------------------
const openScene = async (base, part = 'strike') => {            // a scene of the original's as one of the pack's own
  const o = origin('moves', base), [, who, code] = /^@(\d+)\/(.+)$/.exec(o), r = await scenePictures(+who, code, part);
  return r.ok ? fromOriginal(r, '@' + who, code, part) : null;
};
const asOwn = (scene, o) => { for (const [k, v] of Object.entries(scene?.images || {})) if (typeof v === 'string') scene.images[k] = v.replace(new RegExp('^' + o + '/'), 'self/'); return scene; };
export async function newMove(fighter) {
  const f = fighter && S.doc.fighters?.[fighter], o = fighter ? origin('fighters', fighter) : '@0';
  const r = await newFrom('moves', t('حركة جديدة', 'A new move'), o + '/down.b');
  if (!r) return;
  const id = freeId('moves', /[a-z]/i.test(r.name) ? r.name : 'move'), sid = freeId('scenes', id), scene = asOwn(await openScene(r.base), o), arrive = asOwn(await openScene(r.base, 'arrive'), o), aid = freeId('scenes', id + '_arrive');
  const dir = origin('moves', r.base).split('/')[1].split('.')[0], free = ['r', 'l'].map(b => dir + '.' + b).find(c => !f?.moves?.[c]);
  await edit(t('حركة جديدة: ', 'New move: ') + r.name, d => {
    (d.moves ||= {})[id] = {base: r.base, name: r.name, ...(scene ? {scene: sid} : {}), ...(arrive ? {scene_arrive: aid} : {})};       // a blow is two shots: the one who strikes, then what flies
    if (scene) (d.scenes ||= {})[sid] = scene;
    if (arrive) (d.scenes ||= {})[aid] = arrive;
    if (f && free) put(d, ['fighters', fighter, 'moves', free], id);
  });
  if (f && free) toast(t('وُضعت على ', 'Put on ') + codeName(free), 'good');
  V.tab = 'scene';
  go('moves', id);
}

// ---- values ------------------------------------------------------------------------------------------------------------------
const usedBy = id => Object.entries(S.doc.fighters || {}).flatMap(([f, v]) => Object.entries(v.moves || {}).filter(([, m]) => m === id || Array.isArray(m) && m.some(x => x.use === id)).map(([c]) => [f, c]));
async function main(id, m) {
  const p = ['moves', id], o = origin('moves', id), [, who, code] = /^@(\d+)\/(.+)$/.exec(o || '@0/down.b');
  const base = m.base && m.base[0] !== '@' ? S.moves.find(x => x.id === full(m.base)) : null, b = base || (await api('values', {who: 2 * who})).moves[code], users = usedBy(id);
  const kinds = t('الطريقة', 'How it works');
  return [card(t('التعريف', 'What it is'), textField(t('الاسم', 'Name'), [...p, 'name'], {bilingual: true}),
      id[0] !== '@' && field(t('تنطلق من', 'Starts from'), moveSelect(m.base, v => set(t('الأصل', 'Base'), [...p, 'base'], v), {key: 'base'}), {hint: t('من هذه الحركة تأتي طريقة التنفيذ وما يُرد به عليها، وكل قيمة لم تغيّرها.', 'How it is done and what answers it come from this move, and every value you leave.')}),
      field(kinds, row(moveSelect('', async v => { if (!v) return; const [, w, c] = /^@(\d+)\/(.+)$/.exec(origin('moves', v)), q = (await api('values', {who: 2 * w})).moves[c]; edit(kinds, d => { if (q.class < 0) { delete d.moves[id].class; delete d.moves[id].effect; } else Object.assign(d.moves[id], {class: q.class, effect: q.effect}); }); }, {key: 'like', none: m.class == null ? t('كالأصل', 'as the base') : t('نوع ', 'kind ') + m.class + '/' + (m.effect ?? 0)}), m.class != null && button('↺', () => edit(kinds, d => { delete d.moves[id].class; delete d.moves[id].effect; }))), {hint: t('خذ نوع حركة أخرى وأثرها الخاص (شفاء، تقوية، شلل…) مع بقاء كل شيء آخر.', 'Take the kind and special effect of another move (healing, strengthening, stunning…) and keep the rest.')})),
    card(t('القيم', 'Values'), el('div.cols', {}, VALUES.map(([k, ar, en]) => numberField(t(ar, en), [...p, k], {base: b[k], max: k === 'cost' ? 20 : 255}))), el('div.cols', {}, numberField(t('عدد الضربات', 'Number of hits'), [...p, 'hits', 'count'], {def: 1, min: 1, max: 20}), numberField(t('بين الضربة والأخرى (٦٠ = ثانية)', 'Between hits (60 = a second)'), [...p, 'hits', 'every'], {def: 6, min: 1, max: 60}))),
    card(t('من يستعملها', 'Who uses it'), users.map(([f, c]) => row(el('a', {href: '#/fighters/' + encodeURIComponent(f)}, label('fighters', f)), codeName(c))), !users.length && note(t('لا أحد بعد. ضعها على زر في صفحة المقاتل، أو هنا:', 'Nobody yet. Put it on a button on the fighter’s page, or here:')), give(id)),
    rules([...p, 'rules'], t('قواعد هذه الحركة', 'Rules of this move'))];
}
const give = id => {
  const fs = Object.keys(S.doc.fighters || {});
  if (!fs.length) return null;
  const f = select(fs.map(x => [x, label('fighters', x)]), fs[0], () => {}), c = select(['forward', 'back', 'up', 'down', 'down2'].flatMap(d => ['r', 'l', 'a', 'b', 'x', 'y'].map(b => [d + '.' + b, codeName(d + '.' + b)])), (origin('moves', id) || '@0/down.b').split('/')[1].replace(/\.\w$/, '.r'), () => {});
  f.dataset.act = 'give-who'; c.dataset.act = 'give-code';
  return row(f, c, button(t('ضعها', 'Put it there'), () => edit(t('وضع الحركة على زر', 'Put the move on a button'), d => put(d, ['fighters', f.value, 'moves', c.value], id)), '', 'give'));
};

// ---- the game shows the moment -----------------------------------------------------------------------------------------------
const user = id => { const u = usedBy(id).find(([f]) => f[0] !== '@') || usedBy(id)[0]; return u ? u[0] : (origin('moves', id) || '@0').split('/')[0]; };
async function wanted(id) {
  const m = S.doc.moves[id], c = chain(m, V.kind || 'scene'), n = Math.max(0, Math.min(V.link, c.length - 1)), g = c[n]?.game && gameScene(c[n].game);
  return [id, origin('moves', id).split('/')[1], user(id), V.opponent, 0, PARTS.indexOf(V.kind || 'scene') + 16 * n, g ? (await scenePictures(g.who, g.code, g.part)).id || '' : ''];
}
// One at a time: a battle is played up to the scene for it, and two of them at once would play into each other. What was asked
// for before something newer is not made at all.
let line = Promise.resolve(), asked = 0;
const inTurn = fn => line = line.catch(() => {}).then(fn);
async function makeReady(id) {
  const w = await wanted(id);
  if (moment.key !== w.join('|') || moment.trying !== S.trying) { await prepare(...w); moment.trying = S.trying; }
}
async function show(id, scene) {                                // the moment V.t, with the scene as it is on the page now
  const n = ++asked, old = () => n !== asked;
  try {
    await inTurn(async () => {
      if (!old()) await makeReady(id);
      if (old()) return;
      const s = named(S.doc.moves[id]);
      await seek(V.t, s && [s[0], scene || s[1]]);
    });
  } catch (e) { if (!old()) toast(e.message, 'bad'); }
}
async function run(id) {
  asked++;
  await inTurn(async () => {
    await makeReady(id);
    asked++;                                                    // what was asked for meanwhile is in what plays now
    await replay(named(S.doc.moves[id]));
    V.playing = true;
  });
}

// ---- the scene -----------------------------------------------------------------------------------------------------------------
const frameName = (s, f) => s.images?.[f] ?? f;
function nameImage(s, v) {                                       // the name a picture has in the scene; a new one gets a name
  for (const [k, x] of Object.entries(s.images || {})) if (JSON.stringify(x) === JSON.stringify(v)) return k;
  const want = (typeof v === 'string' ? v : v.file || 'picture').replace(/\.png$/i, '').replace(/^.*\/(?=[^/]+\/[^/]+$)/, '').replace(/[^\w-]+/g, '_');
  let k = want, n = 2;
  while (s.images?.[k]) k = want + '_' + n++;
  (s.images ||= {})[k] = v;
  return k;
}
function scenePage(id, m, kind) {
  const all = chain(m, kind), name = KIND().find(x => x[0] === kind)[1], link = Math.min(V.link, Math.max(0, all.length - 1)), one = all[link], path = one?.path;
  const picker = field(t('أي مشهد', 'Which scene'), select(KIND(), kind, v => { V.kind = v; V.actor = 0; V.link = 0; V.t = 1; V.key = V.event = null; emit('refresh'); }, {key: 'kind'}));
  const steps = all.length > 1 && row(t('تنتقل إلى', 'It goes over into'), all.map((x, i) => button(`${i + 1}`, () => { Object.assign(V, {link: i, actor: 0, t: 1, key: null, event: null, message: false}); emit('refresh'); }, i === link ? 'main' : '', 'link' + i)));
  if (one?.game) {                                             // one of the game's own, as it is
    const g = gameScene(one.game), where = link ? [...all[link - 1].path, 'then'] : ['moves', id, kind];
    return card(null, row(picker, steps, el('span.grow'), button('▶', () => run(id), 'main', 'run-scene'), button(t('احذفه', 'Remove it'), () => { V.link = Math.max(0, link - 1); set(name, where, undefined); }, 'danger', 'drop-scene')),
      note(t('هذا مشهد من اللعبة نفسها كما هو: ', 'This is one of the game’s own scenes as it is: ') + (g ? label('moves', `@${g.who}/${g.code}`) + ' / ' + g.part : one.game)),
      row(button(t('افتحه للتعديل', 'Open it to change it'), async () => { const s = g && asOwn(await openScene(`@${g.who}/${g.code}`, g.part), origin('fighters', user(id))); if (s) await begin(id, kind, s, name, where); }, 'main', 'open-scene')));
  }
  if (!path) {
    return card(null, picker, note(kind === 'scene_arrive' && m.scene ? t('بلا مشهد وصول تبقى آخر صورة من الحركة جامدة حتى تنتهي. افتح مشهد الأصل أو ابدأ واحدًا.', 'Without a scene of arrival the last picture of the move stands still until it is over. Open the original’s or begin one.') : kind === 'scene' ? t('تعرض هذه الحركة مشهد الأصل. افتحه هنا لتعدّل كل شيء فيه: الأجسام ومسارها وتوقيتها وأصواتها.', 'This move plays the scene of its base. Open it here to change everything in it: figures, paths, timing, sounds.') : t('بلا مشهد خاص تُعرض نهاية اللعبة المعتادة.', 'Without a scene of its own the game shows its usual outcome.')),
      row(button(t('افتح مشهد الأصل للتعديل', 'Open the original scene'), async () => { const s = asOwn(await openScene(m.base || id, PART[kind]), origin('fighters', user(id))); if (s) await begin(id, kind, s, name); else toast(t('لا مشهد كهذا في الأصل', 'The original has no such scene'), 'bad'); }, 'main', 'open-scene'),
        button(t('مشهد فارغ', 'An empty scene'), () => begin(id, kind, {length: 60, background: origin('moves', id), images: {}, actors: [], events: []}, name), '', 'empty-scene'),
        choices('scenes', {originals: false}).length > 0 && select(choices('scenes', {originals: false}).map(([v]) => [v, v]), '', v => set(name, ['moves', id, kind], v), {none: t('أو مشهد موجود…', 'or one that exists…'), key: 'have'})));
  }
  const s = at(S.doc, path), change = (what, fn, opt) => edit(what, d => fn(at(d, path)), opt);
  s.actors ||= [];
  if (V.actor >= s.actors.length) V.actor = Math.max(0, s.actors.length - 1);
  const a = s.actors[V.actor], self = user(id);
  return [card(null, row(picker, steps, el('span.grow'), button(t('أعد مشهد الأصل', 'Back to the original scene'), () => { V.link = 0; set(t('مشهد الأصل', 'Original scene'), ['moves', id, kind], undefined); }, 'danger', 'drop-scene')), head(id, s, change), more(id, s, change, path), timeline(id, s, change)),
    V.event != null && s.events?.[V.event] ? eventCard(s, change) : V.message ? messageCard(s, change) : a ? actorCard(s, a, change, self) : card(null, note(t('أضف جسمًا: صورة من صور المقاتل أو من رسمك.', 'Add a figure: one of the fighter’s pictures or your own drawing.'))),
    handles(id, s, change)];
}
async function begin(id, kind, scene, what, where = ['moves', id, kind]) {
  const sid = freeId('scenes', id.replace(/^@/, 'm').replace(/[/.]/g, '_') + (kind === 'scene' ? '' : kind.slice(5)));
  await edit(what, d => { (d.scenes ||= {})[sid] = scene; put(d, where, sid); });
}
// what goes on by itself behind the figures, and the scene that follows
function more(id, s, change, path) {
  const fx = s.effects === 'all' ? ['layers', 'sprites', 'sounds'] : Array.isArray(s.effects) ? s.effects : [], g = gameScene(s.background || ''), parts = ['strike', 'strike2', 'strike3', 'arrive', 'arrive2', 'arrive3', 'hit', 'miss', 'air', 'arrive_air'];
  const flip = k => v => change(t('مؤثرات الخلفية', 'What the background does'), q => { const l = ['layers', 'sprites', 'sounds'].filter(x => x === k ? v : fx.includes(x)); if (l.length) q.effects = l.length === 3 ? 'all' : l; else delete q.effects; });
  const mine = Object.keys(S.doc.scenes || {}).filter(x => x !== path[1]), then = typeof s.then === 'string' ? s.then : s.then ? '{}' : '';
  return el('div', {}, row(t('من خلفية المكان', 'Of the place behind'), g && select(parts.map(p => [p, p]), g.part, v => change(t('الخلفية', 'Background'), q => { q.background = `@${g.who}/${g.code}` + (v === 'strike' ? '' : '/' + v); }), {key: 'bg-part'}),
    tick(t('حركة الطبقات والضوء', 'moving layers and light'), fx.includes('layers'), flip('layers'), 'fx-layers'), tick(t('أجسام المؤثرات', 'effect sprites'), fx.includes('sprites'), flip('sprites'), 'fx-sprites'), tick(t('أصواتها', 'its sounds'), fx.includes('sounds'), flip('sounds'), 'fx-sounds')),
  row(t('ثم تنتقل إلى', 'Then it goes over into'), select([['', t('لا شيء: يأتي ما بعدها في اللعبة', 'nothing: the game goes on')], ...(then && !mine.includes(then) ? [[then, then === '{}' ? t('مشهد مكتوب داخلها', 'a scene written inside it') : then]] : []), ...mine.map(x => [x, x])], then, v => { if (v === '{}') return; change(t('المشهد التالي', 'The next scene'), q => { if (v) q.then = v; else delete q.then; }); }, {key: 'then'}),
    !then && button('+ ' + t('مشهد يليها', 'a scene after it'), () => begin(id, V.kind || 'scene', {length: 60, background: s.background, ...(s.effects ? {effects: s.effects} : {}), images: {}, actors: [], events: []}, t('المشهد التالي', 'The next scene'), [...path, 'then']), '', 'add-then')));
}
function head(id, s, change) {
  const other = v => change(t('الخلفية', 'Background'), q => { if (v) q.background = v; else delete q.background; });
  return row(button('▶', () => run(id), 'main', 'run-scene'), button('⏮', () => { V.t = 1; show(id); emit('refresh'); }), button('‹', () => { V.t = Math.max(1, V.t - 1); show(id); emit('refresh'); }, '', 'back1'), button('›', () => { V.t++; show(id); emit('refresh'); }, '', 'fwd1'),
    t('اللحظة', 'Tick'), box('now', Math.round(V.t), v => { V.t = Math.max(1, v || 1); show(id); emit('refresh'); }, {min: 1}), t('الطول', 'Length'), box('length', s.length, v => change(t('طول المشهد', 'Length of the scene'), q => { q.length = Math.max(1, Math.round(v || 1)); }), {min: 1}),
    t('المكان', 'Place'), moveSelect(s.background || '', other, {key: 'bg', none: t('كالأصل', 'as the base')}),
    t('الخصم', 'Opponent'), fighterSelect(V.opponent, v => { V.opponent = v; show(id); }, {key: 'opp'}), select([2, 3, 5, 8, 12].map(z => [z, z + '×']), V.zoom, z => { V.zoom = +z; emit('refresh'); }, {key: 'zoom'}));
}
function timeline(id, s, change) {
  const z = V.zoom, end = lastTick(s), wide = (end + 30) * z, x = e => (e.clientX - line.getBoundingClientRect().left + line.scrollLeft) / z;
  const headLine = el('div.head', {style: {left: V.t * z + 'px'}});
  V.headLine = headLine;
  const scrub = e => { const go1 = q => { V.t = Math.max(1, Math.round(x(q))); headLine.style.left = V.t * z + 'px'; const n = line.closest('.card').querySelector('[data-key=now]'); if (n) n.value = V.t; show(id); }; drag(e, go1, () => emit('refresh')); go1(e); };
  const ruler = el('div.lane.ruler', {style: {width: wide + 'px'}, data: {act: 'ruler'}, onpointerdown: scrub}, Array.from({length: Math.ceil((end + 30) / 10)}, (_, i) => el('span', {style: {left: i * 10 * z + 'px'}}, i % (z < 4 ? 5 : 1) ? '' : i * 10)));
  // moving a key along its line
  const mover = (get, put1, pick) => e => {
    e.stopPropagation();
    pick();
    const from = x(e), was = get(), me = e.currentTarget;
    let now = was;
    drag(e, q => { now = Math.max(0, Math.round(was + x(q) - from)); me.style.left = now * z + 'px'; }, () => now === was ? emit('refresh') : change(t('تحريك في الزمن', 'Move in time'), q => put1(q, now)));
  };
  const lanes = s.actors.map((a, i) => {
    const {moves: mv, shots} = tracks(a), hides = mv.filter((k, j) => k.hide !== (j ? mv[j - 1].hide : !k.hide));
    const spans = hides.map((k, j) => !k.hide && el('div.span', {style: {left: Math.max(k.t, shots[0]?.t ?? 1e9) * z + 'px', width: Math.max(0, (hides[j + 1]?.t ?? s.length) - Math.max(k.t, shots[0]?.t ?? 1e9)) * z + 'px'}}));
    return el('div.lane', {class: i === V.actor && V.event == null && !V.message ? 'on' : '', style: {width: wide + 'px'}, data: {act: 'lane' + i}, onclick: () => { V.actor = i; V.event = null; V.message = false; emit('refresh'); }}, spans, el('b', {}, (i + 1) + ' ' + actorName(s, a)),
      (a.keys || []).map((k, j) => el('button.key', {class: (i === V.actor && V.key === j ? 'on ' : '') + (k.hide ? 'hide' : ''), title: String(k.t ?? 0), style: {left: (k.t ?? 0) * z + 'px'}, data: {act: `key${i}.${j}`}, onclick: e => e.stopPropagation(), onpointerdown: mover(() => k.t ?? 0, (q, n) => { const b = q.actors[i], o = b.keys[j]; o.t = n; b.keys = b.keys.filter((y, g) => g === j || y.t !== n); sortKeys(b); V.key = b.keys.indexOf(o); }, () => { V.actor = i; V.key = j; V.event = null; V.message = false; V.t = Math.max(1, k.t ?? 0); show(id); })})));
  });
  const events = el('div.lane', {class: V.event != null ? 'on' : '', style: {width: wide + 'px'}}, el('b', {}, t('أحداث', 'Events')), (s.events || []).map((e1, j, all) => el('button.key.event', {class: V.event === j ? 'on' : '', title: eventName(e1), style: {left: (e1.t ?? 0) * z + 'px', top: 3 + 6 * Math.min(2, all.slice(0, j).filter(o => o.t === e1.t).length) + 'px'}, data: {act: 'event' + j}, onpointerdown: mover(() => e1.t ?? 0, (q, n) => { const o = q.events[j]; if (o.to != null) o.to += n - o.t; o.t = n; }, () => { V.event = j; V.message = false; V.t = Math.max(1, e1.t ?? 1); show(id); })})));
  const msgs = [s.message].flat().filter(v => v != null && v !== '').map(v => typeof v === 'object' ? v : {t: 0, text: v});
  const text = el('div.lane', {class: V.message ? 'on' : '', style: {width: wide + 'px'}, data: {act: 'lane-text'}, onclick: () => { V.message = true; V.event = null; emit('refresh'); }}, el('b', {}, t('النص', 'Text')), msgs.map(v => el('div.span', {style: {left: (v.t || 0) * z + 'px', width: (v.ticks ?? s.length - (v.t || 0)) * z + 'px', background: '#7a6a3a'}})));
  const line = el('div.line', {onscroll: () => { V.scroll = line.scrollLeft; }}, ruler, lanes, events, text, headLine, el('div.end', {style: {left: s.length * z + 'px', width: wide - s.length * z + 'px'}}));
  queueMicrotask(() => requestAnimationFrame(() => { line.scrollLeft = V.scroll; }));
  const addEvent = v => change(t('حدث جديد', 'New event'), q => { V.event = (q.events ||= []).push({t: V.t, ...v}) - 1; V.message = false; });
  return el('div', {}, line, row(
    button('+ ' + t('جسم', 'figure'), async () => { const v = await pickPicture({self: user(id)}); if (v) await change(t('جسم جديد', 'New figure'), q => { V.actor = (q.actors ||= []).push({who: 'self', keys: [{t: V.t, frame: nameImage(q, v), x: 128, y: 112}]}) - 1; V.key = 0; V.event = null; V.message = false; }); }, '', 'add-actor'),
    sequences(change), button('+ ' + t('صوت', 'sound'), () => addEvent({sound: '@5'}), '', 'add-sound'), button('+ ' + t('وميض', 'flash'), () => addEvent({flash: '#FFFFFF', ticks: 10}), '', 'add-flash'), button('+ ' + t('اهتزاز', 'shake'), () => addEvent({shake: 3, ticks: 14}), '', 'add-shake'),
    button('+ ' + t('تحريك الخلفية', 'moving background'), () => addEvent({scroll: 1, x: 1, y: 0, to: V.t + 40}), '', 'add-scroll')));
}
function sequences(change) {                                    // frames drawn on the Art page, with their times
  const list = Object.entries(S.doc.sequences || {});
  return list.length > 0 && select(list.map(([n]) => [n, n]), '', async n => {
    const q = S.doc.sequences[n], v = await Promise.all(q.map(f => fileValue(f.image)));
    await change(t('تتابع صور: ', 'Pictures: ') + n, s => {
      const names = v.map(x => nameImage(s, x)), same = q.every(f => f.ticks === q[0].ticks);
      let at1 = V.t;
      const keys = same ? [{t: at1, frame: names, every: q[0].ticks, x: 128, y: 112}] : names.map((f, i) => { const k = {t: at1, frame: f, ...(i ? {} : {x: 128, y: 112})}; at1 += q[i].ticks; return k; });
      V.actor = (s.actors ||= []).push({who: 'self', keys}) - 1; V.key = 0; V.event = null; V.message = false;
    });
  }, {none: '+ ' + t('تتابع صور…', 'pictures in turn…'), key: 'seq'});
}
function drag(e, move, up) {
  const m = q => move(q), u = () => { removeEventListener('pointermove', m); removeEventListener('pointerup', u); up(); };
  e.preventDefault();
  addEventListener('pointermove', m);
  addEventListener('pointerup', u);
}
const actorName = (s, a) => { const f = (a.keys || []).find(k => k.frame != null)?.frame, v = frameName(s, Array.isArray(f) ? f[0] : f); return a.name || (typeof v === 'string' ? v : v?.file || v?.ref || ''); };
const eventName = e => e.sound != null ? '♪ ' + (e.sound.file || e.sound) : e.flash ? t('وميض', 'flash') : e.shake ? t('اهتزاز', 'shake') : e.scroll != null ? t('خلفية', 'background') : '?';

// ---- a figure and its key -----------------------------------------------------------------------------------------------------
function actorCard(s, a, change, self) {
  const i = V.actor, st = stateAt(a, V.t), here = (a.keys || []).findIndex(k => (k.t ?? 0) === V.t), key = here >= 0 ? a.keys[here] : null;
  const put1 = (what, v) => change(what, q => { setAt(q.actors[i], V.t, v); V.key = null; }, {merge: 'key' + i + '/' + V.t + Object.keys(v)});
  const num = (k, text, v, step) => el('label.mini', {}, el('span', {class: key && k in key ? 'own' : ''}, text), box('k' + k, Math.round(v * 1000) / 1000, x => put1(text, k === 'sx' ? {scale: [x ?? 1, st.sy]} : k === 'sy' ? {scale: [st.sx, x ?? 1]} : k === 'scale' ? {scale: x ?? 1} : {[k]: x ?? 0}), {step, data: {key: 'k' + k, act: 'k-' + k}}));
  const f = key?.frame, list = f == null ? [] : Array.isArray(f) ? f : [f];
  const setFrames = (l, more) => change(t('صور', 'Pictures'), q => { const k = setAt(q.actors[i], V.t, {}); if (l.length) k.frame = l.length > 1 ? l : l[0]; else delete k.frame; if (l.length > 1) Object.assign(k, {every: k.every ?? 6, ...more}); else { delete k.every; delete k.times; } });
  const addFrame = async () => { const v = await pickPicture({self}); if (v) await change(t('صورة', 'Picture'), q => { const k = setAt(q.actors[i], V.t, {}), n = nameImage(q, v), l = k.frame == null ? [] : [k.frame].flat(); k.frame = l.length ? [...l, n] : n; if (l.length) k.every ??= 6; }); };
  return card(t('الجسم ', 'Figure ') + (i + 1) + ' — ' + actorName(s, a) + ' — ' + t('اللحظة ', 'tick ') + V.t + (key ? '' : t(' (بين مفتاحين)', ' (between keys)')),
    row(field(t('ألوان من ومكانه', 'Whose colours and place'), select([['self', t('صاحب الحركة', 'the one who does it')], ['target', t('الخصم', 'the opponent')]], a.who || 'self', v => change(t('صاحب الجسم', 'Whose figure'), q => { q.actors[i].who = v; }), {key: 'who'})),
      field(t('المزج', 'Blending'), select([['mix', t('عادي', 'normal')], ['add', t('ضوء', 'light')], ['subtract', t('ظل', 'shadow')], ['multiply', t('ضرب', 'multiply')]], a.blend || 'mix', v => change(t('المزج', 'Blending'), q => { if (v === 'mix') delete q.actors[i].blend; else q.actors[i].blend = v; }), {key: 'blend'})),
      el('span.grow'), button('↑', () => change(t('ترتيب الأجسام', 'Order of figures'), q => { if (!i) return; [q.actors[i - 1], q.actors[i]] = [q.actors[i], q.actors[i - 1]]; V.actor--; }), '', 'up'), button('↓', () => change(t('ترتيب الأجسام', 'Order of figures'), q => { if (i + 1 >= q.actors.length) return; [q.actors[i + 1], q.actors[i]] = [q.actors[i], q.actors[i + 1]]; V.actor++; }), '', 'down'),
      button(t('نسخ', 'Duplicate'), () => change(t('نسخ جسم', 'Copy a figure'), q => { q.actors.splice(i + 1, 0, structuredClone(q.actors[i])); V.actor++; }), '', 'copy-actor'), button(t('حذف الجسم', 'Delete the figure'), () => change(t('حذف جسم', 'Delete a figure'), q => { q.actors.splice(i, 1); V.key = null; }), 'danger', 'drop-actor')),
    el('h4', {}, t('الصورة من هذه اللحظة', 'Picture from this tick')), row(list.map((n, j) => el('span', {}, thumb(frameName(s, n), self), button('✕', () => setFrames(list.filter((_, q) => q !== j)), 'reset'))), !list.length && st.frame && el('span.dim', {}, thumb(frameName(s, st.frame), self)),
      button(list.length ? '+ ' + t('صورة تليها', 'another in turn') : t('غيّر الصورة هنا', 'Change the picture here'), addFrame, '', 'add-frame'), list.length > 1 && [t('كل', 'every'), box('every', key.every ?? 6, v => setFrames(list, {every: Math.max(1, v || 6)})), t('لحظة، مرات', 'ticks, times'), box('times', key.times ?? 1, v => setFrames(list, {times: Math.max(1, v || 1)}))]),
    el('h4', {}, t('الحركة من هذه اللحظة', 'Movement from this tick')), el('div.minis', {}, num('x', t('أفقي', 'X'), st.x, 1), num('y', t('رأسي', 'Y'), st.y, 1), num('scale', t('الحجم', 'Size'), st.sx, 0.05), num('sx', t('العرض', 'Width'), st.sx, 0.05), num('sy', t('الارتفاع', 'Height'), st.sy, 0.05), num('rotate', t('الدوران', 'Turn'), st.rotate, 5), num('tremble', t('رجفة', 'Tremble'), Array.isArray(st.tremble) ? st.tremble[0] : st.tremble, 1), s.effects && num('level', t('بين الطبقات ٠-٣', 'Level 0-3'), st.level, 1), num('alpha', t('الوضوح', 'Opacity'), st.alpha, 0.05)),
    row(tick(t('مقلوب أفقيًا', 'mirrored'), st.flip.includes('h'), v => put1(t('قلب', 'Mirror'), {flip: (v ? 'h' : '') + (st.flip.includes('v') ? 'v' : '')}), 'fh'), tick(t('مقلوب رأسيًا', 'upside down'), st.flip.includes('v'), v => put1(t('قلب', 'Mirror'), {flip: (st.flip.includes('h') ? 'h' : '') + (v ? 'v' : '')}), 'fv'), tick(t('مخفي', 'hidden'), st.hide, v => put1(t('إخفاء', 'Hide'), {hide: v}), 'hide'),
      t('السير إلى المفتاح التالي', 'Towards the next key'), select(EASES.map((e, n) => [e, [t('منتظم', 'steady'), t('يثبت ثم يقفز', 'holds, then jumps'), t('يتسارع', 'speeds up'), t('يتباطأ', 'slows down'), t('ناعم', 'soft')][n]]), st.ease, v => put1(t('نوع السير', 'Kind of movement'), {ease: v}), {key: 'ease'}),
      t('صبغة', 'Tint'), colour('tint', st.tint, v => put1(t('صبغة', 'Tint'), {tint: v, tint_by: st.tint_by || 0.5})), box('tintby', Math.round(st.tint_by * 100) / 100, v => put1(t('صبغة', 'Tint'), {tint: st.tint, tint_by: v ?? 0}), {min: 0, max: 1, step: 0.1})),
    row(!key && button('+ ' + t('مفتاح هنا', 'a key here'), () => put1(t('مفتاح جديد', 'New key'), {x: Math.round(st.x), y: Math.round(st.y)}), '', 'add-key'), key && button(t('حذف المفتاح', 'Delete the key'), () => change(t('حذف مفتاح', 'Delete a key'), q => { q.actors[i].keys.splice(here, 1); if (!q.actors[i].keys.length) q.actors.splice(i, 1); V.key = null; }), 'danger', 'drop-key')),
    note(t('اسحب الدائرة فوق صورة اللعبة لتحريك الجسم، واسحب المفاتيح على الشريط لتغيير التوقيت.', 'Drag the circle over the game’s picture to move the figure; drag keys on the line to change the timing.')));
}
function eventCard(s, change) {
  const j = V.event, e = s.events[j], put1 = (k, v) => change(t('حدث', 'Event'), q => { const o = q.events[j]; if (v === undefined || v === '') delete o[k]; else o[k] = v; }, {merge: 'ev' + j + k});
  const volume = typeof e.sound === 'object' ? e.sound.volume : undefined, file = typeof e.sound === 'object' ? e.sound.file : e.sound;
  return card(t('حدث عند اللحظة ', 'Event at tick ') + (e.t ?? 0), row(
    e.sound != null && [soundSelect(file, v => put1('sound', v ? volume != null && /\.wav$/i.test(v) ? {file: v, volume} : v : '@5'), {key: 'evs'}), /\.wav$/i.test(file) && [t('العلو', 'volume'), box('evv', volume ?? 0.8, v => put1('sound', {file, volume: v ?? 0.8}), {min: 0, max: 2, step: 0.1})]],
    e.flash && [colour('evf', e.flash, v => put1('flash', v)), t('لحظات', 'ticks'), box('evt', e.ticks ?? 10, v => put1('ticks', v))], e.shake != null && [t('القوة', 'strength'), box('evk', e.shake, v => put1('shake', v ?? 0)), t('لحظات', 'ticks'), box('evt', e.ticks ?? 12, v => put1('ticks', v))],
    e.scroll != null && [select([[0, t('الطبقة الأولى', 'first layer')], [1, t('الطبقة الثانية', 'second layer')]], e.scroll, v => put1('scroll', +v), {key: 'evl'}), t('أفقي', 'x'), box('evx', e.x, v => put1('x', v ?? 0)), t('رأسي', 'y'), box('evy', e.y, v => put1('y', v ?? 0)), t('إلى اللحظة', 'until tick'), box('evo', e.to, v => put1('to', v))],
    el('span.grow'), button(t('حذف', 'Delete'), () => change(t('حذف حدث', 'Delete an event'), q => { q.events.splice(j, 1); V.event = null; }), 'danger', 'drop-event')));
}
function messageCard(s, change) {
  const list = [s.message].flat().filter(v => v != null && v !== '').map(v => typeof v === 'object' ? v : typeof v === 'number' ? {t: 0, message: v} : {t: 0, text: v});
  const save = l => change(t('نص الحركة', 'Text of the move'), q => { if (l.length) q.message = l; else delete q.message; });
  const one = (i, k, v) => save(list.map((x, j) => j === i ? Object.fromEntries(Object.entries({...x, [k]: v, ...(k === 'text' ? {message: undefined} : {})}).filter(([, y]) => y !== undefined)) : x));
  return card(t('النص في شريط الرسائل', 'Text in the message strip'), note(t('يُكتب في المكان الذي تكتب فيه اللعبة رسائلها.', 'It is written where the game writes its own messages.')), list.map((m, i) => row(t('من', 'from'), box('mt' + i, m.t ?? 0, v => one(i, 't', v ?? 0)), t('لحظات', 'ticks'), box('mk' + i, m.ticks, v => one(i, 'ticks', v)), el('input.long', {value: typeof m.text === 'string' ? m.text : '', placeholder: m.message ? t('رسالة اللعبة رقم ', 'The game’s message ') + m.message : '', dir: 'auto', data: {key: 'mx' + i}, onchange: e => one(i, 'text', e.target.value || undefined)}), button('✕', () => save(list.filter((_, j) => j !== i)), 'danger'))),
    button('+ ' + t('نص', 'text'), () => save([...list, {t: V.t, ticks: 60, text: '...'}]), '', 'add-text'));
}
// circles over the game's picture, one for each figure that is there; the one who does the move stands on the left in this view
function handles(id, s, change) {
  const wide = s.effects && s.effects !== 'none' ? 256 : 255;    // how the engine mirrors a place
  layer.replaceChildren(...(live.on ? [] : s.actors.map((a, i) => {
    const st = stateAt(a, V.t);
    if (!st.seen) return null;
    const h = el('button.handle', {class: i === V.actor ? 'on' : '', title: actorName(s, a), 'aria-label': t('الجسم ', 'Figure ') + (i + 1), data: {act: 'handle' + i}, style: {left: (wide - st.x) / 2.56 + '%', top: st.y / 2.24 + '%'}});
    h.addEventListener('pointerdown', e => {
      const r = layer.getBoundingClientRect(), draft = structuredClone(s), x0 = e.clientX, y0 = e.clientY;
      let now = null;
      V.actor = i; V.event = null; V.message = false;
      drag(e, q => {
        now = {x: Math.round(st.x - (q.clientX - x0) / r.width * 256), y: Math.round(st.y + (q.clientY - y0) / r.height * 224)};
        h.style.left = (wide - now.x) / 2.56 + '%'; h.style.top = now.y / 2.24 + '%';
        setAt(draft.actors[i], V.t, now);
        show(id, draft);
      }, () => now ? change(t('تحريك جسم', 'Move a figure'), q => { setAt(q.actors[i], V.t, now); V.key = null; }) : emit('refresh'));
    });
    return h;
  }).filter(Boolean)));
  return null;
}
on('tick', () => {                                               // the line follows the game while it plays the scene
  if (!V.playing || !V.headLine?.isConnected) return;
  const n = since(), p = here(S.doc.moves?.[V.of])?.path, s = p && at(S.doc, p);
  V.t = Math.max(1, n);
  V.headLine.style.left = V.t * V.zoom + 'px';
  if (s && n >= s.length) { V.t = s.length; V.playing = false; play(false); emit('refresh'); }
});

page({id: 'moves', order: 20, icon: '⚡', ar: 'الحركات', en: 'Moves', leave() { layer.replaceChildren(); V.playing = false; asked++; }, async render(root, arg) {
  if (!S.doc) return root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  const list = S.doc.moves || {}, id = list[arg] ? arg : Object.keys(list)[0], m = list[id];
  layer.replaceChildren();
  if (id !== V.of) Object.assign(V, {of: id, t: 1, actor: 0, key: null, event: null, message: false, kind: 'scene', link: 0, scroll: 0});
  if (!S.loaded) await ready(S.trying);
  const change = async () => { const s = moveSelect('@0/down.b', () => {}), v = await dialog(t('تعديل حركة أصلية', 'Change an original move'), s, [[t('افتح', 'Open'), () => s.value], [t('إلغاء', 'Cancel'), null]]); if (!v) return; if (!list[v]) await edit(t('تعديل ', 'Change ') + label('moves', v), d => { (d.moves ||= {})[v] = {}; }); go('moves', v); };
  const side = el('div', {}, entryList('moves', id, 'moves', {add: () => newMove()}), button(t('تعديل حركة أصلية', 'Change an original'), change, 'small', 'original'));
  if (!m) { root.append(el('h1', {}, t('الحركات', 'Moves')), el('div.split', {}, side, note(t('كل حركة كيان مستقل: لها مشهدها وتوقيتها وصورها وأصواتها وقيمها القتالية وقواعدها.', 'Every move is an entity of its own: scene, timing, pictures, sounds, battle values and rules.')))); return; }
  root.append(el('h1', {}, label('moves', id)), el('div.split', {}, side, el('div', {},
    row(button('▶ ' + t('شغّل الحركة', 'Play the move'), () => run(id), 'main', 'play-move'), button(t('قاتل بها', 'Fight with it'), () => duel(user(id), V.opponent), '', 'fight')),
    tabs([['main', t('الخصائص', 'Values')], ['scene', t('المشهد والتوقيت', 'Scene and timing')]], V.tab, v => { V.tab = v; emit('refresh'); }),
    V.tab === 'main' ? await main(id, m) : scenePage(id, m, V.kind || 'scene'), entryTools('moves', id, 'moves'))));
  if (V.tab === 'scene' && !live.on && here(m)) show(id);
}});
void numberOf; void fileList; void isMove;
