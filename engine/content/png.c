/* png.c - png.h: inflate (its slow Huffman decoding after Mark Adler's puff.c, zlib licence), the five row filters, the colour
 * types. Holds no game data. */
#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "files.h"

/* ---- inflate ---------------------------------------------------------------------------------------------------------- */
typedef struct { const uint8_t *p, *end; uint64_t bits; int n, bad; uint8_t *out; size_t at, cap; } Z;
enum { QUICK = 10 };                                      /* codes up to this long are looked up at once, the rare longer ones bit by bit */
typedef struct { uint16_t count[16], sym[288], quick[1 << QUICK]; } Huff;      /* quick: symbol << 4 | length, 0: longer */
static inline void fill(Z *z) {
  if (z->end - z->p >= 8) {                               /* as many whole bytes as there is room for, at once */
    uint64_t v;
    memcpy(&v, z->p, 8);
    z->bits |= v << z->n;
    z->p += (63 - z->n) >> 3;
    z->n |= 56;
  } else while (z->n <= 56 && z->p < z->end) { z->bits |= (uint64_t)*z->p++ << z->n; z->n += 8; }
}
static inline uint32_t bits(Z *z, int n) {
  if (z->n < n) { fill(z); if (z->n < n) { z->bad = 1; return 0; } }
  const uint32_t v = (uint32_t)(z->bits & ((1u << n) - 1));
  z->bits >>= n;
  z->n -= n;
  return v;
}
static void huff(Huff *h, const uint8_t *len, int n) {
  uint16_t at[16];
  uint32_t code[16];
  memset(h->count, 0, sizeof h->count);
  memset(h->quick, 0, sizeof h->quick);
  for (int i = 0; i < n; i++) h->count[len[i]]++;
  h->count[0] = 0;
  at[1] = 0; code[1] = 0;
  for (int i = 1; i < 15; i++) { at[i + 1] = (uint16_t)(at[i] + h->count[i]); code[i + 1] = (code[i] + h->count[i]) << 1; }
  for (int i = 0; i < n; i++) {
    const int l = len[i];
    if (!l) continue;
    h->sym[at[l]++] = (uint16_t)i;
    uint32_t c = code[l]++, r = 0;
    if (l > QUICK || c >> l) continue;
    for (int k = 0; k < l; k++) { r = r << 1 | (c & 1); c >>= 1; }     /* the file holds a code's first bit lowest */
    for (; r < 1u << QUICK; r += 1u << l) h->quick[r] = (uint16_t)(i << 4 | l);
  }
}
static inline int symbol(Z *z, const Huff *h) {
  if (z->n < 15) fill(z);
  const int q = h->quick[z->bits & ((1u << QUICK) - 1)];
  if (q && (q & 15) <= z->n) { z->bits >>= q & 15; z->n -= q & 15; return q >> 4; }
  int code = 0, first = 0, index = 0;
  for (int i = 1; i < 16; i++) {
    code |= (int)bits(z, 1);
    if (z->bad) return -1;
    const int c = h->count[i];
    if (code - c < first) return h->sym[index + (code - first)];
    index += c;
    first = (first + c) << 1;
    code <<= 1;
  }
  z->bad = 1;
  return -1;
}
static void codes(Z *z, const Huff *l, const Huff *d) {
  static const uint16_t LB[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const uint8_t LX[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const uint16_t DB[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static const uint8_t DX[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  for (;;) {
    const int s = symbol(z, l);
    if (s < 0 || s == 256) return;
    if (s < 256) { if (z->at >= z->cap) { z->bad = 1; return; } z->out[z->at++] = (uint8_t)s; continue; }
    if (s > 285) { z->bad = 1; return; }
    const size_t n = LB[s - 257] + bits(z, LX[s - 257]);
    const int q = symbol(z, d);
    if (q < 0 || q > 29) { z->bad = 1; return; }
    const size_t back = DB[q] + bits(z, DX[q]);
    if (z->bad || back > z->at || z->at + n > z->cap) { z->bad = 1; return; }
    uint8_t *o = z->out + z->at;
    if (back >= n) memcpy(o, o - back, n); else for (size_t i = 0; i < n; i++) o[i] = o[(ptrdiff_t)i - (ptrdiff_t)back];
    z->at += n;
  }
}
static int inflate(const uint8_t *data, size_t n, uint8_t *out, size_t cap) {
  Z z = {.p = data + 2, .end = data + n, .out = out, .cap = cap};
  if (n < 2 || (data[0] & 15) != 8) return -1;
  int last;
  do {
    last = (int)bits(&z, 1);
    const int kind = (int)bits(&z, 2);
    if (kind == 0) {
      z.p -= z.n >> 3;                                    /* whole bytes taken ahead go back */
      z.bits = 0; z.n = 0;
      if (z.end - z.p < 4) return -1;
      const size_t len = z.p[0] | (size_t)z.p[1] << 8;
      z.p += 4;
      if ((size_t)(z.end - z.p) < len || z.at + len > cap) return -1;
      memcpy(out + z.at, z.p, len);
      z.p += len; z.at += len;
    } else if (kind == 3) return -1;
    else {
      Huff l, d;
      uint8_t len[320];
      if (kind == 1) {
        for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        huff(&l, len, 288);
        memset(len, 5, 30);
        huff(&d, len, 30);
      } else {
        static const uint8_t ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nl = (int)bits(&z, 5) + 257, nd = (int)bits(&z, 5) + 1, nc = (int)bits(&z, 4) + 4;
        memset(len, 0, sizeof len);
        for (int i = 0; i < nc; i++) len[ORDER[i]] = (uint8_t)bits(&z, 3);
        huff(&l, len, 19);
        memset(len, 0, sizeof len);
        for (int i = 0; i < nl + nd;) {
          const int s = symbol(&z, &l);
          if (s < 0) return -1;
          if (s < 16) { len[i++] = (uint8_t)s; continue; }
          const uint8_t v = s == 16 && i ? len[i - 1] : 0;
          int k = s == 16 ? 3 + (int)bits(&z, 2) : s == 17 ? 3 + (int)bits(&z, 3) : 11 + (int)bits(&z, 7);
          if (i + k > nl + nd) return -1;
          while (k--) len[i++] = v;
        }
        huff(&l, len, nl);
        huff(&d, len + nl, nd);
      }
      codes(&z, &l, &d);
    }
  } while (!last && !z.bad);
  return z.bad || z.at != cap ? -1 : 0;
}

/* ---- the file --------------------------------------------------------------------------------------------------------- */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int bad(char *err, size_t errn, const char *what) { snprintf(err, errn, "%s", what); return -1; }
static int paeth(int a, int b, int c) {
  const int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}
/* a row's filter undone; up: the row before it (NULL: none), fb: bytes of one pixel */
static void unfilter(uint8_t *row, const uint8_t *up, size_t n, size_t fb, int f) {
  const size_t m = n < fb ? n : fb;
  if (f == 1) for (size_t i = fb; i < n; i++) row[i] = (uint8_t)(row[i] + row[i - fb]);
  else if (f == 2 && up) for (size_t i = 0; i < n; i++) row[i] = (uint8_t)(row[i] + up[i]);
  else if (f == 3) {
    for (size_t i = 0; i < m; i++) row[i] = (uint8_t)(row[i] + (up ? up[i] : 0) / 2);
    for (size_t i = fb; i < n; i++) row[i] = (uint8_t)(row[i] + (row[i - fb] + (up ? up[i] : 0)) / 2);
  } else if (f == 4) {
    if (!up) { unfilter(row, NULL, n, fb, 1); return; }
    for (size_t i = 0; i < m; i++) row[i] = (uint8_t)(row[i] + up[i]);
    for (size_t i = fb; i < n; i++) row[i] = (uint8_t)(row[i] + paeth(row[i - fb], up[i], up[i - fb]));
  }
}

int png_read(Png *p, const uint8_t *d, size_t n, char *err, size_t errn) {
  static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  memset(p, 0, sizeof *p);
  if (n < 33 || memcmp(d, SIG, 8)) return bad(err, errn, "this is not a PNG picture");
  const uint32_t w = be32(d + 16), h = be32(d + 20);
  const int depth = d[24], type = d[25], lace = d[28];
  static const uint8_t CH[7] = {1, 0, 3, 1, 2, 0, 4};
  if (!w || !h || w > 0x7FFFFFFF / 8 || h > 0x7FFFFFFF / 8 || (uint64_t)w * h > SIZE_MAX / 16) return bad(err, errn, "the picture's size is out of range");
  if (type > 6 || !CH[type] || (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) || lace > 1)
    return bad(err, errn, "a PNG of an unknown kind");
  uint8_t *z = malloc(n);
  size_t zn = 0;
  int trans = 0;
  uint16_t key[3] = {0, 0, 0};
  for (int i = 0; i < 256; i++) p->color[i][3] = 255;
  if (!z) return bad(err, errn, "out of memory");
  for (size_t at = 8; at + 12 <= n;) {
    const uint32_t len = be32(d + at);
    const uint8_t *t = d + at + 4, *b = t + 4;
    if (len > n - at - 12) break;
    if (!memcmp(t, "PLTE", 4)) { p->ncolors = (int)(len / 3) > 256 ? 256 : (int)(len / 3); for (int i = 0; i < p->ncolors; i++) memcpy(p->color[i], b + 3 * i, 3); }
    else if (!memcmp(t, "tRNS", 4)) {
      if (type == 3) for (uint32_t i = 0; i < len && i < 256; i++) p->color[i][3] = b[i];
      else { trans = 1; for (uint32_t i = 0; i < 3 && 2 * i + 1 < len; i++) key[i] = (uint16_t)(b[2 * i] << 8 | b[2 * i + 1]); }
    } else if (!memcmp(t, "IDAT", 4)) { memcpy(z + zn, b, len); zn += len; }
    else if (!memcmp(t, "IEND", 4)) break;
    at += 12 + (size_t)len;
  }
  static const uint8_t X0[7] = {0, 4, 0, 2, 0, 1, 0}, Y0[7] = {0, 0, 4, 0, 2, 0, 1}, DX[7] = {8, 8, 4, 4, 2, 2, 1}, DY[7] = {8, 8, 8, 4, 4, 2, 2};
  const int bpp = CH[type] * depth, np = lace ? 7 : 1;
  size_t raw = 0;
  for (int k = 0; k < np; k++) {
    const uint32_t pw = lace ? (w + DX[k] - 1 - X0[k]) / DX[k] : w, ph = lace ? (h + DY[k] - 1 - Y0[k]) / DY[k] : h;
    if (pw && ph) raw += ((size_t)pw * (size_t)bpp + 7) / 8 * ph + ph;
  }
  if (raw / 1032 > zn) { free(z); return bad(err, errn, "the picture's data is damaged"); }      /* nothing packs better: no memory for it */
  /* any size, as long as there is memory for it: the rows as packed, the colours, the numbers. Asking for more than there is would
   * stop the whole computer, not only this picture */
  const double need = (double)raw + (double)w * h * (type == 3 ? 5 : 4), there = (double)memory_there();
  if (need > there) {
    char t[160];
    snprintf(t, sizeof t, "the picture has %u x %u pixels and needs %.0f MB of memory; %.0f MB are free", (unsigned)w, (unsigned)h, need / 1048576, there / 1048576);
    free(z);
    return bad(err, errn, t);
  }
  uint8_t *r = malloc(raw ? raw : 1);
  p->rgba = malloc((size_t)w * h * 4);
  p->index = type == 3 ? malloc((size_t)w * h) : NULL;
  p->w = (int)w; p->h = (int)h;
  if (!r || !p->rgba || (type == 3 && !p->index)) { free(z); free(r); png_free(p); return bad(err, errn, "there is not enough memory for the picture"); }
  if (inflate(z, zn, r, raw)) { free(z); free(r); png_free(p); return bad(err, errn, "the picture's data is damaged"); }
  free(z);
  uint8_t *row = r;
  const int fb = bpp < 8 ? 1 : bpp / 8;
  for (int k = 0; k < np; k++) {
    const uint32_t pw = lace ? (w + DX[k] - 1 - X0[k]) / DX[k] : w, ph = lace ? (h + DY[k] - 1 - Y0[k]) / DY[k] : h;
    if (!pw || !ph) continue;
    const size_t line = ((size_t)pw * (size_t)bpp + 7) / 8;
    const uint8_t *up = NULL;
    for (uint32_t y = 0; y < ph; y++) {
      const int f = *row++;
      unfilter(row, up, line, (size_t)fb, f);
      if (!lace && depth == 8 && (type == 6 || type == 3 || (type == 2 && !trans))) {      /* the usual ones */
        uint8_t *o = p->rgba + 4 * (size_t)w * y;
        if (type == 6) memcpy(o, row, line);
        else if (type == 2) for (uint32_t x = 0; x < w; x++) { o[4 * x] = row[3 * x]; o[4 * x + 1] = row[3 * x + 1]; o[4 * x + 2] = row[3 * x + 2]; o[4 * x + 3] = 255; }
        else { memcpy(p->index + (size_t)w * y, row, w); for (uint32_t x = 0; x < w; x++) memcpy(o + 4 * x, p->color[row[x]], 4); }
        up = row;
        row += line;
        continue;
      }
      for (uint32_t x = 0; x < pw; x++) {
        uint16_t s[4] = {0, 0, 0, 0};
        for (int q = 0; q < CH[type]; q++) {
          const size_t bit = ((size_t)x * (size_t)CH[type] + (size_t)q) * (size_t)depth;
          s[q] = depth == 16 ? (uint16_t)(row[bit / 8] << 8 | row[bit / 8 + 1]) : depth == 8 ? row[bit / 8] :
                 (uint16_t)(row[bit / 8] >> (8 - depth - (int)(bit & 7)) & ((1 << depth) - 1));
        }
        const size_t at = ((size_t)(lace ? Y0[k] + y * DY[k] : y)) * w + (lace ? X0[k] + x * DX[k] : x);
        uint8_t *o = p->rgba + 4 * at;
        if (type == 3) { p->index[at] = (uint8_t)s[0]; memcpy(o, p->color[s[0] & 255], 4); continue; }
        const int gray = type == 0 || type == 4;
        const int hide = trans && s[0] == key[0] && (gray || (s[1] == key[1] && s[2] == key[2]));
        uint8_t v[4];
        for (int q = 0; q < 4; q++) v[q] = depth == 16 ? (uint8_t)(s[q] >> 8) : depth == 8 ? (uint8_t)s[q] : (uint8_t)(s[q] * 255 / ((1 << depth) - 1));
        o[0] = v[0]; o[1] = gray ? v[0] : v[1]; o[2] = gray ? v[0] : v[2];
        o[3] = hide ? 0 : type == 4 ? v[1] : type == 6 ? v[3] : 255;
      }
      up = row;
      row += line;
    }
  }
  free(r);
  return 0;
}
int png_load(Png *p, const char *path, char *err, size_t errn) {
  size_t n = 0;
  uint8_t *b = (uint8_t *)file_read(path, &n);
  memset(p, 0, sizeof *p);
  if (!b) return bad(err, errn, "the picture's file cannot be read");
  const int rc = png_read(p, b, n, err, errn);
  free(b);
  return rc;
}
static uint32_t crc_of(uint32_t c, const uint8_t *p, size_t n) {
  while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1; }
  return c;
}
int png_check(const char *path, char *err, size_t errn) {
  static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  size_t n = 0;
  uint8_t *d = (uint8_t *)file_read(path, &n);
  int rc = 0, data = 0, end = 0;
  if (!d) return bad(err, errn, "the picture's file cannot be read");
  if (n < 33 || memcmp(d, SIG, 8) || memcmp(d + 12, "IHDR", 4)) rc = bad(err, errn, "this is not a PNG picture");
  for (size_t at = 8; !rc && !end && at < n;) {
    const uint32_t len = n - at < 12 ? 0 : be32(d + at);
    if (n - at < 12 || len > n - at - 12) { rc = bad(err, errn, "the picture's file is damaged: it is cut off"); break; }
    if (~crc_of(~0u, d + at + 4, (size_t)len + 4) != be32(d + at + 8 + len)) { rc = bad(err, errn, "the picture's file is damaged: a part of it has another sum"); break; }
    data |= !memcmp(d + at + 4, "IDAT", 4);
    end = !memcmp(d + at + 4, "IEND", 4);
    at += 12 + (size_t)len;
  }
  if (!rc && (!data || !end)) rc = bad(err, errn, "the picture's file is damaged: it is cut off");
  free(d);
  return rc;
}
void png_free(Png *p) { free(p->rgba); free(p->index); p->rgba = p->index = NULL; }

static void chunk(FILE *f, const char *t, const uint8_t *b, size_t n) {
  const uint8_t len[4] = {(uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n};
  const uint32_t c = ~crc_of(crc_of(~0u, (const uint8_t *)t, 4), b, n);
  const uint8_t e[4] = {(uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
  fwrite(len, 4, 1, f); fwrite(t, 4, 1, f); if (n) fwrite(b, n, 1, f); fwrite(e, 4, 1, f);
}
int png_save(const char *path, const uint8_t *rgba, int w, int h) {
  const size_t line = (size_t)w * 4 + 1, raw = line * (size_t)h;
  uint8_t *z = malloc(raw + raw / 65535 * 5 + 16), *o = z;
  FILE *f = z ? file_open(path, "wb") : NULL;
  if (!f) { free(z); return -1; }
  uint32_t a = 1, b = 0;
  *o++ = 0x78; *o++ = 1;
  for (size_t at = 0; at < raw;) {
    const size_t n = raw - at > 65535 ? 65535 : raw - at;
    *o++ = at + n == raw; *o++ = (uint8_t)n; *o++ = (uint8_t)(n >> 8); *o++ = (uint8_t)~n; *o++ = (uint8_t)(~n >> 8);
    for (size_t i = 0; i < n; i++, at++) {
      const uint8_t v = at % line ? rgba[at - at / line - 1] : 0;
      *o++ = v;
      a = (a + v) % 65521; b = (b + a) % 65521;
    }
  }
  *o++ = (uint8_t)(b >> 8); *o++ = (uint8_t)b; *o++ = (uint8_t)(a >> 8); *o++ = (uint8_t)a;
  const uint8_t ih[13] = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 6, 0, 0, 0};
  fwrite("\x89PNG\r\n\x1a\n", 8, 1, f);
  chunk(f, "IHDR", ih, 13); chunk(f, "IDAT", z, (size_t)(o - z)); chunk(f, "IEND", NULL, 0);
  free(z);
  return fclose(f) ? -1 : 0;
}
