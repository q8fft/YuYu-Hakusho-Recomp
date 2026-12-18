/* story.c - the original story for tools: its letters, and the text of a scene as a pack would write it. Every letter of the
 * game has a code of its own in a pack's text: U+E000 + N the narrow ones, U+E100, U+E200, U+E300 and U+E400 + N the wide
 * ones of its four pages (N: the number the game's script uses). They are read from the player's game when they are
 * drawn. Holds no game data. */
#include <stdlib.h>
#include <string.h>
#include "ct.h"
#include "lz.h"
#include "text.h"

enum { SCRIPTS = 0x8C902C, SCENES = 59, CHAPTERS = 48, VARIANTS = 0x81F54D, VARIANTS_N = 11, END_TYPES = 0x81F641, LETTERS = 0xE000 };
enum { NARROW_LOW = 0x4000, NARROW = 0x4200, SMALL_FROM = 0x10, FROM = 0x30 };
static const struct { u32 from, at; } PART[3] = {{0xB4ACCC, 0x4000}, {0xB0D018, 0x4F00}, {0xB08000, 0x7900}};
static const u16 PAGE[4] = {0x4F00, 0x6900, 0x8300, 0x9D00};
static u8 *sheet;

static const u8 *cell(uint32_t code, int *wide) {
  const int page = (int)(code - LETTERS) >> 8, n = (int)(code & 0xFF);
  if (code < LETTERS || page > 4 || n < (page ? FROM : SMALL_FROM)) return NULL;
  if (!sheet) {
    sheet = calloc(1, 0x10000);
    for (int i = 0; sheet && i < 3; i++) lz_unpack(PART[i].from, sheet + PART[i].at, 0x10000 - PART[i].at);
    if (!sheet) return NULL;
  }
  *wide = page != 0;
  return sheet + (page ? PAGE[page - 1] + 32 * (n - FROM) : n < FROM ? NARROW_LOW + 16 * (n - SMALL_FROM) : NARROW + 16 * (n - FROM));
}
int game_letter(uint32_t code, uint16_t row[16]) {
  int wide = 0;
  const u8 *c = cell(code, &wide);
  if (!c) return 0;
  for (int y = 0; y < 16; y++) row[y] = (uint16_t)(c[y] << 8 | (wide ? c[16 + y] : 0));
  return wide ? 16 : 8;
}

static int scene_start(int n) { return n < 0 || n >= SCENES ? -1 : mem16(SCRIPTS + 2u * (u32)n); }
static int scene_end(int n) {                           /* where the next one in the stream starts */
  const int a = scene_start(n);
  int e = 0xCD37;
  for (int i = 0; i < SCENES; i++) { const int b = scene_start(i); if (b > a && b < e) e = b; }
  return e;
}
static void put8(FILE *f, uint32_t c) { fputc((int)(0xE0 | c >> 12), f); fputc((int)(0x80 | (c >> 6 & 63)), f); fputc((int)(0x80 | (c & 63)), f); }
/* pages: what is written between two clearings of the window; "ticks": how long the game leaves it */
int story_print(FILE *f, int n) {
  int at = scene_start(n);
  if (at < 0) return -1;
  const int end = scene_end(n);
  int page = 0, open = 0, first = 1, wait = 0, speed = 0, blank = 1;
  fprintf(f, "{\"scene\":%d,\"end\":%d,\"for\":", n, n < CHAPTERS ? mem8(END_TYPES + (u32)n) & 0xFE : -1);
  int who = -1;
  for (u32 i = 0; i < VARIANTS_N; i++) if (mem16(VARIANTS + 3 * i + 1) == 2 * n) who = mem8(VARIANTS + 3 * i) / 2;
  fprintf(f, "%d,\"say\":[", who);
  while (at < end) {
    const u8 c = mem8(0x8C0000u | (u32)at++);
    if (c >= SMALL_FROM) {
      if (!open) {
        fputs(first ? "{" : ",{", f);
        if (wait) fprintf(f, "\"before\":%d,", wait);
        fputs("\"text\":\"", f);
        open = 1; first = 0; blank = 1;
      }
      put8(f, (uint32_t)(LETTERS + (c < FROM || !page ? 0 : page << 8) + c));
      wait = 0; blank = 0;
      continue;
    }
    switch (c) {
      case 1: case 0: case 3:
        if (open && (c != 0 || at >= end)) { fprintf(f, "\",\"ticks\":%d,\"speed\":%d}", wait > 0 ? wait : 60, speed ? speed : 2); open = wait = 0; }
        if (c == 3) at = end;
        break;
      case 2: if (open) fputs("\xE3\x80\x80", f); break;
      case 4: if (open && !blank) fputs("\\n", f); break;
      case 5: case 0xE: at++; break;
      case 6: wait += mem8(0x8C0000u | (u32)at++); break;
      case 7: page = 0; break;
      case 8: case 9: case 0xA: case 0xB: page = c - 7; break;
      case 0xF: {
        const int s = mem8(0x8C0000u | (u32)at++) & 15;
        if (s == 1) speed = mem8(0x8C0000u | (u32)at++);
        if (s == 2) at += 2;
        break;
      }
      default: break;
    }
  }
  if (open) fprintf(f, "\",\"ticks\":%d,\"speed\":%d}", wait > 0 ? wait : 60, speed ? speed : 2);
  fputs("]}", f);
  return 0;
}
/* every letter the game's story has: [code, width, 16 rows] */
void letters_print(FILE *f) {
  u8 used[5][256] = {{0}};
  int page = 0;
  for (int at = scene_start(0), end = 0xCD37; at < end;) {
    const u8 c = mem8(0x8C0000u | (u32)at++);
    if (c >= SMALL_FROM) { used[c < FROM ? 0 : page][c] = 1; continue; }
    if (c == 5 || c == 6 || c == 0xE) at++;
    else if (c == 7) page = 0;
    else if (c >= 8 && c <= 0xB) page = c - 7;
    else if (c == 0xF) { const int s = mem8(0x8C0000u | (u32)at++) & 15; at += s == 1 ? 1 : s == 2 ? 2 : 0; }
  }
  int n = 0;
  fputc('[', f);
  for (int p = 0; p < 5; p++)
    for (int c = 0; c < 256; c++) {
      uint16_t row[16];
      const uint32_t code = (uint32_t)(LETTERS + (p << 8) + c);
      const int w = used[p][c] ? game_letter(code, row) : 0;
      if (!w) continue;
      fprintf(f, "%s[%u,%d", n++ ? "," : "", (unsigned)code, w);
      for (int y = 0; y < 16; y++) fprintf(f, ",%d", row[y]);
      fputc(']', f);
    }
  fputc(']', f);
}
