/* er.c - the engine's native compositor. The pixel model is in er.h; an independent re-implementation of it
 * was the check of the beyond-hardware features during development. Holds no game data. */
#include "er.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  uint8_t depth, blend, backdrop;
  uint32_t cidx;
} ErPx;

static int region_hit(int region, int inside)
{
  switch (region) {
  case ER_REGION_NEVER: return 0;
  case ER_REGION_OUTSIDE: return !inside;
  case ER_REGION_INSIDE: return inside;
  default: return 1;
  }
}

int er_window_inside(const ErLine *ln, const ErWinMask *m, int x)
{
  int any = 0, acc = 0;
  for (int i = 0; i < ln->nwin && i < ER_MAX_WIN; i++) {
    if (!((m->use >> i) & 1)) continue;
    int t = x >= ln->win[i].l && x <= ln->win[i].r;
    if ((m->inv >> i) & 1) t = !t;
    if (!any) { acc = t; any = 1; continue; }
    switch (m->op & 3) {
    case ER_OP_OR: acc = acc || t; break;
    case ER_OP_AND: acc = acc && t; break;
    case ER_OP_XOR: acc = acc != t; break;
    default: acc = acc == t; break;
    }
  }
  return any ? acc : 0;
}

static int32_t floor_mod(int64_t a, int32_t m)
{
  int64_t r = a % m;
  return (int32_t)(r < 0 ? r + m : r);
}

/* one sample of an affine layer: returns 1 with colour index and depth when opaque */
static int sample_affine(const ErScene *s, const ErLayerLine *L, int xs, uint32_t *cidx, uint8_t *depth)
{
  if (L->map >= s->nmaps || L->store >= s->nstores) return 0;
  const ErMap *map = &s->maps[L->map];
  const ErTileStore *st = &s->stores[L->store];
  if (map->w <= 0 || map->h <= 0 || !st->count) return 0;
  int32_t u = (int32_t)((uint32_t)L->u0 + (uint32_t)xs * (uint32_t)L->du);
  int32_t v = (int32_t)((uint32_t)L->v0 + (uint32_t)xs * (uint32_t)L->dv);
  int32_t tx = u >> 8, ty = v >> 8;   /* arithmetic shift: floor */
  int pw = map->w * 8, ph = map->h * 8;
  uint32_t tile;
  int px, py;
  if (tx < 0 || tx >= pw || ty < 0 || ty >= ph) {
    if (L->outside == ER_OUT_CLEAR) return 0;
    if (L->outside == ER_OUT_TILE0) {
      tile = 0;
      px = tx & 7; py = ty & 7;
      goto fetch;
    }
    tx = floor_mod(tx, pw); ty = floor_mod(ty, ph);
  }
  {
    const ErCell *c = &map->cells[(size_t)(ty >> 3) * (size_t)map->w + (size_t)(tx >> 3)];
    px = tx & 7; py = ty & 7;
    if (c->flags & ER_HFLIP) px = 7 - px;
    if (c->flags & ER_VFLIP) py = 7 - py;
    tile = (uint32_t)(((uint64_t)L->tile_base + c->tile) % st->count);
  }
fetch:
  {
    uint8_t p = st->pix[(size_t)(tile % st->count) * 64 + (size_t)py * 8 + (size_t)px];
    if (!p) return 0;
    *cidx = L->pal_base + p;
    *depth = L->depth_lo;
    return 1;
  }
}

/* a loop written once for the usual picture and for the finer one: each call with a constant gets a body of its own */
#define EACH static inline __attribute__((always_inline))
static int is_pow2(uint32_t v) { return v && !(v & (v - 1)); }

/* the sprite layer of one line: first opaque sprite in list order per column; place: where in the list it stands (or NULL) */
static inline int cut_away(const ErCut *c, int turn) { return turn && (turn < c->from || turn > c->to); }
EACH void sprites_of(const ErScene *s, int y, int w, ErPx *out, uint8_t *have, int32_t *place, const ErCut *cut)
{
  memset(have, 0, (size_t)w);
  for (int i = 0; i < s->nsprites; i++) {
    const ErSprite *sp = &s->sprites[i];
    int row = y - sp->y;
    if (row < 0 || row >= sp->h || sp->store >= s->nstores || (cut && cut_away(cut, sp->turn))) continue;
    const ErTileStore *st = &s->stores[sp->store];
    if (!st->count) continue;
    int fy = (sp->flags & ER_VFLIP) ? sp->h - 1 - row : row;
    int x0 = sp->x < 0 ? -sp->x : 0, x1 = sp->x + sp->w > w ? w - sp->x : sp->w;
    if (cut && sp->turn && sp->turn == cut->from && x1 > cut->x - sp->x) x1 = cut->x - sp->x;
    /* per sprite line: the tile row and the pixel row are fixed; power-of-two store and wrap sizes take masks
     * (the same residues as the divisions they replace) */
    const uint64_t trow = (uint64_t)sp->tile_row0 + (uint64_t)(fy >> 3) * sp->row_stride;
    const size_t prow = (size_t)(fy & 7) * 8;
    const int cnt_p2 = is_pow2(st->count), wrap_p2 = is_pow2(sp->col_wrap);
    const uint32_t cnt_m = st->count - 1, wrap_m = sp->col_wrap - 1;
    const int hflip = (sp->flags & ER_HFLIP) != 0;
    for (int sx = x0; sx < x1; sx++) {
      int X = sp->x + sx;
      if (have[X]) continue;
      int fx = hflip ? sp->w - 1 - sx : sx;
      uint32_t col = sp->col0 + (uint32_t)(fx >> 3);
      if (sp->col_wrap) col = wrap_p2 ? (col & wrap_m) : col % sp->col_wrap;
      uint64_t t = trow + col;
      uint32_t tile = cnt_p2 ? ((uint32_t)t & cnt_m) : (uint32_t)(t % st->count);
      uint8_t p = st->pix[(size_t)tile * 64 + prow + (size_t)(fx & 7)];
      if (!p) continue;
      have[X] = 1;
      out[X].cidx = sp->pal + p;
      out[X].depth = sp->depth;
      out[X].blend = sp->blend;
      out[X].backdrop = 0;
      if (place) place[X] = i;
    }
  }
}

static void sprite_line(const ErScene *s, int y, int w, ErPx *out, uint8_t *have, int32_t *place) {
  if (s->cuts) sprites_of(s, y, w, out, have, place, &s->cuts[y]); else sprites_of(s, y, w, out, have, place, NULL);
}

/* window masks of the line being drawn, each column's er_window_inside() worked out once per distinct mask */
enum { WIN_SLOTS = 8 };
typedef struct {
  int n, w;
  ErWinMask key[WIN_SLOTS];
  uint8_t *arr;                 /* WIN_SLOTS * w */
} WinCache;

static const uint8_t *win_get(WinCache *wc, const ErLine *ln, const ErWinMask *m)
{
  for (int k = 0; k < wc->n; k++)
    if (wc->key[k].use == m->use && wc->key[k].inv == m->inv && wc->key[k].op == m->op)
      return wc->arr + (size_t)k * (size_t)wc->w;
  int k = wc->n < WIN_SLOTS ? wc->n++ : WIN_SLOTS - 1;   /* at most 6 masks on a line; the last slot is reused */
  wc->key[k] = *m;
  uint8_t *a = wc->arr + (size_t)k * (size_t)wc->w;
  const int w = wc->w;
  /* er_window_inside() for every column at once: the windows in order, each combined into the running value */
  int any = 0;
  for (int i = 0; i < ln->nwin && i < ER_MAX_WIN; i++) {
    if (!((m->use >> i) & 1)) continue;
    const int l = ln->win[i].l, r = ln->win[i].r, inv = (m->inv >> i) & 1, op = m->op & 3;
    for (int x = 0; x < w; x++) {
      const uint8_t t = (uint8_t)((x >= l && x <= r) ^ inv);
      if (!any) a[x] = t;
      else if (op == ER_OP_OR) a[x] = a[x] | t;
      else if (op == ER_OP_AND) a[x] = a[x] & t;
      else if (op == ER_OP_XOR) a[x] = a[x] ^ t;
      else a[x] = a[x] == t;
    }
    any = 1;
  }
  if (!any) memset(a, 0, (size_t)w);
  if (k == WIN_SLOTS - 1) wc->n = WIN_SLOTS - 1;           /* never served from the reused slot by key */
  return a;
}

/* one tiled layer into px[], the same samples as sample_tiled() per column, with the line's constants hoisted and
 * the cell's lookups done once per cell run */
typedef struct { const ErFine *pic; int u, v; uint8_t depth, blend; } ErFineCell;   /* a layer's column whose picture is fine: where in it */
EACH void layer_tiled(const ErScene *s, const ErLayerLine *L, int sub, const uint8_t *win, ErPx *px, ErFineCell *fine)
{
  if (L->map >= s->nmaps || L->store >= s->nstores) return;
  const ErMap *map = &s->maps[L->map];
  const ErTileStore *st = &s->stores[L->store];
  if (map->w <= 0 || map->h <= 0 || !st->count) return;
  const int w = s->width;
  const int mos = L->mosaic > 1 ? L->mosaic : 1;
  const int xsc = L->xscale ? L->xscale : 1;
  const int phase = sub ? L->phase_sub : L->phase_main;
  const int pw = map->w * 8;
  const int ly = floor_mod(L->src_y + L->scroll_y, map->h * 8);
  const ErCell *rowc = &map->cells[(size_t)(ly >> 3) * (size_t)map->w];
  const int pyy = ly & 7;
  const int pw_p2 = is_pow2((uint32_t)pw), cnt_p2 = is_pow2(st->count);
  const uint32_t cnt_m = st->count - 1;
  int last_cx = -1, hf = 0;
  const uint8_t *rp = NULL;
  uint32_t cbase = 0;
  uint8_t dep = 0;
  ErFineCell cell = {0};
  const uint8_t blend = L->blend;
  for (int x = 0, n = 1; x < w; x += n) {
    int xs = mos > 1 ? x - x % mos : x;
    int lx = (xs + L->scroll_x) * xsc + phase;
    lx = pw_p2 ? (lx & (pw - 1)) : floor_mod(lx, pw);
    const int cx = lx >> 3;
    if (cx != last_cx) {
      const ErCell *c = &rowc[cx];
      const int py = (c->flags & ER_VFLIP) ? 7 - pyy : pyy;
      const uint32_t tile = cnt_p2 ? ((L->tile_base + c->tile) & cnt_m)
                                   : (uint32_t)(((uint64_t)L->tile_base + c->tile) % st->count);
      rp = st->pix + (size_t)tile * 64 + (size_t)py * 8;
      hf = (c->flags & ER_HFLIP) != 0;
      cbase = L->pal_base + (uint32_t)c->pal * L->pal_stride;
      if (c->flags & ER_OWN) {
        const ErTileStore *own = &s->stores[s->nstores - 1];
        rp = own->pix + (size_t)(c->tile % own->count) * 64 + (size_t)py * 8;
        cbase = (uint32_t)c->pal * 16;
      }
      dep = (c->flags & ER_PRIO) ? L->depth_hi : L->depth_lo;
      last_cx = cx;
      if (fine && xsc == 1) {                             /* (a double-density layer shows its tiles) */
        const int own = (c->flags & ER_OWN) && s->own_tiles ? (int)(c->tile / (uint32_t)s->own_tiles) : -1;
        cell.pic = own >= 0 && own < s->nown_fine ? s->own_fine[own] : NULL;
        if (cell.pic) cell = (ErFineCell){cell.pic, (int)(c->tile % (uint32_t)s->own_tiles % 8) * 8, (int)(c->tile % (uint32_t)s->own_tiles / 8) * 8 + py, dep, L->blend};
      }
    }
    if (mos == 1 && xsc == 1) { n = 8 - (lx & 7); if (n > w - x) n = w - x; }      /* the rest of the cell at once */
    for (int i = 0, f = hf ? 7 - (lx & 7) : lx & 7, d = hf ? -1 : 1; i < n; i++, f += d) {
      if (win && win[x + i]) continue;
      if (fine && cell.pic) {
        if (dep > fine[x + i].depth) { fine[x + i] = cell; fine[x + i].u += f; }
        continue;
      }
      const uint8_t p = rp[f];
      ErPx *o = &px[x + i];
      if (p && dep > o->depth) *o = (ErPx){.cidx = cbase + p, .depth = dep, .blend = blend};
    }
  }
}

EACH void composite_of(const ErScene *s, int y, int sub, const ErPx *spr, const uint8_t *have, ErPx *px,
                       WinCache *wc, ErFineCell *fine)                        /* have NULL: the layers alone */
{
  const ErLine *ln = &s->lines[y];
  const int w = s->width;
  for (int x = 0; x < w; x++) {
    px[x].depth = 0; px[x].cidx = ln->backdrop; px[x].blend = ln->backdrop_blend; px[x].backdrop = 1;
  }
  if (have && (sub ? ln->spr_sub : ln->spr_main)) {
    const int windowed = sub ? ln->spr_win_sub : ln->spr_win_main;
    const uint8_t *win = windowed ? win_get(wc, ln, &ln->spr_win) : NULL;
    for (int x = 0; x < w; x++) {
      if (!have[x] || (win && win[x])) continue;
      if (spr[x].depth > px[x].depth) {
        px[x] = spr[x];
        px[x].blend = (uint8_t)(spr[x].blend && ln->spr_blend);
      }
    }
  }
  for (int i = 0; i < s->nlayers; i++) {
    const ErLayerLine *L = &s->layer_lines[(size_t)y * (size_t)s->nlayers + (size_t)i];
    if (L->kind == ER_LAYER_OFF || !(sub ? L->on_sub : L->on_main)) continue;
    const int windowed = sub ? L->win_sub : L->win_main;
    const uint8_t *win = windowed ? win_get(wc, ln, &L->win) : NULL;
    if (L->kind != ER_LAYER_AFFINE) { layer_tiled(s, L, sub, win, px, fine); continue; }
    const int mos = L->mosaic > 1 ? L->mosaic : 1;
    for (int x = 0; x < w; x++) {
      if (win && win[x]) continue;
      int xs = x - x % mos;
      uint32_t cidx; uint8_t depth;
      int hit = sample_affine(s, L, xs, &cidx, &depth);
      if (hit && depth > px[x].depth) {
        px[x].depth = depth; px[x].cidx = cidx; px[x].blend = L->blend; px[x].backdrop = 0;
      }
    }
  }
}

static void composite(const ErScene *s, int y, int sub, const ErPx *spr, const uint8_t *have, ErPx *px, WinCache *wc) { composite_of(s, y, sub, spr, have, px, wc, NULL); }
static void composite_cells(const ErScene *s, int y, int sub, const ErPx *spr, const uint8_t *have, ErPx *px, WinCache *wc, ErFineCell *fine) { composite_of(s, y, sub, spr, have, px, wc, fine); }

static uint32_t pal_at(const ErScene *s, uint32_t i) { return i < s->npal ? s->pal[i] : 0; }

static uint8_t bright(const ErScene *s, unsigned c, unsigned l)
{
  unsigned v = (2u * c * l + 15u) / 30u;
  if (s->chan_bits == 5) return (uint8_t)((v << 3) | (v >> 2));
  return (uint8_t)(v > 255 ? 255 : v);
}

static void picture_line(const ErScene *s, const ErPicture *p, int y, const uint8_t *win, const uint8_t *lut, unsigned l,
                         uint8_t *row, int hires) {
  const int x0 = p->x0 < 0 ? 0 : p->x0, x1 = p->x1 > s->width ? s->width : p->x1;
  const int64_t dy = (int64_t)y * 256 + 128 - p->cy;
  /* |dx| and |dy| are at most 2^17 + |cx| (|cy|): where the products may leave 64 bits, they are taken in 128, so any value means what it says */
  const double most = 131072.0 + fmax(fabs((double)p->cx), fabs((double)p->cy));
  const int narrow = (fabs((double)p->m[0]) + fabs((double)p->m[1])) * most < 0x1p62 && (fabs((double)p->m[2]) + fabs((double)p->m[3])) * most < 0x1p62;
  for (int x = x0; x < x1; x++) {
    if (win && win[x]) continue;
    const int64_t dx = (int64_t)x * 256 + 128 - p->cx;
    int64_t u, v;
    if (narrow) {
      u = (((int64_t)p->m[0] * dx + (int64_t)p->m[1] * dy) >> 8) + (int64_t)p->ox * 256;
      v = (((int64_t)p->m[2] * dx + (int64_t)p->m[3] * dy) >> 8) + (int64_t)p->oy * 256;
      if (u < 0 || v < 0 || (u >>= 16) >= p->w || (v >>= 16) >= p->h) continue;
    } else {
      const __int128 U = (((__int128)p->m[0] * dx + (__int128)p->m[1] * dy) >> 8) + (__int128)p->ox * 256;
      const __int128 V = (((__int128)p->m[2] * dx + (__int128)p->m[3] * dy) >> 8) + (__int128)p->oy * 256;
      if (U < 0 || V < 0 || (U >> 16) >= p->w || (V >> 16) >= p->h) continue;
      u = (int64_t)(U >> 16); v = (int64_t)(V >> 16);
    }
    const size_t at = (size_t)v * (size_t)p->w + (size_t)u;
    unsigned c[3], a = p->alpha;
    if (p->index) {
      const uint8_t i = p->index[at];
      if (!i) continue;
      const uint32_t q = p->pal[i];
      for (int k = 0; k < 3; k++) {
        const unsigned ch = q >> (8 * k) & 0xFF;
        c[k] = p->pal_bits == 8 ? (2u * ch * l + 15u) / 30u : lut[ch];
      }
    } else {
      const uint8_t *q = p->rgba + 4 * at;
      if (!q[3]) continue;
      a = a * q[3] / 255;
      for (int k = 0; k < 3; k++) c[k] = (2u * q[k] * l + 15u) / 30u;
    }
    if (p->tint_by) for (int k = 0; k < 3; k++) c[k] = (c[k] * (255u - p->tint_by) + (2u * p->tint[k] * l + 15u) / 30u * p->tint_by) / 255u;
    for (int n = hires ? 2 : 1, i = 0; i < n; i++) {
      uint8_t *d = row + (size_t)(x * n + i) * 4;
      for (int k = 0; k < 3; k++) {
        const unsigned o = d[k], z = c[k];
        unsigned r;
        switch (p->mode) {
          case ER_ADD: r = o + z * a / 255; d[k] = (uint8_t)(r > 255 ? 255 : r); break;
          case ER_SUB: r = z * a / 255; d[k] = (uint8_t)(o > r ? o - r : 0); break;
          case ER_MUL: d[k] = (uint8_t)((o * (255 - a) + o * z / 255 * a) / 255); break;
          default: d[k] = a == 255 ? (uint8_t)z : (uint8_t)((o * (255 - a) + z * a) / 255);
        }
      }
    }
  }
}

/* what drawing lines needs, kept from line to line */
typedef struct {
  ErPx *spr, *mainc, *subc;
  uint8_t *have;
  WinCache wc;
  /* bright(c, l) for every channel value a pixel can carry (0..255: palette bytes, or sums clamped to cmax) */
  uint8_t lut[256];
  int lut_l;
  unsigned l;
} Work;
static int work_open(Work *k, int w)
{
  k->spr = malloc(sizeof(ErPx) * (size_t)w);
  k->mainc = malloc(sizeof(ErPx) * (size_t)w);
  k->subc = malloc(sizeof(ErPx) * (size_t)w);
  k->have = malloc((size_t)w);
  k->wc.w = w;
  k->wc.arr = malloc((size_t)WIN_SLOTS * (size_t)w);
  k->lut_l = -1;
  return k->spr && k->mainc && k->subc && k->have && k->wc.arr;
}
static void work_close(Work *k) { free(k->spr); free(k->mainc); free(k->subc); free(k->have); free(k->wc.arr); }
static void work_bright(Work *k, const ErScene *s, const ErLine *ln)
{
  k->l = ln->bright > 15 ? 15 : ln->bright;
  if ((int)k->l != k->lut_l) {
    for (unsigned c = 0; c < 256; c++) k->lut[c] = bright(s, c, k->l);
    k->lut_l = (int)k->l;
  }
}
/* the two composites become the line's pixels */
static void line_mix(const ErScene *s, const ErLine *ln, Work *k, uint8_t *row)
{
  const int w = s->width;
  const unsigned l = k->l, cmax = (1u << s->chan_bits) - 1u;
  const uint8_t *lut = k->lut;
  const ErPx *mainc = k->mainc, *subc = k->subc;
  /* deeper than 8 bits a clamped sum can pass 255, past the table: those take bright() itself */
#define CH(v) (cmax <= 255u ? lut[(v) & 0xffu] : bright(s, (v), l))
  /* the colour window only matters where a region is "inside" or "outside" */
  const int clip_r = ln->clip_region, off_r = ln->math_off_region;
  const int need_in = clip_r == ER_REGION_OUTSIDE || clip_r == ER_REGION_INSIDE ||
                      off_r == ER_REGION_OUTSIDE || off_r == ER_REGION_INSIDE;
  const uint8_t *cwin = need_in ? win_get(&k->wc, ln, &ln->color_win) : NULL;
  /* bytes are written below: what stands in memory would be read again for every column */
  const int hires = ln->hires, math_sub = ln->math_sub, minus = ln->math_subtract, half = ln->math_half;
  const uint32_t fixed = ln->math_const, npal = s->npal, *const pal = s->pal;
#define PAL(i) ((i) < npal ? pal[i] : 0)
  for (int x = 0; x < w; x++) {
    uint32_t c = PAL(mainc[x].cidx);
    unsigned r = c & 0xff, g = (c >> 8) & 0xff, b = (c >> 16) & 0xff;
    const int inside = cwin ? cwin[x] : 0;
    const int clip = region_hit(clip_r, inside);
    if (clip) r = g = b = 0;
    if (mainc[x].blend && !region_hit(off_r, inside)) {
      uint32_t c2;
      int halve;
      if (math_sub && !subc[x].backdrop) { c2 = PAL(subc[x].cidx); halve = 1; }
      else { c2 = fixed; halve = !math_sub; }
      unsigned r2 = c2 & 0xff, g2 = (c2 >> 8) & 0xff, b2 = (c2 >> 16) & 0xff;
      if (minus) {
        r = r >= r2 ? r - r2 : 0; g = g >= g2 ? g - g2 : 0; b = b >= b2 ? b - b2 : 0;
      } else {
        r += r2; g += g2; b += b2;
      }
      if (half && halve && !clip) { r >>= 1; g >>= 1; b >>= 1; }
      if (r > cmax) r = cmax;
      if (g > cmax) g = cmax;
      if (b > cmax) b = cmax;
    }
    if (hires) {
      uint32_t cs = PAL(subc[x].cidx);
      uint8_t *d = row + (size_t)(2 * x) * 4;
      d[0] = CH(cs & 0xff); d[1] = CH((cs >> 8) & 0xff); d[2] = CH((cs >> 16) & 0xff); d[3] = 255;
      d += 4;
      d[0] = CH(r); d[1] = CH(g); d[2] = CH(b); d[3] = 255;
    } else {
      uint8_t *d = row + (size_t)x * 4;
      d[0] = CH(r); d[1] = CH(g); d[2] = CH(b); d[3] = 255;
    }
  }
#undef CH
#undef PAL
}

void er_render_lines(const ErScene *s, int y0, int y1, uint8_t *rgba, size_t pitch)
{
  const int w = s->width;
  Work k;
  if (w <= 0) return;
  if (!work_open(&k, w)) { work_close(&k); return; }
  for (int y = y0 < 0 ? 0 : y0; y < y1 && y < s->height; y++) {
    const ErLine *ln = &s->lines[y];
    uint8_t *row = rgba + (size_t)y * pitch;
    const int cols = ln->hires ? 2 * w : w;
    if (ln->blank) {
      for (int x = 0; x < cols; x++) { row[x * 4] = row[x * 4 + 1] = row[x * 4 + 2] = 0; row[x * 4 + 3] = 255; }
      continue;
    }
    k.wc.n = 0;
    sprite_line(s, y, w, k.spr, k.have, NULL);
    composite(s, y, 0, k.spr, k.have, k.mainc, &k.wc);
    if (ln->hires || ln->math_sub) composite(s, y, 1, k.spr, k.have, k.subc, &k.wc);
    work_bright(&k, s, ln);
    line_mix(s, ln, &k, row);
    for (int i = 0; i < s->npictures; i++) {
      const ErPicture *p = &s->pictures[i];
      if (y < p->y0 || y >= p->y1 || !p->alpha || p->src) continue;
      picture_line(s, p, y, p->windowed && ln->spr_win_main ? win_get(&k.wc, ln, &ln->spr_win) : NULL, k.lut, k.l, row, ln->hires);
    }
  }
  work_close(&k);
}

void er_double_lines(const ErScene *s, int y0, int y1, uint8_t *rgba, size_t pitch)
{
  const int k = s->k > 1 ? s->k : 1;
  for (int y = y0 < 0 ? 0 : y0; y < y1 && y < s->height; y++) {
    if (s->lines[y].hires) continue;
    for (int q = 0; q < k; q++) {
      uint8_t *row = rgba + ((size_t)y * (size_t)k + (size_t)q) * pitch;
      for (int x = s->width * k - 1; x >= 0; x--) {
        memcpy(row + (size_t)(2 * x + 1) * 4, row + (size_t)x * 4, 4);
        memcpy(row + (size_t)(2 * x) * 4, row + (size_t)x * 4, 4);
      }
    }
  }
}

/* ---- a finer frame (er.h) ------------------------------------------------------------------------------------------------ */
/* a level x 256 at brightness l as 8 bits: whole levels as bright() has them, the rest on the way between */
static const uint8_t *fine_bright(unsigned l) {
  static uint8_t *tab[16];
  if (tab[l]) return tab[l];
  uint8_t *t = malloc(ER_LEVELS);
  if (!t) return NULL;
  for (int v = 0; v < ER_LEVELS; v++) {
    if (!(v & (ER_LEVEL - 1))) { const unsigned c = (2u * (unsigned)(v / ER_LEVEL) * l + 15u) / 30u; t[v] = (uint8_t)(c << 3 | c >> 2); continue; }
    const double q = (double)v * l / 15 / ER_LEVEL;
    const int a = (int)q, b = a < 31 ? a + 1 : 31, A = a << 3 | a >> 2, B = b << 3 | b >> 2;
    t[v] = (uint8_t)(A + (q - a) * (B - A) + 0.5);
  }
  return tab[l] = t;
}
static const uint8_t *fine_bright8(unsigned l) {           /* the same for 8-bit values */
  static uint8_t tab[16][256];
  const uint8_t *t = fine_bright(l);
  if (t && l && !tab[l][255]) for (int v = 0; v < 256; v++) tab[l][v] = t[er_levels()[v]];
  return tab[l];
}

/* what a sprite's pixel becomes in a base column, worked out once for its K x K pixels */
enum { COL_NONE, COL_FIXED, COL_PLAIN, COL_MATH };
typedef struct {
  uint8_t kind, left;           /* left: the left half of a double-density column shows the sprite */
  uint8_t own, with;            /* the main pixel is the sprite's; so is the operand */
  uint8_t clip, math, half;
  uint16_t m[3], o[3];          /* the main pixel and the operand when they are not */
  uint8_t z[4], zl[4];          /* COL_FIXED: the result; the left half when it is not the sprite's */
} Col;
typedef struct {
  const uint8_t *T;
  int sub;
} Mix;
static inline void mix_px(const Mix *X, const Col *c, const uint16_t f[3], uint8_t z[3]) {
  const uint16_t *m = c->own ? f : c->m, *o = c->with ? f : c->o;
  for (int i = 0; i < 3; i++) {
    int v = c->clip ? 0 : m[i];
    if (c->math) {
      v = X->sub ? (v > o[i] ? v - o[i] : 0) : v + o[i];
      if (c->half) v = v & (ER_LEVEL - 1) ? v >> 1 : v >> 9 << 8;            /* whole levels halve as the game's do */
      if (v > ER_LEVELS - 1) v = ER_LEVELS - 1;
    }
    z[i] = X->T[v];
  }
}
static inline void put_px(uint8_t *d, const uint8_t *z, unsigned a) {
  if (a == 255) { memcpy(d, z, 3); return; }
  for (int i = 0; i < 3; i++) d[i] = (uint8_t)((d[i] * (255 - a) + z[i] * a + 127) / 255);
}
static void level3(uint32_t v, uint16_t c[3]) { for (int i = 0; i < 3; i++) c[i] = (uint16_t)((v >> 8 * i & 31) * ER_LEVEL); }

typedef struct {
  Work w;
  ErPx *lay[2];                 /* the composites of the layers alone */
  ErFineCell *cell[2];          /* ... and their fine cells */
  int32_t *place;               /* the sprite of the game's resolution in each column: where in the list */
  Col *col;
  uint8_t *show[2];             /* the thing drawn is the composite's pixel there, if it is opaque */
  uint8_t *row;                 /* the line at the game's resolution */
  struct Smp { uint8_t c[3], a; } *smp;
} Fine;

/* pieces of p in columns [x0, x1) of base line y, as f->show and f->col say */
static void paint(const ErScene *s, Fine *f, int y, const ErFineSprite *p, int x0, int x1, uint8_t *rgba, size_t pitch) {
  const ErLine *ln = &s->lines[y];
  const int k = s->k > 1 ? s->k : 1, n = er_fine_cols(s, ln->hires), split = ln->hires ? n / 2 : 0;
  const Mix X = {fine_bright(f->w.l), ln->math_subtract};
  const uint8_t *T8 = fine_bright8(f->w.l);
  const uint16_t *lv = er_levels();
  if (!X.T) return;
  int32_t by[16][3];
  int moves = 0;
  memset(by, 0, sizeof by);
  if (p->now != ER_STAYS)
    for (int i = 1; i < 16; i++) {
      const uint32_t v = pal_at(s, p->now + (uint32_t)i);
      for (int c = 0; c < 3; c++) { by[i][c] = (int32_t)(v >> 8 * c & 31) * ER_LEVEL - p->pic->rest[i][c]; moves |= by[i][c]; }
    }
  const int hf = p->flags & ER_HFLIP;
  for (int Y = y * k; Y < (y + 1) * k; Y++) {
    const int r = Y - p->y;
    if (r < 0 || r >= p->h) continue;
    const ErTexel *t = p->pic->px + (size_t)(p->v + (p->flags & ER_VFLIP ? p->h - 1 - r : r)) * (size_t)p->pic->w + (hf ? p->u + p->w - 1 : p->u);
    uint8_t *row = rgba + (size_t)Y * pitch;
    for (int x = x0; x < x1; x++) {
      const Col *c = &f->col[x];
      if (c->kind == COL_NONE) continue;
      uint8_t *d = row + (size_t)x * (size_t)n * 4;
      for (int j = 0; j < n; j++, d += 4) {
        const int q = x * k + (n == k ? j : j >> 1) - p->x;
        if (q < 0 || q >= p->w) continue;
        const ErTexel *e = hf ? t - q : t + q;
        if (!e->a) continue;
        if (j < split ? !c->left : c->kind == COL_FIXED) { put_px(d, j < split ? c->zl : c->z, e->a); continue; }
        const int alone = j < split || c->kind == COL_PLAIN;
        uint8_t z[3];
        if (moves && e->kin) {
          uint16_t v[3];
          for (int i = 0; i < 3; i++) { const int q = lv[e->c[i]] + by[e->kin][i]; v[i] = (uint16_t)(q < 0 ? 0 : q > ER_LEVELS - 1 ? ER_LEVELS - 1 : q); }
          if (alone) for (int i = 0; i < 3; i++) z[i] = X.T[v[i]]; else mix_px(&X, c, v, z);
        } else if (alone) for (int i = 0; i < 3; i++) z[i] = T8[e->c[i]];
        else mix_px(&X, c, (const uint16_t[3]){lv[e->c[0]], lv[e->c[1]], lv[e->c[2]]}, z);
        put_px(d, z, e->a);
      }
    }
  }
}
/* the columns [x0, x1) for a thing drawn on line y where f->show says; behind it stand the composites base[0] and base[1] */
static void columns(const ErScene *s, Fine *f, int y, int x0, int x1, int blend, ErPx *const base[2]) {
  const ErLine *ln = &s->lines[y];
  const int clip_r = ln->clip_region, off_r = ln->math_off_region;
  const int need_in = clip_r == ER_REGION_OUTSIDE || clip_r == ER_REGION_INSIDE || off_r == ER_REGION_OUTSIDE || off_r == ER_REGION_INSIDE;
  const uint8_t *cwin = need_in ? win_get(&f->w.wc, ln, &ln->color_win) : NULL;
  const Mix X = {fine_bright(f->w.l), ln->math_subtract};
  const int need_sub = ln->hires || ln->math_sub;
  if (!X.T) { for (int x = x0; x < x1; x++) f->col[x].kind = COL_NONE; return; }
  for (int x = x0; x < x1; x++) {
    Col *c = &f->col[x];
    if (c->kind == COL_NONE) continue;
    const ErPx *a = &base[0][x], *b = &base[1][x];
    const int inside = cwin ? cwin[x] : 0, with = need_sub && f->show[1][x];
    c->own = f->show[0][x];
    c->left = (uint8_t)with;
    c->clip = (uint8_t)region_hit(clip_r, inside);
    c->math = (c->own ? blend : a->blend) && !region_hit(off_r, inside);
    if (!c->own) level3(pal_at(s, a->cidx), c->m);
    const int from_sub = ln->math_sub && (with || !b->backdrop);
    c->with = (uint8_t)(from_sub && with);
    c->half = (uint8_t)(ln->math_half && (from_sub || !ln->math_sub) && !c->clip);
    if (!c->with) level3(from_sub ? pal_at(s, b->cidx) : ln->math_const, c->o);
    const int open = (c->own && !c->clip) || (c->math && c->with);
    static const uint16_t none[3];
    c->kind = !open ? COL_FIXED : c->math || c->clip ? COL_MATH : COL_PLAIN;
    if (!open) mix_px(&X, c, none, c->z);
    if (ln->hires && !with) { uint16_t v[3]; level3(pal_at(s, b->cidx), v); for (int i = 0; i < 3; i++) c->zl[i] = X.T[v[i]]; }
  }
}
static void fine_sprite(const ErScene *s, Fine *f, int y, const ErFineSprite *p, uint8_t *rgba, size_t pitch) {
  const ErLine *ln = &s->lines[y];
  const int k = s->k > 1 ? s->k : 1;
  int x0 = p->x >= 0 ? p->x / k : 0, x1 = (p->x + p->w + k - 1) / k;
  if (p->x + p->w <= 0) return;
  if (x1 > s->width) x1 = s->width;
  if (s->cuts && cut_away(&s->cuts[y], p->turn)) return;
  if (s->cuts && p->turn && p->turn == s->cuts[y].from && x1 > s->cuts[y].x) x1 = s->cuts[y].x;
  if (x0 >= x1) return;
  for (int sub = 0; sub < 2; sub++) {
    const int on = sub ? ln->spr_sub : ln->spr_main, windowed = sub ? ln->spr_win_sub : ln->spr_win_main;
    const uint8_t *win = on && windowed ? win_get(&f->w.wc, ln, &ln->spr_win) : NULL;
    const ErPx *lay = f->lay[sub];
    const ErFineCell *cell = f->cell[sub];
    for (int x = x0; x < x1; x++) f->show[sub][x] = on && !(win && win[x]) && p->depth >= lay[x].depth && p->depth >= cell[x].depth;
  }
  for (int x = x0; x < x1; x++)                         /* an opaque sprite ahead of it in the list, or a fine cell over it */
    f->col[x].kind = f->w.have[x] && f->place[x] < p->before ? COL_NONE : f->cell[0][x].depth > p->depth ? COL_NONE : COL_PLAIN;
  columns(s, f, y, x0, x1, p->blend && ln->spr_blend, f->lay);       /* it hides the sprites behind it, whether it shows or not */
  paint(s, f, y, p, x0, x1, rgba, pitch);
}
/* the layers' fine cells, where nothing of the game's resolution stands over them */
static void fine_cells(const ErScene *s, Fine *f, int y, uint8_t *rgba, size_t pitch) {
  const int k = s->k > 1 ? s->k : 1;
  for (int x0 = 0, x1; x0 < s->width; x0 = x1) {
    const ErFineCell *a = f->cell[0][x0].pic ? &f->cell[0][x0] : &f->cell[1][x0];
    x1 = x0 + 1;
    if (!a->pic) continue;
    int step = 0;                                         /* a run of one picture's columns, as it is or turned */
    while (x1 < s->width) {
      const ErFineCell *b = f->cell[0][x1].pic ? &f->cell[0][x1] : &f->cell[1][x1];
      if (b->pic != a->pic || b->v != a->v || b->depth != a->depth || (b->u - a->u != x1 - x0 && a->u - b->u != x1 - x0)) break;
      const int to = b->u > a->u ? 1 : -1;
      if (step && to != step) break;
      step = to;
      x1++;
    }
    for (int sub = 0; sub < 2; sub++)
      for (int x = x0; x < x1; x++) f->show[sub][x] = f->cell[sub][x].pic && f->cell[sub][x].depth > (sub ? f->w.subc : f->w.mainc)[x].depth;
    for (int x = x0; x < x1; x++) f->col[x].kind = f->show[0][x] || f->show[1][x] ? COL_PLAIN : COL_NONE;
    columns(s, f, y, x0, x1, a->blend, (ErPx *[2]){f->w.mainc, f->w.subc});
    const int u = step < 0 ? a->u - (x1 - x0 - 1) : a->u;
    const ErFineSprite p = {.pic = a->pic, .x = x0 * k, .y = y * k, .w = (x1 - x0) * k, .h = k, .u = u * k - a->pic->x, .v = a->v * k - a->pic->y, .now = ER_STAYS, .flags = step < 0 ? ER_HFLIP : 0};
    if (p.u >= 0 && p.v >= 0 && p.u + p.w <= a->pic->w && p.v + k <= a->pic->h) paint(s, f, y, &p, x0, x1, rgba, pitch);
  }
}

/* ---- pictures on it */
static inline void picture_put(uint8_t *d, const uint8_t z[3], unsigned a, int mode) {
  for (int k = 0; k < 3; k++) {
    const unsigned o = d[k], v = z[k];
    unsigned r;
    switch (mode) {
      case ER_ADD: r = o + v * a / 255; d[k] = (uint8_t)(r > 255 ? 255 : r); break;
      case ER_SUB: r = v * a / 255; d[k] = (uint8_t)(o > r ? o - r : 0); break;
      case ER_MUL: d[k] = (uint8_t)((o * (255 - a) + o * v / 255 * a) / 255); break;
      default: d[k] = a == 255 ? (uint8_t)v : (uint8_t)((o * (255 - a) + v * a) / 255);
    }
  }
}
/* the pixels [X0, X1) of row Y of a frame k times as fine, and how much each covers; 0 clear */
static void picture_read(const ErPicture *p, int k, int Y, int X0, int X1, const uint8_t *lut, unsigned l, struct Smp *o) {
  ErSource *src = p->src;
  const int smooth = src && src->smooth;
  const uint8_t *from = p->rgba, *kin = NULL;
  int w = p->w, h = p->h, by[16][3], moves = 0;
  double fx = 1, fy = 1;
  memset(o, 0, (size_t)(X1 - X0) * sizeof *o);
  if (smooth) {                                             /* the size whose pixels are about as large as the frame's */
    const double a = hypot((double)p->m[0], (double)p->m[2]), b = hypot((double)p->m[1], (double)p->m[3]);
    const double s = (a > b ? a : b) / 65536 / k;
    int n = 0;
    while (n + 1 < ER_MIPS && s >= 1.5 * (1 << n)) n++;
    while (n >= 0 && !(from = er_source_level(src, n, &w, &h))) n--;
    if (!from) return;
    fx = (double)w / p->w; fy = (double)h / p->h;
  }
  if (src && src->follow && p->pal && (smooth || !p->index)) {
    for (int i = 1; i < 16; i++)
      for (int c = 0; c < 3; c++) {
        const int a = (int)(p->pal[i] >> 8 * c & 31), b = (int)(src->rest[i] >> 8 * c & 31);
        by[i][c] = (a << 3 | a >> 2) - (b << 3 | b >> 2);
        moves |= by[i][c];
      }
    if (moves && !(kin = er_near(src->rest))) moves = 0;
  }
  /* image places in 1/2^32 pixels, stepped along the row */
  const double ax = (2.0 * X0 + 1) * 128 - (double)p->cx * k, ay = (2.0 * Y + 1) * 128 - (double)p->cy * k, unit = 65536.0 * 256 * k, one = 4294967296.0;
  const double u0 = ((double)p->m[0] * ax + (double)p->m[1] * ay) / unit + p->ox / 256.0, v0 = ((double)p->m[2] * ax + (double)p->m[3] * ay) / unit + p->oy / 256.0;
  const double du = (double)p->m[0] * 256 / unit, dv = (double)p->m[2] * 256 / unit;
  /* the part of the row that lies in the picture */
  double lo = 0, hi = X1 - X0;
  const double at[2] = {u0, v0}, step[2] = {du, dv}, end[2] = {p->w, p->h};
  for (int i = 0; i < 2; i++) {
    if (fabs(step[i]) < 1e-9) { if (at[i] < -1 || at[i] > end[i] + 1) return; continue; }
    double a = (-1 - at[i]) / step[i], b = (end[i] + 1 - at[i]) / step[i];
    if (a > b) { const double t = a; a = b; b = t; }
    if (a > lo) lo = a;
    if (b < hi) hi = b;
  }
  if (hi <= lo) return;
  const int i0 = (int)lo, i1 = (int)ceil(hi) < X1 - X0 ? (int)ceil(hi) : X1 - X0;
  const double near_one = k & (k - 1) ? 2048 : 0;           /* thirds and the like are rounded: a place on a pixel's edge stays on it */
  /* u runs from a step before the picture to a step past it: where that does not fit 64 bits (a huge step, or a picture of 2^30 pixels), each
   * place is worked out by itself, and only those in the picture are taken */
  const double fu = du * fx * one, fv = dv * fy * one;
  const int steady = (2 * fabs(du) + (double)p->w + 2) * fx * one < 0x1p62 && (2 * fabs(dv) + (double)p->h + 2) * fy * one < 0x1p62;   /* a factor 2 for rounding and near_one */
  int64_t u = steady ? (int64_t)floor((u0 + i0 * du) * fx * one + near_one) : 0, v = steady ? (int64_t)floor((v0 + i0 * dv) * fy * one + near_one) : 0;
  const int64_t su = steady ? (int64_t)floor(fu + 0.5) : 0, sv = steady ? (int64_t)floor(fv + 0.5) : 0;
  for (int i = i0; i < i1; i++, u += su, v += sv) {
    unsigned c[3], a;
    if (!steady) {
      const double U = (u0 + i * du) * fx, V = (v0 + i * dv) * fy;
      if (!(U > -4 && U < (double)w + 4 && V > -4 && V < (double)h + 4)) continue;
      u = (int64_t)floor(U * one + near_one); v = (int64_t)floor(V * one + near_one);
    }
    if (smooth) {
      const int64_t U = u - 0x80000000LL, V = v - 0x80000000LL;
      const int64_t x = U >> 32, y = V >> 32;
      const unsigned qx = (unsigned)(U >> 24 & 255), qy = (unsigned)(V >> 24 & 255);
      if (x < -1 || y < -1 || x >= w || y >= h) continue;
      if (!(qx | qy)) {
        if (x < 0 || y < 0) continue;
        const uint8_t *q = from + 4 * ((size_t)y * (size_t)w + (size_t)x);
        c[0] = q[0]; c[1] = q[1]; c[2] = q[2]; a = q[3];
      } else {
        unsigned sum = 0, t[3] = {0, 0, 0};
        for (int j = 0; j < 4; j++) {
          const int64_t xx = x + (j & 1), yy = y + (j >> 1);
          if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
          const uint8_t *q = from + 4 * ((size_t)yy * (size_t)w + (size_t)xx);
          const unsigned f = (j & 1 ? qx : 256 - qx) * (j >> 1 ? qy : 256 - qy) >> 4, g = f * q[3];       /* sums below 2^32 */
          sum += g;
          const unsigned e = g >> 4;
          t[0] += e * q[0]; t[1] += e * q[1]; t[2] += e * q[2];
        }
        const unsigned e = sum >> 4;
        a = (sum + 2048) >> 12;
        if (!a || !e) continue;
        for (int j = 0; j < 3; j++) { c[j] = (t[j] + e / 2) / e; if (c[j] > 255) c[j] = 255; }
        if (a > 255) a = 255;
      }
    } else {
      const int64_t x = u >> 32, y = v >> 32;
      if (x < 0 || y < 0 || x >= p->w || y >= p->h) continue;
      const size_t e = (size_t)y * (size_t)p->w + (size_t)x;
      if (p->index) {
        const uint8_t n = p->index[e];
        if (!n) continue;
        const uint32_t q = p->pal[n];
        for (int j = 0; j < 3; j++) { const unsigned ch = q >> (8 * j) & 0xFF; o[i].c[j] = (uint8_t)(p->pal_bits == 8 ? (2u * ch * l + 15u) / 30u : lut[ch]); }
        a = 255;
        goto tint;
      }
      const uint8_t *q = from + 4 * e;
      c[0] = q[0]; c[1] = q[1]; c[2] = q[2]; a = q[3];
    }
    if (!a) continue;
    if (moves) {
      const int *b = by[kin[c[0] >> 3 | c[1] >> 3 << 5 | c[2] >> 3 << 10]];
      for (int j = 0; j < 3; j++) { const int z = (int)c[j] + b[j]; c[j] = (unsigned)(z < 0 ? 0 : z > 255 ? 255 : z); }
    }
    for (int j = 0; j < 3; j++) o[i].c[j] = (uint8_t)((2u * c[j] * l + 15u) / 30u);
tint:
    if (p->tint_by) for (int j = 0; j < 3; j++) o[i].c[j] = (uint8_t)((o[i].c[j] * (255u - p->tint_by) + (2u * p->tint[j] * l + 15u) / 30u * p->tint_by) / 255u);
    o[i].a = (uint8_t)(p->alpha * a / 255);
  }
}
static void fine_picture(const ErScene *s, Fine *f, int y, const ErPicture *p, uint8_t *rgba, size_t pitch) {
  const ErLine *ln = &s->lines[y];
  const int k = s->k > 1 ? s->k : 1, n = er_fine_cols(s, ln->hires), fine = p->fine ? k : 1;
  const int x0 = p->x0 < 0 ? 0 : p->x0, x1 = p->x1 > s->width ? s->width : p->x1, rep = n / fine;
  const uint8_t *win = p->windowed && ln->spr_win_main ? win_get(&f->w.wc, ln, &ln->spr_win) : NULL;
  if (x0 >= x1) return;
  for (int q = 0; q < k; q++) {
    if (!q || fine > 1) picture_read(p, fine, y * fine + (fine > 1 ? q : 0), x0 * fine, x1 * fine, f->w.lut, f->w.l, f->smp);
    uint8_t *row = rgba + ((size_t)y * (size_t)k + (size_t)q) * pitch + (size_t)x0 * (size_t)n * 4;
    const struct Smp *m = f->smp;
    for (int x = x0; x < x1; x++, m += fine, row += (size_t)n * 4) {
      if (win && win[x]) continue;
      for (int i = 0; i < fine; i++) if (m[i].a) for (int j = 0; j < rep; j++) picture_put(row + (size_t)(i * rep + j) * 4, m[i].c, m[i].a, p->mode);
    }
  }
}

static void widen(const uint8_t *from, int w, int by, uint8_t *to) {
  const uint32_t *a = (const uint32_t *)(const void *)from;
  uint32_t *o = (uint32_t *)(void *)to;
  if (by == 4) { for (int x = 0; x < w; x++, o += 4) o[0] = o[1] = o[2] = o[3] = a[x]; return; }
  for (int x = 0; x < w; x++) for (int i = 0; i < by; i++) *o++ = a[x];
}
void er_render_fine(const ErScene *s, int y0, int y1, uint8_t *rgba, size_t pitch)
{
  const int w = s->width, k = s->k > 1 ? s->k : 1;
  if (w <= 0) return;
  Fine f;
  memset(&f, 0, sizeof f);
  const size_t W = (size_t)w;
  int ok = work_open(&f.w, w);
  for (int i = 0; i < 2; i++) {
    ok &= (f.lay[i] = calloc(W, sizeof(ErPx))) != NULL;
    ok &= (f.cell[i] = calloc(W, sizeof(ErFineCell))) != NULL;
    ok &= (f.show[i] = malloc(W)) != NULL;
  }
  ok &= (f.place = malloc(W * sizeof *f.place)) != NULL;
  ok &= (f.col = malloc(W * sizeof *f.col)) != NULL;
  ok &= (f.row = malloc(2 * W * 4)) != NULL;
  ok &= (f.smp = malloc(W * (size_t)k * sizeof *f.smp)) != NULL;
  for (int y = y0 < 0 ? 0 : y0; ok && y < y1 && y < s->height; y++) {
    const ErLine *ln = &s->lines[y];
    uint8_t *top = rgba + (size_t)y * (size_t)k * pitch;
    const int n = er_fine_cols(s, ln->hires), cols = ln->hires ? 2 : 1;
    const size_t wide = W * (size_t)n * 4;
    if (ln->blank) {
      for (int q = 0; q < k; q++) for (size_t x = 0; x < W * (size_t)n; x++) memcpy(top + (size_t)q * pitch + 4 * x, "\0\0\0\xFF", 4);
      continue;
    }
    int fine = 0, cells = 0, pics = 0;
    for (int i = 0; i < s->nfsprites && !fine; i++) { const ErFineSprite *p = &s->fsprites[i]; fine = p->y < (y + 1) * k && p->y + p->h > y * k; }
    for (int i = 0; i < s->npictures && !pics; i++) { const ErPicture *p = &s->pictures[i]; pics = p->src && p->alpha && y >= p->y0 && y < p->y1; }
    const int need_sub = ln->hires || ln->math_sub;
    Work *q = &f.w;
    q->wc.n = 0;
    work_bright(q, s, ln);
    sprite_line(s, y, w, q->spr, q->have, f.place);
    if (!fine && !s->nown_fine) {
      composite(s, y, 0, q->spr, q->have, q->mainc, &q->wc);
      if (need_sub) composite(s, y, 1, q->spr, q->have, q->subc, &q->wc);
    } else {
      if (s->nown_fine) for (int sub = 0; sub < 2; sub++) memset(f.cell[sub], 0, W * sizeof(ErFineCell));
      for (int sub = 0; sub <= need_sub; sub++) {           /* the layers first: what stands behind a figure that is in front of them */
        ErPx *lay = f.lay[sub], *px = sub ? q->subc : q->mainc;
        if (s->nown_fine) composite_cells(s, y, sub, NULL, NULL, lay, &q->wc, f.cell[sub]); else composite(s, y, sub, NULL, NULL, lay, &q->wc);
        memcpy(px, lay, W * sizeof *px);
        for (int x = 0; x < w && !cells; x++) cells = f.cell[sub][x].pic != NULL;
        if (!(sub ? ln->spr_sub : ln->spr_main)) continue;
        const uint8_t *win = (sub ? ln->spr_win_sub : ln->spr_win_main) ? win_get(&q->wc, ln, &ln->spr_win) : NULL;
        for (int x = 0; x < w; x++)
          if (q->have[x] && !(win && win[x]) && q->spr[x].depth >= lay[x].depth) { px[x] = q->spr[x]; px[x].blend = (uint8_t)(q->spr[x].blend && ln->spr_blend); }
      }
    }
    line_mix(s, ln, q, f.row);
    if (!fine && !cells && !pics)                           /* all of it at the game's resolution */
      for (int i = 0; i < s->npictures; i++) {
        const ErPicture *p = &s->pictures[i];
        if (y >= p->y0 && y < p->y1 && p->alpha) picture_line(s, p, y, p->windowed && ln->spr_win_main ? win_get(&q->wc, ln, &ln->spr_win) : NULL, q->lut, q->l, f.row, ln->hires);
      }
    widen(f.row, w * cols, n / cols, top);
    for (int i = 1; i < k; i++) memcpy(top + (size_t)i * pitch, top, wide);
    if (!fine && !cells && !pics) continue;
    if (cells) fine_cells(s, &f, y, rgba, pitch);
    for (int i = s->nfsprites; i-- > 0;) {                  /* from behind: each over the picture without it */
      const ErFineSprite *p = &s->fsprites[i];
      if (p->y < (y + 1) * k && p->y + p->h > y * k) fine_sprite(s, &f, y, p, rgba, pitch);
    }
    for (int i = 0; i < s->npictures; i++) {
      const ErPicture *p = &s->pictures[i];
      if (y >= p->y0 && y < p->y1 && p->alpha) fine_picture(s, &f, y, p, rgba, pitch);
    }
  }
  work_close(&f.w);
  for (int i = 0; i < 2; i++) { free(f.lay[i]); free(f.cell[i]); free(f.show[i]); }
  free(f.place); free(f.col); free(f.row); free(f.smp);
}
