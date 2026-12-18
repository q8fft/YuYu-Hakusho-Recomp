// agents.js - the AI agents that are installed on this computer, the tasks they can be given, and their jobs. Optional: every other page
// works without it, and nothing runs and no agent is asked anything before this page is opened or a task begun. Which agents there are
// say the files of agents/ (NAME.json and NAME.js), which tasks the files of tasks/; this one knows neither by name. What an agent
// makes is shown first and goes into the pack only when it is accepted. Holds no game data.
import {S, t, el, on, emit, page, go, route, button, card, note, field, select, dialog, toast, choose, history, readPacks, ready} from './core.js';

document.head.append(el('link', {rel: 'stylesheet', href: 'css/agents.css'}));
const SAVED = 'agents', set = JSON.parse(localStorage[SAVED] || '{}'), keep = () => { localStorage[SAVED] = JSON.stringify(set); };
const MANY = 8;                                              // so many pictures at once: a copy of the pack is kept first
async function call(method, url, body) {
  const r = await fetch(url, {method, body, headers: {'X-Studio': '1'}});
  if (!r.ok) throw Error(await r.text() || r.statusText);
  return r;
}
const json = async (method, url, body) => (await call(method, url, body && JSON.stringify(body))).json();
const path = n => n.split('/').map(encodeURIComponent).join('/');

// ---- the agents ----------------------------------------------------------------------------------------------------------------------
let found = null;
const asked = new Map();
const list = () => found ||= json('GET', '/agents/list').catch(e => { found = null; throw e; });      // which there are; runs nothing
const moduleOf = d => import(new URL(d.url || '/agents/' + d.module, location.origin));
/* what an agent says of itself, asked once: {version, models, model, efforts, effort, skills, tools, plugins, modes, can, notes} or {error} */
function about(d) {
  if (!asked.has(d.id)) asked.set(d.id, (async () => {
    try { return {can: {}, ...await (await moduleOf(d)).detect(name => json('POST', '/agents/ask', {agent: d.id, ask: name}))}; }
    catch (e) { console.error(d.id, e); return {can: {}, error: e.message}; }
  })());
  return asked.get(d.id);
}
/* all of them, with what they say of themselves */
export async function agents() { return Promise.all((await list()).map(async d => ({...d, installed: !!d.path, info: d.path ? await about(d) : null}))); }
const words = x => !x ? '' : typeof x === 'string' ? x : t(x.ar, x.en);          // a text, or {ar, en}
const plain = s => { try { const m = JSON.parse(s); return m.error?.message || m.message || s; } catch { return s; } };      // an error that came as the service's own JSON
const named = l => [...new Map((l || []).map(x => [x.id ?? x, x])).values()].map(x => typeof x === 'string' ? {id: x, name: x, about: ''} : {...x, name: words(x.name) || x.id, about: words(x.about)});
const provider = d => words(d.provider) || t('الشركة التي تقف وراء ', 'the company behind ') + d.name;

// ---- the tasks -------------------------------------------------------------------------------------------------------------------------
let known = null;
export const tasks = () => known ||= (async () => {
  const o = [];
  for (const f of await (await fetch('tasks/list.json')).json()) try { o.push((await import('../tasks/' + f)).default); } catch (e) { console.error(f, e); toast(f + ': ' + e.message, 'bad'); }
  return o;
})();
const taskOf = async id => (await tasks()).find(x => x.id === id);
/* what is set for a kind of task: its own, else the task's */
const setting = (id, kind) => ({...(set[id] || {}), ...(kind && set[id + '/' + kind] || {})});

// ---- choosing an agent and how it works ---------------------------------------------------------------------------------------------------
/* the model set in an agent's own settings may be none it offers, and then a run without a choice fails: the first offered one that sees
 * pictures, for this job only. '' when nothing is to be done */
const offers = (i, id) => named(i.models).some(x => x.id === id);
function instead(i) {
  const l = named(i.models);
  return !l.length || !i.model || offers(i, i.model) ? '' : (l.find(x => x.pictures) || l.find(x => x.pictures !== false) || l[0]).id;
}
async function choice(o, again, {minutes, brief} = {}) {     // the fields; o is changed in place
  const all = (await list()).filter(d => d.path && !d.error);
  if (!all.length) return [note(t('لم يُعثر على وكيل على هذا الجهاز. صفحة «وكلاء الذكاء الاصطناعي» تقول ما الذي بُحث عنه.', 'No agent was found on this computer. The page "AI agents" says what was looked for.'))];
  if (!all.some(d => d.id === o.agent)) Object.assign(o, {agent: all[0].id, model: '', effort: '', skill: '', mode: '', tools: undefined, lost: undefined, asis: undefined});
  const d = all.find(x => x.id === o.agent), i = await about(d), other = instead(i);
  if (o.model && i.models?.length && !offers(i, o.model)) o.model = '';        // kept from an earlier day
  if (other && !o.model && !o.asis && !brief) { o.model = other; o.lost = i.model; }
  const models = named(i.models), modes = named(i.modes), m = models.find(x => x.id === (o.model || i.model)), efforts = named(m?.efforts?.length ? m.efforts : i.efforts), as = v => t('كما في إعداداته', 'as it is set') + (v ? ` (${v})` : '');
  const pick = (k, name, l, now) => l.length > 0 && field(name, select(l.map(x => [x.id, x.name]), l.some(x => x.id === o[k]) ? o[k] : '', v => { o[k] = v; if (k === 'model') { delete o.lost; o.asis = !v; } again(); }, {none: now, key: 'ag-' + k}), {hint: l.find(x => x.id === o[k])?.about});
  if (o.effort && !efforts.some(x => x.id === o.effort)) o.effort = '';
  if (!modes.some(x => x.id === o.mode)) o.mode = i.mode || modes[0]?.id || '';
  const tools = named(i.tools);
  return [el('div.cols', {}, field(t('الوكيل', 'Agent'), select(all.map(x => [x.id, x.name]), o.agent, v => { Object.assign(o, {agent: v, model: '', effort: '', skill: '', mode: '', tools: undefined, lost: undefined, asis: undefined}); again(); }, {key: 'ag-agent'})),
      pick('model', t('النموذج', 'Model'), models, as(models.find(x => x.id === i.model)?.name || i.model) + (other ? ' — ' + t('ليس في قائمته، فقد يخفق', 'not in its list, so it may fail') : '')), pick('effort', t('مستوى الجهد', 'Effort'), efforts, as(i.effort)),
      !brief && pick('skill', t('مهارة يستعملها', 'A skill it uses'), named(i.skills), t('يختار بنفسه', 'it chooses itself')), !brief && pick('mode', t('ما يُسمح له به في هذا العمل', 'What it may do in this job'), modes),
      minutes && field(t('أطول مدة (دقائق)', 'Longest time (minutes)'), el('input', {type: 'number', min: 1, max: 1440, value: String(o.minutes || minutes), data: {act: 'ag-minutes', key: 'ag-minutes'}, onchange: e => { o.minutes = Math.min(1440, Math.max(1, +e.target.value || minutes)); }}))),
    brief ? other && !o.model && note(t(`النموذج المضبوط في ${d.name} ‏(${i.model}) ليس في قائمة ما يعرضه من نماذج. اختر نموذجًا هنا، وإلا اختير أول المعروض عند كل مهمة.`, `The model set in ${d.name} (${i.model}) is not in the list of those it offers. Choose one here; otherwise the first offered one is taken for each job.`))
      : o.lost && el('p.warning', {data: {act: 'model-why'}}, t(`النموذج المضبوط في ${d.name} ‏(${o.lost}) ليس في قائمة ما يعرضه من نماذج، فاختير ${models.find(x => x.id === o.model)?.name || o.model} لهذه المهمة. إعدادات ${d.name} تبقى كما هي.`, `The model set in ${d.name} (${o.lost}) is not in the list of those it offers, so ${models.find(x => x.id === o.model)?.name || o.model} is chosen for this job. The settings of ${d.name} stay as they are.`)),
    !brief && tools.length > 0 && el('details', {open: !!o.tools?.length}, el('summary', {data: {act: 'ag-tools'}}, t('أدوات بعينها', 'Particular tools')), note(t('لا شيء محددًا: يستعمل ما تسمح به إعداداته.', 'None chosen: it uses what its own settings allow.')), el('div.row', {}, tools.map(x => el('label.check', {title: x.about || ''}, el('input', {type: 'checkbox', checked: !!o.tools?.includes(x.id), data: {act: 'ag-tool-' + x.id}, onchange: e => { const l = new Set(o.tools || []); if (e.target.checked) l.add(x.id); else l.delete(x.id); o.tools = l.size ? [...l] : undefined; }}), x.name)))),
    i.error && el('p.error', {}, t('لم يجب عن أسئلة الاستوديو: ', 'It did not answer the studio’s questions: ') + i.error)];
}

// ---- starting --------------------------------------------------------------------------------------------------------------------------------
const PROMPT = 'Read the file brief.md in the current folder and carry out the task it describes, to its end. Look at the pictures in input/. Write results only below output/. Nobody can answer questions while you work: decide open points yourself.';
/* the dialog for a task: what is chosen, what is wanted, who does it, what leaves the computer. Answers with the first job's id or null */
export async function openTask(id, what, {wish: given, earlier} = {}) {
  const task = await taskOf(id);
  if (!task) throw Error(t('لا توجد مهمة بهذا الاسم: ', 'There is no task of this name: ') + id);
  if (!S.doc) throw Error(t('أنشئ حزمة أولًا.', 'Make a pack first.'));
  const wish = given || task.start(what), box = el('div.ag-task', {data: {act: 'task-' + id}}), pics = el('div.pics', {}, note(t('لحظة…', 'One moment…')));
  let o = {...(earlier?.opt || setting(id, wish.kind)), lost: undefined, asis: undefined}, kind = wish.kind, first = null, busy = false, round = 0;
  task.thumbs?.(what).then(l => pics.replaceChildren(...l.filter(Boolean)), e => pics.replaceChildren(note(e.message)));
  const say = el('div', {data: {act: 'task-says'}});
  async function draw() {
    const me = ++round, at = box.scrollTop, key = box.contains(document.activeElement) ? document.activeElement.dataset.key : null;
    if (wish.kind !== kind) { kind = wish.kind; if (!earlier?.opt) o = {...o, ...setting(id, kind)}; }
    const fields = await choice(o, draw, {minutes: task.minutes || 30}), d = (await list()).find(x => x.id === o.agent), i = d?.path ? await about(d) : null;
    if (me !== round) return;
    box.replaceChildren(...[earlier ? card(t('ملاحظتك على النتيجة السابقة', 'Your remark on the earlier result'), el('p', {dir: 'auto'}, earlier.remark)) : null, el('section.card', {}, el('h3', {}, t('المختار', 'What is chosen')), pics), el('section.card', {}, task.form(what, wish, draw)),
      el('section.card', {}, el('h3', {}, t('من يعمل', 'Who does it')), fields, d && el('label.check', {}, el('input', {type: 'checkbox', checked: !!set.remember, data: {act: 'ag-remember'}, onchange: e => { set.remember = e.target.checked; keep(); }}), t('اجعل هذا الاختيار افتراضيًا لهذا النوع من المهام', 'Make this the default for this kind of task')),
        i && i.can.makePictures === false && el('p.note', {data: {act: 'ag-advice'}}, task.advice?.(wish, i.can) || t('هذا الوكيل لا يولّد صورًا؛ يعمل على النقاط ببرامج يكتبها. يصلح لتغيير الألوان والتعديلات المحسوبة أكثر من الرسم الجديد.', 'This agent has no picture generator; it works on the pixels with programs it writes. Better for colours and measured changes than for new drawing.')), i && i.can.seePictures === false && el('p.warning', {}, t('هذا الوكيل لا يرى الصور.', 'This agent cannot see pictures.'))),
      d && el('section.card', {class: 'ag-leaves', data: {act: 'leaves'}}, el('h3', {}, t('ما يخرج من هذا الجهاز', 'What leaves this computer')), el('p', {}, t('الصور المختارة وصورة الوقوف وما يجاورها في الحركة، وألوان المقاتل، وكلماتك أعلاه تُرسل إلى ', 'The chosen pictures, the standing picture and those beside them in the animation, the fighter’s colours and your words above are sent to '), el('b', {}, provider(d)), t(` بحسابك أنت في ${d.name}، وتسري عليها شروطه وحدود اشتراكك. لا يُرسل شيء آخر من الحزمة أو اللعبة.`, ` with your own account in ${d.name}; its terms and the limits of your subscription apply. Nothing else of the pack or the game is sent.`)),
        note(t('يعمل في مجلد جديد خاص بهذه المهمة، خارج اللعبة والحزم. إعداداته وصلاحياته تبقى كما هي.', 'It works in a new folder of this task alone, outside the game and the packs. Its settings and permissions stay as they are.'), ' ', named(i?.modes).find(x => x.id === o.mode)?.about || words(i?.run)), button(t('أرني ما سيُرسل', 'Show me what is sent'), show, 'small', 'task-show'))].filter(Boolean), say);
    box.scrollTop = at;
    if (key) box.querySelector(`[data-key="${CSS.escape(key)}"]`)?.focus({preventScroll: true});
  }
  const parts = async () => { const d = (await list()).find(x => x.id === o.agent); return task.prepare(what, wish, {can: d ? (await about(d)).can : {}, earlier}); };
  async function show() {
    const l = await parts(), p = l[0], pics = p.pictures.filter(n => p.files[n]).map(n => el('figure', {}, el('img', {src: URL.createObjectURL(new Blob([p.files[n]], {type: 'image/png'})), alt: n}), el('figcaption', {dir: 'ltr'}, n)));
    dialog(t('ما سيُرسل', 'What is sent') + (l.length > 1 ? ' — ' + t(`المهمة الأولى من ${l.length}`, `the first job of ${l.length}`) : ''), el('div.ag-sent', {data: {act: 'sent'}}, el('div.ag-pics', {dir: 'ltr'}, pics), el('pre.dump', {dir: 'ltr'}, p.brief)));
  }
  async function begin() {
    if (busy || first) return;                                 // one start, one job
    const why = task.missing?.(what, wish), d = (await list()).find(x => x.id === o.agent && x.path);
    if (why || !d) { say.replaceChildren(el('p.error', {}, why || t('اختر وكيلًا.', 'Choose an agent.'))); say.scrollIntoView({block: 'nearest'}); return; }
    busy = true;
    say.replaceChildren(note(t('يجهّز الملفات…', 'Preparing the files…')));
    say.scrollIntoView({block: 'nearest'});
    try {
      if (set.remember) { set[id + (wish.kind ? '/' + wish.kind : '')] = {...o}; set[id] ||= {...o}; keep(); }
      first = await create(id, what, wish, o, await parts(), earlier);
      const d = box.closest('dialog');
      d.close();
      d.dispatchEvent(new Event('close'));                       // a page that is not on screen gets it late
    } catch (e) { console.error(e); say.replaceChildren(el('p.error', {}, e.message)); } finally { busy = false; }
  }
  draw().catch(e => box.replaceChildren(el('p.error', {}, e.message)));
  await dialog(t(task.ar, task.en), box, [[t('ابدأ', 'Start'), () => { begin(); }], [t('إلغاء', 'Cancel'), null]]);
  if (first) go('agents', first);
  return first;
}
/* jobs that follow each other; the first begins at once. The folder of each holds studio.json: all that is needed to go on with it another day */
async function create(id, what, wish, o, parts, earlier) {
  const made = [], batch = Date.now().toString(36);
  try {
    for (const [i, p] of parts.entries()) {
      const j = await json('POST', '/jobs', {agent: o.agent, title: p.title, task: id, limit: 60 * (o.minutes || 30), start: false});
      made.push(j.id);
      const own = {v: 1, task: id, agent: o.agent, title: p.title, pack: S.dir, what, wish, opt: {...o}, batch, part: i + 1, parts: parts.length, after: made[i - 1] || null, look: i === 1, pictures: p.pictures, data: p.data, ...(earlier ? {remark: earlier.remark, of: earlier.job} : {})};
      for (const [n, b] of Object.entries({...p.files, 'studio.json': new TextEncoder().encode(JSON.stringify(own))})) await call('PUT', `/jobs/${j.id}/files/${path(n)}`, b);
    }
    await launch(made[0]);
  } catch (e) { for (const j of made) await call('DELETE', '/jobs/' + j).catch(() => {}); throw e; }
  return made[0];
}
async function launch(id) {
  await jobs();
  const j = J.get(id), own = await owned(j), d = (await list()).find(x => x.id === own.agent);
  if (!d?.path) throw Error(t('الوكيل غير موجود على هذا الجهاز: ', 'The agent is not on this computer: ') + own.agent);
  const o = own.opt, run = (await moduleOf(d)).start({folder: j.folder, prompt: PROMPT, pictures: own.pictures, model: o.model, effort: o.effort, skill: o.skill, tools: o.tools, mode: o.mode, extra: o.extra});
  await json('POST', `/jobs/${id}/start`, run).catch(e => { if (!/JSON/.test(e.message)) throw e; });
  Object.assign(j, {state: 'running', from: 0, rest: '', lines: [], seconds: 0});
  emit('jobs');
  watch();
}

// ---- the jobs ------------------------------------------------------------------------------------------------------------------------------------
const J = new Map(), bytes = async (id, n) => new Uint8Array(await (await call('GET', `/jobs/${id}/files/${path(n)}`)).arrayBuffer());
async function jobs() {                                      // all there are, also those of earlier days
  const l = await json('GET', '/jobs'), there = new Set(l.map(j => j.id));
  for (const id of [...J.keys()]) if (!there.has(id)) J.delete(id);
  for (const j of l) { const was = J.get(j.id); J.set(j.id, Object.assign(was || {from: 0, rest: '', lines: [], files: null}, {...j, began: j.at})); }
  watch();
  return [...J.values()].sort((a, b) => b.began - a.began || (a.id < b.id ? 1 : -1));
}
async function owned(j) { return j.own ||= JSON.parse(new TextDecoder().decode(await bytes(j.id, 'studio.json'))); }
const STEPS = [[/image|draw|paint/i, 'يرسم', 'draws'], [/command|bash|shell|exec|run/i, 'يشغّل برنامجًا', 'runs a program'], [/file_change|write|edit|patch|replace/i, 'يكتب ملفات', 'writes files'], [/reason|think|plan|todo/i, 'يفكر', 'thinks'], [/search|web|fetch/i, 'يبحث', 'searches'], [/read|view|glob|grep|list/i, 'ينظر في الملفات', 'looks at files'], [/skill/i, 'يستعمل مهارة', 'uses a skill'], [/mcp|tool/i, 'يستعمل أداة', 'uses a tool'], [/agent|task/i, 'يوكل مساعدًا', 'uses a helper']];
const stepName = s => { const q = s && STEPS.find(([r]) => r.test(s)); return q ? t(q[1], q[2]) : s || ''; };          // each agent names its steps in its own way
async function look(j) {                                     // what is new of one: its lines in the agent's own words, made plain by its module
  const r = await json('GET', `/jobs/${j.id}?from=${j.from}`), mod = j.reader ||= await list().then(l => moduleOf(l.find(d => d.id === j.agent))).catch(() => ({read: x => ({text: x})}));
  Object.assign(j, {state: r.state, code: r.code, seconds: r.seconds, files: r.files, why: r.why, from: r.at});
  const all = (j.rest + (r.log || '')).split(/\r?\n/);
  j.rest = r.state === 'running' ? all.pop() : '';
  for (const x of all) {
    if (!x.trim()) continue;
    let q = null;
    try { q = mod.read(x); } catch { q = {text: x}; }
    if (!q) continue;
    if (q.usage) j.usage = q.usage;
    if (q.refused?.length) j.refused = q.refused;
    const line = {text: [stepName(q.step), plain(words(q.error === true ? q.text : q.error || q.text))].filter(Boolean).join(': '), step: !!q.step, bad: !!q.error, quiet: !!q.quiet};
    if (line.text && !j.lines.slice(-6).some(x => x.text === line.text)) j.lines.push(line);          // a step says itself when it begins and when it ends
  }
  if (j.lines.length > 500) j.lines.splice(0, j.lines.length - 500);
}
let timer = 0, polling = false;
function watch() { if (timer || polling || ![...J.values()].some(j => j.state === 'running')) return; timer = setTimeout(poll, 1000); }
async function poll() {
  timer = 0;
  polling = true;
  for (const j of [...J.values()].filter(j => j.state === 'running')) {
    try { await look(j); j.lost = 0; } catch (e) { if ((j.lost = (j.lost || 0) + 1) > 20) { j.state = 'failed'; j.why = e.message; } continue; }
    if (j.state !== 'running') await ended(j).catch(e => toast(e.message, 'bad'));
  }
  polling = false;
  emit('jobs');
  watch();
}
async function ended(j) {
  const ok = j.state === 'done';
  if (route().id !== 'agents' || route().arg !== j.id) toast((ok ? t('انتهى الوكيل من: ', 'The agent is done with: ') : t('توقف عمل الوكيل: ', "The agent's work ended early: ")) + j.title, ok ? 'good' : 'bad', 9000);
  const next = ok && await after(j);
  if (next && !next.own.look) await proceed(j, next);
}
const after = async j => { for (const n of J.values()) if (n.state === 'ready' && (await owned(n).catch(() => null))?.after === j.id) return n; return null; };
/* the next job of a row: it gets what the first one made, as far as it was accepted (or all that can be used) */
async function proceed(j, next) {
  const task = await taskOf(next.own.task);
  let first = j;
  while ((await owned(first)).after && J.get(first.own.after)) first = J.get(first.own.after);
  const r = await result(first), yes = r.items.filter(x => first.own.accepted?.includes(x.n)), more = await task.follow(next.own.data, yes.length ? yes : r.items.filter(x => x.state !== 'bad'));
  for (const [n, b] of Object.entries(more.files)) await call('PUT', `/jobs/${next.id}/files/${path(n)}`, b);
  next.own.pictures = [...next.own.pictures, ...more.pictures.filter(n => !next.own.pictures.includes(n))];
  await keepOwn(next);
  await launch(next.id);
}
const keepOwn = j => call('PUT', `/jobs/${j.id}/files/studio.json`, new TextEncoder().encode(JSON.stringify(j.own)));
async function stop(j) { await call('POST', `/jobs/${j.id}/stop`); await look(j); emit('jobs'); }
async function retry(j) {                                    // the same job anew; those that wait for it wait for the new one
  const own = await owned(j), d = (await list()).find(x => x.id === own.agent && x.path), i = d && await about(d), other = i && !own.opt.asis && (!own.opt.model || !offers(i, own.opt.model)) ? instead(i) : '';
  if (other) own.opt = {...own.opt, model: other};             // the model it failed with is not offered
  const n = await json('POST', '/jobs', {agent: own.agent, title: own.title, task: own.task, limit: 60 * (own.opt.minutes || 30), start: false});
  if (!j.files) await look(j);
  for (const [name] of j.files) if (!name.startsWith('output/') && !name.startsWith('work/') && name !== 'studio.json') await call('PUT', `/jobs/${n.id}/files/${path(name)}`, await bytes(j.id, name));
  await call('PUT', `/jobs/${n.id}/files/studio.json`, new TextEncoder().encode(JSON.stringify({...own, accepted: undefined})));
  await jobs();
  const next = await after(j);
  if (next) { next.own.after = n.id; await keepOwn(next); }
  await launch(n.id);
  go('agents', n.id);
}
async function remove(j) {
  if (!await dialog(t('حذف المهمة', 'Remove the job'), note(t('يُحذف مجلدها وما جاء فيها. ما قُبل منها يبقى في الحزمة.', 'Its folder goes with everything that came. What was accepted stays in the pack.')), [[t('احذف', 'Remove'), true], [t('إلغاء', 'Cancel'), null]])) return;
  if (j.state === 'running') await stop(j);
  await call('DELETE', '/jobs/' + j.id);
  J.delete(j.id);
  R.delete(j.id);
  if (route().arg === j.id) go('agents'); else emit('jobs');
}

// ---- the result --------------------------------------------------------------------------------------------------------------------------------------
const R = new Map();                                         // job -> {items, notes, chosen, way, show}: what is being looked at
async function result(j) {
  if (!j.files || j.state !== 'running' && !j.settled) { await look(j); j.settled = j.state !== 'running'; }
  const own = await owned(j), key = JSON.stringify([j.files.filter(f => f[0].startsWith('output/')), document.documentElement.lang]), was = R.get(j.id);
  if (was?.key === key) return was;
  const task = await taskOf(own.task), {items, notes} = await task.collect({id: j.id, data: own.data, what: own.what, wish: own.wish, files: j.files, read: n => bytes(j.id, n)});
  const r = {key, items, notes, way: was?.way || own.way, show: 'all', remark: was?.remark || '', chosen: new Set(was ? [...was.chosen].filter(n => items.some(x => x.n === n && x.after)) : items.filter(x => x.state === 'ok').map(x => x.n))};
  R.set(j.id, r);
  return r;
}
const usable = x => x.after && x.state !== 'bad';
const MARK = {ok: '✔', warn: '⚠', bad: '✖'};
async function review(j) {
  const own = await owned(j), task = await taskOf(own.task);
  if (!task) return note(t('نوع هذه المهمة لم يعد موجودًا.', 'This kind of task is not there any more.'));
  if (own.pack !== S.dir) return S.docs[own.pack] ? el('div', {}, note(t('هذه المهمة لحزمة أخرى: ', 'This job belongs to another pack: ') + own.pack), button(t('انتقل إليها', 'Go to it'), () => choose(own.pack), 'main', 'ag-pack')) : note(t('الحزمة التي بدأت منها هذه المهمة لم تعد موجودة.', 'The pack this job began from is not there any more.'));
  const r = await result(j), count = s => r.items.filter(x => x.state === s).length, picked = () => r.items.filter(x => r.chosen.has(x.n) && usable(x)), box = el('div.ag-review'), ctx = {what: own.what, wish: own.wish, agent: own.agent, job: j.id, now: () => new Set(picked().map(x => x.n))};
  const ways = task.ways ? await task.ways(own.what) : [], next = await after(j), taken = r.entry ? history().list.indexOf(r.entry) >= 0 && history().list.indexOf(r.entry) < history().at : own.accepted?.length > 0;
  if (!ways.some(w => w[0] === r.way)) r.way = ways[0]?.[0];
  const counts = el('span'), cards = el('div.ag-items'), top = el('div'), whole = el('div');
  const pick = l => { r.chosen = new Set(l.map(x => x.n)); draw(); };
  function draw() {
    counts.textContent = t(`اختير ${picked().length} من ${r.items.length}`, `${picked().length} of ${r.items.length} chosen`);
    cards.replaceChildren(...r.items.filter(x => r.show === 'all' || x.state === r.show).map(x => el('article.ag-item', {class: x.state + (r.chosen.has(x.n) && usable(x) ? ' on' : ''), data: {act: 'item-' + x.n, state: x.state, why: x.why.map(w => w[0]).join(' ')}},
      el('label.check', {}, el('input', {type: 'checkbox', checked: r.chosen.has(x.n) && usable(x), disabled: !usable(x), data: {act: 'take-' + x.n}, onchange: e => { if (e.target.checked) r.chosen.add(x.n); else r.chosen.delete(x.n); e.target.closest('.ag-item').classList.toggle('on', e.target.checked); counts.textContent = t(`اختير ${picked().length} من ${r.items.length}`, `${picked().length} of ${r.items.length} chosen`); }}), el('b', {class: 'ag-' + x.state}, MARK[x.state]), ' ' + x.n + ' ', el('small', {dir: 'ltr'}, x.key)),
      task.compare(x), x.why.map(([, w]) => el('p', {class: x.state === 'bad' ? 'error' : 'warning'}, w)), taken && own.accepted?.includes(x.n) && el('p.good', {}, t('في الحزمة', 'in the pack')))));
  }
  const trying = () => task.trying?.();
  async function accept() {
    const l = picked();
    if (!l.length) throw Error(t('لم يُختر شيء.', 'Nothing is chosen.'));
    if (trying()) await task.endTrial();
    if (l.length >= MANY) try { await json('POST', `/backup?pack=${encodeURIComponent(S.dir)}&label=${encodeURIComponent(j.title)}`); } catch (e) { if (!await dialog(t('لم تُحفظ نسخة من الحزمة', 'No copy of the pack was kept'), note(e.message), [[t('أكمل بدونها', 'Go on without it'), true], [t('إلغاء', 'Cancel'), null]])) return; }
    const says = await task.apply(l, {...ctx, way: r.way}), h = history();
    r.entry = h.list[h.at - 1];
    own.accepted = l.map(x => x.n);
    await keepOwn(j);
    toast(t(`وُضعت ${l.length} صورة في الحزمة. «تراجع» يعيدها كلها كما كانت. `, `${l.length} pictures are in the pack. Undo takes them all back. `) + (says || ''), 'good', 8000);
    emit('refresh');
  }
  const again = async () => {
    const l = picked(), remark = r.remark.trim();
    if (!remark) throw Error(t('اكتب ملاحظتك أولًا.', 'Write your remark first.'));
    if (!l.length) throw Error(t('اختر ما تريد تحسينه.', 'Choose what is to be improved.'));
    const q = task.again(own.what, own.wish, l);
    await openTask(own.task, q.what, {wish: q.wish, earlier: {items: q.items, remark, job: j.id, opt: own.opt}});
  };
  const bar = () => top.replaceChildren(...[el('p', {data: {act: 'ag-counts'}}, el('b.ag-ok', {}, `✔ ${count('ok')}`), ' ' + t('سليمة', 'good') + ' · ', el('b.ag-warn', {}, `⚠ ${count('warn')}`), ' ' + t('فيها ملاحظة', 'with a remark') + ' · ', el('b.ag-bad', {}, `✖ ${count('bad')}`), ' ' + t('لا تصلح', 'of no use')), r.notes.map(([code, w]) => el('p.note', {data: {note: code}}, w)),
    el('div.row', {}, button(t('السليمة', 'The good ones'), () => pick(r.items.filter(x => x.state === 'ok')), '', 'pick-ok'), button(t('كل ما يصلح', 'All that can be used'), () => pick(r.items.filter(usable)), '', 'pick-all'), button(t('لا شيء', 'None'), () => pick([]), '', 'pick-none'), counts, el('span.grow'), t('أظهر', 'Show'), select([['all', t('الكل', 'all')], ['ok', '✔'], ['warn', '⚠'], ['bad', '✖']], r.show, v => { r.show = v; draw(); }, {key: 'ag-show'})),
    el('div.row', {}, ways.length > 1 && select(ways, r.way, v => { r.way = v; own.way = v; }, {key: 'ag-way'}), button(t('اقبل المختار', 'Accept the chosen'), accept, 'main', 'accept'),
      task.trial && button('▶ ' + (trying() ? t('مرة أخرى في اللعبة', 'Once more in the game') : t('جرّبها في اللعبة', 'Try them in the game')), async () => { const l = picked(); if (!l.length) throw Error(t('لم يُختر شيء.', 'Nothing is chosen.')); try { r.said = await task.trial(l, {...ctx, way: r.way}); } catch (x) { r.said = ''; throw x; } finally { bar(); } }, '', 'trial'), trying() && button(t('أنهِ التجربة', 'End the trial'), async () => { r.said = ''; await task.endTrial(); bar(); }, 'on', 'end-trial'),
      task.align && r.items.some(x => x.fit && x.why.some(w => ['shift', 'size', 'jump'].includes(w[0]))) && button(t('ضع المختار على موضع أصله', 'Put the chosen onto the place of their originals'), () => { const n = task.align(picked()); toast(t(`ضُبطت ${n} صورة؛ شاهد الحركة قبل القبول.`, `${n} pictures put in place; look at the animation before you accept.`)); bar(); draw(); }, '', 'align')),
    r.said && el(r.said.bad ? 'p.ag-bad' : 'p', {data: {act: 'trial-says'}}, r.said.bad || r.said),
    trying() && note(t('تجربة: الحزمة لم تتغير، وكل شيء يعود عند إنهائها أو مغادرة الصفحة.', 'A trial: the pack has not changed, and everything is as before when it ends or you leave the page.')),
    next && el('div.row', {data: {act: 'next-part'}}, t(`بقيت ${own.parts - own.part} من ${own.parts} مهام تنتظر رأيك في هذه: ما تقبله منها يصير مرجعًا للبقية.`, `${own.parts - own.part} of ${own.parts} jobs wait for your word on this one: what you accept of it is the reference for the rest.`), button(t('أكمل البقية', 'Go on with the rest'), async () => { await proceed(j, next); go('agents', next.id); }, 'main', 'go-on'))].flat(2).filter(Boolean));
  bar();
  draw();
  if (task.whole) { const put = async () => { const e = await task.whole(r.items, {...ctx, again: put}).catch(x => note(x.message)); whole.replaceChildren(...(e ? [card(t('الحركة كلها', 'The whole animation'), e)] : [])); }; put(); }
  box.append(card(t('النتيجة', 'The result'), top), whole, cards, task.again ? card(t('أرسل ملاحظة', 'Send a remark'), note(t('يعمل الوكيل من جديد على المختار وحده، وأمامه نتيجته السابقة وملاحظتك.', 'The agent works again on the chosen ones only, with its earlier result and your remark before it.')),
    el('textarea', {rows: 2, dir: 'auto', value: r.remark, data: {act: 'remark', key: 'ag-remark'}, oninput: e => { r.remark = e.target.value; }}), button(t('أرسل ملاحظة', 'Send a remark'), again, '', 'send-remark')) : '');
  return box;
}

// ---- the page ------------------------------------------------------------------------------------------------------------------------------------------
const STATE = {ready: ['ينتظر دوره', 'waiting'], running: ['يعمل', 'working'], done: ['انتهى', 'done'], failed: ['أخفق', 'failed'], stopped: ['أُوقف', 'stopped'], late: ['انتهت مهلته', 'out of time']};
const state = j => el('span', {class: 'ag-state ' + j.state, data: {act: 'state', state: j.state}}, t(...(STATE[j.state] || [j.state, j.state])));
const time = s => s == null ? '' : s < 60 ? Math.round(s) + ' ' + t('ث', 's') : Math.floor(s / 60) + ':' + String(Math.round(s % 60)).padStart(2, '0');
const when = s => s ? new Date(s * 1000).toLocaleString(document.documentElement.lang, {dateStyle: 'short', timeStyle: 'short'}) : '';
const used = u => typeof u === 'string' ? u : Object.entries(u).filter(([, v]) => v && typeof v === 'number').map(([k, v]) => k === 'cost' ? '$' + v.toFixed(3) : k.replace(/_/g, ' ') + ' ' + v.toLocaleString('en')).join(' · ');
/* an element drawn afresh whenever the jobs move on, as long as it is on the page */
function living(fn) {
  const e = el('div');
  let seen = false;
  const off = on('jobs', () => { if (e.isConnected) { seen = true; draw(); } else if (seen) off(); }), draw = async () => { const x = await fn(); if (x) e.replaceChildren(...[x].flat(3).filter(Boolean)); };
  draw();
  return e;
}
const tools = j => [j.state === 'running' && button(t('أوقفه', 'Stop it'), () => stop(j), 'danger', 'stop'), j.state === 'ready' && j.own && !j.own.after && button(t('ابدأ', 'Start'), () => launch(j.id), '', 'start'), ['failed', 'stopped', 'late', 'done'].includes(j.state) && button(t('أعد المحاولة', 'Try again'), () => retry(j), '', 'retry'), button('✕', () => remove(j), 'danger', 'remove')];

const chips = (l, act) => { const n = named(l); return n.length ? el('div.ag-chips', {data: {act}}, n.slice(0, 60).map(x => el('span', {title: x.about || '', dir: 'auto'}, x.name)), n.length > 60 && el('span', {}, '+ ' + (n.length - 60))) : null; };
const CAN = {seePictures: ['يرى الصور', 'sees pictures'], makePictures: ['يولّد الصور', 'makes pictures'], editPictures: ['يعدّل صورة تُعطى له', 'edits a given picture'], skills: ['مهارات', 'skills'], tools: ['أدوات', 'tools'], plugins: ['إضافات', 'plugins'], mcp: ['خوادم MCP', 'MCP servers'], web: ['يبحث في الشبكة', 'searches the web'], runPrograms: ['يشغّل برامج', 'runs programs']};
function agentCard(d) {
  const body = el('div', {}, d.error ? el('p.error', {}, d.error) : !d.path ? note(t('غير موجود على هذا الجهاز. بُحث عن: ', 'Not on this computer. Looked for: ') + (d.programs || []).join(', ')) : note(t('يُسأل عما فيه…', 'Being asked what it has…')));
  if (d.path && !d.error) about(d).then(i => {
    const part = (name, l, act) => { const n = named(l).length; return n > 0 && el('details', {}, el('summary', {}, name + ' (' + n + ')'), chips(l, act)); }, m = named(i.models).find(x => x.id === i.model);
    body.replaceChildren(...[i.error && el('p.error', {}, i.error), el('p', {}, t('الإصدار ', 'Version '), el('b', {dir: 'ltr', data: {act: 'version'}}, i.version || '?'), ' · ', el('small', {dir: 'ltr'}, d.path)),
      (i.model || i.effort) && el('p', {}, t('يأخذ من إعداداته هو: ', 'Taken from its own settings: '), [i.model && t('النموذج ', 'model ') + (m?.name || i.model), i.effort && t('الجهد ', 'effort ') + i.effort].filter(Boolean).join(' · ')),
      el('p.row', {}, Object.entries(i.can).filter(([, v]) => typeof v === 'boolean').map(([k, v]) => el('span', {class: 'ag-can' + (v ? ' good' : ' no')}, (v ? '✔ ' : '✖ ') + (CAN[k] ? t(...CAN[k]) : k)))),
      part(t('النماذج', 'Models'), i.models, 'models'), part(t('مستويات الجهد', 'Efforts'), i.efforts, 'efforts'), part(t('المهارات', 'Skills'), i.skills, 'skills'), part(t('الأدوات', 'Tools'), i.tools, 'tools'), part(t('الإضافات', 'Plugins'), i.plugins, 'plugins'), part(t('ما يُسمح له به', 'What it may be allowed'), i.modes, 'modes'),
      [i.notes].flat().filter(Boolean).map(x => note(words(x)))].flat(2).filter(Boolean));
  });
  return card(null, el('h3', {}, d.name || d.id, d.provider && el('small', {}, ' — ' + provider(d))), body);
}
async function defaults() {                                  // who does what: a task, and each kind of it by itself if wanted
  const o = [];
  for (const task of await tasks()) for (const [key, name] of [[task.id, t(task.ar, task.en)], ...Object.entries(task.kinds || {}).map(([k, x]) => [task.id + '/' + k, t(x.ar, x.en)])]) {
    const own = key.includes('/'), box = el('div', {data: {act: 'default-' + key}}), draw = async () => {
      const v = set[key], all = (await list()).filter(d => d.path && !d.error);
      box.replaceChildren(own ? select(all.map(d => [d.id, d.name]), v?.agent || '', async a => { if (a) set[key] = {agent: a}; else delete set[key]; keep(); draw(); }, {none: t('كالمهمة', 'as for the task'), key: 'def-' + key}) : '', ...(own && !v ? [] : await choice(set[key] ||= {}, () => { keep(); draw(); }, {brief: own, minutes: own ? 0 : task.minutes || 30})).filter(Boolean));
    };
    draw().catch(e => box.replaceChildren(note(e.message)));
    o.push(own ? field(name, box) : el('h4', {}, name), own ? '' : box);
  }
  return o;
}
async function backups() {
  const l = await json('GET', '/backups').catch(() => []);
  return l.length > 0 && card(t('نسخ الحزم المحفوظة', 'Kept copies of packs'), note(t('تُحفظ نسخة قبل كل قبول كبير. إعادتها تضع الحزمة كلها كما كانت يومها.', 'A copy is kept before every large acceptance. Bringing one back puts the whole pack as it was then.')), el('table', {}, l.slice(0, 30).map(b => el('tr', {}, el('td', {}, when(b.at)), el('td', {dir: 'auto'}, b.pack), el('td', {dir: 'auto'}, b.auto ? t('ما كان فيها قبل إعادة نسخة', 'what stood there before a copy was brought back') : b.label), el('td', {}, el('div.row', {}, button(t('أعدها', 'Bring it back'), async () => {
    if (!await dialog(t('إعادة نسخة', 'Bring back a copy'), note(t('ما غُيّر في الحزمة بعدها يُحفظ أولًا في نسخة أخرى.', 'What was changed since is kept in another copy first.')), [[t('أعدها', 'Bring it back'), true], [t('إلغاء', 'Cancel'), null]])) return;
    await call('POST', '/restore?id=' + encodeURIComponent(b.id));
    delete S.history[b.pack];
    await readPacks();
    for (const [n] of S.files) if (n.startsWith(b.pack + '/')) S.stamp[n.slice(b.pack.length + 1)] = Date.now();
    S.loaded = false;
    await ready();
    emit('refresh');
    toast(t('عادت الحزمة كما كانت.', 'The pack is as it was.'), 'good');
  }, '', 'restore-' + b.id), button('✕', async () => {
    if (!await dialog(t('حذف نسخة', 'Remove a copy'), note(t('تُحذف هذه النسخة نهائيًا. الحزمة نفسها لا تتغير.', 'This copy is gone for good. The pack itself does not change.')), [[t('احذف', 'Remove'), true], [t('إلغاء', 'Cancel'), null]])) return;
    await call('DELETE', '/backups/' + encodeURIComponent(b.id));
    emit('refresh');
  }, 'danger', 'forget-' + b.id)))))));
}
const front = () => living(async () => {
  const l = [...J.values()].sort((a, b) => b.began - a.began || (a.id < b.id ? 1 : -1));
  return l.length ? el('table.ag-jobs', {}, l.slice(0, 200).map(j => el('tr', {data: {act: 'job-' + j.id}}, el('td', {}, state(j)), el('td', {}, el('a', {href: '#/agents/' + j.id, dir: 'auto', data: {act: 'open-' + j.id}}, j.title || j.id), j.state === 'running' && el('div.note', {dir: 'auto'}, j.lines.findLast(x => !x.quiet)?.text.slice(0, 160) || '')), el('td', {}, j.agent), el('td', {}, time(j.seconds)), el('td', {}, when(j.began)), el('td', {}, el('div.row', {}, tools(j)))))) : note(t('لا مهام بعد. اختر في صفحة «سبريتات المقاتل» ما تريد، ثم اضغط «طوّر بوكيل…».', 'No jobs yet. Choose what you want on the page "Fighter’s sprites", then press "Develop with an agent…".'));
});
async function jobPage(root, j) {
  await owned(j).catch(() => {});
  if (!j.files || !j.settled) await look(j).catch(() => {});
  let state0 = j.state;
  const head = living(() => {
    if (state0 === 'running' && j.state !== 'running') { state0 = j.state; emit('refresh'); }
    return [el('div.row', {}, state(j), el('span', {}, time(j.seconds)), el('span.note', {}, j.agent + (j.own?.opt?.model ? ' · ' + j.own.opt.model : '') + (j.own?.opt?.effort ? ' · ' + j.own.opt.effort : '')), j.usage && el('span.note', {dir: 'ltr'}, used(j.usage)), el('span.grow'), tools(j)),
      j.why && el('p.error', {dir: 'auto'}, j.why), j.refused && el('p.warning', {data: {act: 'refused'}}, t('لم يُسمح له بهذا، فقد يكون عمله ناقصًا: ', 'It was not allowed this, so its work may be incomplete: '), el('bdi', {}, j.refused.join(' · ').slice(0, 600))), j.state === 'failed' && el('p.error', {}, t('انتهى البرنامج بالرمز ', 'The program ended with the code ') + j.code + '. ', el('bdi', {}, j.lines.findLast(x => x.bad && !x.quiet)?.text.slice(0, 500) || '')), j.state === 'late' && note(t('انتهت المهلة قبل أن يفرغ. ما وصل منه قبلها معروض أدناه؛ ويمكن إعادة المحاولة بمهلة أطول.', 'The time was over before it was done. What had come by then is below; try again with a longer time.'))];
  });
  const says = living(() => { const l = j.lines.slice(-200), e = el('div.ag-log', {dir: 'auto', data: {act: 'log'}}, l.length ? l.map(x => el('p', {class: x.quiet ? 'quiet' : x.bad ? 'error' : x.step ? 'step' : '', dir: 'auto'}, x.text)) : note(j.state === 'running' ? t('بدأ؛ لم يقل شيئًا بعد.', 'It has begun and said nothing yet.') : t('لا كلام منه.', 'It said nothing.'))); requestAnimationFrame(() => { e.scrollTop = e.scrollHeight; }); return e; });
  const sent = el('details', {ontoggle: async e => {
    const b = e.target.querySelector('.ag-sent');
    if (!e.target.open || b.childElementCount) return;
    const pics = await Promise.all((j.own?.pictures || []).map(async n => el('figure', {}, el('img', {src: URL.createObjectURL(new Blob([await bytes(j.id, n)], {type: 'image/png'})), alt: n}), el('figcaption', {dir: 'ltr'}, n))));
    b.replaceChildren(el('div.ag-pics', {dir: 'ltr'}, pics), el('pre.dump', {dir: 'ltr'}, new TextDecoder().decode(await bytes(j.id, 'brief.md'))));
  }}, el('summary', {}, t('ما أُرسل إليه', 'What it was sent')), el('div.ag-sent'));
  root.append(el('p', {}, el('a', {href: '#/agents', data: {act: 'ag-back'}}, t('كل المهام', 'All jobs'))), el('h1', {dir: 'auto', data: {act: 'job', id: j.id}}, j.title || j.id), el('section.card', {}, head, j.own?.remark && note(t('ملاحظتك: ', 'Your remark: ') + j.own.remark), el('details', {open: j.state !== 'done'}, el('summary', {}, t('ما يقوله الوكيل', 'What the agent says')), says), sent));
  if (j.own && !['running', 'ready'].includes(j.state)) {
    const box = el('div', {}, note(t('يقرأ النتيجة ويقيسها…', 'Reading the result and measuring it…'))), done = review(j).catch(e => { console.error(e); return el('p.error', {data: {act: 'review-error'}}, e.message); }).then(e => box.replaceChildren(e));
    root.append(box);
    await Promise.race([done, new Promise(r => setTimeout(r, 400))]);          // known already: no flicker; otherwise the page does not wait for it
  }
  if (j.state === 'ready' && j.own?.after) root.append(note(t('تنتظر المهمة التي قبلها.', 'It waits for the job before it.')));
}
page({id: 'agents', order: 87, icon: '✧', ar: 'وكلاء الذكاء الاصطناعي', en: 'AI agents', leave: async () => { for (const x of known ? await known : []) x.endTrial?.().catch(() => {}); }, async render(root, arg) {
  await jobs();
  const j = arg && J.get(arg);
  if (j) return jobPage(root, j);
  root.append(el('h1', {}, t('وكلاء الذكاء الاصطناعي', 'AI agents')), arg ? note(t('هذه المهمة لم تعد موجودة.', 'This job is not there any more.')) : '',
    card(null, note(t('اختياري: كل ما في الاستوديو يعمل دون هذه الصفحة. ما يُعرض هنا برامج ثبّتها صاحب الجهاز وتعمل بحسابه؛ والاستوديو لا يغيّر إعداداتها ولا يقرأ بيانات دخولها، ولا يسألها شيئًا حتى تُفتح هذه الصفحة أو تبدأ مهمة.', 'Optional: everything in the studio works without this page. What is shown here are programs installed on this computer that work with your own account; the studio never changes their settings or reads their sign-ins, and asks them nothing before this page is opened or a task begun.')),
      button(t('ابحث واسأل من جديد', 'Look and ask again'), () => { found = null; asked.clear(); emit('refresh'); }, 'small', 'ag-look')),
    card(t('المهام', 'Jobs'), front()), el('div.ag-agents', {data: {act: 'agents'}}, (await list()).map(agentCard)), el('details.card', {data: {act: 'defaults'}, ontoggle: async e => { const b = e.target.querySelector('div'); if (e.target.open && !b.childElementCount) b.append(...(await defaults())); }}, el('summary', {data: {act: 'defaults-open'}}, t('من يعمل ماذا', 'Who does what')), el('div')), await backups() || '');
}});
