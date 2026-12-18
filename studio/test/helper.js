// helper.js - the drawings between two frames, and the optional helper against a stand-in for the user's own program (tools/studio_check.py
// helper, ?test=helper&at=PORT): nothing is asked while it is off; what it makes goes into the pack only by a click. Holds no game data.
import {S, step, putFile, readPacks} from '../js/core.js';
import {add, picture} from '../js/art.js';

const at = new URLSearchParams(location.search).get('at'), wait = ms => new Promise(r => setTimeout(r, ms)), found = [], log = [];
const one = a => document.querySelector(`dialog[open] [data-act="${CSS.escape(a)}"]`) || document.querySelector(`#page [data-act="${CSS.escape(a)}"]`) || document.querySelector(`[data-act="${CSS.escape(a)}"], [data-key="${CSS.escape(a)}"]`);
async function until(ok, what, ms = 15000) { for (const end = performance.now() + ms; performance.now() < end; await wait(40)) { const v = await ok(); if (v) return v; } throw Error('waited in vain for ' + what); }
const still = async () => { await wait(80); await until(() => S.loaded, 'the engine'); await wait(150); };
async function click(a) { const e = await until(() => { const x = one(a); return x && !x.disabled && x; }, 'the button ' + a); log.push('click ' + a); e.click(); await still(); }
async function fill(a, v) { const e = await until(() => one(a), 'the field ' + a); log.push('fill ' + a); e.value = String(v); for (const k of ['input', 'change']) e.dispatchEvent(new Event(k, {bubbles: true})); await still(); }
const must = (ok, what, more = '') => { found.push([!!ok, what, String(more)]); if (!ok) throw Error(what + ' ' + more); };

let asked = 0;
const fetched = window.fetch;
window.fetch = (u, o) => { if (String(u).startsWith('/helper')) asked++; return fetched(u, o); };
/* a figure of colours 1-5: a head, a body, and an arm that reaches from x0 to x1 */
const figure = (name, dx, arm) => {
  const w = 64, h = 72, d = new Uint8Array(w * h), rect = (x, y, a, b, c) => { for (let j = y; j < y + b; j++) for (let i = x; i < x + a; i++) d[j * w + i + dx] = i === x || j === y || i === x + a - 1 || j === y + b - 1 ? 1 : c; };
  rect(24, 8, 16, 18, 2); rect(27, 13, 3, 3, 5); rect(20, 25, 24, 40, 3); rect(20 - arm, 32, 14, 9, 4);
  return {name, w, h, d, full: false, ox: 32, oy: 72, who: '@0'};
};
async function test() {
  await click('new-pack'); await fill('ask', 'Helped'); await click('dialog0');
  await add('two', [figure('a.png', 0, 0), figure('b.png', 6, 8)], d => { d.sequences = {walk: [{image: 'a.png', ticks: 12}, {image: 'b.png', ticks: 12}]}; });
  location.hash = '#/art/' + encodeURIComponent('seq:walk'); await still();
  await fill('between-n', 3); await click('between');
  const l = await until(() => S.doc.sequences.walk.length === 5 && S.doc.sequences.walk, 'the frames in between'), ps = await Promise.all(l.map(f => picture(f.image)));
  const left = p => { let x = 99; p.d.forEach((c, i) => { if (c === 2) x = Math.min(x, i % p.w - p.ox); }); return x; }, count = p => p.d.filter(Boolean).length, where = ps.map(left);
  must(ps.every(p => !p.full && p.d.every(c => c <= 5)), 'three drawings between two have only the colours of the two');
  must(where.every((x, i) => !i || x >= where[i - 1]) && where[0] < where[2] && where[2] < where[4], 'the figure moves on from one to the next', where.join(' '));
  must(ps.every(p => Math.abs(count(p) - count(ps[0])) < count(ps[0]) * .08), 'nothing of it is lost', ps.map(count).join(' '));
  must(l.reduce((a, f) => a + f.ticks, 0) === 24, 'they take the time the two had');
  await step(-1); await still();
  must(S.doc.sequences.walk.length === 2 && !S.files.some(([n]) => /between/.test(n)), 'undo takes them away');

  await click('page-helper');
  must(!one('helper-draw') && !one('helper-write') && !asked, 'the helper is off until a port is given, and nothing was asked');
  await fill('port-text', at); await fill('port-image', at);
  await fill('helper-kind', 'moves'); await fill('wish-want', 'a weak strike'); await click('helper-write');
  await until(() => one('helper-text'), 'what it wrote');
  must(!S.doc.moves, 'what it wrote waits for a click');
  await click('helper-put');
  const id = Object.keys(S.doc.moves || {})[0];
  must(id && S.doc.moves[id].cost === 2 && !S.messages.some(m => m.level === 'error'), 'it is a move of the pack the engine takes', id);
  await click('page-helper'); await fill('helper-file', 'a.png'); await fill('wish-wish', 'arm forward'); await click('helper-draw');
  await until(() => one('helper-add'), 'what it drew');
  await click('helper-add');
  const p = await until(() => S.doc.pictures?.['a_helper.png'] && S.files.some(([n]) => n.endsWith('a_helper.png')) && picture('a_helper.png'), 'its picture');
  const same = p.d.filter((c, i) => c === figure('', 0, 0).d[i]).length / p.d.length;
  must(p.w === 64 && p.h === 72 && !p.full && same > .97, 'its picture is in the size and the colours of the fighter', Math.round(same * 100) + '%');
  must(S.doc.pictures['a_helper.png'].made?.wish, 'the pack says that a helper made it');
  await step(-2); await still();
  must(!S.doc.moves && !S.doc.pictures['a_helper.png'], 'undo takes both away');
  await click('page-helper'); await fill('port-text', 1); await fill('wish-want', 'x'); await click('helper-write');
  await until(() => one('helper-write') && !one('helper-write').classList.contains('off'), 'the end of a failed question');
  must(!one('helper-text'), 'no program at the port: it says so and nothing changes');
  await readPacks();
}
let error = null;
try { await test(); } catch (e) { error = e.message; console.error(e); }
await putFile('helper.json', new TextEncoder().encode(JSON.stringify({error, found, clicks: log.length, log}, null, 1)));
