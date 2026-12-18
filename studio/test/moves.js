// moves.js - every move of the game comes up in the studio's preview, and a new move does too on every button a fighter has.
// Started with ?test=moves (tools/studio_check.py). &control=1 plants a wrong moment in the first move's preview and a button
// that is never pressed, with fighter 0's moves only: both must be found, so that run must fail. Holds no game data.
import {api, choose, putFile, CODES, DIRS, BUTTONS, readPacks, ready} from '../js/core.js';
import {prepare, seek, duel, command} from '../js/live.js';

const found = [], bad = [], CONTROL = new URLSearchParams(location.search).get('control') === '1';
let error = null, good = 0;
try {
  let first = true;
  for (let f = 0; f < (CONTROL ? 1 : 20); f++) for (const c of CODES) if (c !== 'up.x') {
    try { await prepare(`@${f}/${c}`, c, '@' + f); await seek(CONTROL && first ? 22 : 20); first = false; const s = await api('state'); if (s.records[0].scene_tick && Math.abs(s.records[0].scene_tick - 20) > 1) throw Error('moment ' + s.records[0].scene_tick); good++; } catch (e) { bad.push(`@${f}/${c} ${e.message}`); }
  }
  found.push([!bad.length, good + ' original moves in the preview', bad.slice(0, 12).join('; ')]);
  const moves = {}, at = DIRS.filter(([d]) => d !== 'down2').flatMap(([d]) => BUTTONS.map(b => d + '.' + b)), no = [];
  for (const c of at) moves[c] = 'm';
  await putFile('all/pack.json', new TextEncoder().encode(JSON.stringify({yyh_pack: 2, id: 'all', name: 'All', fighters: {f: {base: '@0', moves}}, moves: {m: {base: '@0/down.b', name: 'M', cost: 0, scene: {length: 30, images: {}, actors: []}}}})));
  await readPacks(); choose('all'); await ready();
  for (const c of at) { await duel('f', '@3', {idle: true, full: true, seen: false}); if (!(CONTROL && c === at[0])) await command(c); await api('run', {ticks: 900, stop: {part: 0}}); const s = await api('state'); if (s.part !== 0) no.push(c); }
  found.push([!no.length, `a new move on ${at.length} buttons`, no.join(' ')]);
} catch (e) { error = e.message; }
await putFile('moves.json', new TextEncoder().encode(JSON.stringify({error, found, log: []})));
