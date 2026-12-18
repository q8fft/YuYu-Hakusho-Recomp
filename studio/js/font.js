// font.js - the letters the game's own story is written with, as a font of the page: the engine hands them out as rows of
// bits, so original lines read in the text boxes as they do in the game. Made on the spot, kept nowhere. Holds no game data.
import {api} from './core.js';

const PX = 64, UP = 13;                                         // units a pixel, rows above the line
class Out {
  b = [];
  u8(v) { this.b.push(v & 255); return this; }
  u16(v) { return this.u8(v >> 8).u8(v); }
  u32(v) { return this.u16(v >>> 16).u16(v); }
  text(s) { for (const c of s) this.u8(c.charCodeAt(0)); return this; }
  pad(n) { while (this.b.length % n) this.u8(0); return this; }
}
function glyph(rows) {                                          // every run of pixels is a rectangle
  const q = [];
  rows.forEach((r, y) => { for (let x = 0; x < 16; x++) if (r >> 15 - x & 1) { const a = x; while (x < 16 && r >> 15 - x & 1) x++; q.push([a * PX, (UP - y - 1) * PX, x * PX, (UP - y) * PX]); } });
  const o = new Out();
  if (!q.length) return o;
  o.u16(q.length);
  for (const [i, f] of [[0, Math.min], [1, Math.min], [2, Math.max], [3, Math.max]]) o.u16(f(...q.map(r => r[i])));
  q.forEach((_, i) => o.u16(4 * i + 3));
  o.u16(0);
  for (let i = 0; i < 4 * q.length; i++) o.u8(1);
  const points = q.flatMap(([a, b, c, d]) => [[a, b], [a, d], [c, d], [c, b]]);
  for (const k of [0, 1]) { let was = 0; for (const p of points) { o.u16(p[k] - was); was = p[k]; } }
  return o.pad(4);
}
export function makeFont(letters, name) {                       // [[code, width, 16 rows], ...] in the order of their codes
  const list = [[0, 8, ...Array(16).fill(0)], ...letters], g = list.map(l => glyph(l.slice(2))), n = list.length, glyf = new Out(), loca = new Out(), hmtx = new Out();
  g.forEach((x, i) => { loca.u32(glyf.b.length); glyf.b.push(...x.b); hmtx.u16(list[i][1] * PX).u16(0); });
  loca.u32(glyf.b.length);
  const runs = [];
  list.forEach(([c], i) => { if (!i) return; const r = runs.at(-1); if (r && c === r.to + 1) r.to = c; else runs.push({from: c, to: c, at: i}); });
  runs.push({from: 0xFFFF, to: 0xFFFF, at: 0});
  const s = runs.length, pow = 2 ** Math.floor(Math.log2(s)), map = new Out();
  map.u16(0).u16(1).u16(3).u16(1).u32(12).u16(4).u16(16 + 8 * s).u16(0).u16(2 * s).u16(2 * pow).u16(Math.log2(pow)).u16(2 * (s - pow));
  for (const r of runs) map.u16(r.to);
  map.u16(0);
  for (const r of runs) map.u16(r.from);
  for (const r of runs) map.u16(r.at - r.from);
  for (const r of runs) { void r; map.u16(0); }
  const names = new Out(), words = [[1, name], [2, 'Regular'], [4, name], [6, name]];
  names.u16(0).u16(words.length).u16(6 + 12 * words.length);
  let at = 0;
  for (const [id, w] of words) { names.u16(3).u16(1).u16(0x409).u16(id).u16(2 * w.length).u16(at); at += 2 * w.length; }
  for (const [, w] of words) for (const c of w) names.u16(c.charCodeAt(0));
  const wide = 16 * PX, up = UP * PX, down = (16 - UP) * PX;
  const tables = {
    'OS/2': new Out().u16(3).u16(wide).u16(400).u16(5).u16(0).u16(650).u16(700).u16(0).u16(140).u16(650).u16(700).u16(0).u16(480).u16(50).u16(250).u16(0).text('\0'.repeat(10)).u32(0).u32(1 << 28).u32(0).u32(0).text('NONE').u16(0x40).u16(letters[0][0]).u16(letters.at(-1)[0]).u16(up).u16(-down).u16(0).u16(up).u16(down).u32(1).u32(0).u16(500).u16(700).u16(0).u16(32).u16(1),
    cmap: map, glyf, head: new Out().u32(0x10000).u32(0x10000).u32(0).u32(0x5F0F3CF5).u16(3).u16(1024).u32(0).u32(0).u32(0).u32(0).u16(0).u16(-down).u16(wide).u16(up).u16(0).u16(8).u16(2).u16(1).u16(0),
    hhea: new Out().u32(0x10000).u16(up).u16(-down).u16(0).u16(wide).u16(0).u16(0).u16(wide).u16(1).u16(0).u16(0).u32(0).u32(0).u16(0).u16(n), hmtx, loca,
    maxp: new Out().u32(0x10000).u16(n).u16(Math.max(4, ...g.map(x => x.b.length ? 4 * (x.b[0] << 8 | x.b[1]) : 0))).u16(Math.max(1, ...g.map(x => x.b.length ? x.b[0] << 8 | x.b[1] : 0))).u16(0).u16(0).u16(2).u16(0).u16(0).u16(0).u16(0).u16(0).u16(0).u16(0).u16(0),
    name: names, post: new Out().u32(0x30000).u32(0).u16(0).u16(0).u32(0).u32(0).u32(0).u32(0).u32(0)};
  const tags = Object.keys(tables).sort(), out = new Out(), p2 = 2 ** Math.floor(Math.log2(tags.length)), sum = b => { let v = 0; for (let i = 0; i < b.length; i += 4) v = v + ((b[i] << 24 | (b[i + 1] || 0) << 16 | (b[i + 2] || 0) << 8 | (b[i + 3] || 0)) >>> 0) >>> 0; return v; };
  out.u32(0x10000).u16(tags.length).u16(16 * p2).u16(Math.log2(p2)).u16(16 * (tags.length - p2));
  let where = 12 + 16 * tags.length;
  for (const tag of tags) { const b = tables[tag].b, size = b.length; tables[tag].pad(4); out.text(tag).u32(sum(b)).u32(where).u32(size); where += b.length; }
  for (const tag of tags) for (const x of tables[tag].b) out.b.push(x);
  return new Uint8Array(out.b);
}
let loaded = null;
export const LETTERS = [];
export const gameFont = () => loaded ||= (async () => {
  const {letters} = await api('letters');
  LETTERS.push(...letters.sort((a, b) => a[0] - b[0]));
  const f = new FontFace('Game', makeFont(LETTERS, 'Game').buffer);
  document.fonts.add(await f.load());
  return LETTERS;
})().catch(e => { console.error(e); return []; });
