/* test_fine.c - the finer frame (er_render_fine) against the game's own resolution: scenes made of random layers, windows, colour
 * math, double-density lines, mosaic, sprites and pictures are drawn once as the game draws them, and once K times as fine
 * with some of the sprites, pictures and layer cells given as pictures enlarged K times. Every pixel of the first must be
 * there K x K times in the second.
 *   test_fine [SCENES]      exit 0 equal, 1 not
 *   test_fine --control     one pixel of an enlarged picture is another colour: must be found (exit 1)
 *   test_fine --speed       what a frame costs at K = 4 with two figures of 100 x 100
 * Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "er.h"

static uint32_t seed = 1;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
static int pick(int n) { return (int)(rnd() % (uint32_t)n); }

enum { W = 256, H = 64, LAYERS = 4, SPR = 14, TILES = 256, OWN = 4, STORE_OWN = 1, PAL = 256 * (1 + OWN) };
static uint8_t tile[TILES * 64], own[OWN * 16 * 64];
static uint32_t pal[PAL];
static ErCell cells[2][64 * 32];
static ErMap map[2] = {{64, 32, cells[0]}, {64, 32, cells[1]}};
static ErTileStore store[2] = {{TILES, tile}, {OWN * 16, own}};
static ErLine line[H];
static ErLayerLine ll[H * LAYERS];
static ErSprite spr[SPR], few[SPR];
static ErFineSprite fspr[SPR];
static ErSource src[SPR], psrc[4], osrc[OWN];
static const ErFine *own_fine[OWN];
static ErPicture pic[4], fpic[4];
static uint8_t pix[4][40 * 40];
static uint32_t ppal[4][256];
static int pkind[4];
static void *made[64];
static int nmade;
static void *keep(size_t n) { return made[nmade++] = calloc(n, 1); }

/* an indexed picture enlarged k times, as numbers or as true colours */
static void enlarge(ErSource *s, const uint8_t *ix, int w, int h, const uint32_t *colors, int k, int kind) {
  uint8_t *o = keep((size_t)(w * k) * (size_t)(h * k) * 4);
  for (int y = 0; y < h * k; y++)
    for (int x = 0; x < w * k; x++) {
      const int v = ix[y / k * w + x / k];
      const size_t at = (size_t)(y * w * k + x);
      if (!kind) { o[at] = (uint8_t)v; continue; }
      const uint32_t c = colors[v];
      for (int j = 0; j < 3; j++) { const unsigned q = c >> 8 * j & 31; o[4 * at + (size_t)j] = (uint8_t)(q << 3 | q >> 2); }
      o[4 * at + 3] = v ? 255 : 0;
    }
  *s = (ErSource){.w = w * k, .h = h * k, .index = kind ? NULL : o, .rgba = kind ? o : NULL, .pal = colors, .pal_bits = 5, .body = -1, .gw = w, .gh = h, .smooth = kind == 2};
}

static void scene_random(void) {
  for (int i = 0; i < TILES * 64; i++) tile[i] = (uint8_t)(pick(3) ? pick(16) : 0);
  for (int i = 0; i < OWN * 16 * 64; i++) own[i] = (uint8_t)(1 + pick(255));
  for (int i = 0; i < PAL; i++) pal[i] = (uint32_t)pick(32) | (uint32_t)pick(32) << 8 | (uint32_t)pick(32) << 16;
  for (int m = 0; m < 2; m++)
    for (int i = 0; i < 64 * 32; i++)
      cells[m][i] = (ErCell){(uint32_t)(pick(3) ? pick(TILES) : 0), (uint16_t)pick(8), (uint8_t)pick(8), 0};
  for (int i = 0; i < 3; i++) {                               /* a few 8 x 2 blocks of the engine's own pictures */
    const int x = pick(30), y = pick(30), o = pick(OWN), hf = pick(2);
    for (int t = 0; t < 16; t++) cells[1][(y + t / 8) * 64 + x + (hf ? 7 - t % 8 : t % 8)] = (ErCell){(uint32_t)(o * 16 + t), (uint16_t)(16 * (1 + o)), (uint8_t)(ER_OWN | (hf ? ER_HFLIP : 0) | (pick(2) ? ER_PRIO : 0)), 0};
  }
  static const uint8_t LO[LAYERS] = {8, 7, 1, 5}, HI[LAYERS] = {12, 11, 3, 5};      /* no two layers stand at one depth, as in the game */
  ErLine ln = {0};
  ErLayerLine l1[LAYERS];
  for (int y = 0; y < H; y++) {
    if (y % 8 == 0) {
      ln = (ErLine){.bright = (uint8_t)(pick(3) ? 15 : pick(16)), .blank = !pick(12), .hires = !pick(4), .spr_main = pick(5) > 0, .spr_sub = (uint8_t)pick(2), .spr_win_main = (uint8_t)pick(2),
                    .spr_win_sub = (uint8_t)pick(2), .spr_blend = (uint8_t)pick(2), .backdrop_blend = (uint8_t)pick(2), .math_sub = (uint8_t)pick(2), .math_subtract = (uint8_t)pick(2),
                    .math_half = (uint8_t)pick(2), .clip_region = (uint8_t)(pick(2) ? 0 : pick(4)), .math_off_region = (uint8_t)(pick(2) ? 0 : pick(4)), .nwin = 2,
                    .math_const = (uint32_t)pick(32) | (uint32_t)pick(32) << 8 | (uint32_t)pick(32) << 16, .spr_win = {(uint8_t)pick(4), (uint8_t)pick(4), (uint8_t)pick(4)},
                    .color_win = {(uint8_t)pick(4), (uint8_t)pick(4), (uint8_t)pick(4)}};
      for (int i = 0; i < 2; i++) { ln.win[i].l = (int16_t)pick(W); ln.win[i].r = (int16_t)pick(W); }
      for (int i = 0; i < LAYERS; i++)
        l1[i] = (ErLayerLine){.kind = (uint8_t)(i == 3 ? (pick(2) ? ER_LAYER_AFFINE : 0) : ER_LAYER_TILED), .on_main = (uint8_t)pick(2), .on_sub = (uint8_t)pick(2), .win_main = (uint8_t)pick(2),
                              .win_sub = (uint8_t)pick(2), .blend = (uint8_t)pick(2), .depth_lo = LO[i], .depth_hi = HI[i], .mosaic = (uint8_t)(pick(3) ? 1 : 1 + pick(8)),
                              .xscale = ln.hires ? 2 : 1, .phase_main = ln.hires, .map = (uint16_t)(i & 1), .pal_stride = 16, .scroll_x = pick(512), .scroll_y = pick(256), .u0 = pick(99999), .v0 = pick(99999),
                              .du = pick(600) - 300, .dv = pick(600) - 300, .win = {(uint8_t)pick(4), (uint8_t)pick(4), (uint8_t)pick(4)}};
    }
    line[y] = ln;
    for (int i = 0; i < LAYERS; i++) { ll[y * LAYERS + i] = l1[i]; ll[y * LAYERS + i].src_y = y; }
  }
  for (int i = 0; i < SPR; i++) {
    const int s = 8 << pick(4);
    spr[i] = (ErSprite){.x = pick(W + 40) - 30, .y = pick(H + 20) - 20, .w = s, .h = s, .tile_row0 = (uint32_t)(16 * pick(16)), .col0 = (uint32_t)pick(16), .col_wrap = 16, .row_stride = 16,
                        .pal = (uint32_t)(128 + 16 * pick(8)), .flags = (uint8_t)pick(4), .depth = (uint8_t)(4 * pick(4) + 2), .blend = (uint8_t)pick(2)};
  }
  for (int i = 0; i < 4; i++) {
    const int w = 8 + pick(32), h = 8 + pick(32);
    for (int k = 0; k < 40 * 40; k++) pix[i][k] = (uint8_t)(pick(3) ? pick(256) : 0);
    for (int k = 0; k < 256; k++) ppal[i][k] = (uint32_t)pick(32) | (uint32_t)pick(32) << 8 | (uint32_t)pick(32) << 16;
    pic[i] = (ErPicture){.w = w, .h = h, .index = pix[i], .pal = ppal[i], .pal_bits = 5, .mode = (uint8_t)pick(4), .alpha = (uint8_t)(pick(2) ? 255 : pick(256)), .windowed = (uint8_t)pick(2), .tint_by = (uint8_t)(pick(2) ? 0 : pick(256)),
                         .tint = {(uint8_t)pick(256), 9, 200}, .cx = 256 * pick(W), .cy = 256 * pick(H), .ox = 256 * pick(w), .oy = 256 * pick(h), .m = {pick(2) ? 65536 : -65536, 0, 0, pick(2) ? 65536 : -65536},
                         .x1 = W, .y1 = H};
    if ((pkind[i] = pick(3))) {                               /* true colours: their brightness is worked out in 8 bits, at any size */
      enlarge(&psrc[i], pix[i], w, h, ppal[i], 1, 1);
      pic[i].rgba = psrc[i].rgba; pic[i].index = NULL;
    }
  }
}

int main(int argc, char **argv) {
  const int control = argc > 1 && !strcmp(argv[1], "--control"), speed = argc > 1 && !strcmp(argv[1], "--speed");
  const int scenes = control || speed ? 40 : argc > 1 ? atoi(argv[1]) : 400;
  enum { KMAX = 5 };
  uint8_t *a = malloc(2 * W * H * 4), *b = malloc((size_t)2 * KMAX * W * 4 * H * KMAX);
  long wrong = 0, seen = 0;
  if (!a || !b) return 2;
  for (int n = 0; n < scenes; n++) {
    seed = (uint32_t)n * 7919u + 17u;
    const int K = speed ? 4 : 1 + n % KMAX;
    scene_random();
    ErScene s = {.width = W, .height = H, .chan_bits = 5, .npal = PAL, .pal = pal, .nstores = 2, .nmaps = 2, .nsprites = SPR, .nlayers = LAYERS, .stores = store, .maps = map, .sprites = spr,
                 .lines = line, .layer_lines = ll, .pictures = pic, .npictures = 4};
    er_render_lines(&s, 0, H, a, 2 * W * 4);
    /* the same with some of the sprites as pictures */
    int few_n = 0, fine_n = 0, hires = 0;
    for (int i = 0; i < SPR; i++) {
      if (pick(2) || n % 3 == 1) { few[few_n++] = spr[i]; continue; }     /* a figure behind a see-through fine cell is not the game's case */
      const ErSprite *q = &spr[i];
      uint8_t *ix = keep((size_t)(q->w * q->h));
      for (int y = 0; y < q->h; y++)
        for (int x = 0; x < q->w; x++) ix[y * q->w + x] = tile[(q->tile_row0 + (uint32_t)(y >> 3) * 16 + ((q->col0 + (uint32_t)(x >> 3)) & 15)) % TILES * 64 + (uint32_t)((y & 7) * 8 + (x & 7))];
      uint32_t *rest = keep(256 * 4), now = q->pal;
      const int kind = pick(3);
      for (int c = 1; c < 16; c++) rest[c] = kind ? pal[q->pal + (uint32_t)c] : (uint32_t)pick(32) | (uint32_t)pick(32) << 8 | (uint32_t)pick(32) << 16;
      enlarge(&src[fine_n], ix, q->w, q->h, rest, K, kind);
      src[fine_n].body = kind ? -1 : 0;
      if (pick(2) || !kind) er_source_rest(&src[fine_n], rest); else now = ER_STAYS;
      const ErFine *f = er_fine(&src[fine_n], K);
      if (!f) return 2;
      fspr[fine_n++] = (ErFineSprite){.pic = f, .x = q->x * K, .y = q->y * K, .w = f->w, .h = f->h, .now = now, .before = few_n, .flags = q->flags, .depth = q->depth, .blend = q->blend};
    }
    for (int i = 0; i < 4; i++) {
      fpic[i] = pic[i];
      if (pick(2)) continue;
      const int kind = pkind[i], w = pic[i].w, h = pic[i].h;
      enlarge(&psrc[i], pix[i], w, h, ppal[i], K, kind);
      fpic[i].src = &psrc[i]; fpic[i].fine = K > 1; fpic[i].w = w * K; fpic[i].h = h * K; fpic[i].ox *= K; fpic[i].oy *= K;
      fpic[i].index = psrc[i].index; fpic[i].rgba = psrc[i].rgba; if (kind) fpic[i].pal = NULL;
      for (int j = 0; j < 4; j++) fpic[i].m[j] *= K;
    }
    for (int o = 0; o < OWN; o++) {
      uint8_t *ix = keep(64 * 16);
      for (int y = 0; y < 16; y++) for (int x = 0; x < 64; x++) ix[y * 64 + x] = own[((y >> 3) * 8 + (x >> 3) + o * 16) * 64 + (y & 7) * 8 + (x & 7)];
      enlarge(&osrc[o], ix, 64, 16, pal + 256 * (1 + o), K, pick(3));
      own_fine[o] = er_fine(&osrc[o], K);
    }
    if (control && fine_n) ((ErTexel *)(uintptr_t)fspr[0].pic->px)[fspr[0].w * (fspr[0].h / 2) + fspr[0].w / 2] = (ErTexel){{9, 130, 220}, 255, 0};
    ErScene t = s;
    t.k = K; t.sprites = few; t.nsprites = few_n; t.fsprites = fspr; t.nfsprites = fine_n; t.pictures = fpic;
    if (n % 3 == 1) { t.own_fine = own_fine; t.nown_fine = OWN; t.own_tiles = 16; }
    const size_t pitch = (size_t)2 * KMAX * W * 4;
    er_render_fine(&t, 0, H, b, pitch);
    for (int y = 0; y < H; y++) hires |= line[y].hires;
    if (hires) { er_double_lines(&s, 0, H, a, 2 * W * 4); if (K & 1) er_double_lines(&t, 0, H, b, pitch); }
    const int cols = hires ? 2 * W : W, wide = hires && (K & 1) ? 2 * K * W : K * W;
    long bad = 0;
    for (int y = 0; y < H * K; y++)
      for (int x = 0; x < wide; x++) {
        const uint8_t *p = a + (size_t)(y / K) * 2 * W * 4 + (size_t)(x * cols / wide) * 4, *q = b + (size_t)y * pitch + (size_t)x * 4;
        seen++;
        if (memcmp(p, q, 4) && !bad++ && wrong < 3 && !control)
          printf("scene %d (%d) K %d line %d%s column %d: %d %d %d, should be %d %d %d\n", n, n % 3, K, y / K, line[y / K].hires ? " (double)" : "", x * W / wide, q[0], q[1], q[2], p[0], p[1], p[2]);
      }
    wrong += bad > 0;
    for (int i = 0; i < SPR; i++) if (i < fine_n) er_source_drop(&src[i]);
    for (int i = 0; i < 4; i++) if (fpic[i].src) er_source_drop(&psrc[i]);
    for (int i = 0; i < OWN; i++) er_source_drop(&osrc[i]);
    er_sources_free_all();                               /* nothing is drawn from them any more */
    while (nmade) free(made[--nmade]);
  }
  printf("fine frame: %d scenes, %ld pixels, %ld scenes differ\n", scenes, seen, wrong);
  free(a); free(b);
  return wrong ? 1 : 0;
}
