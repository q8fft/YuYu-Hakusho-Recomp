// inspect.js - the running game under the eyes: the two fighters, any place of its memory, finding a value by how it changes,
// holding one. What is written here changes the running game only, never a pack or the game's file. Holds no game data.
import {S, t, el, page, api, button, card, note, emit, on, label, select} from './core.js';
import {row, tick} from './parts.js';
import {live, play, ticks} from './live.js';

const RAM = 0x7E0000, SIZE = 0x20000, REC = 0x1000, EACH = 0x180;
const FIELDS = [['hp', 0x1E, 'الصحة (الكاملة ٢٤٥٧٦)', 'Health (24576 is full)', 100], ['charge', 0x20, 'الشحن', 'Charge', 0x6000], ['power', 0x22, 'القوة', 'Power', 20], ['spirit', 0x24, 'الروح', 'Spirit', 20], ['state', 0, 'الحالة', 'State'], ['sub', 2, 'الخطوة', 'Step'], ['pose', 0x54, 'الوضعية', 'Pose'], ['frame', 0x56, 'الإطار', 'Frame'], ['code', 0x64, 'الأمر', 'Command'], ['ticks', 0xB0, 'زمن المشهد', 'Scene time']];
const V = {at: 0x7E1000, held: new Map(), was: null, hits: null, size: 2, shown: [], text: ''};
const hex = (v, n = 2) => v.toString(16).toUpperCase().padStart(n, '0');
const address = s => { const v = parseInt(String(s).replace(/^[$]|^0x|:/gi, ''), 16); return v < SIZE ? RAM + v : v; };
const num = s => /^\$|^0x/i.test(s) ? parseInt(s.replace(/^\$|^0x/i, ''), 16) : parseInt(s, 10);
const read = async (at, n) => (await api('read', {at, n})).bytes;
const word = (b, i, size) => size === 1 ? b[i] : b[i] | b[i + 1] << 8;
const write = (at, v, size = 2) => api('write', {at, bytes: size === 1 ? [v & 255] : [v & 255, v >> 8 & 255]});
async function hold(at, v, size = 2) {
  if (v == null) V.held.delete(at); else V.held.set(at, [v, size]);
  await api('freeze', {list: [...V.held].map(([a, [x, n]]) => [a, x, n])});
  emit('refresh');
}
const all = async () => [...await read(RAM, 0x10000), ...await read(RAM + 0x10000, 0x10000)];
const TESTS = [['eq', t => t('يساوي', 'is')], ['changed', t => t('تغيّر', 'has changed')], ['same', t => t('لم يتغير', 'is as it was')], ['more', t => t('زاد', 'has grown')], ['less', t => t('نقص', 'has fallen')]];
async function search(how, value) {
  const now = await all(), size = V.size, ok = {eq: i => word(now, i, size) === value, changed: i => word(now, i, size) !== word(V.was, i, size), same: i => word(now, i, size) === word(V.was, i, size), more: i => word(now, i, size) > word(V.was, i, size), less: i => word(now, i, size) < word(V.was, i, size)}[how];
  if (how !== 'eq' && !V.was) { V.was = now; V.hits = null; return emit('refresh'); }
  const from = V.hits || Array.from({length: SIZE - size + 1}, (_, i) => i);
  V.hits = from.filter(ok);
  V.was = now;
  emit('refresh');
}

page({id: 'inspect', order: 80, icon: '⌕', ar: 'الفاحص', en: 'Inspector', async render(root) {
  const recs = [await read(RAM + REC, 0x100), await read(RAM + REC + EACH, 0x100)], cells = [];
  const value = (r, [, off, , , top]) => {
    const at = RAM + REC + r * EACH + off, i = el('input', {type: 'number', value: String(word(recs[r], off, 2)), style: {width: '84px'}, data: {key: 'r' + r + off, act: 'rec' + r + '-' + off}, onchange: e => { const v = +e.target.value; return V.held.has(at) ? hold(at, v) : write(at, v); }});
    cells.push([i, r, off]);
    return el('td', {}, row(i, top && tick('❄', V.held.has(at), v => hold(at, v ? +i.value : null), 'h' + at)));
  };
  const who = r => { const n = word(recs[r], 0x1A, 2), f = S.fighters.find(x => x.number === n); return f ? label('fighters', f.id) : label('fighters', '@' + n / 2); };
  const dump = el('pre.dump', {dir: 'ltr'}), rows = async () => { const b = await read(V.at, 256); dump.textContent = Array.from({length: 16}, (_, y) => hex(V.at + 16 * y, 6) + '  ' + b.slice(16 * y, 16 * y + 16).map(v => hex(v)).join(' ') + '  ' + b.slice(16 * y, 16 * y + 16).map(v => v > 32 && v < 127 ? String.fromCharCode(v) : '·').join('')).join('\n'); };
  await rows();
  const place = el('input', {value: hex(V.at, 6), dir: 'ltr', data: {key: 'at', act: 'at'}, style: {width: '110px'}, onchange: e => { const a = address(e.target.value); if (a >= 0) { V.at = a; emit('refresh'); } }});
  const put = el('input', {dir: 'ltr', placeholder: '12 / $0C', data: {key: 'put', act: 'put'}, style: {width: '110px'}}), want = el('input', {value: V.text, dir: 'ltr', placeholder: '100', data: {key: 'want', act: 'want'}, style: {width: '110px'}, onchange: e => { V.text = e.target.value; }});
  const now = V.hits?.length ? V.was : null;
  root.append(el('h1', {}, t('الفاحص', 'Inspector')), note(t('ما تغيّره هنا يخص اللعبة الجارية وحدها؛ لا يُحفظ في حزمة.', 'What you change here is the running game only; it goes into no pack.'), live.main === 8 ? '' : ' ' + t('ابدأ معركة لترى المقاتلين.', 'Start a battle to see the fighters.')),
    card(t('المقاتلان', 'The two fighters'), el('table', {}, el('tr', {}, el('th', {}, ''), el('th', {}, who(0)), el('th', {}, who(1))), FIELDS.map(f => el('tr', {}, el('td', {}, t(f[2], f[3])), value(0, f), value(1, f)))), note(t('❄ يثبّت القيمة مهما فعلت اللعبة.', '❄ holds the value whatever the game does.'))),
    card(t('الذاكرة', 'Memory'), row(t('من', 'From'), place, button('◀', () => { V.at -= 256; emit('refresh'); }), button('▶', () => { V.at += 256; emit('refresh'); })), dump,
      row(t('اكتب في العنوان أعلاه', 'Write at the place above'), put, button(t('اكتب', 'Write'), async () => { const v = num(put.value); if (v >= 0) { await write(V.at, v, v > 255 ? 2 : 1); emit('refresh'); } }, '', 'write'), button('❄ ' + t('ثبّت', 'Hold'), () => { const v = num(put.value); return v >= 0 && hold(V.at, v, v > 255 ? 2 : 1); }, '', 'hold'))),
    card(t('ابحث عن قيمة', 'Find a value'), note(t('ابحث عن رقم تراه، غيّره في اللعبة، ثم ابحث ثانية حتى يبقى القليل.', 'Look for a number you see, let it change in the game, then look again until few are left.')),
      row(select([[1, t('بايت', 'one byte')], [2, t('بايتان', 'two bytes')]], V.size, v => { V.size = +v; V.hits = V.was = null; emit('refresh'); }), want, TESTS.map(([k, n]) => button(n(t), () => { const v = num(want.value); V.text = want.value; if (k === 'eq' && !(v >= 0)) return; return search(k, v); }, '', 'find-' + k)), button('↺', () => { V.hits = V.was = null; emit('refresh'); }, '', 'find-new')),
      V.hits && el('p', {data: {act: 'hits'}}, t('النتائج: ', 'Found: ') + V.hits.length), now && V.hits.slice(0, 24).map(i => row(el('code', {dir: 'ltr'}, hex(RAM + i, 6)), word(now, i, V.size), button(t('اذهب', 'Go'), () => { V.at = RAM + i; emit('refresh'); }, 'small'), button('❄', () => hold(RAM + i, word(now, i, V.size), V.size), 'small')))),
    V.held.size > 0 && card(t('قيم مثبتة', 'Held values'), [...V.held].map(([a, [v]]) => row(el('code', {dir: 'ltr'}, hex(a, 6)), v, button('✕', () => hold(a, null), 'small'))), button(t('أطلقها كلها', 'Let all go'), () => { V.held.clear(); return api('freeze', {list: []}).then(() => emit('refresh')); }, '', 'thaw')),
    row(button('⏭ ' + t('لحظة', 'one tick'), async () => { play(false); await ticks(1); emit('refresh'); }, '', 'one')));
  V.shown = cells;
  V.rows = rows;
}, leave() { V.shown = []; }});
let busy = false, last = 0;
on('tick', async () => {                                       // the numbers move with the game, ten times a second
  if (!V.shown.length || busy || performance.now() - last < 100) return;
  busy = true;
  last = performance.now();
  try {
    const recs = [await read(RAM + REC, 0x100), await read(RAM + REC + EACH, 0x100)];
    for (const [i, r, off] of V.shown) if (document.activeElement !== i) i.value = String(word(recs[r], off, 2));
    await V.rows();
  } finally { busy = false; }
});
