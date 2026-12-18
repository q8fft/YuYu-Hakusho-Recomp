// agents.js - sprites of a fighter given to an agent and taken back, with a stand-in for the agent (studio/test/agent/) whose results are good
// or have one fault each: the review must find the fault, at the right figure and nowhere else; what is accepted is one change, and undo
// takes it back. ?test=agents (tools/studio_check.py agents); &control=1: every result is a good one, so this check must fail.
// Holds no game data.
import {S, step, putFile, readPacks, api, history} from '../js/core.js';
import {catalogue, pixels} from '../js/sprites.js';

const control = new URLSearchParams(location.search).has('control'), wait = ms => new Promise(r => setTimeout(r, ms)), found = [], log = [];
const one = a => { const s = `[data-act="${CSS.escape(a)}"], [data-key="${CSS.escape(a)}"]`; return [...document.querySelectorAll('dialog[open]')].at(-1)?.querySelector(s) || document.querySelector('#page ' + s.replace(', ', ', #page ')) || document.querySelector(s); };
async function until(ok, what, ms = 30000) { for (const end = performance.now() + ms; performance.now() < end; await wait(60)) { const v = await ok(); if (v) return v; } throw Error('waited in vain for ' + what); }
const still = async () => { await wait(100); await until(() => S.loaded, 'the engine'); await wait(150); };
async function click(a) { const e = await until(() => { const x = one(a); return x && !x.disabled && x; }, 'the button ' + a); log.push('click ' + a); e.click(); await still(); }
async function fill(a, v) { const e = await until(() => one(a), 'the field ' + a); log.push(`fill ${a}: ${v}`); if (e.tagName === 'SELECT' && ![...e.options].some(o => o.value === String(v))) throw Error(`the list ${a} has no ${v}`); e.value = String(v); for (const k of ['input', 'change']) e.dispatchEvent(new Event(k, {bubbles: true})); await still(); }
const must = (ok, what, more = '') => { found.push([!!ok, what, String(more)]); if (!ok) throw Error(what + ' ' + more); };

let asked = 0;
const fetched = window.fetch;
window.fetch = (u, o) => { if (/\/(agents\/(ask|list)|jobs)/.test(String(u.url || u))) asked++; return fetched(u, o); };
const items = () => [...document.querySelectorAll('.ag-item')].map(e => ({n: +e.dataset.act.slice(5), state: e.dataset.state, why: e.dataset.why.split(' ').filter(Boolean)}));
const says = l => l.map(x => x.n + ':' + x.state + (x.why.length ? '(' + x.why + ')' : '')).join(' ');
let last = '';
async function begun() {                                     // a new job is on the page, with its result
  const e = await until(() => { const h = one('job'); return !document.querySelector('dialog[open]') && h && h.dataset.id !== last && location.hash.endsWith(h.dataset.id) && (document.querySelector('.ag-item') || one('review-error')); }, 'the result of the job', 90000);
  last = one('job').dataset.id;
  return e;
}
const ask = async u => (await fetched(u, {headers: {'X-Studio': '1'}})).json();
/* through the dialog, with the stand-in and one of its behaviours */
async function start(what, behaviour, wishes = {}) {
  const {openTask} = await import('../js/agents.js');
  openTask('sprites', what);
  await until(() => one('ag-agent'), 'the dialog');
  for (const [k, v] of Object.entries(wishes)) await fill(k, v);
  await fill('ag-agent', 'standin');
  await fill('ag-model', control ? 'good' : behaviour);
  must(one('leaves').textContent.length > 40, 'what leaves the computer is said before the start');
  await click('dialog0');
}
async function job(...a) {                                   // answers with the items of the review
  await start(...a);
  await begun();
  if (one('review-error')) throw Error(one('review-error').textContent);
  await still();
  return items();
}
async function test() {
  await click('new-pack'); await fill('ask', 'Agents'); await click('dialog0');
  must(!asked, 'no agent and no job is asked for before the page is opened');
  await click('page-agents');
  await until(() => [...document.querySelectorAll('[data-act="version"]')].some(e => /\d/.test(e.textContent)), 'the stand-in with its version');
  must(asked > 0, 'the page shows the agent that is installed', document.querySelector('[data-act="agents"]').textContent.slice(0, 80));
  const c = await catalogue('@0'), g = c.groups.find(x => x.kind === 'move' && new Set(x.ticks.flat().map(f => f[0]).filter(id => c.by.get(id)?.part === 'body')).size >= 4) || c.groups.find(x => x.kind === 'stance');
  const ids = [...new Set((g.ticks ? g.ticks.flat() : g.frames).map(f => f[0]))].filter(id => c.by.get(id)?.part === 'body').slice(0, 5), what = {ref: '@0', ids, group: g.id}, N = ids.length;
  must(N >= 4, 'sprites of one move', g.id + ' ' + N);
  const before = JSON.stringify(S.doc), files = S.files.length;

  let l = await job(what, 'good');
  must(l.length === N && l.every(x => x.state === 'ok'), 'good results are all taken for good', says(l));
  {                                                             // a soft drawing on the plain ground: no rim of the ground stays between its hairs
    const sh = await import('../tasks/sheets.js'), c = Object.assign(document.createElement('canvas'), {width: 120, height: 120}), x = c.getContext('2d', {willReadFrequently: true});
    x.fillStyle = '#FF00FF'; x.fillRect(0, 0, 120, 120); x.filter = 'blur(1.5px)'; x.fillStyle = '#101010'; x.beginPath(); x.moveTo(20, 100);
    for (let i = 0; i < 8; i++) { x.lineTo(25 + 10 * i, 15); x.lineTo(30 + 10 * i, 60); }
    x.lineTo(100, 100); x.fill();
    const p = {w: 120, h: 120, d: new Uint32Array(x.getImageData(0, 0, 120, 120).data.buffer)}, left = d => d.filter(v => { const [r, g, b, a] = sh.rgb(v); return a && r < 235 && Math.min(r, b) - g > 30; }).length, q = sh.unground(p, sh.findGround(p, [255, 0, 255]), null, [[16, 16, 16]]);
    must(left(p.d) > 300 && !left(q.d) && q.d.filter(v => v >>> 24).length > 3000, 'no rim of the ground stays around a soft drawing', `${left(p.d)} > ${left(q.d)}`);
  }
  {                                                             // the sheet handed back as it was given: enlarged pixels are no finer drawing
    const id = one('job').dataset.id, H = {headers: {'X-Studio': '1'}}, get = async n => new Uint8Array(await (await fetch(`/jobs/${id}/files/${n.replace(/^output/, 'input')}`, H)).arrayBuffer());
    const own = JSON.parse(new TextDecoder().decode(await get('studio.json'))), {files} = await (await fetch(`/jobs/${id}?from=0`, H)).json();
    const r = await (await import('../tasks/sprites.js')).default.collect({id, data: own.data, what: own.what, wish: own.wish, files, read: get});
    must(r.items.length === N && r.items.every(x => x.why.some(w => w[0] === 'same')), 'the original merely enlarged is called so', r.items.map(x => x.why.map(w => w[0]).join('+') || x.state).join(' '));
  }
  must(JSON.stringify(S.doc) === before, 'nothing is in the pack before it is accepted');
  await until(() => one('move-after')?.dataset.tick > 0, 'the whole animation, playing');
  await click('trial');
  await until(() => one('end-trial'), 'the trial in the game');
  must(S.trying?.trial && JSON.stringify(S.doc) === before && S.files.length === files, 'a trial in the game leaves the pack as it is');
  const tried = (await api('sprites', {who: 0, out: 'try'})).sprites.filter(s => Object.keys(s.art || {}).length).map(s => s.id);
  must(ids.every(id => tried.includes(id)), 'and the engine shows the new ones meanwhile', tried.length);
  await click('end-trial');
  await until(() => !one('end-trial'), 'the end of the trial');
  must(!S.trying, 'the trial ends');
  {                                                             // pictures no command shows by itself: the game is led to them, or the page says that it was not
    const task = (await import('../tasks/sprites.js')).default, own = JSON.parse(new TextDecoder().decode(new Uint8Array(await (await fetch(`/jobs/${one('job').dataset.id}/files/studio.json`, {headers: {'X-Studio': '1'}})).arrayBuffer()))), id = one('job').dataset.id;
    const {files: out} = await (await fetch(`/jobs/${id}?from=0`, {headers: {'X-Studio': '1'}})).json(), r = await task.collect({id, data: own.data, what: own.what, wish: own.wish, files: out, read: async n => new Uint8Array(await (await fetch(`/jobs/${id}/files/${n}`, {headers: {'X-Studio': '1'}})).arrayBuffer())});
    for (const group of ['outcome', 'hurt', 'stance']) {
      const of = c.groups.find(x => x.id === group), s = of && c.sprites.find(x => x.part === 'body' && x.uses.includes(group) && x.key !== 'stance/0' && !x.uses.some(u => /\./.test(u)));      // not the one he stands in anyway
      if (!s) continue;
      const said = await task.trial([{...r.items[0], id: s.id}], {what: {ref: '@0', ids: [s.id], group}, way: 'shared'}), there = (await api('where', {rec: -1})).sprites.some(x => x.id === s.id);
      must(S.trying?.trial && (there ? typeof said === 'string' && said : said.bad), `the trial of "${group}" shows the picture, or says that it does not`, `${s.id} ${there ? 'stands there' : 'is not there'}: ${said.bad || said}`.slice(0, 160));
      must(there || group !== 'outcome', 'the end of a fight is reached', s.id);
    }
    await task.endTrial();
  }
  await click('pick-none'); await click('take-1'); await click('take-3');
  await click('accept');
  await until(() => JSON.stringify(S.doc) !== before, 'the accepted ones');
  const f = S.doc.fighters['@0'], keys = [...Object.keys(f.art || {}), ...Object.values(f.art_in || {}).flatMap(Object.keys)];
  must(keys.length === 2 && S.files.length === files + 2, 'two accepted, two in the pack', keys.join(' '));
  const now = await pixels('@0', ids[0], {group: g.id}), was = await pixels('@0', ids[0], {original: true});
  must(Math.abs(now.w / now.size[0] - 4) < .05 && Math.abs(now.size[1] - was.size[1]) < 4, 'in the wanted resolution, as large in the game as before', `${now.w} x ${now.h} for ${now.size}`);
  must(history().at === 1, 'it is one change');
  await step(-1); await still();
  must(JSON.stringify(S.doc) === before && S.files.length === files, 'undo takes both back');

  const faults = [['shifted', 2, 'shift'], ['size', 2, 'size'], ['empty', 2, 'empty'], ['missing', N, 'missing']];
  for (const [behaviour, n, code] of faults) {
    l = await job(what, behaviour);
    const x = l.find(q => q.n === n), rest = l.filter(q => q.n !== n && q.state !== 'ok');
    must(x?.why.includes(code) && x.state === (['empty', 'missing'].includes(code) ? 'bad' : 'warn'), `${behaviour}: figure ${n} is marked`, says(l));
    must(!rest.length, `${behaviour}: the others are not`, says(rest));
    if (behaviour === 'shifted') must(document.querySelector('[data-note="fitted"]'), 'the sheet that came a little off is put right as a whole');
    if (x.state === 'bad') must(one('take-' + n).disabled, 'what is of no use cannot be accepted');
  }
  l = await job(what, 'good', {'wish-kind': 'poses', 'wish-count': 2, 'wish-poses': 'raises an arm\njumps', 'wish-name': 'Extra'});
  must(l.length === 2 && l.every(x => x.state === 'ok'), 'two new poses', says(l));
  await click('accept');
  const run = await until(() => S.doc.sequences?.Extra, 'the run of the new pictures');
  must(run.length === 2 && run.every(x => S.doc.pictures[x.image]?.for === '@0' && S.files.some(([n]) => n.endsWith('/' + x.image))), 'they are pictures of the fighter and a named run');
  await step(-1); await still();
  must(JSON.stringify(S.doc) === before, 'undo takes them back');
  l = await job(what, 'good');
  await fill('remark', 'the hair a little lighter'); await click('send-remark');
  await until(() => one('ag-agent'), 'the dialog for the remark');
  must(one('ag-agent').value === 'standin' && one('ag-model').value === 'good', 'who made it is the one to improve it', one('ag-model').value);
  await click('dialog0');
  await begun();
  must(items().length === N, 'a remark makes a new job with the earlier result');

  (await import('../js/agents.js')).openTask('sprites', what);  // an agent set to a model it does not offer, and without a picture generator
  await until(() => one('ag-agent'), 'the dialog');
  await fill('ag-agent', 'plain');
  await until(() => one('model-why'), 'why another model is chosen');
  must(one('ag-model').value === 'good' && /gone/.test(one('model-why').textContent), 'a model that is offered is chosen, and it says why', one('model-why').textContent);
  await fill('ag-model', '');
  await until(() => !one('model-why'), 'the owner may still take it as it is set');
  must(one('ag-model').value === '' && /may fail/.test(one('ag-model').selectedOptions[0].textContent), 'and is told that it may fail', one('ag-model').selectedOptions[0]?.textContent);
  must(/enlarged/.test(one('ag-advice')?.textContent), 'what an agent without a picture generator makes of this wish', one('ag-advice')?.textContent);
  await fill('wish-kind', 'clothes');
  await until(() => one('ag-advice') && !/enlarged/.test(one('ag-advice').textContent), 'and of another');
  await fill('ag-agent', 'standin');
  await until(() => !one('model-why') && !one('ag-advice'), 'nothing of the kind for the other agent');
  must(one('ag-model').value === '', 'which runs as it is set');
  await click('dialog1');

  // a whole fighter: several jobs, the first alone; the others get what was accepted of it
  const all = c.sprites.filter(s => s.part === 'body').map(s => s.id), whole = {ref: '@0', ids: all, group: ''}, clean = JSON.stringify(S.doc), arts = () => Object.keys(S.doc.fighters?.['@0']?.art || {}).length;
  l = await job(whole, 'good', {'wish-per': 4});
  const first = l.length, copies = (await ask('/backups')).length;
  must(first <= 4 && all.length > 8, 'the first job of a whole fighter is one sheet', `${first} of ${all.length}`);
  await click('pick-all'); await click('accept');
  await until(() => arts() === first, 'the first ones accepted');
  await click('go-on');
  await begun();
  must((await ask('/jobs/' + last + '?from=0')).files.some(f => f[0] === 'input/made.png'), 'the next one has the accepted ones before it as a reference');
  must(items().length > first && items().every(x => x.n > first), 'and works on the others', says(items()));
  await step(-1); await still();
  must(JSON.stringify(S.doc) === clean, 'undo takes the first ones back');
  l = await job(whole, 'good', {'wish-per': 24, 'wish-factor': 2});
  must(l.length >= 8, 'many on one sheet', says(l));
  await click('pick-all'); await click('accept');
  await until(() => arts() === l.length, 'all of them accepted');
  must((await ask('/backups')).length === copies + 1, 'a copy of the pack was kept before so many');
  await step(-1); await still();
  must(JSON.stringify(S.doc) === clean, 'undo takes all of them back');

  // what goes wrong with the agent itself
  await start(what, 'hang');
  await until(() => document.querySelector('[data-act="state"]').dataset.state === 'running' && /still at it/.test(one('log').textContent), 'a job that works');
  await click('stop');
  await until(() => document.querySelector('[data-act="state"]').dataset.state === 'stopped', 'the stopped job');
  must(true, 'a running job shows what it says and can be stopped');
  last = one('job').dataset.id;
  await start(what, 'fail');
  await until(() => one('job').dataset.id !== last && document.querySelector('[data-act="state"]').dataset.state === 'failed', 'the failed job');
  must(/no wish to draw/.test(one('log').textContent), 'a job that fails says why');
  last = one('job').dataset.id;
  await click('retry');
  await until(() => one('job').dataset.id !== last && document.querySelector('[data-act="state"]').dataset.state === 'failed', 'the second try');
  must(true, 'and can be tried again');
  const gone = one('job').dataset.id, many = (await ask('/jobs')).length;
  await click('remove'); await click('dialog0');
  await until(async () => (await ask('/jobs')).length === many - 1, 'the removed job');
  must(!(await ask('/jobs')).some(j => j.id === gone), 'and removed');
  await readPacks();
}
let error = null;
try { await test(); } catch (e) { error = e.message; console.error(e); }
await putFile('agents.json', new TextEncoder().encode(JSON.stringify({error, found, clicks: log.length, log}, null, 1)));
