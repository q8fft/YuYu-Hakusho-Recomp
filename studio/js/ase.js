// ase.js - reads Aseprite files (.ase, .aseprite): full, grey and numbered colours, layers with their groups, order and
// opacity, packed and linked cels, frame times and tags. Every frame comes out as one flat picture. Holds no game data.
import {inflate} from './png.js';

const TILES = 3, LINKED = 1, PACKED = 2;
const BLEND = {                                             // channels 0-255: what is below, what is on top
  1: (b, s) => b * s / 255, 2: (b, s) => b + s - b * s / 255, 4: Math.min, 5: Math.max, 10: (b, s) => Math.abs(b - s), 16: (b, s) => Math.min(255, b + s), 17: (b, s) => Math.max(0, b - s)};

/* -> {w, h, frames: [{rgba, ms}], tags: [{name, frames: [n, ...]}], missing: ['what could not be read as drawn']} */
export async function readAse(bytes) {
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), u8 = a => v.getUint8(a), u16 = a => v.getUint16(a, true), s16 = a => v.getInt16(a, true), u32 = a => v.getUint32(a, true);
  if (bytes.length < 128 || u16(4) !== 0xA5E0) throw Error('this is no Aseprite file');
  const count = u16(6), w = u16(8), h = u16(10), depth = u16(12), flags = u32(14), speed = u16(18), clear = u8(28), bpp = depth >> 3;
  if (![8, 16, 32].includes(depth) || !w || !h || w * h > 1 << 26) throw Error('an Aseprite file of an unknown kind');
  const text = a => new TextDecoder().decode(bytes.subarray(a + 2, a + 2 + u16(a)));
  const palette = Array.from({length: 256}, () => [0, 0, 0, 255]), layers = [], cels = [], frames = [], tags = [], missing = new Set();
  let newPalette = false;
  for (let f = 0, at = 128; f < count && at + 16 <= bytes.length; f++) {
    const end = at + u32(at), chunks = u32(at + 12) || u16(at + 6);
    if (u16(at + 4) !== 0xF1FA) throw Error('a damaged frame in the Aseprite file');
    frames.push({ms: u16(at + 8) || speed || 100});
    for (let k = 0, c = at + 16; k < chunks && c + 6 <= end; k++) {
      const size = u32(c), type = u16(c + 4), p = c + 6, stop = c + size;
      if (size < 6) break;
      if (type === 0x2004) layers.push({flags: u16(p), type: u16(p + 2), level: u16(p + 4), blend: u16(p + 10), opacity: flags & 1 ? u8(p + 12) : 255, name: text(p + 16)});
      else if (type === 0x2019) { newPalette = true; for (let i = u32(p + 4), q = p + 20; i <= u32(p + 8) && q < stop; i++) { if (i < 256) palette[i] = [u8(q + 2), u8(q + 3), u8(q + 4), u8(q + 5)]; q += 6 + (u16(q) & 1 ? 2 + u16(q + 6) : 0); } }
      else if ((type === 4 || type === 0x11) && !newPalette) for (let n = u16(p), q = p + 2, i = 0; n--;) { i += u8(q); const m = u8(q + 1) || 256; q += 2; for (let j = 0; j < m; j++, i++, q += 3) if (i < 256) palette[i] = [0, 1, 2].map(z => type === 4 ? u8(q + z) : u8(q + z) * 255 / 63 | 0).concat(255); }
      else if (type === 0x2005) {
        const o = {frame: f, layer: u16(p), x: s16(p + 2), y: s16(p + 4), opacity: u8(p + 6), type: u16(p + 7), z: s16(p + 9)};
        if (o.type === LINKED) o.link = u16(p + 16);
        else if (o.type === TILES) { missing.add('tilemap'); c = stop; continue; }
        else { o.w = u16(p + 16); o.h = u16(p + 18); const d = bytes.subarray(p + 20, stop); o.data = o.type === PACKED ? await inflate(d) : d; }
        cels.push(o);
      } else if (type === 0x2018) for (let n = u16(p), q = p + 10; n--; q += 19 + u16(q + 17)) tags.push({from: u16(q), to: u16(q + 2), way: u8(q + 4), name: text(q + 17)});
      c = stop;
    }
    at = end;
  }
  // what a layer shows depends on the groups it stands in
  const inside = [];
  for (const l of layers) {
    const up = l.level ? inside[l.level - 1] : null;
    l.shown = !!(l.flags & 1) && !(l.flags & 64) && (!up || up.shown);
    l.alpha = (l.type === 1 && !(flags & 2) ? 255 : l.opacity) / 255 * (up ? up.alpha : 1);
    inside[l.level] = l;
    if (l.shown && l.type !== 1 && l.blend && !BLEND[l.blend]) missing.add('blend mode of "' + l.name + '"');
  }
  for (let f = 0; f < frames.length; f++) {
    const out = new Float32Array(w * h * 4);                // colours 0-255, opacity 0-1
    const here = cels.filter(c => c.frame === f && layers[c.layer]?.shown).sort((a, b) => a.layer + a.z - b.layer - b.z || a.z - b.z);
    for (const c of here) {
      let src = c;
      for (let i = 0; src?.link != null && i < 64; i++) src = cels.find(q => q.layer === c.layer && q.frame === src.link);
      if (!src?.data) continue;
      const l = layers[c.layer], mix = BLEND[l.blend], d = src.data;
      for (let y = 0; y < src.h; y++) for (let x = 0; x < src.w; x++) {
        const X = x + src.x, Y = y + src.y, i = (y * src.w + x) * bpp;
        if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
        const s = depth === 32 ? [d[i], d[i + 1], d[i + 2], d[i + 3]] : depth === 16 ? [d[i], d[i], d[i], d[i + 1]] : d[i] === clear && !(l.flags & 8) ? null : palette[d[i]];
        const a = s ? s[3] / 255 * l.alpha * c.opacity / 255 : 0;
        if (!a) continue;
        const o = (Y * w + X) * 4, under = out[o + 3], all = a + under * (1 - a);
        for (let k = 0; k < 3; k++) { const top = mix ? (1 - under) * s[k] + under * mix(out[o + k], s[k]) : s[k]; out[o + k] = (top * a + out[o + k] * under * (1 - a)) / all; }
        out[o + 3] = all;
      }
    }
    const rgba = new Uint8ClampedArray(out.length);
    for (let i = 0; i < out.length; i++) rgba[i] = Math.round(i % 4 === 3 ? out[i] * 255 : out[i]);
    frames[f].rgba = rgba;
  }
  const order = ({from, to, way}) => { const up = []; for (let i = from; i <= Math.min(to, frames.length - 1); i++) up.push(i); const down = [...up].reverse(); return way === 1 ? down : way === 2 ? [...up, ...down.slice(1, -1)] : way === 3 ? [...down, ...up.slice(1, -1)] : up; };
  return {w, h, frames, tags: tags.map(g => ({name: g.name, frames: order(g)})), missing: [...missing]};
}
