/* text.c - text.h. Holds no game data. */
#include "text.h"

#include <stdlib.h>
#include <string.h>
#include "image.h"

typedef struct { uint16_t code; uint8_t form; uint16_t second; uint8_t w; uint16_t row[12]; } Glyph;
#include "font_builtin.h"

uint32_t utf8(const char **s) {
  const unsigned char *p = (const unsigned char *)*s;
  uint32_t c = *p;
  int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
  if (n) c &= 0x3Fu >> n;
  for (p++; n && (*p & 0xC0) == 0x80; n--) c = c << 6 | (*p++ & 0x3F);
  *s = (const char *)p;
  return c;
}

/* ---- fonts of packs -------------------------------------------------------------------------------------------------------- */
typedef struct { const Pack *pack; Image im; int cw, ch, n, up; uint32_t *code; uint8_t *left, *w; } Font;
static Font *font;
static int nfont, loaded;
void text_clear(void) {
  for (int i = 0; i < nfont; i++) { image_free(&font[i].im); free(font[i].code); free(font[i].left); free(font[i].w); }
  free(font);
  font = NULL;
  nfont = loaded = 0;
}
static int ink(const Font *f, int i, int x, int y) {
  const int per = f->im.w / f->cw, px = i % per * f->cw + x, py = i / per * f->ch + y;
  if (x >= f->cw || y < 0 || y >= f->ch || py >= f->im.h) return 0;
  return f->im.index ? f->im.index[py * f->im.w + px] != 0 : f->im.rgba[4 * (py * f->im.w + px) + 3] > 127;
}
static void load(void) {
  if (loaded) return;
  loaded = 1;
  for (int p = packs_count() - 1; p >= 0; p--) {
    const JVal *all = j_get(packs_at(p)->doc.root, "fonts");
    for (const JVal *v = all ? all->child : NULL; v; v = v->next) {
      char err[300] = "no such file";
      const char *file = j_str(v, "file", ""), *chars = j_str(v, "chars", "");
      Font *q = realloc(font, (size_t)(nfont + 1) * sizeof *q);
      if (!q) return;
      font = q;
      Font *f = &font[nfont];
      memset(f, 0, sizeof *f);
      f->pack = packs_at(p);
      char *path = pack_file(f->pack, file);
      const int bad = !path || image_file(&f->im, path, err, sizeof err);
      free(path);
      if (bad) { ct_error(f->pack, v->line, "the font \"%s\": %s", file, err); continue; }
      f->cw = int_of(num_of(j_at(j_get(v, "cell"), 0), 8));
      f->ch = int_of(num_of(j_at(j_get(v, "cell"), 1), 16));
      f->up = j_int(v, "up", 0);
      const int cells = f->cw > 0 && f->ch > 0 ? f->im.w / f->cw * (f->im.h / f->ch) : 0;
      if (!cells || f->cw > 32 || f->ch > 24) { ct_error(f->pack, v->line, "the font \"%s\": a cell is at most 32 x 24 and the picture holds at least one", file); image_free_now(&f->im); continue; }
      f->code = calloc((size_t)cells, sizeof *f->code);
      f->left = calloc((size_t)cells, 1);
      f->w = calloc((size_t)cells, 1);
      if (!f->code || !f->left || !f->w) return;
      const int fixed = j_int(v, "fixed", 0);
      for (const char *s = chars; *s && f->n < cells; f->n++) {
        const int i = f->n;
        f->code[i] = utf8(&s);
        int a = f->cw, b = -1;
        for (int y = 0; y < f->ch; y++) for (int x = 0; x < f->cw; x++) if (ink(f, i, x, y)) { if (x < a) a = x; if (x > b) b = x; }
        f->left[i] = (uint8_t)(b < 0 || fixed ? 0 : a);
        f->w[i] = (uint8_t)(fixed ? f->cw : b < 0 ? f->cw / 2 : b - a + 2);
      }
      nfont++;
    }
  }
}

/* ---- Arabic letters: which join ------------------------------------------------------------------------------------------------- */
static int joins(uint32_t c) {                        /* 0 none, 1 only to the letter before, 2 to both sides */
  if (c < 0x620 || c > 0x64A) return c == 0x640 ? 2 : 0;
  switch (c) {
    case 0x621: return 0;
    case 0x622: case 0x623: case 0x624: case 0x625: case 0x627: case 0x629: case 0x62F: case 0x630: case 0x631: case 0x632:
    case 0x648: case 0x649: return 1;
  }
  return 2;
}
static int arabic(uint32_t c) { return c >= 0x600 && c < 0x700; }
static int mark(uint32_t c) { return c >= 0x64B && c <= 0x65F; }    /* vowel marks: left out, the rows are too few */
static uint32_t alias(uint32_t c) {
  if (c >= 0x660 && c <= 0x669) return '0' + c - 0x660;
  return c == 0x3000 ? ' ' : c == 0x2013 ? '-' : c == 0x2018 ? 0x2019 : c;
}

/* ---- a line: letters in the order they are read, then placed ------------------------------------------------------------------------ */
typedef struct { const Glyph *g; const Font *f; int i, w, rtl, game; uint32_t code; } Let;
enum { MOST = 256 };
static const Glyph *builtin(uint32_t c, int form, uint32_t second) {
  static const int8_t TRY[4][4] = {{0, 3, 1, 2}, {1, 2, 0, 3}, {2, 1, 3, 0}, {3, 0, 2, 1}};
  for (int t = 0; t < 4; t++)
    for (size_t i = 0; i < sizeof BUILTIN / sizeof *BUILTIN; i++)
      if (BUILTIN[i].code == c && BUILTIN[i].second == second && BUILTIN[i].form == TRY[form][t]) return &BUILTIN[i];
  return NULL;
}
static int letters(const Pack *p, const char *s, const char *end, Let *l, int *bytes, uint32_t *missing) {
  uint32_t c[MOST];
  int at[MOST + 1], n = 0, k = 0;
  const char *q = s;
  load();
  while (q < end && *q && *q != '\n' && n < MOST - 1) { at[n] = (int)(q - s); c[n] = alias(utf8(&q)); if (!mark(c[n])) n++; }
  at[n] = (int)(q - s);
  for (int i = 0; i < n; i++, k++) {
    Let *t = &l[k];
    *t = (Let){.code = c[i], .rtl = arabic(c[i])};
    bytes[k] = at[i];
    for (int pass = 0; pass < 2 && !t->f; pass++)        /* the pack's own fonts first */
      for (int f = 0; f < nfont && !t->f; f++) {
        if ((font[f].pack == p) == pass) continue;
        for (int j = 0; j < font[f].n; j++) if (font[f].code[j] == c[i]) { t->f = &font[f]; t->i = j; t->w = font[f].w[j]; break; }
      }
    if (t->f) continue;
    { uint16_t row[16]; if (c[i] >= 0xE000 && c[i] < 0xE500 && (t->w = game_letter(c[i], row)) != 0) { t->game = 1; continue; } }
    const int before = i && joins(c[i - 1]) == 2 && joins(c[i]), after = i + 1 < n && joins(c[i]) == 2 && joins(c[i + 1]);
    if (c[i] == 0x644 && i + 1 < n && (c[i + 1] == 0x627 || c[i + 1] == 0x623 || c[i + 1] == 0x625 || c[i + 1] == 0x622)) {
      t->g = builtin(c[i], before ? 3 : 0, c[i + 1]);
      if (t->g) { t->w = t->g->w + 1; i++; continue; }
    }
    t->g = builtin(c[i], before && after ? 2 : after ? 1 : before ? 3 : 0, 0);
    if (!t->g) { if (missing && !*missing) *missing = c[i]; t->w = 6; continue; }
    t->w = t->g->w + (arabic(c[i]) && !after);
  }
  bytes[k] = at[n];
  return k;
}
int text_rtl(const char *s, int n) {
  for (const char *e = s + n; s < e && *s && *s != '\n';) { const uint32_t c = utf8(&s); if (arabic(c)) return 1; if ((c | 32) >= 'a' && (c | 32) <= 'z') return 0; }
  return 0;
}
int text_measure(const Pack *p, const char *s, int w, int *width, uint32_t *missing) {
  Let l[MOST];
  int b[MOST + 1], x = 0, cut = -1, cut_w = 0;
  if (missing) *missing = 0;
  const int n = letters(p, s, s + strlen(s), l, b, missing);
  for (int i = 0; i < n; i++) {
    if (w && x + l[i].w > w + 1) {                       /* too wide: at the last space, or here */
      if (cut < 0) { cut = i; cut_w = x; }
      if (width) *width = cut_w;
      int e = b[cut];
      while (s[e] == ' ') e++;
      return e > 0 ? e : b[1];
    }
    if (l[i].code == ' ' || l[i].code >= 0x3000) { cut = l[i].code == ' ' ? i : i + 1; cut_w = l[i].code == ' ' ? x : x + l[i].w; }
    x += l[i].w;
  }
  if (width) *width = x;
  return b[n] + (s[b[n]] == '\n');
}
static void dot(uint8_t *bits, int stride, int cols, int rows, int x, int y) {
  if (x >= 0 && y >= 0 && x < cols && y < rows) bits[y * stride + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
}
static int strong_ltr(uint32_t c) { return !arabic(c) && c > ' ' && !strchr("!?.,:;\"'()-", c < 128 ? (int)c : 'a'); }
int text_draw(const Pack *p, const char *s, int bytes, uint8_t *bits, int stride, int cols, int rows, int x, int y, int show, int right) {
  Let l[MOST];
  int b[MOST + 1], order[MOST], at[MOST];
  const int n = letters(p, s, s + bytes, l, b, NULL), rtl = text_rtl(s, bytes);
  int total = 0;
  for (int i = 0; i < n; i++) total += l[i].w;
  /* the order from the left: runs against the line's direction keep their own */
  int k = 0;
  if (!rtl) for (int i = 0; i < n; i++) order[k++] = i;
  else
    for (int i = n - 1; i >= 0;) {
      if (!strong_ltr(l[i].code)) { order[k++] = i--; continue; }
      int j = i;
      while (j > 0 && !arabic(l[j - 1].code) && (strong_ltr(l[j - 1].code) || (j > 1 && strong_ltr(l[j - 2].code)))) j--;
      for (int t = j; t <= i; t++) order[k++] = t;
      i = j - 1;
    }
  int px = rtl ? right - total : x;
  for (int t = 0; t < n; t++) { at[order[t]] = px; px += l[order[t]].w; }
  for (int i = 0; i < n && (show < 0 || i < show); i++) {
    if (l[i].f) {
      const Font *f = l[i].f;
      const int top = y + (TEXT_H - f->ch) / 2 - f->up;
      for (int r = 0; r < f->ch; r++) for (int c = 0; c < f->cw; c++) if (ink(f, l[i].i, c, r)) dot(bits, stride, cols, rows, at[i] + c - f->left[l[i].i], top + r);
    } else if (l[i].game) {
      uint16_t row[16];
      game_letter(l[i].code, row);
      for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++) if (row[r] << c & 0x8000) dot(bits, stride, cols, rows, at[i] + c, y + r);
    } else if (l[i].g) {
      const int gap = l[i].rtl ? l[i].w - l[i].g->w : 0;   /* the free column of a last letter is on its left */
      for (int r = 0; r < 12; r++) for (int c = 0; c < 12; c++) if (l[i].g->row[r] << c & 0x8000) dot(bits, stride, cols, rows, at[i] + gap + c, y + 2 + r);
    } else for (int r = 3; r < 11; r++) for (int c = 0; c < 5; c++) if (r == 3 || r == 10 || !c || c == 4) dot(bits, stride, cols, rows, at[i] + c, y + r);
  }
  return n;
}
