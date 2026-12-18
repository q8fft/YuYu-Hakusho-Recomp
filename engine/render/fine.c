/* fine.c - fine.h. Holds no game data. */
#include "fine.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t level_of[256];
static void levels_make(void) {                    /* 5 bits v are 8 bits v << 3 | v >> 2; between two of them by distance */
  for (int v = 0; v < 31; v++) {
    const int a = v << 3 | v >> 2, b = (v + 1) << 3 | (v + 1) >> 2;
    for (int q = a; q <= b; q++) level_of[q] = (uint16_t)(v * ER_LEVEL + ((q - a) * ER_LEVEL + (b - a) / 2) / (b - a));
  }
}
const uint16_t *er_levels(void) { if (!level_of[255]) levels_make(); return level_of; }

/* ---- which of the 15 colours a pixel belongs to --------------------------------------------------------------------- */
const uint8_t *er_near(const uint32_t rest[16]) {
  enum { TABLES = 16 };
  static struct { uint32_t rest[16]; uint8_t *of; unsigned used; } tab[TABLES];
  static unsigned clock;
  int at = 0;
  for (int i = 0; i < TABLES; i++) {
    if (tab[i].of && !memcmp(tab[i].rest + 1, rest + 1, 15 * sizeof *rest)) { tab[i].used = ++clock; return tab[i].of; }
    if (tab[i].used < tab[at].used) at = i;
  }
  if (!tab[at].of && !(tab[at].of = malloc(32768))) return NULL;
  memcpy(tab[at].rest, rest, sizeof tab[at].rest);
  tab[at].used = ++clock;
  for (int v = 0; v < 32768; v++) {
    int best = 1, far = 1 << 30;
    for (int i = 1; i < 16; i++) {
      const int r = (v & 31) - (int)(rest[i] & 31), g = (v >> 5 & 31) - (int)(rest[i] >> 8 & 31), b = (v >> 10) - (int)(rest[i] >> 16 & 31);
      const int d = r * r + g * g + b * b;
      if (d < far) { far = d; best = i; }
    }
    tab[at].of[v] = (uint8_t)best;
  }
  return tab[at].of;
}

/* ---- another size ------------------------------------------------------------------------------------------------------ */
/* what each new pixel reads: a run of old ones with their weights, between two pixels when it grows, all it covers when it
 * shrinks */
static int whole(double v) { enum { FAR = 1 << 29 }; return v >= FAR ? FAR : v > -FAR ? (int)v : -FAR; }   /* so far off that nothing is there, and two of them can be added */
typedef struct { int from, n; float *w; } Tap;
static Tap *taps(int n, int dn, double x0, double s, float **room) {
  const double reach = s > 1 ? s : 1;
  const int most = whole(ceil(2 * reach)) + 2;
  Tap *t = malloc((size_t)dn * sizeof *t);
  float *w = *room = malloc((size_t)dn * (size_t)most * sizeof *w);
  if (!t || !w) { free(t); free(w); *room = NULL; return NULL; }
  for (int i = 0; i < dn; i++, w += most) {
    const double c = x0 + i * s;
    int a = whole(floor(c - reach)), b = whole(ceil(c + reach));
    if (a < 0) a = 0;
    if (b > n) b = n;
    double sum = 0;
    int k = 0, first = -1;
    for (int j = a; j < b; j++) {
      const double v = 1 - fabs(j + 0.5 - c) / reach;
      if (v <= 1e-9) { if (first >= 0) break; continue; }
      if (first < 0) first = j;
      w[k++] = (float)v;
      sum += v;
    }
    if (!k) { first = c < 0.5 ? 0 : n - 1; w[k++] = 1; sum = 1; }
    for (int j = 0; j < k; j++) w[j] = (float)(w[j] / sum);
    t[i] = (Tap){first, k, w};
  }
  return t;
}
int er_resample(const uint8_t *rgba, int w, int h, uint8_t *out, int dw, int dh, double x0, double y0, double sx, double sy) {
  float *rx = NULL, *ry = NULL;
  Tap *tx = taps(w, dw, x0, sx, &rx), *ty = taps(h, dh, y0, sy, &ry);
  int most = 1, rc = -1;
  for (int j = 0; ty && j < dh; j++) if (ty[j].n > most) most = ty[j].n;
  /* the rows read lately, already in the new width: colours times alpha, alpha */
  float *rows = malloc((size_t)most * (size_t)dw * 4 * sizeof *rows), *sum = malloc((size_t)dw * 4 * sizeof *sum);
  int *held = malloc((size_t)most * sizeof *held);
  if (tx && ty && rows && sum && held) {
    for (int i = 0; i < most; i++) held[i] = -1;
    for (int j = 0; j < dh; j++) {
      const Tap *v = &ty[j];
      memset(sum, 0, (size_t)dw * 4 * sizeof *sum);
      for (int q = 0; q < v->n; q++) {
        const int y = v->from + q;
        float *r = rows + (size_t)(y % most) * (size_t)dw * 4;
        if (held[y % most] != y) {
          held[y % most] = y;
          const uint8_t *from = rgba + (size_t)y * (size_t)w * 4;
          for (int i = 0; i < dw; i++) {
            float c[4] = {0, 0, 0, 0};
            const uint8_t *p = from + (size_t)tx[i].from * 4;
            for (int k = 0; k < tx[i].n; k++, p += 4) {
              const float a = tx[i].w[k] * p[3];
              c[0] += a * p[0]; c[1] += a * p[1]; c[2] += a * p[2]; c[3] += a;
            }
            memcpy(r + 4 * i, c, sizeof c);
          }
        }
        const float f = v->w[q];
        for (int i = 0; i < 4 * dw; i++) sum[i] += f * r[i];
      }
      uint8_t *o = out + (size_t)j * (size_t)dw * 4;
      for (int i = 0; i < dw; i++, o += 4) {
        const float a = sum[4 * i + 3];
        const int A = (int)(a + 0.5f);
        if (A <= 0) { memset(o, 0, 4); continue; }
        for (int c = 0; c < 3; c++) { const int z = (int)(sum[4 * i + c] / a + 0.5f); o[c] = (uint8_t)(z > 255 ? 255 : z); }
        o[3] = (uint8_t)(A > 255 ? 255 : A);
      }
    }
    rc = 0;
  }
  free(rows); free(sum); free(held); free(tx); free(ty); free(rx); free(ry);
  return rc;
}

/* ---- a source ------------------------------------------------------------------------------------------------------------ */
static size_t held;
size_t er_fine_held(void) { return held; }
typedef struct { uint8_t *p; ErFine *f; unsigned at; } Old;
static Old *old;
static int nold, capold, age = 3, most = -1;
static unsigned cleared;
static int (*holder)(const void *p);
static void old_free(const Old *o) {
  /* o->p is a size made of a source (a mip level): no list holds one, they are fetched per row; asked all the same, it can only say no */
  if (holder && ((o->f && holder(o->f)) || (o->p && holder(o->p)))) {
    fputs("a picture made for drawing is freed while a list still holds it\n", stderr); fflush(stderr); __builtin_trap();
  }
  if (o->f && o->f->px) held -= (size_t)o->f->w * (size_t)o->f->h * sizeof *o->f->px;
  if (o->f) free(o->f->px);
  free(o->f); free(o->p);
}
static void retire(uint8_t *p, ErFine *f) {
  if (!p && !f) return;
  if (holder && !age) { old_free(&(Old){p, f, cleared}); return; }
  if (nold == capold) {
    Old *q = realloc(old, (size_t)(capold ? 2 * capold : 64) * sizeof *q);
    if (!q) return;                                         /* no memory to remember it: it is kept, never drawn from freed memory */
    old = q;
    capold = capold ? 2 * capold : 64;
  }
  old[nold++] = (Old){p, f, cleared};
}
void er_sources_cleared(void) {
  int k = 0;
  cleared++;
  for (int i = 0; holder && i < nold; i++)
    if (((old[i].f && holder(old[i].f)) || (old[i].p && holder(old[i].p))) && (int)(cleared - old[i].at) > most) most = (int)(cleared - old[i].at);
  for (int i = 0; i < nold; i++) if (cleared - old[i].at >= (unsigned)age) old_free(&old[i]); else old[k++] = old[i];
  nold = k;
}
void er_sources_free_all(void) { for (int i = 0; i < nold; i++) old_free(&old[i]); nold = 0; }
void er_sources_check(int (*held_by)(const void *p), int n) { holder = held_by; age = n; }
int er_sources_most(void) { return most; }
static void fine_drop(ErSource *s) { retire(NULL, s->at); s->at = NULL; }
void er_source_drop(ErSource *s) {
  fine_drop(s);
  for (int i = 0; i < ER_MIPS; i++) { if (s->level[i] != s->rgba) retire(s->level[i], NULL); s->level[i] = NULL; }
}
void er_source_rest(ErSource *s, const uint32_t rest[16]) {
  if (!rest) { if (s->follow) { s->follow = 0; er_source_drop(s); } return; }
  if (s->follow && !memcmp(s->rest + 1, rest + 1, 15 * sizeof *rest)) return;
  s->follow = 1;
  memcpy(s->rest, rest, sizeof s->rest);
  er_source_drop(s);
}
double er_source_scale(const ErSource *s) { const double x = s->w / s->gw, y = s->h / s->gh; return x > y ? x : y; }

static uint32_t eight(uint32_t v) { return (v << 3 & 0xF8F8F8) | (v >> 2 & 0x070707); }
static uint32_t rest_of(const ErSource *s, int i) {               /* one of the 15: as it was drawn for, or as the file has it */
  if (s->follow) return s->rest[i];
  const uint32_t v = s->body < 0 ? 0 : s->pal[s->body + i];
  return s->pal_bits == 8 ? v >> 3 & 0x1F1F1F : v;
}
static uint32_t color_at(const ErSource *s, int i) {            /* an index picture's colour, 8 bits a channel */
  const int b = s->body < 0 ? 0 : i - s->body;
  if (b > 0 && b < 16) return eight(rest_of(s, b));
  return s->pal_bits == 8 ? s->pal[i] : eight(s->pal[i]);
}
const uint8_t *er_source_level(ErSource *s, int n, int *w, int *h) {
  for (int i = 0; i <= n && i < ER_MIPS; i++) {
    if (s->level[i]) continue;
    if (!i) {
      s->lw[0] = s->w; s->lh[0] = s->h;
      if (s->rgba) { s->level[0] = (uint8_t *)(uintptr_t)s->rgba; continue; }
      uint8_t *o = s->level[0] = malloc((size_t)s->w * (size_t)s->h * 4);
      if (!o) return NULL;
      uint32_t c[256];
      for (int k = 0; k < 256; k++) c[k] = color_at(s, k);
      for (size_t k = 0, m = (size_t)s->w * (size_t)s->h; k < m; k++, o += 4) {
        const uint32_t v = c[s->index[k]];
        o[0] = (uint8_t)v; o[1] = (uint8_t)(v >> 8); o[2] = (uint8_t)(v >> 16); o[3] = s->index[k] ? 255 : 0;
      }
      continue;
    }
    if (s->lw[i - 1] == 1 && s->lh[i - 1] == 1) return NULL;
    const int lw = (s->lw[i - 1] + 1) / 2, lh = (s->lh[i - 1] + 1) / 2;
    const double sx = (double)s->lw[i - 1] / lw, sy = (double)s->lh[i - 1] / lh;
    s->level[i] = malloc((size_t)lw * (size_t)lh * 4);
    if (!s->level[i] || er_resample(s->level[i - 1], s->lw[i - 1], s->lh[i - 1], s->level[i], lw, lh, sx / 2, sy / 2, sx, sy)) { free(s->level[i]); s->level[i] = NULL; return NULL; }
    s->lw[i] = lw; s->lh[i] = lh;
  }
  if (n >= ER_MIPS) return NULL;
  *w = s->lw[n]; *h = s->lh[n];
  return s->level[n];
}

const ErFine *er_fine(ErSource *s, int k) {
  if (s->at && s->at->k == k) return s->at->px ? s->at : NULL;
  fine_drop(s);
  ErFine *f = s->at = calloc(1, sizeof *f);
  if (!f) return NULL;
  f->k = k;
  /* the pixels of the frame whose middle lies in the picture */
  const double step = 1.0 / k, e = 1e-9;
  const int x0 = whole(ceil(-s->gx * k - 0.5 - e)), y0 = whole(ceil(-s->gy * k - 0.5 - e));
  const int x1 = whole(ceil((s->gw - s->gx) * k - 0.5 - e)), y1 = whole(ceil((s->gh - s->gy) * k - 0.5 - e));
  if (x1 <= x0 || y1 <= y0) return NULL;
  f->x = x0; f->y = y0; f->w = x1 - x0; f->h = y1 - y0;
  ErTexel *o = f->px = malloc((size_t)f->w * (size_t)f->h * sizeof *o);
  if (!o) { f->k = 0; return NULL; }
  held += (size_t)f->w * (size_t)f->h * sizeof *o;
  for (int i = 0; i < 16; i++) for (int c = 0; c < 3; c++) f->rest[i][c] = i ? (int32_t)(rest_of(s, i) >> 8 * c & 31) * ER_LEVEL : 0;
  const double sx = s->w / s->gw, sy = s->h / s->gh;                 /* its pixels for one of the game's */
  const double u0 = ((x0 + 0.5) * step + s->gx) * sx, v0 = ((y0 + 0.5) * step + s->gy) * sy;
  const uint8_t *kin = s->follow ? er_near(s->rest) : NULL;
  const double px = u0 - 0.5, py = v0 - 0.5;                         /* pixel on pixel: nothing lies between two of them */
  const int same = fabs(sx * step - 1) < 1e-9 && fabs(sy * step - 1) < 1e-9 && fabs(px - floor(px + 0.5)) < 1e-6 && fabs(py - floor(py + 0.5)) < 1e-6;
  if (s->smooth && !same) {
    int w, h, n = 0;
    while (n + 1 < ER_MIPS && sx * step >= (4 << n) && sy * step >= (4 << n)) n++;       /* far too fine: from a smaller one */
    const uint8_t *from = er_source_level(s, n, &w, &h);
    uint8_t *t = malloc((size_t)f->w * (size_t)f->h * 4);
    const double qx = from ? (double)w / s->w : 1, qy = from ? (double)h / s->h : 1;
    if (!from || !t || er_resample(from, w, h, t, f->w, f->h, u0 * qx, v0 * qy, sx * step * qx, sy * step * qy)) { free(t); fine_drop(s); return NULL; }
    const uint8_t *q = t;
    for (size_t i = 0, m = (size_t)f->w * (size_t)f->h; i < m; i++, q += 4, o++) {
      memcpy(o->c, q, 4);                                  /* c and a */
      o->kin = kin ? kin[q[0] >> 3 | q[1] >> 3 << 5 | q[2] >> 3 << 10] : 0;
    }
    free(t);
    return f;
  }
  ErTexel pal[256];
  if (s->index) {
    memset(pal, 0, sizeof pal);
    for (int i = 1; i < 256; i++) {
      const int b = s->body < 0 ? 0 : i - s->body;
      const uint32_t v = color_at(s, i);
      for (int c = 0; c < 3; c++) pal[i].c[c] = (uint8_t)(v >> 8 * c);
      pal[i].a = 255;
      pal[i].kin = (uint8_t)(b > 0 && b < 16 ? b : s->body < 0 && kin ? kin[(v >> 3 & 31) | (v >> 11 & 31) << 5 | (v >> 19 & 31) << 10] : 0);
    }
  }
  for (int y = 0; y < f->h; y++) {
    int v = whole(floor(v0 + y * step * sy + e));
    v = v < 0 ? 0 : v >= s->h ? s->h - 1 : v;
    const size_t row = (size_t)v * (size_t)s->w;
    for (int x = 0; x < f->w; x++, o++) {
      int u = whole(floor(u0 + x * step * sx + e));
      u = u < 0 ? 0 : u >= s->w ? s->w - 1 : u;
      if (s->index) { *o = pal[s->index[row + (size_t)u]]; continue; }
      const uint8_t *q = s->rgba + (row + (size_t)u) * 4;
      memcpy(o->c, q, 4);                                  /* c and a */
      o->kin = kin ? kin[q[0] >> 3 | q[1] >> 3 << 5 | q[2] >> 3 << 10] : 0;
    }
  }
  return f;
}
