/* rights.c - is something of the player's game in a pack? Pictures are compared with the shapes of the game's own tiles
 * (whatever their colours, mirrored too, at any place), files with the bytes of the game. The shapes are taken from the
 * player's own game when they are asked for and are kept nowhere. Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "files.h"
#include "ct.h"
#include "eng_rom.h"
#include "lz.h"
#include "png.h"

enum { SLOTS = 1 << 18, MIN_COLORS = 4, RUN = 32, HALF = 16, BLOCKS = 1 << 19 };
static uint64_t *shapes;                                  /* a set; 0: free */
static uint32_t *blocks;                                  /* where in the game 16 even bytes are: place + 1 */

static uint64_t mix(uint64_t h, uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15u; return h ^ h >> 29; }
/* the shape of 8 x 8 pixels: each colour by the order it first shows up in. 0: too plain to say anything */
static uint64_t shape(const uint32_t *p, int pitch, int step) {
  uint32_t seen[16];
  int n = 0, most = 0, count[16] = {0};
  uint64_t h = 1;
  for (int y = 0; y < 8; y++) {
    uint64_t line = 0;
    for (int x = 0; x < 8; x++) {
      const uint32_t v = p[y * pitch + x * step];
      int k = 0;
      while (k < n && seen[k] != v) k++;
      if (k == n) { if (n == 16) return 0; seen[n++] = v; }
      count[k]++;
      line = line << 4 | (unsigned)k;
    }
    h = mix(h, line);
  }
  for (int k = 0; k < n; k++) if (count[k] > most) most = count[k];
  return n < MIN_COLORS || most > 44 ? 0 : h ? h : 1;
}
static int known(uint64_t h, int add) {
  for (uint32_t i = (uint32_t)(h & (SLOTS - 1));; i = (i + 1) & (SLOTS - 1)) {
    if (shapes[i] == h) return 1;
    if (!shapes[i]) { if (add) shapes[i] = h; return 0; }
  }
}
static void tiles_add(const u8 *t, size_t n) {
  for (size_t a = 0; a + 32 <= n; a += 32) {
    uint32_t p[64];
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++) {
        const u8 *r = t + a + 2 * y;
        const int b = 7 - x;
        p[8 * y + x] = (uint32_t)((r[0] >> b & 1) | (r[1] >> b & 1) << 1 | (r[16] >> b & 1) << 2 | (r[17] >> b & 1) << 3);
      }
    uint64_t h = shape(p, 8, 1);
    if (h) known(h, 1);
    h = shape(p + 7, 8, -1);
    if (h) known(h, 1);
  }
}
static int prepare(void) {
  if (shapes) return 0;
  uint32_t size;
  const uint8_t *rom = eng_rom_image(&size);
  u8 *t = malloc(0x10000);
  shapes = calloc(SLOTS, sizeof *shapes);
  blocks = calloc(BLOCKS, sizeof *blocks);
  if (!rom || !t || !shapes || !blocks) { free(t); free(shapes); free(blocks); shapes = NULL; blocks = NULL; return -1; }
  for (int who = 0; who < 40; who += 2) {
    const u32 list = 0x810000u | mem16(game_table[TAB_BODY_LISTS] + (u32)who);
    for (u32 f = 0; f < 10; f++) tiles_add(t, lz_unpack(mem24(list + 3u * (mem8(0x819FA1u + f) / 2u)), t, 0x4000));
    for (int code = 0; code < 20; code++) {
      if (orig_open(who, who == 4 ? 0 : 4, orig_header(who, code), code, 0)) continue;
      for (int q = 0; q < 2; q++) { tiles_add(game_ram + 0x1A000, 0x5F00); for (int k = 0; k < 40 && orig_step(); k++) {} }
      orig_close();
    }
  }
  for (int s = 0; s < ORIG_STAGES; s++) {
    Image im;
    static u16 words[2048];
    if (orig_stage(&im, s, words)) continue;
    uint32_t *p = malloc((size_t)im.w * im.h * 4);
    for (int i = 0; p && i < im.w * im.h; i++) p[i] = im.index[i];
    for (int y = 0; p && y + 8 <= im.h; y += 8) for (int x = 0; x + 8 <= im.w; x += 8) { const uint64_t h = shape(p + y * im.w + x, im.w, 1); if (h) known(h, 1); }
    free(p);
    image_free_now(&im);
  }
  for (uint32_t a = 0; a + HALF <= size; a += HALF) {
    uint64_t h = 1;
    int plain = 1;
    for (int i = 0; i < HALF; i++) { h = mix(h, rom[a + i]); plain &= rom[a + i] == rom[a] || rom[a + i] == rom[a + 1]; }
    if (plain) continue;
    uint32_t i = (uint32_t)(h & (BLOCKS - 1));
    while (blocks[i]) i = (i + 1) & (BLOCKS - 1);
    blocks[i] = a + 1;
  }
  free(t);
  return 0;
}
static size_t bytes_same(const uint8_t *d, size_t n) {    /* how many bytes stand in runs of 32 and more of the game */
  uint32_t size;
  const uint8_t *rom = eng_rom_image(&size);
  size_t same = 0;
  for (size_t at = 0; at + HALF <= n;) {
    uint64_t h = 1;
    size_t best = 0, from = at;
    for (int i = 0; i < HALF; i++) h = mix(h, d[at + i]);
    for (uint32_t i = (uint32_t)(h & (BLOCKS - 1)); blocks[i]; i = (i + 1) & (BLOCKS - 1)) {
      const uint32_t a = blocks[i] - 1;
      if (memcmp(rom + a, d + at, HALF)) continue;
      size_t e = HALF, b = 0;
      while (at + e < n && a + e < size && rom[a + e] == d[at + e]) e++;
      while (b < at && b < a && b < HALF && rom[a - b - 1] == d[at - b - 1]) b++;
      if (e + b > best) { best = e + b; from = at - b; }
    }
    if (best >= RUN) { same += best; at = from + best; } else at++;
  }
  return same;
}
/* one file of a pack: how many percent of a picture are shapes of the game, how many bytes are runs of the game */
int rights_check(const char *path, double *percent, int *tiles, size_t *bytes) {
  *percent = 0; *tiles = 0; *bytes = 0;
  if (prepare()) return -1;
  size_t n = 0;
  uint8_t *d = (uint8_t *)file_read(path, &n);
  if (!d) return -1;
  char err[200];
  Png p = {0};
  const int picture = n > 8 && !memcmp(d + 1, "PNG", 3);
  if (!picture) *bytes = bytes_same(d, n);
  if (picture && !png_read(&p, d, n, err, sizeof err)) {
    const int w = p.w, h = p.h;
    uint32_t *v = malloc((size_t)w * h * 4);
    uint8_t *hit = calloc((size_t)w, (size_t)h);
    size_t full = 0, same = 0;
    for (int i = 0; v && i < w * h; i++) { const uint8_t *c = p.rgba + 4 * i; v[i] = c[3] < 128 ? 0xFFFFFFFFu : (uint32_t)c[0] << 16 | c[1] << 8 | c[2]; full += c[3] >= 128; }
    for (int y = 0; v && hit && y + 8 <= h; y++)
      for (int x = 0; x + 8 <= w; x++) {
        const uint64_t s = shape(v + y * w + x, w, 1);
        if (!s || !known(s, 0)) continue;
        ++*tiles;
        for (int j = 0; j < 8; j++) memset(hit + (y + j) * w + x, 1, 8);
      }
    for (int i = 0; v && hit && i < w * h; i++) same += hit[i] && v[i] != 0xFFFFFFFFu;
    if (full) *percent = 100.0 * (double)same / (double)full;
    free(v);
    free(hit);
    png_free(&p);
  }
  free(d);
  return 0;
}
