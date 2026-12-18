/* space.c - space.h. Holds no game data. */
#include "space.h"
#include "eng_rom.h"

#include <stdlib.h>
#include <string.h>

/* beyond the game's 24 bits, with the bit set that tells data from work memory (game_mem.h) */
enum { FLAT = 0x10400000, FLAT_STEP = 0x800000 };
enum { KEY_BASE, KEY_VAR, KEY_LIST };
static const struct { u32 at; int size, rows, key; } TAB[TAB_COUNT] = {
#define TAB(name, at, size, rows, key) {at, size, rows, KEY_##key},
#include "tables.def"
#undef TAB
};
u32 game_table[TAB_COUNT] = {
#define TAB(name, at, size, rows, key) at,
#include "tables.def"
#undef TAB
};

static u8 *flat[TAB_COUNT];
static u32 flat_n[TAB_COUNT];
enum { BANK = 0x10000, BANK_ALL = BANK + BANK / 8 };
static u8 *bank[256];                         /* content banks: 64 KiB, and a bit for each byte content has put there; program banks: 32 KiB, the lower half */
static u32 low_at[256];
static const u8 *upper[256];                  /* what the upper half of a content bank shows while its scene plays */

/* the byte offset of row `number` (2 per fighter); a list's rows count from its own first one */
static u32 row_at(int t, int number) { return (u32)number / 2 * (u32)TAB[t].size; }

static int is_put(u32 b, u32 o) { return bank[b][BANK + o / 8] >> (o & 7) & 1; }
static void put_now(u32 b, u32 o, size_t n) { for (; n; n--, o++) bank[b][BANK + o / 8] |= (u8)(1 << (o & 7)); }
/* Does a scene of content play whose header stands in this bank? The game takes a scene's bank for its data bank, so then, and only then,
 * the bank looks like one of the program's: work memory below, the cartridge's bank the scene names above. At any other time it is what it
 * is without packs: the original has reads and writes that go astray to these banks, and they must find the same there */
static int plays(u32 b) {
  static const u16 SCENE_BANK[4] = {0x412, 0x1092, 0x1212, 0x47C};   /* of the scene on the screen, of either record's, of the one it goes over into */
  if (b < SPACE_FIRST || b > SPACE_LAST || !bank[b] || W(0) != 8) return 0;
  for (int i = 0; i < 4; i++) if (game_ram[SCENE_BANK[i]] == b) return 1;
  return 0;
}
/* The colours of a pack's fighter are taken with their bank for the data bank, too: the routine (81:8500) looks from there which of the two
 * rows it is (record + $12) and writes to the colours the screen gets ($0900). Those words, and no others, are seen through that bank */
static int colours(u32 b, u32 o) { return b == SPACE_SHARED && bank[b] && ((o >= 0x900 && o < 0x9C0) || (o & ~1u) == 0x1012 || (o & ~1u) == 0x1192); }
u8 space_read(u32 a, int *ok) {
  *ok = 1;
  if (a >= FLAT) {
    const u32 t = (a - FLAT) / FLAT_STEP, o = (a - FLAT) % FLAT_STEP;
    if (t < TAB_COUNT && o < flat_n[t]) return flat[t][o];
  } else if (a < 0x1000000) {
    const u32 b = a >> 16, o = a & 0xFFFF;
    if (bank[b] && b < SPACE_FIRST && o >= 0x2000 && o < low_at[b]) return bank[b][o];
    if (bank[b] && b >= SPACE_FIRST) {
      if (is_put(b, o)) return bank[b][o];
      if ((o < 0x2000 || o >= 0x8000) && plays(b)) return o < 0x2000 ? game_ram[o] : upper[b] ? upper[b][o & 0x7FFF] : 0;
      if (colours(b, o)) return game_ram[o];
      const u8 *rom = eng_rom_bank((int)b);
      if (rom) return rom[o & 0x7FFF];
    }
  }
  *ok = 0;
  return 0;
}
int space_write(u32 a, u8 v) {
  const u32 b = a >> 16, o = a & 0xFFFF;
  if (o >= 0x2000 || (!plays(b) && !colours(b, o))) return 0;
  game_ram[o] = v;
  return 1;
}
u8 *space_at(u32 a) {
  const u32 b = a >> 16, o = a & 0xFFFF;
  if (a >= FLAT) {
    const u32 t = (a - FLAT) / FLAT_STEP, q = (a - FLAT) % FLAT_STEP;
    return t < TAB_COUNT && q < flat_n[t] ? flat[t] + q : NULL;
  }
  return b < 256 && bank[b] && o >= 0x2000 ? bank[b] + o : NULL;
}

void space_clear(void) {
  for (int t = 0; t < TAB_COUNT; t++) { free(flat[t]); flat[t] = NULL; flat_n[t] = 0; game_table[t] = TAB[t].at; }
  for (int b = 0; b < 256; b++) {
    if (bank[b] && b >= SPACE_FIRST) game_bank[b] = eng_rom_bank(b);
    free(bank[b]);
    bank[b] = NULL;
    upper[b] = NULL;
    low_at[b] = 0;
  }
}
void space_tables(int rows) {
  for (int t = 0; t < TAB_COUNT; t++) {
    const u32 o = (u32)(TAB[t].rows * TAB[t].size), f = row_at(t, FIGHTER_NEW + 2 * rows), n = f > o ? f : o;
    free(flat[t]);
    flat[t] = calloc(n, 1);
    if (!flat[t]) { flat_n[t] = 0; game_table[t] = TAB[t].at; continue; }
    flat_n[t] = n;
    for (u32 i = 0; i < n; i++) flat[t][i] = mem8(TAB[t].at + (i < o ? i : i % (u32)TAB[t].size));
    game_table[t] = FLAT + (u32)t * FLAT_STEP;
  }
}
int space_row_size(int t) { return TAB[t].size; }
u8 *space_row(int t, int number) {
  static u8 none[32];
  const u32 at = row_at(t, number);
  return flat[t] && at + (u32)TAB[t].size <= flat_n[t] ? flat[t] + at : none;
}

static u8 *bank_of(int b) {
  if (!bank[b]) {
    bank[b] = calloc(b >= SPACE_FIRST ? BANK_ALL : 0x8000, 1);
    if (bank[b] && b >= SPACE_FIRST) game_bank[b] = NULL;      /* asked for byte by byte, in space_read: only while packs have it */
  }
  return bank[b];
}
Space space_banks(int first, int last) {
  for (int b = first; b <= last; b++) if (bank[b]) { memset(bank[b], 0, BANK_ALL); upper[b] = NULL; }
  return (Space){first, last, first, 0x2000, 0};
}
u32 space_put(Space *s, const void *p, size_t n) {
  if (s->at + n > 0x10000) { s->bank++; s->at = 0x2000; }
  if (s->bank > s->last || n > 0xE000 || !bank_of(s->bank)) { s->full = 1; return 0; }
  const u32 a = (u32)s->bank << 16 | s->at;
  if (p) memcpy(bank[s->bank] + s->at, p, n);
  s->at += (u32)n;
  put_now((u32)s->bank, a & 0xFFFF, n);
  return a;
}
u8 *space_place(u32 a, size_t n) {
  u8 *p = a >> 16 >= SPACE_FIRST && a >> 16 <= SPACE_LAST && (a & 0xFFFF) + n <= BANK ? space_at(a) : NULL;
  if (p) put_now(a >> 16, a & 0xFFFF, n);
  return p;
}
u32 space_low(int b, const void *p, size_t n) {
  if (!low_at[b]) low_at[b] = 0x2000;
  if (low_at[b] + n > 0x8000 || !bank_of(b)) return 0;
  const u32 a = (u32)b << 16 | low_at[b];
  if (p) memcpy(bank[b] + low_at[b], p, n);
  low_at[b] += (u32)n;
  return a;
}
void space_alias(int b, int rom_bank) { upper[b] = eng_rom_bank(rom_bank); }
