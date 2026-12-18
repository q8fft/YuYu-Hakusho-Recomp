// png.js - reads every kind of PNG and writes two: numbered colours (colour 0 is clear) and full colour. A picture is
// {w, h, index, colors, rgba}: rgba always, index and colors ([r, g, b, a] each) when the file has numbered ones. Other kinds of
// picture files (readAny) are read by the browser. Holds no game data.

const SIG = [0x89, 0x50, 0x4E, 0x47, 13, 10, 26, 10], CHANNELS = [1, 0, 3, 1, 2, 0, 4], BLACK = [0, 0, 0, 255];
const through = async (bytes, stream) => new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(stream)).arrayBuffer());
export const inflate = bytes => through(bytes, new DecompressionStream('deflate'));
export const deflate = bytes => through(bytes, new CompressionStream('deflate'));
const CRC = Uint32Array.from({length: 256}, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xEDB88320 ^ n >>> 1 : n >>> 1; return n; });
const crc = b => { let c = -1; for (const x of b) c = CRC[(c ^ x) & 255] ^ c >>> 8; return ~c >>> 0; };
const paeth = (a, b, c) => { const p = a + b - c, x = Math.abs(p - a), y = Math.abs(p - b), z = Math.abs(p - c); return x <= y && x <= z ? a : y <= z ? b : c; };

export async function readPng(b) {
  if (SIG.some((x, i) => b[i] !== x)) throw Error('this is not a PNG picture');
  const v = new DataView(b.buffer, b.byteOffset, b.byteLength), w = v.getUint32(16), h = v.getUint32(20), depth = b[24], type = b[25], lace = b[28];
  if (!w || !h || w > 16384 || h > 16384 || !CHANNELS[type]) throw Error('a PNG of an unknown kind');
  const data = [], colors = [];
  let key = null;
  for (let at = 8; at + 12 <= b.length;) {
    const n = v.getUint32(at), name = String.fromCharCode(...b.subarray(at + 4, at + 8)), c = b.subarray(at + 8, at + 8 + n);
    if (name === 'PLTE') for (let i = 0; i + 2 < n; i += 3) colors.push([c[i], c[i + 1], c[i + 2], 255]);
    else if (name === 'tRNS') { if (type === 3) c.forEach((a, i) => { if (colors[i]) colors[i][3] = a; }); else key = [...c].filter((_, i) => i % 2).map((x, i) => c[2 * i] << 8 | x); }
    else if (name === 'IDAT') data.push(c);
    else if (name === 'IEND') break;
    at += 12 + n;
  }
  const raw = await inflate(await new Blob(data).arrayBuffer()), ch = CHANNELS[type], bits = ch * depth, step = Math.max(1, bits >> 3);
  const rgba = new Uint8ClampedArray(w * h * 4), index = type === 3 ? new Uint8Array(w * h) : null, top = (1 << depth) - 1, s = [0, 0, 0, 0];
  let at = 0;
  for (const [x0, y0, dx, dy] of lace ? [[0, 0, 8, 8], [4, 0, 8, 8], [0, 4, 4, 8], [2, 0, 4, 4], [0, 2, 2, 4], [1, 0, 2, 2], [0, 1, 1, 2]] : [[0, 0, 1, 1]]) {
    const pw = Math.ceil((w - x0) / dx), ph = Math.ceil((h - y0) / dy), line = pw * bits + 7 >> 3;
    if (pw < 1 || ph < 1) continue;
    let up = new Uint8Array(line);
    for (let y = 0; y < ph; y++) {
      const f = raw[at++], row = raw.subarray(at, at += line);
      for (let i = 0; i < line; i++) {
        const l = i >= step ? row[i - step] : 0, u = up[i], c = i >= step ? up[i - step] : 0;
        row[i] += f === 1 ? l : f === 2 ? u : f === 3 ? l + u >> 1 : f === 4 ? paeth(l, u, c) : 0;
      }
      up = row;
      if (depth === 8 && !lace && !key) {                       // the kinds most files are, without a detour for every pixel
        const o = y * w;
        if (type === 6) { rgba.set(row, 4 * o); continue; }
        if (type === 2) { for (let x = 0, i = 0, q = 4 * o; x < w; x++, q += 4) { rgba[q] = row[i++]; rgba[q + 1] = row[i++]; rgba[q + 2] = row[i++]; rgba[q + 3] = 255; } continue; }
        if (type === 3) { index.set(row, o); for (let x = 0, q = 4 * o; x < w; x++, q += 4) { const c = colors[row[x]] || BLACK; rgba[q] = c[0]; rgba[q + 1] = c[1]; rgba[q + 2] = c[2]; rgba[q + 3] = c[3]; } continue; }
      }
      for (let x = 0; x < pw; x++) {
        for (let k = 0; k < ch; k++) {
          const i = x * ch + k;
          s[k] = depth === 8 ? row[i] : depth === 16 ? row[2 * i] << 8 | row[2 * i + 1] : row[i * depth >> 3] >> 8 - depth - (i * depth & 7) & top;
        }
        const p = (y0 + y * dy) * w + x0 + x * dx, to8 = q => depth === 16 ? q >> 8 : depth === 8 ? q : q * 255 / top;
        if (type === 3) { index[p] = s[0]; rgba.set(colors[s[0]] || [0, 0, 0, 255], 4 * p); continue; }
        const grey = type === 0 || type === 4, clear = key && (grey ? s[0] === key[0] : s[0] === key[0] && s[1] === key[1] && s[2] === key[2]);
        rgba.set([to8(s[0]), to8(grey ? s[0] : s[1]), to8(grey ? s[0] : s[2]), clear ? 0 : type === 4 ? to8(s[1]) : type === 6 ? to8(s[3]) : 255], 4 * p);
      }
    }
  }
  return {w, h, index, colors: index && colors, rgba};
}
/* index and colors: numbered, 8 bits each; otherwise rgba */
export async function writePng({w, h, index, colors, rgba}) {
  const out = [Uint8Array.from(SIG)], n = index ? 1 : 4, from = index || rgba, raw = new Uint8Array(h * (w * n + 1));
  const chunk = (name, body) => {
    const b = new Uint8Array(body.length + 12), v = new DataView(b.buffer);
    v.setUint32(0, body.length);
    b.set([...name].map(x => x.charCodeAt(0)), 4);
    b.set(body, 8);
    v.setUint32(8 + body.length, crc(b.subarray(4, 8 + body.length)));
    out.push(b);
  };
  const head = new Uint8Array(13), hv = new DataView(head.buffer);
  hv.setUint32(0, w); hv.setUint32(4, h);
  head.set([8, index ? 3 : 6], 8);
  chunk('IHDR', head);
  if (index) { chunk('PLTE', Uint8Array.from(colors.flatMap(c => c.slice(0, 3)))); chunk('tRNS', Uint8Array.from(colors, (c, i) => i ? c[3] ?? 255 : 0)); }
  for (let y = 0; y < h; y++) raw.set(from.subarray(y * w * n, (y + 1) * w * n), y * (w * n + 1) + 1);
  chunk('IDAT', await deflate(raw));
  chunk('IEND', new Uint8Array(0));
  return new Uint8Array(await new Blob(out).arrayBuffer());
}

// ---- every other kind -----------------------------------------------------------------------------------------------------
export const PICTURES = /\.(png|apng|jpe?g|jfif|webp|gif|bmp|avif|ico|svg|ase|aseprite)$/i;      // .ase: ase.js
const KIND = {jpg: 'jpeg', jfif: 'jpeg', svg: 'svg+xml', ico: 'x-icon', apng: 'png'};
export const isPng = b => !SIG.some((x, i) => b[i] !== x);
const moving = b => { for (let i = 8, v = new DataView(b.buffer, b.byteOffset, b.byteLength); i + 12 <= b.length; i += 12 + v.getUint32(i)) { const n = String.fromCharCode(...b.subarray(i + 4, i + 8)); if (n === 'acTL') return true; if (n === 'IDAT') return false; } return false; };
function drawn(x, w, h) {                                   // what the browser has read, as pixels
  const c = new OffscreenCanvas(w, h), q = c.getContext('2d', {willReadFrequently: true});
  q.drawImage(x, 0, 0);
  return {w, h, index: null, colors: null, rgba: q.getImageData(0, 0, w, h).data};
}
/* any picture file the browser knows -> [{w, h, index, colors, rgba, ms}]: one, or one for every picture of a moving file */
export async function readAny(bytes, name = '') {
  if (isPng(bytes) && !moving(bytes)) return [await readPng(bytes)];
  const end = /\.(\w+)$/.exec(name)?.[1].toLowerCase() || 'png', type = 'image/' + (KIND[end] || end);
  if (['image/gif', 'image/webp', 'image/png', 'image/avif'].includes(type) && globalThis.ImageDecoder && await ImageDecoder.isTypeSupported(type)) {
    const d = new ImageDecoder({data: bytes, type, colorSpaceConversion: 'none', premultiplyAlpha: 'none'});
    try {
      await d.completed;
      const n = d.tracks.selectedTrack?.frameCount || 1, o = [];
      if (n > 1) { for (let i = 0; i < n; i++) { const f = (await d.decode({frameIndex: i})).image; o.push({...drawn(f, f.displayWidth, f.displayHeight), ms: (f.duration || 100000) / 1000}); f.close(); } return o; }
    } catch { /* the plain way may still read it */ } finally { d.close(); }
  }
  let b;
  if (end === 'svg') {                                       // drawn, not decoded: as large as it says it is
    const u = URL.createObjectURL(new Blob([bytes], {type})), i = new Image();
    try { i.src = u; await i.decode(); return [drawn(i, i.naturalWidth || 256, i.naturalHeight || 256)]; } finally { URL.revokeObjectURL(u); }
  }
  try { b = await createImageBitmap(new Blob([bytes], {type}), {colorSpaceConversion: 'none', premultiplyAlpha: 'none'}); } catch { throw Error('the browser cannot read this picture'); }
  const p = drawn(b, b.width, b.height);
  b.close();
  return [p];
}
