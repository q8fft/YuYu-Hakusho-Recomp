// zip.js - zip files (a pack as one file), and the sums and streams other parts use. Files are stored in the order of their
// names without dates, so the same pack always makes the same file. Holds no game data.
const TABLE = Uint32Array.from({length: 256}, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xEDB88320 ^ n >>> 1 : n >>> 1; return n >>> 0; });
export function crc32(b, c = 0xFFFFFFFF) { for (let i = 0; i < b.length; i++) c = TABLE[(c ^ b[i]) & 255] ^ c >>> 8; return (c ^ 0xFFFFFFFF) >>> 0; }
const through = async (b, s) => new Uint8Array(await new Response(new Blob([b]).stream().pipeThrough(s)).arrayBuffer());
export const deflate = (b, kind = 'deflate-raw') => through(b, new CompressionStream(kind));
export const inflate = (b, kind = 'deflate-raw') => through(b, new DecompressionStream(kind));
export const sha = async b => [...new Uint8Array(await crypto.subtle.digest('SHA-256', b))].map(x => x.toString(16).padStart(2, '0')).join('');
export function join(...parts) { const o = new Uint8Array(parts.reduce((n, p) => n + p.length, 0)); let i = 0; for (const p of parts) { o.set(p, i); i += p.length; } return o; }
const words = list => { const b = new Uint8Array(list.reduce((n, [, k]) => n + k, 0)); let i = 0; for (const [v, k] of list) for (let j = 0; j < k; j++) b[i++] = Math.floor(v / 256 ** j) & 255; return b; };

export async function zip(files) {
  const parts = [], dir = [];
  let at = 0;
  for (const name of Object.keys(files).sort()) {
    const n = new TextEncoder().encode(name), data = files[name], small = await deflate(data), use = small.length < data.length, body = use ? small : data;
    const common = [[20, 2], [0x800, 2], [use ? 8 : 0, 2], [0, 2], [0x21, 2], [crc32(data), 4], [body.length, 4], [data.length, 4], [n.length, 2], [0, 2]];
    const head = words([[0x04034B50, 4], ...common]);
    parts.push(head, n, body);
    dir.push(words([[0x02014B50, 4], [20, 2], ...common, [0, 2], [0, 2], [0, 2], [0, 4], [at, 4]]), n);
    at += head.length + n.length + body.length;
  }
  const d = join(...dir), count = Object.keys(files).length;
  return join(...parts, d, words([[0x06054B50, 4], [0, 2], [0, 2], [count, 2], [count, 2], [d.length, 4], [at, 4], [0, 2]]));
}
export async function unzip(b) {
  const v = new DataView(b.buffer, b.byteOffset, b.length), o = {};
  let e = b.length - 22;
  while (e >= 0 && v.getUint32(e, true) !== 0x06054B50) e--;
  if (e < 0) throw Error('not a zip file');
  for (let i = 0, p = v.getUint32(e + 16, true), n = v.getUint16(e + 10, true); i < n; i++) {
    const how = v.getUint16(p + 10, true), size = v.getUint32(p + 20, true), full = v.getUint32(p + 24, true), nl = v.getUint16(p + 28, true), at = v.getUint32(p + 42, true);
    const name = new TextDecoder().decode(b.subarray(p + 46, p + 46 + nl)), from = at + 30 + v.getUint16(at + 26, true) + v.getUint16(at + 28, true);
    if (!name.endsWith('/')) { const raw = b.subarray(from, from + size); const x = how === 8 ? await inflate(raw) : raw.slice(); if (x.length !== full || crc32(x) !== v.getUint32(p + 16, true)) throw Error(name + ': damaged'); o[name.replace(/\\/g, '/')] = x; }
    p += 46 + nl + v.getUint16(p + 30, true) + v.getUint16(p + 32, true);
  }
  return o;
}
