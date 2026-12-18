// style_check.js - does a picture look as if it belonged to the game? Colours, clear pixels, size of the pixels, soft
// edges, outline, dithering and size, with limits measured on the game's own pictures (never stored here). Holds no game data.
import {t} from './core.js';

// OKLab: distances in it are close to what the eye sees
const lin = Float64Array.from({length: 256}, (_, i) => i <= 10 ? i / 3294.6 : ((i / 255 + .055) / 1.055) ** 2.4);
export function lab(r, g, b) {
  r = lin[r]; g = lin[g]; b = lin[b];
  const l = Math.cbrt(.4122214708 * r + .5363325363 * g + .0514459929 * b), m = Math.cbrt(.2119034982 * r + .6806995451 * g + .1073969566 * b), s = Math.cbrt(.0883024619 * r + .2817188376 * g + .6299787005 * b);
  return [.2104542553 * l + .793617785 * m - .0040720468 * s, 1.9779984951 * l - 2.428592205 * m + .4505937099 * s, .0259040371 * l + .7827717662 * m - .808675766 * s];
}
export const far = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);

/* the numbers everything below is decided by; image: {w, h, index, colors} or {w, h, rgba}, palette: the fighter's 15 */
export function measure({w, h, index, colors, rgba, palette}) {
  const n = w * h, px = new Int32Array(n), key = new Map(), of = [null], count = [0];
  let half = 0, off = 0, solid = 0, x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (let i = 0; i < n; i++) {
    const c = index ? index[i] && colors[index[i]] : rgba.subarray(4 * i, 4 * i + 4);
    if (!c || !index && !c[3]) continue;
    if (!index && c[3] < 255) half++;
    const k = c[0] << 16 | c[1] << 8 | c[2];
    let q = key.get(k);
    if (!q) { key.set(k, q = of.length); of.push({lab: lab(c[0], c[1], c[2]), rgb: [c[0], c[1], c[2]]}); count.push(0); }
    px[i] = q; count[q]++; solid++;
    const x = i % w, y = i / w | 0;
    if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; y1 = y;
  }
  const at = (x, y) => x < 0 || y < 0 || x >= w || y >= h ? 0 : px[y * w + x];
  if (palette) of.forEach((c, i) => { if (c && !palette.some(p => Math.abs(p[0] - c.rgb[0]) < 8 && Math.abs(p[1] - c.rgb[1]) < 8 && Math.abs(p[2] - c.rgb[2]) < 8)) off += count[i]; });
  const dark = of.map(c => !!c && c.lab[0] < .4);
  // the outline: pixels beside clear ones, and how deep the dark goes in from there
  let edge = 0, edgeDark = 0, deep = 0, thin = 0, soft = 0, steps = 0, alone = 0, turns = 0, every2 = 0;
  for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) {
    const c = at(x, y);
    if (!c) continue;
    for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) {
      if (at(x - dx, y - dy) || x - dx < 0 || y - dy < 0 || x - dx >= w || y - dy >= h) continue;
      edge++;
      if (!dark[c]) continue;
      edgeDark++;
      const a = at(x + dx, y + dy), b = at(x + 2 * dx, y + 2 * dy);
      if (!a || !b) continue;                                // a thin limb says nothing
      deep++;
      if (!dark[a]) thin++;
    }
    // a pixel half way between two neighbours that are far from each other: what smoothing leaves
    for (const [a, b] of [[at(x - 1, y), at(x + 1, y)], [at(x, y - 1), at(x, y + 1)]]) {
      if (!a || !b || a === b) continue;
      const d = far(of[a].lab, of[b].lab);
      if (d < .3) continue;
      steps++;
      if (c !== a && c !== b && far(of[a].lab, of[c].lab) > .25 * d && far(of[b].lab, of[c].lab) > .25 * d && far(of[a].lab, of[c].lab) + far(of[b].lab, of[c].lab) < 1.15 * d) soft++;
    }
    const l = at(x - 1, y), r = at(x + 1, y), u = at(x, y - 1), v = at(x, y + 1);
    if (l && r && u && v) {
      if (c !== l && c !== r && c !== u && c !== v) alone++;
      if (c !== l || c !== u) turns++;
      if (l === r && l !== c && u === v && u !== c) every2++;
    }
  }
  // pixels of another size: lines between columns (and rows) where nothing changes although much changes around them
  const N = 24;
  let windows = 0, big = 0;
  for (let y = y0; y < y1; y += N / 2) for (let x = x0; x < x1; x += N / 2) {
    let lines = N, changes = 0;
    const cols = new Uint8Array(N), rows = new Uint8Array(N);
    for (let b = 0; b < N; b++) for (let a = 0; a < N; a++) {
      const c = at(x + a, y + b);
      if (a && c !== at(x + a - 1, y + b)) { cols[a]++; changes++; }
      if (b && c !== at(x + a, y + b - 1)) { rows[b]++; changes++; }
    }
    // only between the first and the last line with a change; both ways, for stripes are no large pixels
    let both = 1;
    for (const l of [cols, rows]) { const i = l.findIndex(v => v), j = l.findLastIndex(v => v); let none = 0; for (let k = Math.max(i, 0); k <= j; k++) none += !l[k]; lines = Math.min(lines, j - i); both = Math.min(both, none / (j - i + 1)); }
    if (changes < 90 || lines < 10) continue;
    windows++;
    if (both > .25) big++;
  }
  const r = (a, b) => b ? a / b : 0;
  return {w, h, solid, width: x1 - x0 + 1, height: y1 - y0 + 1, colours: of.length - 1, half: r(half, solid), off: r(off, solid), outline: r(edgeDark, edge), edge, thin: r(thin, deep), soft: r(soft, steps), steps, alone: r(alone, turns), dither: r(every2, turns), windows, big: r(big, windows)};
}

// Limits from the 594 different pictures of the 20 fighters (stances and all moves), with a margin; in brackets what the
// originals reach. Figures are those of 900 pixels and 9 colours or more; smaller and simpler ones are effects and are
// free in outline, shading and grain, as the game's own are.
const LIMIT = {colours: 15 /* 15 */, soft: .285 /* .272 */, dither: .07 /* .049 */, big: .2 /* .125 */, outline: .55 /* .656 */, thin: .015 /* .023 */, width: 200 /* 192 */, height: 152 /* 144 */};
const pc = x => (x * 100).toFixed(x < .1 ? 1 : 0) + '%';
/* image: {w, h, index, colors} or {w, h, rgba}; palette (optional): the 15 colours it should keep to, [r, g, b] each.
 * -> {ok, notes: [{level: 'error' | 'warning' | 'info', key, text}]}; ok when there is no error */
export function checkStyle(image) {
  const m = measure(image), notes = [], figure = m.solid > 900 && m.colours > 8, say = (level, key, text) => notes.push({level, key, text});
  const strict = figure ? 'error' : 'warning';
  if (!m.solid) { say('warning', 'empty', t('الصورة فارغة.', 'The picture is empty.')); return {ok: true, notes, measured: m}; }
  if (m.colours > LIMIT.colours) say('error', 'colours', t(`فيها ${m.colours} لونًا، ورسوم اللعبة لا تتجاوز ١٥.`, `It has ${m.colours} colours; the game's pictures never have more than 15.`));
  if (m.half) say('error', 'half', t(`${pc(m.half)} من النقاط نصف شفافة؛ في اللعبة النقطة شفافة أو غير شفافة.`, `${pc(m.half)} of the pixels are half transparent; in the game a pixel is clear or it is not.`));
  if (m.off) say(strict, 'palette', t(`${pc(m.off)} من النقاط بألوان خارج ألوان المقاتل.`, `${pc(m.off)} of the pixels have colours that are not the fighter's.`));
  if (m.big > LIMIT.big) say(figure || m.colours > 2 && m.windows > 5 ? 'error' : 'warning', 'pixels', t('حجم النقاط غير موحّد أو مكبّر؛ نقطة الرسم يجب أن تساوي نقطة واحدة.', 'Its pixels are enlarged or of mixed sizes; one drawn pixel must be one pixel.'));
  if (m.soft > LIMIT.soft && m.steps > 40) say(strict, 'soft', t('حوافّه ناعمة كأن الصورة كُبّرت أو أُديرت بتنعيم؛ أعد رسم الخطوط بلون واحد.', 'Its lines are soft, as after scaling or turning with smoothing; draw them again in one colour.'));
  if (m.dither > LIMIT.dither) say(strict, 'dither', t('فيه تنقيط متناوب لا تستعمله اللعبة؛ استعمل مساحات من لون واحد.', 'It has dithering, which the game does not use; use areas of one colour.'));
  if (figure && m.outline < LIMIT.outline) say('error', 'outline', t(`الخط الداكن حول الرسم ناقص: ${pc(m.outline)} من الحافة فقط.`, `The dark outline is missing: only ${pc(m.outline)} of the edge has it.`));
  else if (figure && m.thin < LIMIT.thin) say('error', 'thick', t('الخط الخارجي سميك؛ خط اللعبة نقطة أو نقطتان.', 'The outline is thick; the game draws it one or two pixels wide.'));
  if (m.width > LIMIT.width || m.height > LIMIT.height) say('error', 'size', t(`الرسم كبير: ${m.width}×${m.height}؛ أكبر رسم في اللعبة ١٩٢×١٤٤.`, `It is large: ${m.width}×${m.height}; the largest of the game is 192×144.`));
  else if (figure && m.height < 48) say('info', 'small', t(`الرسم صغير: ${m.width}×${m.height}؛ المقاتل الواقف بين ٤٨ و١٢٨ نقطة.`, `It is small: ${m.width}×${m.height}; a standing fighter has 48 to 128 pixels.`));
  if (!figure) say('info', 'effect', t('رسم صغير أو قليل الألوان: فُحص كمؤثر، بلا شرط للخط الخارجي.', 'Small or of few colours: checked as an effect, for which no outline is asked.'));
  return {ok: !notes.some(n => n.level === 'error'), notes, measured: m};
}
