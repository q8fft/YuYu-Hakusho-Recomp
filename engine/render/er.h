/* er.h - the engine's native compositor. It draws engine data, not console data: decoded tiles
 * (8x8 indexed pixels) in tile stores of any size, tile maps of any size, one palette of any size, a sprite list of
 * any length, any number of layers with per-line parameters (tiled or affine), windows with logic, colour math (add /
 * subtract / half against a second composite or a constant), mosaic, brightness, an output width that is a parameter,
 * and a double-density line path (hi-res columns, interlaced fields). No console formats or register numbers here:
 * the video unit (engine/video) turns the original game's register writes into this data. Holds no game data.
 *
 * Pixel model (per output line y, per output column x):
 *  - Two composites, main and sub. Each starts as the backdrop (depth 0, colour line.backdrop). The sprite layer is
 *    drawn, then every layer in index order; a pixel replaces the composite's pixel when its depth is greater
 *    (strictly), so on equal depth the earlier drawn wins. A layer or the sprite layer is drawn on a composite when it
 *    is on there and, if it is windowed there, x is outside its window region.
 *  - Sprites: among the sprites covering (x, y) with an opaque pixel, the first in list order wins; its depth and
 *    colour then compete with the layers.
 *  - Tiled layer: xs = x - x % mosaic; lx = (xs + scroll_x) * xscale + phase(main|sub); ly = src_y + scroll_y; both
 *    taken modulo the map's pixel size; cell = map[ly/8][lx/8]; texel (lx%8, ly%8) with the cell's flips; tile id =
 *    (tile_base + cell.tile) mod store size; pixel 0 is transparent; colour = pal_base + cell.pal * pal_stride +
 *    pixel; depth = cell.prio ? depth_hi : depth_lo. A cell with ER_OWN takes its pixels from the last tile
 *    store (tile id as it is) and its colours from 16 * cell.pal + pixel: content of the engine's own in a map of the
 *    original.
 *  - Affine layer: xs as above; u = u0 + xs * du, v = v0 + xs * dv (1/256 texel units); texel (u >> 8, v >> 8) over
 *    the map's pixel plane; outside the plane: ER_OUT_WRAP wraps, ER_OUT_CLEAR is transparent, ER_OUT_TILE0 uses
 *    tile 0 of the store (texel taken modulo 8); colour = pal_base + pixel; depth = depth_lo.
 *  - Windows: up to ER_MAX_WIN spans per line, [l, r] inclusive (empty when l > r). A mask selects windows (use),
 *    inverts some (inv) and combines the selected ones with op (OR, AND, XOR, XNOR); no window selected = outside.
 *  - Colour math on main pixels whose source has blend on (sprites: the line's sprite blend AND the sprite's own):
 *    the colour window region decides clip (main colour to black: never / outside / inside / always) and math off
 *    (never / outside / inside / always). Operand: the sub composite's pixel, or the constant where the sub
 *    composite shows its backdrop or when math_sub is 0. add or subtract per channel; half (>> 1) applies when the
 *    operand is a sub pixel or the constant without math_sub, and the main colour was not clipped; clamp to
 *    [0, channel max]. Then brightness: v = (2 * c * bright + 15) / 30 at channel scale (bright 0..15), expanded to
 *    8 bits (5-bit channels: v << 3 | v >> 2).
 *  - Double-density line (line.hires): the output line has 2 * width columns; column 2x shows the sub composite's
 *    colour at x (brightness only), column 2x + 1 the main result at x. A frame with any such line has every other
 *    line doubled (each column written twice).
 *  - Pictures (content the original data cannot hold: any size, any number of colours, turned, scaled, see-through):
 *    after the steps above, in list order, each over what is there. For the output pixel (x, y) inside the picture's
 *    clip box: d = (x * 256 + 128 - cx, y * 256 + 128 - cy); image point (1/65536) = origin * 256 + (m * d) >> 8;
 *    floor of it is the image pixel. Its colour at the line's brightness is mixed, added, subtracted or multiplied with
 *    weight alpha / 255 (times its own alpha). With `windowed` the sprites' window of the line hides it.
 *  - Blank line: black.
 *
 * A finer frame (er_render_fine, scene.k = K): K x K pixels stand for each one above. What has the game's own resolution is
 * worked out once and repeated. Fine sprites (ErFineSprite) and fine pictures (ErPicture.src) are read at every pixel:
 *  - A fine sprite stands in the sprite list in front of sprite `before`. Opaque, it wins there as any sprite does, and
 *    depth, windows, colour math and brightness are then those of the base pixel it lies in. A pixel of alpha a is a / 255 of
 *    the picture with it opaque and the rest of the picture without it.
 *  - Its colours are levels x 256 (fine.h); whole levels give bit for bit what a sprite of the game with that colour gives. A pixel
 *    that belongs to one of the 15 colours is moved by what the scene's palette has there now less what it was at rest.
 *  - Cells with ER_OWN whose picture is fine show it in the layer's place, at the cell's depth.
 *  - A pixel column of a double-density line is the sub composite's in its left half, the main result in its right half; with
 *    an odd K such a frame has 2 K columns for each base column.
 */
#ifndef ER_H
#define ER_H
#include <stddef.h>
#include <stdint.h>
#include "fine.h"

#define ER_MAX_WIN 8

enum { ER_HFLIP = 1, ER_VFLIP = 2, ER_PRIO = 4, ER_OWN = 8 };   /* ER_OWN: see the tiled layer */
enum { ER_OP_OR = 0, ER_OP_AND = 1, ER_OP_XOR = 2, ER_OP_XNOR = 3 };
enum { ER_REGION_NEVER = 0, ER_REGION_OUTSIDE = 1, ER_REGION_INSIDE = 2, ER_REGION_ALWAYS = 3 };
enum { ER_LAYER_OFF = 0, ER_LAYER_TILED = 1, ER_LAYER_AFFINE = 2 };
enum { ER_OUT_WRAP = 0, ER_OUT_CLEAR = 1, ER_OUT_TILE0 = 2 };

typedef struct { uint32_t count; uint8_t *pix; } ErTileStore;          /* count tiles of 64 bytes, row-major */
typedef struct { uint32_t tile; uint16_t pal; uint8_t flags, pad; } ErCell;
typedef struct { int w, h; ErCell *cells; } ErMap;                         /* w x h cells of 8x8 pixels */
typedef struct { int16_t l, r; } ErWin;
typedef struct { uint8_t use, inv, op; } ErWinMask;

typedef struct {
  int32_t x, y;                 /* top-left on the output, in base columns and lines */
  int32_t w, h;                 /* pixels, multiples of 8 */
  uint16_t store;
  uint32_t tile_row0;           /* tile of cell (0, 0) without the column part */
  uint32_t col0, col_wrap;      /* cell column c uses (col0 + c) mod col_wrap (0: no wrap) */
  uint32_t row_stride;          /* tiles per cell row */
  uint32_t pal;                 /* colour = pal + pixel */
  uint8_t flags;                /* ER_HFLIP | ER_VFLIP */
  uint8_t depth;
  uint8_t blend;                /* may take part in colour math */
  uint8_t turn;                 /* its place in the list the cuts are for, from 1; 0: no cut is for it */
} ErSprite;

typedef struct {               /* a sprite of any resolution; places in pixels of the finer frame (1/K) */
  const ErFine *pic;
  int32_t x, y, w, h;           /* left top on the output, and how much of the picture */
  int32_t u, v;                 /* ... from this pixel of it on */
  uint32_t now;                 /* where its 16 colours stand in the scene's palette; ER_STAYS: they do not change */
  int before;                   /* the sprite of the list it stands in front of; nsprites: behind all */
  uint8_t flags, depth, blend, turn;
} ErFineSprite;
#define ER_STAYS 0xFFFFFFFFu

typedef struct {               /* a line shows the turns from .. to, and of the first one only what stands left of column x */
  uint8_t from, to;
  int16_t x;
} ErCut;

enum { ER_MIX = 0, ER_ADD = 1, ER_SUB = 2, ER_MUL = 3 };
typedef struct {
  int w, h;
  const uint8_t *index;         /* w * h colour numbers into pal (0: transparent), or NULL: rgba */
  const uint8_t *rgba;          /* w * h * 4 */
  const uint32_t *pal;          /* r | g << 8 | b << 16 */
  uint8_t pal_bits;             /* 5: the scene's channel depth; 8 */
  uint8_t mode, alpha, windowed;
  uint8_t tint[3], tint_by;     /* its colours moved towards tint by tint_by / 255 */
  int32_t cx, cy;               /* where the origin lands, 1/256 output pixel */
  int32_t ox, oy;               /* the origin in the image, 1/256 pixel */
  int64_t m[4];                 /* output offset -> image offset, 1/65536: u = m0 dx + m1 dy, v = m2 dx + m3 dy */
  int16_t x0, y0, x1, y1;       /* clip box on the output, x1 and y1 outside */
  ErSource *src;                /* a picture with a size of its own: drawn by er_render_fine only; pal are then the 16 colours as
                                   they are now (5 bits; NULL: at rest), index and rgba what is read when src is not smooth */
  uint8_t fine;                 /* it has more pixels than the game: read at every pixel of the finer frame */
} ErPicture;

typedef struct {               /* one layer on one line */
  uint8_t kind;                 /* ER_LAYER_* */
  uint8_t on_main, on_sub, win_main, win_sub, blend;
  uint8_t depth_lo, depth_hi;
  uint8_t mosaic;               /* horizontal block width, 0/1 = off */
  uint8_t xscale, phase_main, phase_sub;   /* tiled: layer x per output column, and the start offset per composite */
  uint8_t outside;              /* affine: ER_OUT_* */
  uint16_t map, store;
  uint32_t tile_base, pal_base, pal_stride;
  int32_t scroll_x, scroll_y, src_y;
  int32_t u0, v0, du, dv;       /* affine */
  ErWinMask win;
} ErLayerLine;

typedef struct {               /* everything else on one line */
  uint8_t blank, bright, hires;
  uint8_t spr_main, spr_sub, spr_win_main, spr_win_sub, spr_blend;
  uint8_t backdrop_blend;
  uint8_t math_sub, math_subtract, math_half;
  uint8_t clip_region, math_off_region;    /* ER_REGION_*, against the colour window mask */
  uint8_t nwin;
  uint32_t backdrop;            /* colour index */
  uint32_t math_const;          /* channels: r | g << 8 | b << 16 */
  ErWinMask spr_win, color_win;
  ErWin win[ER_MAX_WIN];
} ErLine;

typedef struct {
  int width, height;            /* output size in base columns (256 for original content) and lines */
  int chan_bits;                /* palette channel depth: 5 or 8 */
  uint32_t npal;
  const uint32_t *pal;          /* r | g << 8 | b << 16, each 0 .. (1 << chan_bits) - 1 */
  int nstores, nmaps, nsprites, nlayers;
  const ErTileStore *stores;
  const ErMap *maps;
  const ErSprite *sprites;
  const ErCut *cuts;            /* height entries; NULL: every sprite is drawn whole */
  const ErLine *lines;          /* height entries */
  const ErLayerLine *layer_lines;   /* height * nlayers entries: line y, layer i at [y * nlayers + i] */
  const ErPicture *pictures;
  int npictures;
  /* a finer frame */
  int k;                        /* pixels for one, 0 and 1: as it is */
  const ErFineSprite *fsprites; /* in list order */
  int nfsprites;
  const ErFine *const *own_fine;   /* the fine pictures of the last store's tiles, own_tiles of them each, 8 a row; NULL: none */
  int nown_fine, own_tiles;
} ErScene;

/* Draws lines [y0, y1) into rgba (R, G, B, A=255 per pixel; line y at rgba + y * pitch). A hi-res line writes
 * 2 * width pixels, any other line width pixels. */
void er_render_lines(const ErScene *s, int y0, int y1, uint8_t *rgba, size_t pitch);
/* Doubles the columns of the lines in [y0, y1) that are not hi-res (after a frame turned out to have hi-res lines). */
void er_double_lines(const ErScene *s, int y0, int y1, uint8_t *rgba, size_t pitch);
/* Draws base lines [y0, y1) of a frame k times as fine: line y fills the k rows at rgba + y * k * pitch. A row has 256 k pixels; a
 * hi-res line has twice as many when k is odd (er_fine_cols). */
void er_render_fine(const ErScene *s, int y0, int y1, uint8_t *rgba, size_t pitch);
static inline int er_fine_cols(const ErScene *s, int hires) { const int k = s->k > 1 ? s->k : 1; return hires && (k & 1) ? 2 * k : k; }   /* pixels of a row for one base column */
int er_window_inside(const ErLine *ln, const ErWinMask *m, int x);
#endif
