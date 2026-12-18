// faults.js - the self-test against a pack with five planted faults, and against the example pack where it must find nothing.
// Started with ?test=faults (tools/studio_check.py). Holds no game data.
import {choose, ready, putFile} from '../js/core.js';
import {testPack} from '../js/check.js';

const found = [];
let error = null;
try {
  choose('faulty');
  await ready();
  const text = (await testPack(() => {})).list.map(x => x[1]);
  for (const [what, sign] of [['a move that never ends', /does not end/], ['a missing picture', /nothere\.png/], ['a part outside its picture', /"rect" goes outside the 5000 x 8 picture/], ['colours outside the palette', /colour\.png.*0-15/], ['a name that leads nowhere', /ghost/]])
    found.push([text.some(x => sign.test(x)), 'planted: ' + what, '']);
  choose('demo');
  await ready();
  const r = await testPack(() => {});
  found.push([!r.list.length && r.played > 5, 'nothing in the example pack', r.list.map(x => x[1]).join('; ') || r.played + ' things played']);
} catch (e) { error = e.message; }
await putFile('faults.json', new TextEncoder().encode(JSON.stringify({error, found, log: []})));
