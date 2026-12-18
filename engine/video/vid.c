/* vid.c - the engine's picture (vid.h): state by meaning, the original content's packed formats decoded into engine data
 * (tile stores, maps, palette, sprite list), and per-line values for the compositor. Holds no game data. */
#include "vid.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eng_rt.h"
#include "options.h"
#include "vid_codes.h"

#define NL VID_LAYERS
#define ROWS VID_H
#define MAXMAPS 64
enum { ST2 = 0, ST4 = 1, ST7 = 2, STFIG = 3, FIGS = VID_FIGURES, STOWN = STFIG + FIGS, STORES, SKINS = 64, SKIN_TILES = 16,
       BD_CELLS = 2048, BD_ROWS = 64, BD_TILE = SKINS * SKIN_TILES, BD_PAL = 256 * (1 + SKINS + FIGS) };

typedef struct {
  uint8_t feed, unit, how, bank, data_bank, count;   /* count: lines left of the table's entry, +$80 a value per line */
  uint16_t addr, size, row;                            /* row: where the table walk stands */
} Slot;

/* the original's time (engine/game/clock.c): how long an upload takes, and when its bytes arrive. NULL: no time */
static void (*upload_starts)(uint32_t clocks), (*upload_at)(uint32_t clocks);
void (*vid_on_sprites)(void);
static uint8_t line_new;                           /* slots switched on in the middle of the picture: they open on their next line */

/* everything a saved state keeps */
static struct {
  uint8_t bright, spr_setup, spr_at_lo, spr_at_hi, mode, mosaic, map[4], tileset[2], plane_setup, screen;
  uint16_t sx[4], sy[4], fixed;
  int16_t plane[8];
  uint8_t win_sel[3], win_l[2], win_r[2], win_logic[2], show_main, show_sub, mask_main, mask_sub, math_source, math_mode;
  uint8_t part, part_x, plane_part;               /* the bytes of values given in two parts */
  uint16_t tile_at, tile_read;
  uint8_t tile_step_hi, tile_order, tile_step;
  uint8_t color_at, color_second, color_part;
  uint8_t spr_at, spr_high, spr_second, spr_part;
  uint8_t even_frame, mosaic_start;
  uint16_t tile[0x8000], color[256], sprite[256];
  uint8_t sprite_hi[32];
  Slot slot[VID_SLOTS];
  uint8_t line_slots, line_done, line_next;        /* the slots walked per line; ended; with a value on the next line */
  int16_t line_at, line_open;                       /* the next line of the walk; the walk has started */
} V;

/* made from it */
typedef struct { uint16_t base; uint8_t wide, high, cw16, ch16; } MapKey;
#define SPR_MAX (256 + FIGS)
static struct {
  uint32_t pal[BD_PAL + 256 * BD_ROWS], bd_pal[256 * BD_ROWS];
  uint16_t bd_word[BD_CELLS];
  int bd_on, bd_map, bd_level[3];
  uint8_t *pix2, *pix4, *pix7;
  VidFigure fig[FIGS];
  int nfig;
  ErTileStore stores[STORES];        /* the tile memory seen as 2-, 4- and 8-bit tiles; the skins' own tiles */
  struct { int sprites, map, first; ErSource *src; } skin[SKINS];
  int nskin;
  ErFineSprite fspr[FIGS + 2 * 128];
  const ErFine *own_fine[SKINS];
  int nfspr;
  double finest;                /* the finest scale in view lately, for that many more frames */
  int finest_left;
  int k;                        /* the picture being made is this many times as fine; 0: not decided yet */
  uint8_t *pixown;
  ErMap maps[MAXMAPS];          /* 0: the turned plane's map; 1..: the layers' maps in use */
  MapKey keys[MAXMAPS];
  int nmaps;
  ErSprite *spr;
  ErPicture *pic;
  int nspr, spr_dirty, npic, cap_pic;
  ErCut cut[ROWS];
  ErLine lines[ROWS];
  ErLayerLine ll[ROWS * NL];
  ErScene scene;
  int cap_line, draw_line, any_hires, ready;
  uint32_t unsupported;
  uint8_t *frame;               /* 512 x 224 RGBA */
  uint8_t (*read)(uint32_t addr);
} D;

static void set_pal(int i) {
  const uint16_t c = V.color[i];
  D.pal[i] = (uint32_t)(c & 31) | (uint32_t)((c >> 5) & 31) << 8 | (uint32_t)((c >> 10) & 31) << 16;
}

/* ---- packed data into engine data ------------------------------------------------------------------------------------ */
static void decode_word(uint16_t a)
{
  a &= 0x7fff;
  const uint16_t w = V.tile[a];
  { /* 2bpp: 8 words per tile, planes in the low and high byte */
    uint8_t *d = D.pix2 + (size_t)(a >> 3) * 64 + (size_t)(a & 7) * 8;
    const uint8_t lo = (uint8_t)w, hi = (uint8_t)(w >> 8);
    for (int x = 0; x < 8; x++) d[x] = (uint8_t)(((lo >> (7 - x)) & 1) | ((hi >> (7 - x)) & 1) << 1);
  }
  { /* 4bpp: 16 words per tile, planes 0-1 in words 0-7, 2-3 in words 8-15 */
    const uint16_t t = (uint16_t)(a >> 4), row = (uint16_t)(a & 7);
    const uint16_t w0 = V.tile[(t << 4) | row], w1 = V.tile[(t << 4) | 8 | row];
    uint8_t *d = D.pix4 + (size_t)t * 64 + (size_t)row * 8;
    for (int x = 0; x < 8; x++) {
      const int s = 7 - x;
      d[x] = (uint8_t)(((w0 >> s) & 1) | ((w0 >> (8 + s)) & 1) << 1 | ((w1 >> s) & 1) << 2 |
                       ((w1 >> (8 + s)) & 1) << 3);
    }
  }
  if (a < 0x4000) { /* affine plane: tile pixels in the high bytes, the 128 x 128 map in the low bytes */
    D.pix7[a] = (uint8_t)(w >> 8);
    ErCell *c = &D.maps[0].cells[a];
    c->tile = w & 0xff;
  }
  for (int k = 1; k < D.nmaps; k++) {
    const MapKey *key = &D.keys[k];
    const int screens = (key->wide ? 2 : 1) * (key->high ? 2 : 1);
    const uint16_t off = (uint16_t)((a - key->base) & 0x7fff);
    if (off >= 0x400 * screens) continue;
    const int scr = off >> 10, within = off & 0x3ff;
    const int sx = key->wide ? (scr & 1) : 0, sy = key->wide ? (scr >> 1) : scr;
    const int c16x = (within & 31) + 32 * sx, c16y = (within >> 5) + 32 * sy;
    ErMap *m = &D.maps[k];
    const int nx = key->cw16 ? 2 : 1, ny = key->ch16 ? 2 : 1;
    for (int dy = 0; dy < ny; dy++)
      for (int dx = 0; dx < nx; dx++) {
        const int hf = (w >> 14) & 1, vf = (w >> 15) & 1;
        uint32_t tile = w & 0x3ff;
        if (key->cw16 && (dx ^ hf)) tile += 1;
        if (key->ch16 && (dy ^ vf)) tile += 16;
        ErCell *c = &m->cells[(size_t)(c16y * ny + dy) * (size_t)m->w + (size_t)(c16x * nx + dx)];
        c->tile = tile & 0x3ff;
        c->pal = (uint16_t)((w >> 10) & 7);
        c->flags = (uint8_t)((hf ? ER_HFLIP : 0) | (vf ? ER_VFLIP : 0) | ((w & 0x2000) ? ER_PRIO : 0));
        const uint32_t bd = (uint32_t)a - (uint32_t)D.bd_map;
        if (D.bd_on && bd < BD_CELLS && D.bd_word[bd] == w) {
          c->tile = BD_TILE + bd;
          c->pal = (uint16_t)((BD_PAL + 256 * (bd >> 5)) / 16);
          c->flags = (uint8_t)(ER_OWN | (c->flags & ER_PRIO));
        }
        for (int i = 0; i < D.nskin; i++)
          if (!D.skin[i].sprites && (a & 0x7C00) == D.skin[i].map && c->tile - (uint32_t)D.skin[i].first < SKIN_TILES) {
            c->tile = (uint32_t)(i * SKIN_TILES) + c->tile - (uint32_t)D.skin[i].first;
            c->pal = (uint16_t)(16 * (1 + i));
            c->flags |= ER_OWN;
            break;
          }
      }
  }
}

static int map_for(uint8_t sc, int cw16, int ch16)
{
  const uint16_t base = (uint16_t)((sc & 0xfc) << 8);
  const uint8_t wide = sc & 1, high = (sc >> 1) & 1;
  for (int k = 1; k < D.nmaps; k++)
    if (D.keys[k].base == base && D.keys[k].wide == wide && D.keys[k].high == high &&
        D.keys[k].cw16 == cw16 && D.keys[k].ch16 == ch16)
      return k;
  if (D.nmaps >= MAXMAPS) return 1;
  const int k = D.nmaps++;
  MapKey *key = &D.keys[k];
  key->base = base; key->wide = wide; key->high = high; key->cw16 = (uint8_t)cw16; key->ch16 = (uint8_t)ch16;
  ErMap *m = &D.maps[k];
  m->w = (wide ? 64 : 32) * (cw16 ? 2 : 1);
  m->h = (high ? 64 : 32) * (ch16 ? 2 : 1);
  m->cells = calloc((size_t)m->w * (size_t)m->h, sizeof(ErCell));
  const int screens = (wide ? 2 : 1) * (high ? 2 : 1);
  for (int i = 0; i < 0x400 * screens; i++) decode_word((uint16_t)(base + i));   /* fills this map (and others) */
  D.scene.maps = D.maps;
  D.scene.nmaps = D.nmaps;
  return k;
}

/* does the picture cover a place of w x h whose left top is its origin? */
static int covers(const ErFine *p, int w, int h) { return p && p->x <= 0 && p->y <= 0 && p->x + p->w >= w * p->k && p->y + p->h >= h * p->k; }
static int put_figures(int before, int n) {
  for (int k = 0; k < D.nfig; k++) {
    const VidFigure *f = &D.fig[k];
    if (f->before != before) continue;
    if (f->src) {
      const ErFine *p = er_fine(f->src, D.k);
      if (!p) continue;
      const int top = f->y * D.k + (f->flags & ER_VFLIP ? -p->y - p->h : p->y), h = !f->end || top + p->h <= f->end * D.k ? p->h : f->end * D.k - top;
      if (h < 1) continue;
      /* turned, its pixels mirror each other about the place it stands at */
      D.fspr[D.nfspr++] = (ErFineSprite){.pic = p, .x = f->x * D.k + (f->flags & ER_HFLIP ? -p->x - p->w : p->x), .y = top,
                                         .w = p->w, .h = h, .v = f->flags & ER_VFLIP ? p->h - h : 0, .now = f->stays ? ER_STAYS : 128 + 16 * (uint32_t)f->row, .before = n, .flags = (uint8_t)f->flags,
                                         .depth = (uint8_t)(4 * f->level + 2), .blend = f->row >= 4};
      continue;
    }
    const int h = !f->end || f->y + f->h <= f->end ? f->h : (f->end - f->y) & ~7;   /* whole rows of tiles */
    if (h < 1) continue;
    uint32_t *c = &D.pal[256 * (1 + SKINS + k)];
    if (f->body >= 0 && !f->stays) for (int i = 1; i < 16; i++) c[f->body + i] = D.pal[128 + 16 * f->row + i];
    D.stores[STFIG + k] = (ErTileStore){(uint32_t)(f->w / 8 * (h / 8)), (uint8_t *)(uintptr_t)f->tiles + (f->flags & ER_VFLIP ? f->w * (f->h - h) : 0)};
    D.spr[n++] = (ErSprite){.x = f->x, .y = f->y, .w = f->w, .h = h, .store = (uint16_t)(STFIG + k), .row_stride = (uint32_t)(f->w / 8),
                            .pal = (uint32_t)(256 * (1 + SKINS + k)), .flags = (uint8_t)f->flags, .depth = (uint8_t)(4 * f->level + 2), .blend = f->row >= 4};
  }
  return n;
}
static const uint8_t SIZES[8][2] = {{8, 16}, {8, 32}, {8, 64}, {16, 32}, {16, 64}, {32, 64}, {16, 32}, {16, 32}};
/* the console's limit, of the game's own list: a line takes the first 32 sprites that stand on it; then 34 of their tiles, from the last of these
 * sprites back to the first, each from its left, so that what is missing is of those in front. Tiles beside the picture are not taken */
static void build_cuts(int first) {
  static struct { uint8_t turn, size; int16_t x; } on[ROWS][32];
  uint8_t n[ROWS] = {0};
  for (int i = 0; i < 128; i++) {
    const uint8_t idx = (uint8_t)(first + 2 * i);
    const int y = V.sprite[idx] >> 8, size = SIZES[V.spr_setup >> 5][(V.sprite_hi[idx >> 3] >> ((idx & 7) + 1)) & 1];
    int x = (V.sprite[idx] & 0xff) | ((V.sprite_hi[idx >> 3] >> (idx & 7)) & 1) << 8;
    if (x >= 256) x -= 512;
    if (x + size <= 0) continue;
    for (int r = 0; r < size; r++) {
      const int l = (y + r) & 255;
      if (l < ROWS && n[l] < 32) { on[l][n[l]].turn = (uint8_t)(i + 1); on[l][n[l]].size = (uint8_t)size; on[l][n[l]++].x = (int16_t)x; }
    }
  }
  for (int l = 0; l < ROWS; l++) {
    ErCut *c = &D.cut[l];
    int left = 34, k = n[l];
    *c = (ErCut){.from = 0, .to = k == 32 ? on[l][31].turn : 255, .x = 0};
    while (k-- > 0) {
      const int x = on[l][k].x, a = x < 0 ? -x / 8 : 0, b = x + on[l][k].size > 256 ? (256 - x + 7) / 8 : on[l][k].size / 8;
      if (b - a > left) { c->from = on[l][k].turn; c->x = (int16_t)(x + 8 * (a + left)); break; }
      left -= b - a;
    }
  }
}
static void build_sprites(void)
{
  const uint8_t first = (V.spr_at_hi & 0x80) ? (uint8_t)(V.spr_at_lo & 0xfe) : 0;
  const uint32_t adr1 = (uint32_t)(V.spr_setup & 7) << 13, adr2 = adr1 + ((uint32_t)((V.spr_setup & 0x18) + 8) << 9);
  int n = 0;
  D.nfspr = 0;
  for (int i = 0; i < 128; i++) {
    if (D.nfig) n = put_figures(i, n);
    const uint8_t idx = (uint8_t)(first + 2 * i);
    const int y = V.sprite[idx] >> 8;
    const int size = SIZES[V.spr_setup >> 5][(V.sprite_hi[idx >> 3] >> ((idx & 7) + 1)) & 1];
    int x = (V.sprite[idx] & 0xff) | ((V.sprite_hi[idx >> 3] >> (idx & 7)) & 1) << 8;
    if (x >= 256) x -= 512;
    if (x + size <= 0) continue;
    const uint16_t at = V.sprite[(uint8_t)(idx + 1)];
    const uint32_t objadr = (at & 0x100) ? adr2 : adr1;
    const uint32_t name = at & 0xff, palnum = (at >> 9) & 7, prio = (at >> 12) & 3;
    ErSprite s;
    memset(&s, 0, sizeof s);
    s.x = x; s.y = y; s.w = size; s.h = size;
    s.store = ST4;
    s.tile_row0 = (objadr >> 4) + (name >> 4) * 16;
    s.col0 = name & 15; s.col_wrap = 16; s.row_stride = 16;
    s.pal = 128 + 16 * palnum;
    s.flags = (uint8_t)(((at & 0x4000) ? ER_HFLIP : 0) | ((at & 0x8000) ? ER_VFLIP : 0));
    s.depth = (uint8_t)(4 * prio + 2);
    s.blend = palnum >= 4;
    s.turn = (uint8_t)(i + 1);
    const ErFine *fine = NULL;
    for (int k = 0; k < D.nskin; k++)
      if (D.skin[k].sprites && size == 16 && !(at & 0x100) && name >= (uint32_t)D.skin[k].first && name < (uint32_t)D.skin[k].first + 8) {
        if (D.skin[k].src && covers(fine = er_fine(D.skin[k].src, D.k), 32, 32)) {
          const int q = (int)(name - (uint32_t)D.skin[k].first) / 2;      /* a quarter of it */
          for (int wrap = 0; wrap < (y + size > 256 ? 2 : 1); wrap++)
            D.fspr[D.nfspr++] = (ErFineSprite){.pic = fine, .x = x * D.k, .y = (y - 256 * wrap) * D.k, .w = 16 * D.k, .h = 16 * D.k, .u = (q & 1) * 16 * D.k - fine->x, .v = (q >> 1) * 16 * D.k - fine->y,
                                               .now = ER_STAYS, .before = n, .flags = s.flags, .depth = s.depth, .blend = s.blend, .turn = s.turn};
          break;
        }
        fine = NULL;
        s.store = STOWN;
        s.tile_row0 = (uint32_t)(k * SKIN_TILES); s.col0 = name - (uint32_t)D.skin[k].first; s.col_wrap = 0; s.row_stride = 8;
        s.pal = (uint32_t)(256 * (1 + k));
        break;
      }
    if (fine) continue;
    D.spr[n++] = s;
    if (y + size > 256) { s.y = y - 256; D.spr[n++] = s; }   /* the reference's 8-bit row wraps to the top */
  }
  if (D.nfig) n = put_figures(128, n);
  D.nspr = n;
  D.scene.nsprites = n;
  D.scene.fsprites = D.fspr;
  D.scene.nfsprites = D.nfspr;
  D.scene.cuts = NULL;
  if (opt_i(OPT_sprite_limit)) { build_cuts(first); D.scene.cuts = D.cut; }
  D.spr_dirty = 0;
}

static ErWinMask win_mask(const int layer)
{
  const uint32_t sel = (uint32_t)V.win_sel[0] | (uint32_t)V.win_sel[1] << 8 | (uint32_t)V.win_sel[2] << 16;
  const uint32_t nib = (sel >> (layer * 4)) & 15;
  const uint32_t log = ((uint32_t)V.win_logic[0] | (uint32_t)V.win_logic[1] << 8) >> (layer * 2);
  ErWinMask m;
  m.use = (uint8_t)(((nib >> 1) & 1) | ((nib >> 3) & 1) << 1);
  m.inv = (uint8_t)((nib & 1) | ((nib >> 2) & 1) << 1);
  m.op = (uint8_t)(log & 3);
  return m;
}

static int sign13(int v) { return (int)((int16_t)(uint16_t)(v << 3) >> 3); }

static void capture(int L)
{
  ErLine *ln = &D.lines[L - 1];
  ErLayerLine *ll = &D.ll[(L - 1) * NL];
  memset(ln, 0, sizeof *ln);
  memset(ll, 0, sizeof(ErLayerLine) * NL);
  const int mode = V.mode & 7;
  ln->blank = (V.bright & 0x80) != 0;
  ln->bright = V.bright & 15;
  ln->backdrop = 0;
  ln->nwin = 2;
  ln->win[0].l = V.win_l[0]; ln->win[0].r = V.win_r[0];
  ln->win[1].l = V.win_l[1]; ln->win[1].r = V.win_r[1];
  ln->spr_main = (V.show_main >> 4) & 1; ln->spr_sub = (V.show_sub >> 4) & 1;
  ln->spr_win_main = (V.mask_main >> 4) & 1; ln->spr_win_sub = (V.mask_sub >> 4) & 1;
  ln->spr_win = win_mask(4);
  ln->spr_blend = (V.math_mode >> 4) & 1;
  ln->backdrop_blend = (V.math_mode >> 5) & 1;
  ln->math_sub = (V.math_source >> 1) & 1;
  ln->math_subtract = (V.math_mode >> 7) & 1;
  ln->math_half = (V.math_mode >> 6) & 1;
  ln->math_const = (uint32_t)(V.fixed & 31) | (uint32_t)((V.fixed >> 5) & 31) << 8 |
                   (uint32_t)((V.fixed >> 10) & 31) << 16;
  ln->color_win = win_mask(5);
  ln->clip_region = (V.math_source >> 6) & 3;
  ln->math_off_region = (V.math_source >> 4) & 3;
  
  const int msize = (V.mosaic >> 4) + 1;
  int supported = mode == 1 || mode == 5 || mode == 7;
  if ((V.math_source & 1) || (V.screen & 0x08) || (mode == 7 && (V.screen & 0x40)))
    supported = 0;                                              /* direct colour, pseudo hi-res, EXTBG */
  if (!supported) {                                            /* counted when it can show */
    if (!ln->blank && ln->bright && !D.unsupported++)          /* the game has none; the comparison tools look for this line */
      fprintf(stderr, "yyh: a screen this engine does not draw: mode %d, screen %02X, math %02X, from line %d\n", mode, V.screen, V.math_source, L);
    return;
  }
  for (int i = 0; i < NL; i++) {
    ErLayerLine *L1 = &ll[i];
    L1->on_main = (V.show_main >> i) & 1; L1->on_sub = (V.show_sub >> i) & 1;
    L1->win_main = (V.mask_main >> i) & 1; L1->win_sub = (V.mask_sub >> i) & 1;
    L1->blend = (V.math_mode >> i) & 1;
    L1->win = win_mask(i);
    L1->xscale = 1;
  }
  if (mode == 7) {
    ErLayerLine *L1 = &ll[0];
    L1->kind = ER_LAYER_AFFINE;
    L1->map = 0; L1->store = ST7;
    L1->depth_lo = L1->depth_hi = 5;
    const int mos_on = V.mosaic & 1;
    L1->mosaic = (uint8_t)(mos_on ? msize : 1);
    const int A = V.plane[0], B = V.plane[1], C = V.plane[2], D = V.plane[3];
    const int hS = sign13(V.plane[6]), vS = sign13(V.plane[7]), xC = sign13(V.plane[4]), yC = sign13(V.plane[5]);
    int cH = hS - xC, cV = vS - yC;
    cH = (cH & 0x2000) ? (cH | ~1023) : (cH & 1023);
    cV = (cV & 0x2000) ? (cV | ~1023) : (cV & 1023);
    int y = L;
    if (mos_on) y = L - L % msize;
    const uint32_t ry = (V.plane_setup & 2) ? (uint32_t)(255 - y) : (uint32_t)y;
    const uint32_t sx = ((uint32_t)(A * cH) & ~63u) + (((uint32_t)B * ry) & ~63u) + ((uint32_t)(B * cV) & ~63u) +
                        (uint32_t)xC * 256u;
    const uint32_t sy = ((uint32_t)(C * cH) & ~63u) + (((uint32_t)D * ry) & ~63u) + ((uint32_t)(D * cV) & ~63u) +
                        (uint32_t)yC * 256u;
    const int xf = V.plane_setup & 1;
    L1->u0 = (int32_t)(sx + (xf ? (uint32_t)A * 255u : 0u));
    L1->v0 = (int32_t)(sy + (xf ? (uint32_t)C * 255u : 0u));
    L1->du = xf ? -A : A;
    L1->dv = xf ? -C : C;
    L1->outside = (V.plane_setup & 0x80) ? ((V.plane_setup & 0x40) ? ER_OUT_TILE0 : ER_OUT_CLEAR) : ER_OUT_WRAP;
    for (int i = 1; i < NL; i++) ll[i].kind = ER_LAYER_OFF;
    return;
  }
  /* tiled modes: 1 (BG1/BG2 4 bpp, BG3 2 bpp) and 5 (hi-res: BG1 4 bpp, BG2 2 bpp, 16-wide cells) */
  static const uint8_t bpp1[NL] = {4, 4, 2, 0}, bpp5[NL] = {4, 2, 0, 0};
  static const uint8_t hi1[NL] = {12, 11, 3, 0}, lo1[NL] = {8, 7, 1, 0};
  static const uint8_t hi5[NL] = {12, 8, 0, 0}, lo5[NL] = {4, 1, 0, 0};
  const int hires = mode == 5;
  ln->hires = (uint8_t)hires;
  if (hires) D.any_hires = 1;
  for (int i = 0; i < NL; i++) {
    ErLayerLine *L1 = &ll[i];
    const int bpp = hires ? bpp5[i] : bpp1[i];
    if (!bpp) { L1->kind = ER_LAYER_OFF; continue; }
    L1->kind = ER_LAYER_TILED;
    const int big = (V.mode >> (4 + i)) & 1;
    L1->map = (uint16_t)map_for(V.map[i], hires ? 1 : big, big);
    const uint32_t nib = (uint32_t)(V.tileset[i >> 1] >> ((i & 1) * 4)) & 15;
    if (bpp == 4) { L1->store = ST4; L1->tile_base = nib << 8; L1->pal_stride = 16; }
    else { L1->store = ST2; L1->tile_base = nib << 9; L1->pal_stride = 4; }
    L1->depth_hi = hires ? hi5[i] : hi1[i];
    L1->depth_lo = hires ? lo5[i] : lo1[i];
    if (!hires && i == 2 && (V.mode & 8)) L1->depth_hi = 15;
    L1->scroll_x = V.sx[i] & 0x3ff;
    L1->scroll_y = V.sy[i] & 0x3ff;
    const int mbit = (V.mosaic >> i) & 1;
    const int mos = mbit && msize > 1;
    L1->mosaic = (uint8_t)(mos ? msize : 1);
    if (!hires) {
      L1->src_y = mos ? L - L % msize : L;
    } else {
      int ly = L;
      if (mos) ly -= (ly - V.mosaic_start) % msize;
      if (V.screen & 1) ly = ly * 2 + ((V.even_frame || mbit) ? 0 : 1);
      L1->src_y = ly;
      L1->xscale = 2;
      L1->phase_main = (uint8_t)(mbit ? 0 : 1);
      L1->phase_sub = 0;
    }
  }
}


/* ---- lines ----------------------------------------------------------------------------------------------------------- */
static int fine_frame(void) { return D.k > 1 || D.nfspr || D.scene.nown_fine; }
/* how fine this picture gets: as its content is told before the first line is drawn, once for all of it */
static void detail_set(void) {
  double most = 1;
#define SEEN(s) do { const double q_ = er_source_scale(s); if (q_ > most) most = q_; } while (0)
  for (int i = 0; i < D.nfig; i++) if (D.fig[i].src) SEEN(D.fig[i].src);
  for (int i = 0; i < D.npic; i++) if (D.pic[i].src && D.pic[i].fine) SEEN(D.pic[i].src);
  int tiles = 0;
  for (int i = 0; i < D.nskin; i++) if (D.skin[i].src) { SEEN(D.skin[i].src); tiles |= !D.skin[i].sprites; }
#undef SEEN
  /* drawings of several sizes come and go: the finest one lately in view decides, or each change would make them all anew */
  enum { LATELY = 600 };
  if (most >= D.finest || !D.finest_left) { D.finest = most; D.finest_left = LATELY; } else D.finest_left--;
  D.k = eng_detail_for(most > 1 ? D.finest : 1);
  /* a row of an odd K may turn out twice as wide (a double-density line): they are drawn with room for it */
  while (D.k > 1 && eng_frame_room((size_t)VID_W * (size_t)(D.k & 1 ? 2 * D.k : D.k) * 4 * ROWS * (size_t)D.k)) D.k--;
  D.scene.k = D.k;
  D.scene.nown_fine = 0;
  for (int i = 0; tiles && i < D.nskin; i++) {
    const ErFine *p = D.skin[i].src && !D.skin[i].sprites ? er_fine(D.skin[i].src, D.k) : NULL;
    D.own_fine[i] = covers(p, 64, 16) ? p : NULL;
    if (D.own_fine[i]) D.scene.nown_fine = i + 1;
  }
  D.scene.own_fine = D.own_fine;
  D.scene.own_tiles = SKIN_TILES;
  D.spr_dirty |= most > 1 || D.nfspr;
}
static int no_picture;
void vid_drawing(int on) { no_picture = !on; }
static void draw_to(int L) {    /* draws the decided lines below L */
  if (!D.k) detail_set();
  if (D.spr_dirty) build_sprites();
  if (L > D.cap_line) L = D.cap_line;
  if (L <= D.draw_line) return;
  D.scene.maps = D.maps;
  D.scene.nmaps = D.nmaps;
  D.scene.pictures = D.pic;
  D.scene.npictures = D.npic;
  int fine = fine_frame();
  for (int i = 0; i < D.npic && !fine; i++) fine = D.pic[i].src != NULL;
  if (D.k > 1) er_render_fine(&D.scene, D.draw_line - 1, L - 1, eng_frame()->rgba, (size_t)VID_W * (size_t)(D.k & 1 ? 2 * D.k : D.k) * 4);
  else (fine ? er_render_fine : er_render_lines)(&D.scene, D.draw_line - 1, L - 1, D.frame, 512 * 4);
  D.draw_line = L;
}

void vid_at_line(int line) {
  if (line < 1) line = 1;
  if (line > ROWS + 1) line = ROWS + 1;
  if (no_picture) { D.cap_line = D.draw_line = line > D.cap_line ? line : D.cap_line; return; }
  while (D.cap_line < line) { capture(D.cap_line); D.cap_line++; }
}

static void before_upload(void) { if (D.draw_line < D.cap_line) draw_to(D.cap_line); }

/* ---- settings -------------------------------------------------------------------------------------------------------- */
void vid_brightness(uint8_t v) { V.bright = v; }
void vid_screen_setup(uint8_t v) { V.screen = v; }
void vid_layer_mode(uint8_t v) { V.mode = v; }
void vid_mosaic(uint8_t v) { V.mosaic = v; V.mosaic_start = 0; }
void vid_layer_map(int layer, uint8_t v) { V.map[layer] = v; }
void vid_layer_tiles(int pair, uint8_t v) { V.tileset[pair] = v; }
void vid_plane_part(int i, uint8_t v) {
  const int w = v << 8 | V.plane_part;
  V.plane[i] = (int16_t)(i < 4 ? w : w & 0x1FFF);
  V.plane_part = v;
}
void vid_plane(int i, uint16_t v) { vid_plane_part(i, (uint8_t)v); vid_plane_part(i, (uint8_t)(v >> 8)); }
void vid_scroll_x_part(int layer, uint8_t v) {
  if (layer == 0) vid_plane_part(6, v);              /* layer 0 is the turned plane in its mode */
  V.sx[layer] = (uint16_t)((v << 8 | (V.part & 0xF8) | (V.part_x & 7)) & 0x3FF);
  V.part = V.part_x = v;
}
void vid_scroll_y_part(int layer, uint8_t v) {
  if (layer == 0) vid_plane_part(7, v);
  V.sy[layer] = (uint16_t)((v << 8 | V.part) & 0x3FF);
  V.part = v;
}
void vid_scroll_x(int layer, uint16_t v) { vid_scroll_x_part(layer, (uint8_t)v); vid_scroll_x_part(layer, (uint8_t)(v >> 8)); }
void vid_scroll_y(int layer, uint16_t v) { vid_scroll_y_part(layer, (uint8_t)v); vid_scroll_y_part(layer, (uint8_t)(v >> 8)); }
void vid_plane_setup(uint8_t v) { V.plane_setup = v; }
void vid_window_edge(int edge, uint8_t v) { if (edge & 1) V.win_r[edge >> 1] = v; else V.win_l[edge >> 1] = v; }
void vid_window_layers(int group, uint8_t v) { V.win_sel[group] = v; }
void vid_window_logic(int group, uint8_t v) { V.win_logic[group] = v; }
void vid_show_main(uint8_t v) { V.show_main = v; }
void vid_show_sub(uint8_t v) { V.show_sub = v; }
void vid_mask_main(uint8_t v) { V.mask_main = v; }
void vid_mask_sub(uint8_t v) { V.mask_sub = v; }
void vid_math_source(uint8_t v) { V.math_source = v; }
void vid_math_mode(uint8_t v) { V.math_mode = v; }
void vid_fixed_color(uint8_t v) {
  for (int k = 0; k < 3; k++)
    if (v & (0x20 << k)) V.fixed = (uint16_t)((V.fixed & ~(0x1F << 5 * k)) | (v & 0x1F) << 5 * k);
}

/* ---- colours --------------------------------------------------------------------------------------------------------- */
void vid_color_at(uint8_t i) { V.color_at = i; V.color_second = 0; }
void vid_color_part(uint8_t v) {
  if (!V.color_second) V.color_part = v;
  else {
    before_upload();
    V.color[V.color_at] = (uint16_t)(v << 8 | V.color_part);
    set_pal(V.color_at++);
  }
  V.color_second = !V.color_second;
}

/* ---- sprites -------------------------------------------------------------------------------------------------------- */
void vid_sprite_setup(uint8_t v) { before_upload(); V.spr_setup = v; D.spr_dirty = 1; }
void vid_sprite_at_lo(uint8_t v) {
  before_upload();
  V.spr_at_lo = v; V.spr_at = v; V.spr_high = V.spr_at_hi & 1; V.spr_second = 0; D.spr_dirty = 1;
}
void vid_sprite_at_hi(uint8_t v) {
  before_upload();
  V.spr_at_hi = v; V.spr_high = v & 1; V.spr_at = V.spr_at_lo; V.spr_second = 0; D.spr_dirty = 1;
}
static void sprite_part(uint8_t v) {
  before_upload();
  if (V.spr_high) {
    V.sprite_hi[(V.spr_at & 15) << 1 | V.spr_second] = v;
    if (V.spr_second && ++V.spr_at == 0) V.spr_high = 0;
  } else if (!V.spr_second) V.spr_part = v;
  else {
    V.sprite[V.spr_at++] = (uint16_t)(v << 8 | V.spr_part);
    if (V.spr_at == 0) V.spr_high = 1;
  }
  V.spr_second = !V.spr_second;
  D.spr_dirty = 1;
}
void vid_add_picture(const ErPicture *p) {
  if (D.npic == D.cap_pic) {
    const int n = D.cap_pic ? 2 * D.cap_pic : 64;
    ErPicture *q = realloc(D.pic, (size_t)n * sizeof *q);
    if (!q) return;
    D.pic = q; D.cap_pic = n;
  }
  D.pic[D.npic++] = *p;
}
void vid_add_figure(const VidFigure *f) {
  if (D.nfig == FIGS) return;
  D.fig[D.nfig] = *f;
  if (!f->src && f->pal) memcpy(&D.pal[256 * (1 + SKINS + D.nfig)], f->pal, 256 * sizeof *f->pal);
  D.nfig++;
  D.spr_dirty = 1;
}
int vid_sprite_pixel(uint16_t word, int x, int y) {
  const uint32_t a1 = (uint32_t)(V.spr_setup & 7) << 13, base = word & 0x100 ? a1 + ((uint32_t)((V.spr_setup & 0x18) + 8) << 9) : a1;
  const uint32_t t = (base >> 4) + (((word & 0xF0) + 16 * (uint32_t)(y >> 3)) & 0xF0) + (((word & 15) + (uint32_t)(x >> 3)) & 15);
  return D.pix4[(size_t)(t & 2047) * 64 + (size_t)(y & 7) * 8 + (size_t)(x & 7)];
}
const uint32_t *vid_palette(void) { return D.pal; }

/* ---- skins ------------------------------------------------------------------------------------------------------------- */
static void maps_again(void) { for (int a = 0; a < 0x8000; a++) decode_word((uint16_t)a); }
void vid_skins_clear(void) {
  if (!D.nskin) return;
  before_upload();
  D.nskin = 0;
  D.spr_dirty = 1;
  maps_again();
}
static int own_ready(void) {
  if (D.pixown) return 0;
  D.pixown = calloc(BD_TILE + BD_CELLS, 64);
  if (!D.pixown) return -1;
  D.stores[STOWN] = (ErTileStore){BD_TILE + BD_CELLS, D.pixown};
  return 0;
}
static int skin_new(int w, int h, const uint8_t *index, const uint8_t *rgba, int pitch, const uint32_t *pal, int bits) {
  if (D.nskin == SKINS) return -1;
  if (own_ready()) return -1;
  before_upload();
  const int k = D.nskin;
  uint32_t *c = &D.pal[256 * (1 + k)];
  D.skin[k].src = NULL;
  int n = 1;
  memset(D.pixown + (size_t)k * SKIN_TILES * 64, 0, SKIN_TILES * 64);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      const size_t at = (size_t)(y * pitch + x);
      uint32_t v;
      if (index) { if (!index[at]) continue; v = pal[index[at]]; if (bits == 8) v = v >> 3 & 0x1F1F1F; }
      else { const uint8_t *q = rgba + 4 * at; if (q[3] < 128) continue; v = (uint32_t)(q[0] >> 3) | (uint32_t)(q[1] >> 3) << 8 | (uint32_t)(q[2] >> 3) << 16; }
      int i = 1, best = 1, far = 1 << 30;
      for (; i < n && c[i] != v; i++) {
        const int r = (int)(c[i] & 31) - (int)(v & 31), g = (int)(c[i] >> 8 & 31) - (int)(v >> 8 & 31), b = (int)(c[i] >> 16 & 31) - (int)(v >> 16 & 31);
        if (r * r + g * g + b * b < far) { far = r * r + g * g + b * b; best = i; }
      }
      if (i == n) { if (n < 256) c[n++] = v; else i = best; }
      /* 8 x 2 tiles: a 32 x 32 picture is its four quarters side by side */
      const int X = h == 32 ? (x & 15) + 16 * (x >> 4) + 32 * (y >> 4) : x, Y = h == 32 ? y & 15 : y;
      D.pixown[(size_t)(k * SKIN_TILES + (Y >> 3) * 8 + (X >> 3)) * 64 + (size_t)(Y & 7) * 8 + (size_t)(X & 7)] = (uint8_t)i;
    }
  return D.nskin++;
}
void vid_backdrop_level(int r, int g, int b) {
  if (r == D.bd_level[0] && g == D.bd_level[1] && b == D.bd_level[2]) return;
  before_upload();
  D.bd_level[0] = r; D.bd_level[1] = g; D.bd_level[2] = b;
  for (int i = 0; i < 256 * BD_ROWS; i++) {
    const uint32_t v = D.bd_pal[i];
    D.pal[BD_PAL + i] = ((v & 31) * (uint32_t)r >> 8) | ((v >> 8 & 31) * (uint32_t)g >> 8) << 8 | ((v >> 16 & 31) * (uint32_t)b >> 8) << 16;
  }
}
void vid_backdrop(int map, const uint16_t *words, const uint32_t *rgb) {
  if (!rgb && !D.bd_on) return;
  if (rgb && own_ready()) return;
  before_upload();
  D.bd_on = rgb != NULL;
  D.bd_map = map;
  if (rgb) {
    memcpy(D.bd_word, words, sizeof D.bd_word);
    for (int row = 0; row < BD_ROWS; row++) {             /* 255 colours for every 8 lines */
      uint32_t *c = D.bd_pal + 256 * row;
      int n = 1;
      for (int i = 0; i < 8 * 256; i++) {
        const int y = i >> 8, x = i & 255;
        const uint32_t v = rgb[(8 * row + y) * 256 + x] >> 3 & 0x1F1F1F;
        int k = 1, best = 1, far = 1 << 30;
        for (; k < n && c[k] != v; k++) {
          const int r = (int)(c[k] & 31) - (int)(v & 31), g = (int)(c[k] >> 8 & 31) - (int)(v >> 8 & 31), b = (int)(c[k] >> 16) - (int)(v >> 16);
          if (r * r + g * g + b * b < far) { far = r * r + g * g + b * b; best = k; }
        }
        if (k == n) { if (n < 256) c[n++] = v; else k = best; }
        D.pixown[(size_t)(BD_TILE + row * 32 + (x >> 3)) * 64 + (size_t)y * 8 + (size_t)(x & 7)] = (uint8_t)k;
      }
    }
    D.bd_level[0] = -1;
    vid_backdrop_level(256, 256, 256);
  }
  maps_again();
}
void vid_skin_sprites(int name, const uint8_t *index, const uint8_t *rgba, int pitch, const uint32_t *pal, int bits) {
  const int k = skin_new(32, 32, index, rgba, pitch, pal, bits);
  if (k < 0) return;
  D.skin[k].sprites = 1; D.skin[k].map = -1; D.skin[k].first = name;
  D.spr_dirty = 1;
}
static int skin_small(ErSource *src, int w, int h) {       /* at the game's own resolution, for frames of that */
  const ErFine *p = er_fine(src, 1);
  uint8_t *q = covers(p, w, h) ? malloc((size_t)(w * h) * 4) : NULL;
  if (!q) return -1;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      const ErTexel *t = &p->px[(size_t)(y - p->y) * (size_t)p->w + (size_t)(x - p->x)];
      memcpy(q + 4 * (y * w + x), t->c, 4);                /* c and a */
    }
  const int k = skin_new(w, h, NULL, q, w, NULL, 8);
  free(q);
  if (k >= 0) D.skin[k].src = src;
  return k;
}
void vid_skin_sprites_fine(int name, ErSource *src) {
  const int k = skin_small(src, 32, 32);
  if (k < 0) return;
  D.skin[k].sprites = 1; D.skin[k].map = -1; D.skin[k].first = name;
  D.spr_dirty = 1;
}
void vid_skin_tiles_fine(int map, int tile, ErSource *src) {
  const int k = skin_small(src, 64, 16);
  if (k < 0) return;
  D.skin[k].sprites = 0; D.skin[k].map = map & 0x7C00; D.skin[k].first = tile;
  maps_again();
}
void vid_skin_tiles(int map, int tile, const uint8_t *index, const uint8_t *rgba, int pitch, const uint32_t *pal, int bits) {
  const int k = skin_new(64, 16, index, rgba, pitch, pal, bits);
  if (k < 0) return;
  D.skin[k].sprites = 0; D.skin[k].map = map & 0x7C00; D.skin[k].first = tile;
  maps_again();
}

/* ---- tile memory ---------------------------------------------------------------------------------------------------- */
static uint16_t tile_word(void) {                    /* the place in the order the upload asked for */
  const uint16_t a = V.tile_at;
  uint16_t w = a;
  switch (V.tile_order) {
    case 1: w = (uint16_t)((a & 0xFF00) | ((a & 0xE0) >> 5) | ((a & 0x1F) << 3)); break;
    case 2: w = (uint16_t)((a & 0xFE00) | ((a & 0x1C0) >> 6) | ((a & 0x3F) << 3)); break;
    case 3: w = (uint16_t)((a & 0xFC00) | ((a & 0x380) >> 7) | ((a & 0x7F) << 3)); break;
    default: break;
  }
  return w & 0x7FFF;
}
void vid_tile_step(uint8_t v) {
  V.tile_step = (v & 3) == 0 ? 1 : (v & 3) == 1 ? 32 : 128;
  V.tile_order = (v & 0xC) >> 2;
  V.tile_step_hi = v >> 7;
}
void vid_tile_at_lo(uint8_t v) { V.tile_at = (uint16_t)((V.tile_at & 0xFF00) | v); V.tile_read = V.tile[tile_word()]; }
void vid_tile_at_hi(uint8_t v) { V.tile_at = (uint16_t)((V.tile_at & 0x00FF) | v << 8); V.tile_read = V.tile[tile_word()]; }
static void put(int hi, uint8_t v) {
  before_upload();
  const uint16_t a = tile_word();
  const uint16_t w = hi ? (uint16_t)((V.tile[a] & 0x00FF) | v << 8) : (uint16_t)((V.tile[a] & 0xFF00) | v);
  if (w != V.tile[a]) { V.tile[a] = w; decode_word(a); }
  if (hi == V.tile_step_hi) V.tile_at = (uint16_t)(V.tile_at + V.tile_step);
}
void vid_put_lo(uint8_t v) { put(0, v); }
void vid_put_hi(uint8_t v) { put(1, v); }
static uint8_t get(int hi) {
  const uint16_t w = V.tile_read;
  if (hi == V.tile_step_hi) { V.tile_read = V.tile[tile_word()]; V.tile_at = (uint16_t)(V.tile_at + V.tile_step); }
  return hi ? (uint8_t)(w >> 8) : (uint8_t)w;
}
uint8_t vid_get_lo(void) { return get(0); }
uint8_t vid_get_hi(void) { return get(1); }

/* ---- a setting by name ----------------------------------------------------------------------------------------------- */
void vid_set(VidSetting s, uint8_t v) {
  switch (s) {
    case SET_BRIGHTNESS: vid_brightness(v); break;
    case SET_SPRITE_SETUP: vid_sprite_setup(v); break;
    case SET_SPRITE_AT_LO: vid_sprite_at_lo(v); break;
    case SET_SPRITE_AT_HI: vid_sprite_at_hi(v); break;
    case SET_SPRITES: sprite_part(v); break;
    case SET_LAYER_MODE: vid_layer_mode(v); break;
    case SET_MOSAIC: vid_mosaic(v); break;
    case SET_MAP0: case SET_MAP1: case SET_MAP2: case SET_MAP3: vid_layer_map((int)(s - SET_MAP0), v); break;
    case SET_TILESET01: case SET_TILESET23: vid_layer_tiles((int)(s - SET_TILESET01), v); break;
    case SET_SCROLL_X0: case SET_SCROLL_X1: case SET_SCROLL_X2: case SET_SCROLL_X3:
      vid_scroll_x_part((int)(s - SET_SCROLL_X0) / 2, v); break;
    case SET_SCROLL_Y0: case SET_SCROLL_Y1: case SET_SCROLL_Y2: case SET_SCROLL_Y3:
      vid_scroll_y_part((int)(s - SET_SCROLL_Y0) / 2, v); break;
    case SET_TILE_STEP: vid_tile_step(v); break;
    case SET_TILE_AT_LO: vid_tile_at_lo(v); break;
    case SET_TILE_AT_HI: vid_tile_at_hi(v); break;
    case SET_TILES: vid_put_lo(v); break;
    case SET_TILES_HIGH: vid_put_hi(v); break;
    case SET_PLANE_SETUP: vid_plane_setup(v); break;
    case SET_PLANE_A: case SET_PLANE_B: case SET_PLANE_C: case SET_PLANE_D: case SET_PLANE_X: case SET_PLANE_Y:
      vid_plane_part((int)(s - SET_PLANE_A), v); break;
    case SET_COLOR_AT: vid_color_at(v); break;
    case SET_PALETTE: vid_color_part(v); break;
    case SET_WINDOWS01: case SET_WINDOWS23: case SET_WINDOWS_SPRITES: vid_window_layers((int)(s - SET_WINDOWS01), v); break;
    case SET_WINDOW0: case SET_WINDOW0_RIGHT: case SET_WINDOW1: case SET_WINDOW1_RIGHT:
      vid_window_edge((int)(s - SET_WINDOW0), v); break;
    case SET_WINDOW_LOGIC: case SET_WINDOW_LOGIC_SPRITES: vid_window_logic((int)(s - SET_WINDOW_LOGIC), v); break;
    case SET_SHOW_MAIN: vid_show_main(v); break;
    case SET_SHOW_SUB: vid_show_sub(v); break;
    case SET_MASK_MAIN: vid_mask_main(v); break;
    case SET_MASK_SUB: vid_mask_sub(v); break;
    case SET_MATH_SOURCE: vid_math_source(v); break;
    case SET_MATH_MODE: vid_math_mode(v); break;
    case SET_FIXED_COLOR: vid_fixed_color(v); break;
    case SET_SCREEN: vid_screen_setup(v); break;
    case SET_NONE: case SET_COUNT: break;
  }
}
static VidSetting code_of(uint16_t code) { return code < sizeof VID_CODE ? (VidSetting)VID_CODE[code] : SET_NONE; }
void vid_setting(uint16_t code, uint8_t v) { vid_set(code_of(code), v); }

/* ---- transfer slots -------------------------------------------------------------------------------------------------- */
static const uint8_t UNIT_N[5] = {1, 2, 2, 4, 4};
static const uint8_t UNIT_AT[5][4] = {{0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1}, {0, 1, 2, 3}};
void slot_feed(int n, VidSetting feed) { V.slot[n].feed = (uint8_t)feed; }
void slot_unit(int n, int unit, int how) { V.slot[n].unit = (uint8_t)unit; V.slot[n].how = (uint8_t)how; }
void slot_setup(int n, VidSetting feed, int unit, int how) { slot_feed(n, feed); slot_unit(n, unit, how); }
void slot_unit_code(int n, uint8_t code) {
  static const uint8_t UNIT[8] = {UNIT_ONE, UNIT_PAIR, UNIT_ONE_TWICE, UNIT_PAIR_TWICE, UNIT_FOUR, UNIT_PAIR, UNIT_ONE_TWICE,
                                  UNIT_PAIR_TWICE};
  slot_unit(n, UNIT[code & 7], (code & 0x08 ? SLOT_FILL : 0) | (code & 0x10 ? SLOT_BACKWARD : 0) | (code & 0x40 ? SLOT_INDIRECT : 0));
}
void slot_feed_code(int n, uint8_t code) { slot_feed(n, code_of(code)); }
void slot_code(int n, uint16_t code) { slot_unit_code(n, (uint8_t)code); slot_feed_code(n, (uint8_t)(code >> 8)); }
void slot_address(int n, uint16_t a) { V.slot[n].addr = a; }
void slot_bank(int n, uint8_t bank) { V.slot[n].bank = bank; }
void slot_data_bank(int n, uint8_t bank) { V.slot[n].data_bank = bank; }
void slot_size(int n, uint16_t bytes) { V.slot[n].size = bytes; }

void vid_transfer(uint8_t slots) {
  uint32_t clocks = 0;
  if (upload_starts) {
    for (int k = 0; k < VID_SLOTS; k++) if (slots >> k & 1) clocks += 8 + 8 * (V.slot[k].size ? V.slot[k].size : 0x10000u);
    if (clocks) upload_starts(clocks);
    clocks = 0;
  }
  for (int k = 0; k < VID_SLOTS; k++) {
    if (!(slots >> k & 1)) continue;
    Slot *s = &V.slot[k];
    const uint32_t n = s->size ? s->size : 0x10000u, bank = (uint32_t)s->bank << 16;
    const int step = s->how & SLOT_FILL ? 0 : s->how & SLOT_BACKWARD ? -1 : 1;
    const uint8_t *at = UNIT_AT[s->unit];
    uint16_t a = s->addr;
    clocks += 8;
    if (vid_on_sprites && s->feed == SET_SPRITES) {
      before_upload();
      D.npic = D.nfig = 0;
      if (!(s->how & SLOT_FILL)) vid_on_sprites();
    }
    for (uint32_t i = 0; i < n; i++) {
      if (upload_starts) upload_at(clocks += 8);
      vid_set((VidSetting)(s->feed + at[i & 3]), D.read(bank | a));
      a = (uint16_t)(a + step);
    }
    s->addr = a;
    s->size = 0;
  }
}

/* per-line tables: entries of a line count (+$80: a new value every line) and the value, or where the values are */
void vid_line_effects(uint8_t slots) {
  if (upload_starts) line_new = (uint8_t)((line_new | (slots & ~V.line_slots)) & slots);
  V.line_slots = slots;
}
static int row_next(int k) {                        /* how long it takes */
  Slot *s = &V.slot[k];
  const uint8_t bit = (uint8_t)(1u << k);
  const uint32_t bank = (uint32_t)s->bank << 16;
  if (s->count & 0x7F) return 0;
  s->count = D.read(bank | s->row++);
  if (!s->count) { V.line_done |= bit; V.line_next &= (uint8_t)~bit; return 0; }
  V.line_next |= bit;
  if (!(s->how & SLOT_INDIRECT)) return 0;
  s->size = D.read(bank | s->row++);
  s->size = (uint16_t)(s->size | D.read(bank | s->row++) << 8);
  return 16;
}
static int row_open(int k) { V.slot[k].row = V.slot[k].addr; V.slot[k].count = 0; return 8 + row_next(k); }
static int lines_open(void) {
  int clocks = 0;
  V.line_done = 0;
  V.line_next = 0xFF;
  for (int k = 0; k < VID_SLOTS; k++)
    if (V.line_slots >> k & 1) clocks += row_open(k);
  V.line_open = 1;
  line_new = 0;
  return clocks ? clocks + 18 : 0;
}
static int run_line(void) {
  int clocks = 0;
  const uint8_t opens = line_new & V.line_slots;
  line_new = 0;
  for (int k = 0; k < VID_SLOTS; k++) {
    if (!(V.line_slots & ~V.line_done & ~opens & V.line_next & 1u << k)) continue;
    Slot *s = &V.slot[k];
    uint16_t *at = s->how & SLOT_INDIRECT ? &s->size : &s->row;
    const uint32_t bank = (uint32_t)(s->how & SLOT_INDIRECT ? s->data_bank : s->bank) << 16;
    for (int i = 0; i < UNIT_N[s->unit]; i++) vid_set((VidSetting)(s->feed + UNIT_AT[s->unit][i]), D.read(bank | (*at)++));
    clocks += 8 * UNIT_N[s->unit];
  }
  for (int k = 0; k < VID_SLOTS; k++) {
    if (opens >> k & 1) { V.line_done &= (uint8_t)~(1u << k); clocks += row_open(k); continue; }
    if (!(V.line_slots & ~V.line_done & 1u << k)) continue;
    Slot *s = &V.slot[k];
    s->count--;
    if (s->count & 0x80) V.line_next |= (uint8_t)(1u << k);
    else V.line_next &= (uint8_t)~(1u << k);
    clocks += 8 + row_next(k);
  }
  return clocks ? clocks + 18 : 0;
}
void vid_run_lines(int upto) {
  if (upto > ROWS + 1) upto = ROWS + 1;
  if (V.line_at >= upto) return;
  if (!V.line_open) lines_open();
  if (!V.line_slots) { V.line_at = (int16_t)upto; return; }
  for (; V.line_at < upto; V.line_at++) {
    vid_at_line(V.line_at + 1);
    run_line();
  }
}

int vid_next_point(void) { return !V.line_slots || V.line_at > ROWS ? -1 : V.line_open ? 1 + V.line_at : 0; }
int vid_run_point(void) {
  if (!V.line_open) return lines_open();
  vid_at_line(V.line_at + 1);
  V.line_at++;
  return run_line();
}
void vid_on_clock(void (*starts)(uint32_t clocks), void (*at)(uint32_t clocks)) { upload_starts = starts; upload_at = at; line_new = 0; }

/* ---- the frame ------------------------------------------------------------------------------------------------------ */
static void field_open(void) {
  D.cap_line = D.draw_line = 1;
  D.any_hires = 0;
  D.k = 0;
  V.line_at = V.line_open = 0;
  V.even_frame = !V.even_frame;
  V.mosaic_start = 1;
}

void vid_frame_end(void) {
  vid_run_lines(ROWS + 1);
  vid_at_line(ROWS + 1);
  if (no_picture) { D.npic = D.nfig = 0; D.spr_dirty = 1; field_open(); return; }
  draw_to(ROWS + 1);
  EngFrame *fr = eng_frame();
  if (D.k > 1) {                                        /* drawn where it is shown */
    const size_t room = (size_t)VID_W * (size_t)(D.k & 1 ? 2 * D.k : D.k) * 4;
    fr->w = VID_W * D.k;
    if ((D.k & 1) && D.any_hires) { er_double_lines(&D.scene, 0, ROWS, fr->rgba, room); fr->w *= 2; }
    for (size_t y = 1, pitch = (size_t)fr->w * 4; pitch < room && y < (size_t)(ROWS * D.k); y++) memmove(fr->rgba + y * pitch, fr->rgba + y * room, pitch);
  } else {
    const int w = D.any_hires ? 512 : 256;
    if (D.any_hires) er_double_lines(&D.scene, 0, ROWS, D.frame, 512 * 4);
    for (int y = 0; y < ROWS; y++) memcpy(fr->rgba + (size_t)y * (size_t)w * 4, D.frame + (size_t)y * 512 * 4, (size_t)w * 4);
    fr->w = w;
  }
  fr->h = ROWS * D.k;
  eng_frame_done();
  if (D.nfspr) D.spr_dirty = 1;                         /* their pictures are gone with the frame */
  if (!vid_on_sprites) D.npic = D.nfig = 0;             /* else they stay as long as the sprites they go with */
  field_open();
}

const ErScene *vid_scene(void) { return &D.scene; }

static void remake(void) {                           /* everything made from V */
  for (int k = 1; k < D.nmaps; k++) { free(D.maps[k].cells); D.maps[k].cells = NULL; }
  D.nmaps = 1;
  for (int i = 0; i < 256; i++) set_pal(i);
  for (int i = 0; i < 0x8000; i++) decode_word((uint16_t)i);
  D.spr_dirty = 1;
  D.cap_line = D.draw_line = 1;
  D.any_hires = D.k = 0;
}
size_t vid_state_size(void) { return sizeof V; }
void vid_state_save(void *to) { memcpy(to, &V, sizeof V); }
void vid_memory(const uint16_t **tile, const uint16_t **color, const uint16_t **sprite, const uint8_t **sprite_hi) {
  *tile = V.tile; *color = V.color; *sprite = V.sprite; *sprite_hi = V.sprite_hi;
}
static const char *state_why = "";
const char *vid_state_why(void) { return state_why; }
int vid_state_check(const void *from, size_t n) {         /* what is used as a place or a count; every other value is one the game may set */
  if (n != sizeof V) { state_why = "it has another size"; return -1; }
  int16_t line;
  int bad = 0;
  memcpy(&line, (const char *)from + ((const char *)&V.line_at - (const char *)&V), 2);
  bad |= line < 0 || line > ROWS + 1;
  for (int k = 0; k < VID_SLOTS; k++) {
    Slot s;
    memcpy(&s, (const char *)from + ((const char *)&V.slot[k] - (const char *)&V), sizeof s);
    bad |= s.unit >= sizeof UNIT_N / sizeof *UNIT_N;
  }
  state_why = "its values make no sense";
  return bad ? -1 : 0;
}
int vid_pictures(const ErPicture **p, const VidFigure **f, int *nf) { *p = D.pic; *f = D.fig; *nf = D.nfig; return D.npic; }
int vid_holds(const void *p) {                         /* fine sprites are read only as built: while marked to be built anew, none */
  for (int i = 0; i < D.npic; i++) if (D.pic[i].rgba == p || D.pic[i].index == p || D.pic[i].src == p) return 1;
  for (int i = 0; i < D.nfig; i++) if (D.fig[i].tiles == p || D.fig[i].src == p) return 1;
  for (int i = 0; i < D.nfspr && !D.spr_dirty; i++) if (D.fspr[i].pic == p) return 1;
  for (int i = 0; i < D.nskin; i++) if (D.skin[i].src == p) return 1;
  for (int i = 0; i < D.scene.nown_fine; i++) if (D.own_fine[i] == p) return 1;   /* the skins' fine tiles, as made for this frame */
  return 0;
}
void vid_pictures_drop(void) { if (vid_on_sprites) { D.npic = D.nfig = 0; D.spr_dirty = 1; } }
void vid_state_load(const void *from, size_t n) { memcpy(&V, from, n); vid_pictures_drop(); remake(); }
static struct { int cap_line, draw_line, any_hires, k; } looking;
void vid_look_begin(void *keep) {                    /* the lines so far are drawn, from what they were made of */
  before_upload();
  vid_state_save(keep);
  looking.cap_line = D.cap_line; looking.draw_line = D.draw_line; looking.any_hires = D.any_hires; looking.k = D.k;
}
void vid_look_end(const void *keep) {
  memcpy(&V, keep, sizeof V);
  remake();
  D.cap_line = looking.cap_line; D.draw_line = looking.draw_line; D.any_hires = looking.any_hires; D.k = looking.k;
}

int vid_init(uint8_t (*read)(uint32_t addr)) {
  memset(&V, 0, sizeof V);
  V.tile_step = 1;
  if (!D.ready) {
    D.pix2 = calloc(4096, 64);
    D.pix4 = calloc(2048, 64);
    D.pix7 = calloc(256, 64);
    D.frame = calloc(512 * ROWS, 4);
    D.spr = calloc(SPR_MAX, sizeof(ErSprite));
    D.maps[0].w = D.maps[0].h = 128;
    D.maps[0].cells = calloc(128 * 128, sizeof(ErCell));
    if (!D.pix2 || !D.pix4 || !D.pix7 || !D.frame || !D.spr || !D.maps[0].cells) return -1;
    if (eng_frame_room(512 * ROWS * 4)) return -1;
    D.nmaps = 1;
    D.stores[ST2] = (ErTileStore){4096, D.pix2};
    D.stores[ST4] = (ErTileStore){2048, D.pix4};
    D.stores[ST7] = (ErTileStore){256, D.pix7};
    ErScene *s = &D.scene;
    s->width = VID_W; s->height = ROWS; s->chan_bits = 5;
    s->npal = sizeof D.pal / sizeof *D.pal; s->pal = D.pal;
    s->nstores = STORES; s->stores = D.stores;
    s->maps = D.maps; s->sprites = D.spr;
    s->nlayers = NL; s->lines = D.lines; s->layer_lines = D.ll;
    D.ready = 1;
  }
  D.read = read;
  D.npic = D.nfig = 0;
  remake();
  V.even_frame = 0;
  field_open();
  return 0;
}
