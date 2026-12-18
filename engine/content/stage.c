/* stage.c - battle stages a pack adds (docs/CONTENT_FORMAT.md): the game's own layer shows the pack's picture, so it
 * scrolls, splits, fades and follows a jump as the original stages do. A stage comes from one of the originals; parts it
 * does not give are the original's in the colours of those it gives, and so are the scenes that show the place.
 * Holds no game data. */
#include <stdlib.h>
#include <string.h>
#include "ct.h"

/* the layer's parts: what both fighters stand before, the ground one falls to, the sky one jumps into */
enum { CW = 256, CH = 512, LAYER = 0x6C00, PARTS = 3, TONES = 64, MAIN_BATTLE = 8, MAIN_SETUP = 6, COLOR_FIRST = 48, COLORS_N = 48 };
static const struct { const char *name; int x, y, w, h; } PART[PARTS] = {{"view", 0, 416, 256, 96}, {"ground", 0, 224, 128, 192}, {"sky", 128, 64, 128, 160}};
static struct { int of, base; u16 words[2048]; u32 rgb[CW * CH], tone[TONES]; int sum[3]; u16 rows[16][16]; int nrows; } S;
static int shown;

static int lum(u32 c) { return (int)((c & 255) * 3 + (c >> 8 & 255) * 6 + (c >> 16 & 255)) / 10; }
static u32 pixel(const Image *im, int i) {
  if (im->index) { const u32 v = im->pal[im->index[i]]; return im->pal_bits == 5 ? v << 3 | (v >> 2 & 0x070707) : v; }
  return (u32)im->rgba[4 * i] | (u32)im->rgba[4 * i + 1] << 8 | (u32)im->rgba[4 * i + 2] << 16;
}
/* the picture in a part, its middle kept, at the size that fills it */
static void put(const Image *im, int k) {
  const double s = (double)im->w / PART[k].w < (double)im->h / PART[k].h ? (double)im->w / PART[k].w : (double)im->h / PART[k].h;
  const double x0 = (im->w - s * PART[k].w) / 2, y0 = (im->h - s * PART[k].h) / 2;
  for (int y = 0; y < PART[k].h; y++)
    for (int x = 0; x < PART[k].w; x++) {
      int sum[3] = {0}, n = 0;
      const int ya = (int)(y0 + y * s), xa = (int)(x0 + x * s);
      int yb = (int)(y0 + (y + 1) * s), xb = (int)(x0 + (x + 1) * s);
      if (yb <= ya) yb = ya + 1;
      if (xb <= xa) xb = xa + 1;
      for (int v = ya; v < yb && v < im->h; v++)
        for (int u = xa; u < xb && u < im->w; u++, n++) { const u32 c = pixel(im, v * im->w + u); for (int i = 0; i < 3; i++) sum[i] += c >> 8 * i & 255; }
      if (n) S.rgb[(PART[k].y + y) * CW + PART[k].x + x] = (u32)(sum[0] / n) | (u32)(sum[1] / n) << 8 | (u32)(sum[2] / n) << 16;
    }
}
static int by_lum(const void *a, const void *b) { return lum(*(const u32 *)a) - lum(*(const u32 *)b); }
static u32 toned(u32 c) { return S.tone[lum(c) * TONES / 256]; }
static u16 toned15(u16 c) { const u32 v = toned(color5(c) << 3); return (u16)((v >> 3 & 31) | (v >> 11 & 31) << 5 | (v >> 19 & 31) << 10); }
/* how the original's colours become those of the given part: the same share of darker pixels */
static void tones(const u32 *was, int k) {
  const int n = PART[k].w * PART[k].h;
  u32 *a = malloc((size_t)n * 8), *b = a + n;
  for (int i = 0; i < TONES; i++) S.tone[i] = (u32)(4 * i) * 0x010101u;
  if (!a) return;
  for (int y = 0; y < PART[k].h; y++) {
    memcpy(a + y * PART[k].w, was + (PART[k].y + y) * CW + PART[k].x, (size_t)PART[k].w * 4);
    memcpy(b + y * PART[k].w, S.rgb + (PART[k].y + y) * CW + PART[k].x, (size_t)PART[k].w * 4);
  }
  qsort(a, (size_t)n, 4, by_lum);
  qsort(b, (size_t)n, 4, by_lum);
  for (int i = 0, at = 0; i < TONES; i++) {
    while (at < n - 1 && lum(a[at]) < 4 * i) at++;
    int from = at - n / 40, to = at + n / 40, sum[3] = {0};
    if (from < 0) from = 0;
    if (to > n - 1) to = n - 1;
    for (int q = from; q <= to; q++) for (int j = 0; j < 3; j++) sum[j] += b[q] >> 8 * j & 255;
    const int m = to - from + 1;
    /* darker or lighter than anything there: on towards black or white */
    const int lo = lum(a[0]), hi = lum(a[n - 1]), l = 4 * i;
    for (int j = 0; j < 3; j++) {
      int v = sum[j] / m;
      if (l < lo) v = v * l / (lo ? lo : 1);
      if (l > hi && hi < 255) v += (255 - v) * (l - hi) / (255 - hi);
      S.tone[i] = (S.tone[i] & ~(0xFFu << 8 * j)) | (u32)v << 8 * j;
    }
  }
  free(a);
}
static void make(const Ent *e) {
  const char *o = ent_origin(e);
  Image im;
  memset(&S, 0, sizeof S);
  S.of = e->index + 1;
  S.base = o ? atoi(o + 1) : 0;
  if (S.base < 0 || S.base >= ORIG_STAGES) { ct_error(e->layer[0].pack, e->layer[0].v->line, "a stage comes from \"@0\", \"@1\" or \"@2\""); S.base = 0; }
  if (orig_stage(&im, S.base, S.words)) return;
  u32 *was = malloc(sizeof S.rgb);
  for (int i = 0; i < CW * CH; i++) { const u32 c = im.pal[im.index[i]]; S.rgb[i] = im.index[i] ? (c << 3 | (c >> 2 & 0x070707)) : 0; }
  for (int i = 1; i < COLORS_N; i++) for (int j = 0; j < 3; j++) S.sum[j] += (int)(im.pal[COLOR_FIRST + i] >> 8 * j & 31);
  image_free_now(&im);
  if (!was) return;
  memcpy(was, S.rgb, sizeof S.rgb);
  int given = -1, has[PARTS] = {0};
  const Pack *p = NULL;
  const JVal *v = ent_get(e, "image", &p);                /* the whole layer at once */
  if (v && !image_make(&im, v, p, 0, 4)) {
    if (im.w == CW && im.h == CH) { for (int i = 0; i < CW * CH; i++) S.rgb[i] = pixel(&im, i); given = 0; has[0] = has[1] = has[2] = 1; }
    else ct_error(p, v->line, "\"image\" is the whole layer, 256 x 512 pixels; \"view\" takes any size");
    image_free_now(&im);
  }
  for (int k = PARTS; k-- > 0;) {
    v = ent_get(e, PART[k].name, &p);
    if (!v || image_make(&im, v, p, 0, 4)) continue;
    put(&im, k);
    image_free_now(&im);
    has[k] = 1;
    given = k;
  }
  orig_close();
  if (given >= 0) tones(was, given);
  else for (int i = 0; i < TONES; i++) S.tone[i] = (u32)(4 * i) * 0x010101u;
  if (given >= 0)
    for (int i = 0; i < CW * CH; i++) {
      int in = 0;
      for (int k = 0; k < PARTS; k++) in |= has[k] && i % CW >= PART[k].x && i % CW < PART[k].x + PART[k].w && i / CW >= PART[k].y && i / CW < PART[k].y + PART[k].h;
      int part = 0;
      for (int k = 0; k < PARTS; k++) part |= i % CW >= PART[k].x && i % CW < PART[k].x + PART[k].w && i / CW >= PART[k].y && i / CW < PART[k].y + PART[k].h;
      if (part && !in) S.rgb[i] = toned(S.rgb[i]);
    }
  free(was);
  static const struct { u32 at; int rows; } TABLE[] = {{0x8184F7, 3}, {0x81AF47, 3}, {0x81AF65, 3}, {0x81AF83, 3}, {0x81B0B9, 1}};
  for (u32 t = 0; t < sizeof TABLE / sizeof *TABLE; t++)     /* the colours its scenes use */
    for (int r = 0; r < TABLE[t].rows && S.nrows < 16; r++, S.nrows++)
      for (u32 c = 0; c < 16; c++) S.rows[S.nrows][c] = mem16(mem24(TABLE[t].at + 3u * (u32)S.base) + 32u * (u32)r + 2 * c);
}

static const Ent *now(void) {
  const Ent *e = ct_on && ct.stage > 0 && ct.stage <= ent_count(K_STAGE) ? ent_at(K_STAGE, ct.stage - 1) : NULL;
  if (e && S.of != ct.stage) make(e);
  return e;
}
int stage_base(int n) {                                    /* the battle's stage: an original's number, or 3 + the place of a pack's */
  ct.stage = n < ORIG_STAGES ? 0 : n - ORIG_STAGES + 1;
  return now() ? S.base : n < ORIG_STAGES ? n : 0;
}
int stage_named(const JVal *v, const Pack *p) {
  if (!v) return 0;
  if (v->type == J_NUM && v->num >= 0 && v->num < ORIG_STAGES) return (int)v->num;
  if (v->type == J_STR && *v->str == '@' && atoi(v->str + 1) >= 0 && atoi(v->str + 1) < ORIG_STAGES) return atoi(v->str + 1);
  const Ent *e = v->type == J_STR ? ent_find(K_STAGE, v->str, p) : NULL;
  if (e) return ORIG_STAGES + e->index;
  ct_error(p, v->line, "there is no such stage: the original ones are 0, 1 and 2");
  return 0;
}
int on_stage(u32 at, GameRegs *q) {                         /* the game draws lots for a free battle's stage */
  (void)at;
  if (!ct_on) return 0;
  int n = 0, pick[64];
  for (int i = 0; i < ent_count(K_STAGE) && n < 64; i++) { const JVal *v = ent_get(ent_at(K_STAGE, i), "random", NULL); if (v && v->num) pick[n++] = i; }
  ct.stage = 0;
  if (!n || !ct_chance(100.0 * n / (n + ORIG_STAGES))) return 0;
  q->a = (u16)stage_base(ORIG_STAGES + pick[(ct.rng >> 8) % (u32)n]);
  return 2;
}
static void sent(int row) {                                /* a row of the colours on the screen: the part the game sends grows to it */
  if (W(0xBC) > 32 * row) W(0xBC) = (u16)(32 * row);
  if (W(0xBE) < 32 * row + 32) W(0xBE) = (u16)(32 * row + 32);
}
static int stage_row(u16 *c) {
  for (int r = 0; r < S.nrows; r++)
    if (!memcmp(c + 1, S.rows[r] + 1, 30)) { for (int i = 1; i < 16; i++) c[i] = toned15(c[i]); return 1; }
  return 0;
}
void stage_clear(void) { if (shown) vid_backdrop(0, NULL, NULL); shown = 0; S.of = 0; }
void stage_frame(void) {
  const int in = W(0) == MAIN_BATTLE || W(0) == MAIN_SETUP;
  if (!in && W(0) != 4) ct.stage = 0;
  const Ent *e = in ? now() : NULL;
  const int want = e && W(0) == MAIN_BATTLE && !W(0x450) ? ct.stage : 0;
  if (e && W(0x450))
    for (int row = 0; row < 8; row++) {
      stage_row((u16 *)(void *)(game_ram + 0x2300 + 32 * row));
      stage_row((u16 *)(void *)(game_ram + 0x2200 + 32 * row));
      if (stage_row((u16 *)(void *)(game_ram + 0x800 + 32 * row))) sent(row);
    }
  if (want != shown) { vid_backdrop(LAYER, S.words, want ? S.rgb : NULL); shown = want; }
  if (want) {                                              /* the game dims or tints the stage by its colours */
    const u32 *c = vid_palette() + COLOR_FIRST;
    int s[3] = {0};
    for (int i = 1; i < COLORS_N; i++) for (int j = 0; j < 3; j++) s[j] += (int)(c[i] >> 8 * j & 31);
    for (int j = 0; j < 3; j++) { s[j] = S.sum[j] ? s[j] * 256 / S.sum[j] : 256; if (s[j] > 256) s[j] = 256; }
    vid_backdrop_level(s[0], s[1], s[2]);
  }
}
