// proofs.js - makes a fighter, a move and a battle out of an empty pack with nothing but the buttons and fields of the pages,
// then lets the engine play them. Started with ?test=proofs (tools/studio_check.py); what it found goes to proofs.json beside
// the packs. Holds no game data.
import {S, api, route, step, history, putFile, readPacks, getFile, on} from '../js/core.js';
import {live, command, play, ticks} from '../js/live.js';

const wait = ms => new Promise(r => setTimeout(r, ms)), log = [], found = [];
const one = a => { const s = a[0] === '#' ? `[data-key="${CSS.escape(a.slice(1))}"]` : `[data-act="${CSS.escape(a)}"]`; return [...document.querySelectorAll('dialog[open]')].at(-1)?.querySelector(s) || document.querySelector('#page ' + s) || document.querySelector(s); };
async function until(ok, what, ms = 15000) { for (const end = performance.now() + ms; performance.now() < end; await wait(40)) { const v = await ok(); if (v) return v; } throw Error('waited in vain for ' + what); }
const still = async () => { await wait(60); await until(() => S.loaded, 'the engine'); await wait(120); };
async function click(a) { const e = await until(() => { const x = one(a); return x && !x.disabled && x; }, 'the button ' + a); e.scrollIntoView({block: 'center'}); log.push('click ' + a); e.click(); await still(); }
async function fill(a, v) {
  const e = await until(() => one(a), 'the field ' + a);
  log.push(`fill ${a}: ${v}`);
  e.focus();
  if (e.tagName === 'SELECT' && ![...e.options].some(o => o.value === String(v))) throw Error(`the list ${a} has no ${v}`);
  e.value = String(v);
  e.dispatchEvent(new Event('input', {bubbles: true}));
  e.dispatchEvent(new Event('change', {bubbles: true}));
  await still();
}
function point(e, type, x, y) { e.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, pointerId: 1, button: type === 'pointermove' ? -1 : 0, buttons: type === 'pointerup' ? 0 : 1, clientX: x, clientY: y, isPrimary: true})); }
async function drag(a, points) {                               // points as parts of the element's size
  const e = await until(() => one(a), a), r = e.getBoundingClientRect(), at = ([x, y]) => [r.left + x * r.width, r.top + y * r.height];
  e.setPointerCapture = () => {};
  log.push('drag on ' + a);
  point(e, 'pointerdown', ...at(points[0]));
  for (const p of points.slice(1)) { point(e, 'pointermove', ...at(p)); await wait(15); }
  point(e, 'pointerup', ...at(points.at(-1)));
  await still();
}
const must = (ok, what, more = '') => { found.push([!!ok, what, String(more)]); if (!ok) throw Error(what + ' ' + more); };
const arg = () => route().arg;

const bad = [];                                              // what the studio complained of
new MutationObserver(l => l.forEach(m => m.addedNodes.forEach(e => e.classList?.contains('bad') && bad.push(e.textContent)))).observe(document.getElementById('toasts'), {childList: true});

async function proofs() {
  // the engine follows an edit: how long from the change to the engine having it
  const times = [];
  let began = 0;
  on('change', () => { began = performance.now(); });
  on('loaded', () => { if (began) times.push(performance.now() - began); began = 0; });

  await click('new-pack'); await fill('ask', 'Proof'); await click('dialog0');
  must(S.doc?.id === 'proof' && !S.doc.fighters, 'an empty pack');
  const empty = JSON.stringify(S.doc);

  await click('page-art'); await click('new-picture');
  await fill('new-name', 'guard'); await fill('new-w', 48); await fill('new-h', 64); await click('dialog0');
  await drag('canvas', [[.4, .3], [.6, .3], [.6, .6], [.4, .6], [.4, .3], [.5, .7]]);
  if (one('apply')) await click('apply');
  must(S.files.some(([n]) => n === 'proof/guard.png'), 'a picture drawn by hand');

  await click('page-fighters'); await click('new-fighters'); await fill('name', 'Proof Fighter'); await fill('base', '@6'); await click('dialog0');
  const who = arg();
  await click('tab-stats'); await fill(`#fighters/${who}/stats/damage_taken`, 90);
  await click('tab-colours'); await fill('#cfalse1', '#c02020');
  await click('tab-stance'); await click('pose0'); await fill('#pick-who', -1); await click('pic:guard.png');
  must(JSON.stringify(S.doc.fighters[who].stance || {}).includes('guard.png'), 'a fighter with a picture of its own');

  await click('tab-moves'); await click('new-move'); await fill('name', 'Proof Strike'); await fill('base', '@6/down.b'); await click('dialog0');
  const move = arg();
  await until(() => one('ruler'), 'the line of time');
  await click('add-actor'); await fill('#pick-who', -1); await click('pic:guard.png');
  await click('add-sound'); await click('add-flash');
  await click('tab-main'); await fill(`#moves/${move}/damage`, 60); await fill(`#moves/${move}/cost`, 2);
  const code = Object.entries(S.doc.fighters[who].moves || {}).find(([, m]) => m === move)?.[0], scene = S.doc.scenes?.[S.doc.moves[move].scene];
  must(code, 'the new move on a button of its own', code);
  must(scene && JSON.stringify(scene).includes('guard.png') && scene.events?.length >= 2, 'a scene of its own with picture, sound and flash');
  const second = S.doc.scenes?.[S.doc.moves[move].scene_arrive];
  must(second?.actors?.length && second.effects === 'all', 'the second shot of the move comes with it, its background alive', second?.actors?.length);
  await click('tab-scene'); await fill('#kind', 'scene_arrive'); await until(() => one('ruler'), 'the second shot on the line of time');
  await click('#fx-sounds'); await click('link1'); await click('open-scene'); await click('add-actor'); await fill('#pick-who', -1); await click('pic:guard.png');
  const third = S.doc.scenes[S.doc.scenes[S.doc.moves[move].scene_arrive].then];
  must(third?.actors?.length && JSON.stringify(third).includes('guard.png') && JSON.stringify(S.doc.scenes[S.doc.moves[move].scene_arrive].effects) === '["layers","sprites"]', 'the third shot, which the game’s own goes over into, opened and changed', third?.actors?.length);
  await until(async () => (await api('state')).part === 17, 'the game at the third shot', 30000);
  await wait(1000);
  must(!bad.length && (await api('state')).part === 17, 'the game stays there, and the studio had nothing to complain of on the way', bad.join('; '));
  for (const at of [7, 30, 12]) await fill('#now', at);
  await until(async () => (await api('state')).clock === 13, 'the moment asked for last');          // its picture is there when the clock stands at the next
  await click('run-scene');
  const runs = await until(async () => { const z = await api('state'); return live.on && z.part === 17 && z.clock > 14 && z; }, 'the scene to play');
  await until(() => !live.on, 'the end of the scene');
  must(!bad.length, 'a moment of one’s choice, and the scene plays to its end', runs.clock);

  await click('page-music'); await click('new-empty'); await fill('new-name', 'Proof Tune'); await click('dialog0');
  for (const x of [.15, .3, .45, .6]) await drag('roll', [[x, .5], [x + .05, .5]]);
  const tune = arg();
  must(S.doc.songs?.[tune] && Object.values(S.doc.songs[tune].patterns).flat(2).some(e => typeof e[0] === 'number' && e[1] >= 0), 'a tune with notes');

  await click('page-battles'); await click('new-battles'); await fill('ask', 'Proof Battle'); await click('dialog0');
  const battle = arg();
  await fill('#fighter', '@0'); await fill('#opponent', who); await fill('#song', tune); await fill(`#battles/${battle}/hp/opponent`, 150);

  // the engine plays it
  await click('play-battle');
  await until(() => live.main === 8 && live.sub === 2, 'the new battle', 30000);
  const s = await api('state');
  must(s.records[1].number >= 64, 'the new fighter stands in the new battle', s.records[1].number);
  must(s.song > 0, 'the new tune plays');
  play(false);
  await fill('#fighter', who); await fill('#opponent', '@3'); await click('play-battle');
  await until(() => live.main === 8 && live.sub === 2, 'the battle the other way round', 30000);
  play(false);
  const hp = (await api('state')).records[1].hp;
  let done = null;
  for (let k = 0; k < 5 && !done; k++) { const r = await command(code); if (r.records[0].move) done = r; else await ticks(240); }
  must(done, 'the new move is carried out on ' + code);
  let last;
  for (let k = 0; k < 20; k++) { await ticks(60); last = await api('state'); if (last.records[1].hp < hp) break; }
  found.push([true, 'health of the other one', `${hp} -> ${last.records[1].hp}`]);

  await click('page-check'); await click('test-all');
  await until(() => one('findings'), 'the self-test', 120000);
  must(!one('findings').children.length, 'the self-test finds nothing', one('findings').textContent);

  // everything can be undone and done again
  const full = JSON.stringify(S.doc), n = history().at;
  await step(-n); await still();
  must(JSON.stringify(S.doc) === empty && !S.files.some(([f]) => /^proof\/.*(png|wav)$/.test(f)), 'undo leads back to the empty pack', n + ' steps');
  await step(n); await still(); await wait(500);
  must(JSON.stringify(S.doc) === full, 'redo brings everything back');
  await readPacks();
  must(JSON.stringify(S.docs.proof) === full, 'the file on the disk is the same');
  times.sort((a, b) => a - b);
  must(times.at(-1) < 2000, 'the engine has an edit within two seconds', `half ${Math.round(times[times.length >> 1])} ms, worst ${Math.round(times.at(-1))} ms`);
}
let error = null;
try { await proofs(); } catch (e) { error = e.message; console.error(e); }
await putFile('proofs.json', new TextEncoder().encode(JSON.stringify({error, found, clicks: log.length, log}, null, 1)));
void getFile;
