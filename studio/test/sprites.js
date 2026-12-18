// sprites.js - the page of a fighter's sprites, used as a person would: one sprite replaced, a group, a whole fighter, shared and
// for one move, sent out and brought in again, the game's own given back, all of it undone. The pictures are made here out of
// what the player's own game shows and are never kept. Started with ?test=sprites (tools/studio_check.py); &control=1 spoils one
// anchor and one pixel on the way, and the checks must find both. Holds no game data.
import {S, api, go, step, history, putFile, on, getFile, parse} from '../js/core.js';
import {live, ticks, play} from '../js/live.js';
import {catalogue, current, pixels, idsOf, bundle, cutSheets, same, drawings, selection, see, place, replace} from '../js/sprites.js';
import {writePng} from '../js/png.js';
import {zip} from '../js/zip.js';
import {bounds} from '../js/art.js';

const wait = ms => new Promise(r => setTimeout(r, ms)), log = [], found = [], CONTROL = new URLSearchParams(location.search).get('control') === '1', WHO = '@0';
const one = a => [...document.querySelectorAll('dialog[open]')].at(-1)?.querySelector(`[data-act="${CSS.escape(a)}"]`) || document.querySelector(`#page [data-act="${CSS.escape(a)}"]`) || document.querySelector(`[data-act="${CSS.escape(a)}"]`);
async function until(ok, what, ms = 30000) { for (const end = performance.now() + ms; performance.now() < end; await wait(40)) { const v = await ok(); if (v) return v; } throw Error('waited in vain for ' + what); }
let shown = 0;
on('rendered', () => shown++);
const still = async () => { await wait(60); await until(() => S.loaded, 'the engine'); for (let n = -1; n !== shown; await wait(150)) n = shown; };
async function click(a, keys = {}) { const e = await until(() => { const x = one(a); return x && !x.disabled && x; }, 'the button ' + a); log.push('click ' + a); e.dispatchEvent(new MouseEvent('click', {bubbles: true, cancelable: true, ...keys})); await still(); }
async function fill(a, v) { const e = await until(() => one(a), 'the field ' + a); log.push(`fill ${a}: ${v}`); if (e.type === 'checkbox') e.checked = v; else e.value = String(v); for (const k of ['input', 'change']) e.dispatchEvent(new Event(k, {bubbles: true})); await still(); }
async function files(a, list) { const e = await until(() => one(a), 'the button ' + a), d = new DataTransfer(); log.push(`files on ${a}: ${list.map(f => f.name).join(' ')}`); for (const f of list) d.items.add(f); e.files = d.files; e.dispatchEvent(new Event('change', {bubbles: true})); await until(() => one('sf-match'), 'the question about the files'); }
const said = () => { const n = document.querySelector('dialog[open] [data-count]'); return n && {count: +n.dataset.count, old: +n.dataset.old, lost: +n.dataset.lost}; };
const ready1 = () => until(said, 'the pairs of pictures and sprites', 120000);
let took = 0;                                              // from the last button to the new step of the history
const accept = async () => { const n = history().at, t0 = performance.now(); await click('dialog0'); await until(() => history().at !== n, 'the sprites to be in the pack', 120000); took = performance.now() - t0; await still(); };
/* a button that changes the pack: its work is done when the history has the step, not when the engine is at rest */
async function change(a) { const n = history().at; await click(a); await until(() => history().at !== n, 'the change by ' + a, 120000); await still(); }
const must = (ok, what, more = '') => { found.push([!!ok, what, String(more)]); if (!ok && !CONTROL) throw Error(what + ' ' + more); };
const near = (a, b, e = .02) => a.length === b.length && a.every((x, i) => Math.abs(x - b[i]) <= e);

// ---- pictures made here ------------------------------------------------------------------------------------------------------------------
const bytesIn = d => new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
const png = async p => writePng({w: p.w, h: p.h, rgba: bytesIn(p.d)});
const file = (name, b, type = 'image/png') => new File([b], name, {type});
const tinted = (p, n = 60) => ({...p, d: p.d.map((v, i) => v ? (v ^ (n << 16 | (i % p.w & 7) << 8)) >>> 0 : 0)});      // another blue everywhere, and no longer flat
const onWall = (p, c = 0xFF20E0FF) => ({...p, d: p.d.map(v => v || c)});
async function byCanvas(p, type) { const c = new OffscreenCanvas(p.w, p.h); c.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(p.d.buffer.slice(p.d.byteOffset, p.d.byteOffset + p.d.byteLength)), p.w, p.h), 0, 0); return new Uint8Array(await (await c.convertToBlob({type, quality: 1})).arrayBuffer()); }
function bmp(p) {
  const line = p.w * 3 + 3 & ~3, b = new Uint8Array(54 + line * p.h), v = new DataView(b.buffer);
  b.set([66, 77]); v.setUint32(2, b.length, true); v.setUint32(10, 54, true); v.setUint32(14, 40, true); v.setInt32(18, p.w, true); v.setInt32(22, p.h, true); v.setUint16(26, 1, true); v.setUint16(28, 24, true);
  for (let y = 0; y < p.h; y++) for (let x = 0; x < p.w; x++) { const q = p.d[y * p.w + x], o = 54 + (p.h - 1 - y) * line + x * 3; b[o] = q >>> 16; b[o + 1] = q >>> 8; b[o + 2] = q; }
  return b;
}
function gif(p) {                                            // colours by 3, 3 and 2 bits; codes that never grow
  const pal = Array.from({length: 256}, (_, i) => [(i >> 5) * 36, (i >> 2 & 7) * 36, (i & 3) * 85]).flat(), o = [71, 73, 70, 56, 57, 97, p.w & 255, p.w >> 8, p.h & 255, p.h >> 8, 0xF7, 0, 0, ...pal, 0x2C, 0, 0, 0, 0, p.w & 255, p.w >> 8, p.h & 255, p.h >> 8, 0, 8], out = [];
  let acc = 0, n = 0;
  const code = c => { acc |= c << n; n += 9; while (n >= 8) { out.push(acc & 255); acc >>>= 8; n -= 8; } };
  p.d.forEach((v, i) => { if (i % 250 === 0) code(256); code((v & 255) >> 5 << 5 | (v >>> 8 & 255) >> 5 << 2 | (v >>> 16 & 255) >> 6); });
  code(257);
  if (n) out.push(acc & 255);
  for (let i = 0; i < out.length; i += 255) o.push(Math.min(255, out.length - i), ...out.slice(i, i + 255));
  return Uint8Array.from([...o, 0, 59]);
}

async function sprites() {
  await putFile('proof/pack.json', new TextEncoder().encode('{"yyh_pack": 2, "id": "proof", "name": "Proof"}'));
  await putFile('proof2/pack.json', new TextEncoder().encode('{"yyh_pack": 2, "id": "proof2", "name": "Proof 2"}'));
  const core = await import('../js/core.js');
  await core.readPacks(); core.choose('proof'); await core.ready();
  const empty = JSON.stringify(S.doc);
  go('sprites', WHO); await until(() => one('bar'), 'the page', 60000); await still();
  let cat = await catalogue(WHO);
  const stand = cat.groups.find(g => g.id === 'stance'), body = id => cat.by.get(id).part === 'body', art = () => S.doc.fighters?.[WHO]?.art || {}, artIn = g => S.doc.fighters?.[WHO]?.art_in?.[g] || {};
  must(stand && cat.groups.filter(g => g.kind === 'move').length > 12 && document.querySelectorAll('.sp-cell').length >= cat.sprites.length, 'every sprite of the fighter is on the page', `${cat.sprites.length} sprites, ${cat.groups.length} groups`);
  const placed = async (id, group, p, what) => {              // what stands there now: its pixels, and the size and anchor of the original
    const q = await pixels(WHO, id, {group}), s = cat.by.get(id);
    must(near(q.size, [s.w, s.h]) && near(q.origin, [s.ox, s.oy]), what + ': size and anchor hold', `${q.size} at ${q.origin}, the original ${[s.w, s.h]} at ${[s.ox, s.oy]}`);
    if (p) must(q.w === p.w && q.h === p.h && same(q, p), what + ': every pixel arrived', `${q.w} x ${q.h}`);
  };
  const tell = async id => { const s = cat.by.get(id), r = await api('sprite', {who: cat.who, id, group: '', out: 'proof.png'}).catch(() => ({})); return r.ok ? [r.size || [r.w, r.h], s] : null; };

  // one sprite, in four times the resolution
  const id = idsOf(stand)[0], big = tinted(await pixels(WHO, id, {scale: 4}));
  await click('sprite:stance|' + id);
  await files('replace-one', [file('anything.png', await png(big))]); await ready1(); await accept();
  await placed(id, '', big, 'one sprite');
  const heard = await tell(id);
  must(!heard || near(heard[0], [heard[1].w, heard[1].h]), 'the engine has it in the same size', heard ? heard[0] : 'the engine has no "sprite" command');
  if (CONTROL) {                                             // spoiled behind the page's back: the two checks above must now say so
    const c = await current(WHO, id), f = c.value.file, z = {...big, d: big.d.slice()};
    z.d[z.d.findIndex(v => v)] ^= 1;
    await core.edit('spoil', d => { d.fighters[WHO].art[cat.by.get(id).key].origin[0] += 1; }, {files: {[f]: await png(z)}});
    await still();
    await placed(id, '', big, 'the spoiled sprite');
    return;
  }
  // the same file in another resolution changes nothing else
  const other = tinted(await pixels(WHO, id, {original: true, scale: 7}));
  await files('replace-one', [file('anything.png', await png(other))]); await ready1(); await accept();
  await placed(id, '', other, 'another resolution');
  must((await drawings(WHO, id)).length === 2, 'both drawings are kept', (await drawings(WHO, id)).length);
  await change('earlier');
  must(S.doc.fighters[WHO].art, 'an earlier drawing is taken back');

  // other kinds of files, with a background that stays until it is told to go
  let loose = id;                                            // one whose figure leaves much of its canvas clear: a solid file must not shrink it
  for (const x of idsOf(stand)) { const p = await pixels(WHO, x, {original: true}), b = bounds(p); if (b.w < p.w * .8 || b.h < p.h * .8) { loose = x; break; } }
  must(loose !== id, 'a sprite with room around its figure is tried too', loose);
  await click('sprite:stance|' + loose);
  const wall = onWall(tinted(await pixels(WHO, loose, {original: true, scale: 3})));
  for (const [end, b] of [['jpg', await byCanvas(wall, 'image/jpeg')], ['webp', await byCanvas(wall, 'image/webp')], ['bmp', bmp(wall)], ['gif', gif(wall)]]) {
    await files('replace-one', [file('x.' + end, b, 'image/' + end)]); await ready1();
    must(one('sf-solid') && one('sf-ground').value === 'none', end + ': no clear pixels is said, nothing is removed unasked');
    if (end === 'bmp') { await fill('sf-ground', 'corner'); await wait(300); await ready1(); }
    await accept();
    const q = await pixels(WHO, loose), s = cat.by.get(loose), clear = q.d.filter(v => !v).length;
    must(q.w === wall.w && q.h === wall.h && near(q.size, [s.w, s.h]) && near(q.origin, [s.ox, s.oy]) && (end === 'bmp' ? clear > 100 : !clear), end + ' comes in, as large as the one before', `${q.w} x ${q.h}, ${clear} clear, ${q.size} at ${q.origin}`);
  }

  // a group by the names of its files; then on one sheet that comes back in another resolution
  const g = cat.groups.filter(x => x.kind === 'move').sort((a, b) => idsOf(b).length - idsOf(a).length)[0], ids = idsOf(g);
  await click('none'); await click('group:' + g.id);
  must(selection().ids.length === ids.length && selection().group === g.id, 'all of a move are chosen', `${g.id}: ${ids.length}`);
  const made = new Map(), list = [];
  for (const id of ids) { const p = tinted(await pixels(WHO, id, {original: true, scale: 2}), 90); made.set(id, p); list.push(file(cat.by.get(id).key.replace(/[./]/g, '_') + '.png', await png(p))); }
  await files('import', list.reverse()); await ready1();
  must(said().count === ids.length && one('sf-match').value === 'name', 'files find their sprites by name', JSON.stringify(said()));
  if (one('sf-scope')) { const e = one('sf-scope'); e.value = 'here'; e.dispatchEvent(new Event('change', {bubbles: true})); log.push('sf-scope: here, and the button at once'); }
  await accept();                                            // pressed before the rows are reckoned again: what was chosen last counts
  const many = ids.filter(i => cat.by.get(i).uses.length > 1);
  cat = await catalogue(WHO);
  for (const id of ids) await placed(id, g.id, made.get(id), 'in ' + g.id);
  if (many.length) {
    const id = many[0], elsewhere = cat.by.get(id).uses.find(u => u !== g.id), was = cat.by.get(id);
    const there = await pixels(WHO, id, {group: elsewhere});
    must(cat.by.get(id).key in artIn(g.id) && !same(there, made.get(id)), 'a shared sprite changed for one move is untouched in the others', `${was.key}, ${elsewhere}`);
    await click(`sprite:${g.id}|${id}`);
    await change('to-all');
    must(was.key in art() && !(was.key in artIn(g.id)) && same(await pixels(WHO, id, {group: elsewhere}), made.get(id)), 'and then made so in every move');
    await change('to-copy');
    must(was.key in art() && was.key in artIn(g.id) && art()[was.key].file !== artIn(g.id)[was.key].file, 'and given a copy of its own in this move');
    await change('restore-one');
    must(was.key in art() && !(was.key in artIn(g.id)), 'the copy alone is given back');
  }
  await click('none'); await click('group:' + g.id);
  await change('restore');
  must(!Object.keys(artIn(g.id)).length, 'a chosen group goes back to the original');

  // files let go on the page, beside the sprites: they are brought in, and the browser does not leave the studio for them
  const let2 = new DataTransfer();
  for (const f of list.slice(0, 2)) let2.items.add(f);
  const let1 = new DragEvent('drop', {bubbles: true, cancelable: true, dataTransfer: let2});
  document.querySelector('#page h1').dispatchEvent(let1);
  await until(() => one('sf-match'), 'the question about dropped files'); await ready1();
  must(let1.defaultPrevented && said().count === 2, 'files dropped on the title of the page are brought in', JSON.stringify(said()));
  await click('dialog1');

  // another pack opened while the work goes on: neither of the two gets it
  const was1 = JSON.stringify(S.doc), at1 = history().at, late = replace(WHO, ids.map(id => ({id, group: g.id, picture: made.get(id)}))).then(() => 'done', e => e.message);
  core.choose('proof2');
  const end1 = await late, other1 = JSON.stringify(S.doc);
  core.choose('proof'); await core.ready(); await still();
  must(end1 !== 'done' && !JSON.parse(other1).fighters && JSON.stringify(S.doc) === was1 && history().at === at1, 'work begun in one pack does not end up in another', end1);

  const b = await bundle(WHO, ids, {scale: 3, sheet: true, original: true}), z = b.sheets[0], back = tinted({w: z.w * 2, h: z.h * 2, d: (() => { const d = new Uint32Array(z.w * z.h * 4); for (let i = 0; i < d.length; i++) d[i] = z.d[(i / (z.w * 2) >> 1) * z.w + (i % (z.w * 2) >> 1)]; return d; })()});
  const cut = cutSheets(b.json, {[z.name]: back});
  must(cut.length === b.sheets[0].items.length && cut.every(x => { const s = cat.by.get(x.id); return near(x.size, [s.w, s.h]) && near(x.origin, [s.ox, s.oy]); }), 'a sheet that came back twice as large is cut as it went out', cut.length);
  await files('import', [file('sheet_1.png', await png(back)), file('sprites.json', b.files['sprites.json'], 'application/json')]); await ready1(); await accept();
  cat = await catalogue(WHO);
  for (const x of cut) await placed(x.id, '', x.picture, 'from the sheet');

  // the whole fighter: out as a ZIP, every picture changed, in again
  await click('none');
  const n0 = history().at, every = cat.sprites.filter(s => !s.own).map(s => s.id), all = await bundle(WHO, every, {scale: 2, original: true}), want = new Map();
  for (const x of all.json.sprites) { const p = tinted(await pixels(WHO, x.id, {original: true, scale: 2}), 120); want.set(x.id, p); all.files[x.file] = await png(p); }
  await files('import', [file('fighter.zip', await zip(all.files), 'application/zip')]); await ready1();
  must(said().count === every.length, 'the whole fighter from one ZIP', JSON.stringify(said()));
  await accept();
  must(history().at === n0 + 1, 'as one step of the history', `after ${Math.round(took)} ms`);
  cat = await catalogue(WHO);
  let off = 0;
  for (const id of every) { const q = await pixels(WHO, id), s = cat.by.get(id); if (!same(q, want.get(id)) || !near(q.size, [s.w, s.h]) || !near(q.origin, [s.ox, s.oy])) off++; }
  must(!off, `all ${every.length} stand where the original ones stood`, off + ' do not');
  const messages = S.messages.filter(m => m.pack === 'proof' && m.level === 'error');
  must(!messages.length, 'the engine takes them all', messages.slice(0, 3).map(m => m.text).join('; '));

  // how a sprite is read goes out with it, and comes in with it
  const f0 = cat.sprites.find(s => !s.own);
  await place(WHO, f0.id, '', {smooth: true, colors: 'own'}); await still();
  const told = (await bundle(WHO, [f0.id], {})).json.sprites[0];
  must(told.smooth === true && told.fixed === true && near(told.size, [f0.w, f0.h]), 'sprites.json says how it is read', JSON.stringify([told.smooth, told.fixed]));
  // what goes out comes in again as the same; one changed pixel is one changed sprite
  const now = await bundle(WHO, every, {});
  await files('import', [file('again.zip', await zip(now.files), 'application/zip')]); await ready1();
  must(said().count === 0 && said().old === every.length, 'out and in again: nothing is different', JSON.stringify(said()));
  await click('dialog1');
  const x = now.json.sprites[3], p = await pixels(WHO, x.id), d = p.d.slice();
  d[d.findIndex(v => v)] ^= 0x404040;
  now.files[x.file] = await png({...p, d});
  await files('import', [file('again.zip', await zip(now.files), 'application/zip')]); await ready1();
  must(said().count === 1 && said().old === every.length - 1, 'one changed pixel is one changed sprite', JSON.stringify(said()));
  await click('dialog1');

  // the game shows it
  const f = cat.groups.find(q => q.id === 'down.b') || g, i = idsOf(f).find(q => cat.by.get(q).part === 'body') || idsOf(f)[0];
  await see(WHO, i, f.id);
  const w = await api('where', {rec: 0}).catch(() => null);
  must(live.main === 8 && !live.fault, 'the move stands still in the game', `tick ${live.tick}`);
  if (w?.ok) must(w.sprites.some(q => q.id === i), 'where the sprite is seen', w.sprites.map(q => q.id).join(' '));
  else found.push([true, 'where the sprite is seen: not asked, the engine has no "where" command', '']);
  // what only comes up between the moves, and what begins outside the picture or belongs to nobody
  for (const [id, group, what] of [[idsOf(stand)[3], 'stance', 'a pose of his leap'], [idsOf(stand)[1], 'stance', 'a step back'], ...['hurt', 'outcome'].map(q => cat.group(q)).filter(Boolean).flatMap(q => [idsOf(q).at(1), idsOf(q).at(-1)].map(x => [x, q.id, 'a sprite of ' + q.id])), ...cat.groups.filter(q => /^(up|down)\./.test(q.id)).flatMap(q => idsOf(q).filter(x => cat.by.get(x).part === 'effect').slice(0, 1).map(x => [x, q.id, 'an effect of ' + q.id])).slice(0, 3)])
    must(await see(WHO, id, group), what + ' comes up in the game', cat.by.get(id).key);
  play(false); await ticks(1);

  // everything can be undone
  const n = history().at, full = JSON.stringify(S.doc);
  await step(-n); await still();
  must(JSON.stringify(S.doc) === empty && !S.files.some(([q]) => /^proof\/.*png$/.test(q)), 'undo leads back to the empty pack', n + ' steps');
  await step(n); await still(); await wait(500);
  must(JSON.stringify(S.doc) === full && JSON.stringify(parse(new TextDecoder().decode(await getFile('proof/pack.json')))) === full, 'redo brings everything back');
  must((await drawings(WHO, i)).length > 0, 'earlier drawings are there after all this');
}
let error = null;
try { await sprites(); } catch (e) { error = e.message; console.error(e); }
await putFile('sprites.json', new TextEncoder().encode(JSON.stringify({error, found, clicks: log.length, log}, null, 1)));
