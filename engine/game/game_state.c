/* game_state.c - a saved state: a header, then one section for each module that remembers something (game_state.h).
 *   header   "YYHST03\0", version of the header (1), number of sections, identity of the game's logic (64 bits), seed, sum of all the rest (64 bits)
 *   section  four letters, version, size in bytes, the bytes
 * Little-endian throughout. The logic's identity and the seed are told, not asked for: between frames the logic holds nothing but the
 * game's memory, so a state goes on under another build of it too. A file is read and checked whole before anything changes.
 * The sum is there because no check can tell a wrong byte of the game's memory from a right one, and the logic may run without end on it.
 * Files of 1.2 ("YYHST02") are loaded when each module takes its part of them. Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "clock.h"
#include "content.h"
#include "eng_audio.h"
#include "game.h"
#include "game_mem.h"
#include "game_state.h"
#include "vid.h"

static char why[300];
const char *game_state_why(void) { return why; }

static size_t ram_size(void) { return sizeof game_ram; }
static void ram_save(void *to) { memcpy(to, game_ram, sizeof game_ram); }
static int ram_check(const void *from, size_t n) { (void)from; return n == sizeof game_ram ? 0 : -1; }
static const char *ram_why(void) { return "it has another size"; }
static void ram_load(const void *from, size_t n) { memcpy(game_ram, from, n); }

/* in the order they are loaded: content corrects addresses in the game's memory, and the sound plays from what content has made ready */
typedef struct {
  char id[5];
  uint32_t version;                                        /* newer ones are refused here, older ones go to the module's check */
  const char *name;
  size_t (*size)(void);                                    /* 0: no memory for it */
  void (*save)(void *to);
  int (*check)(const void *from, size_t n);
  const char *(*why)(void);
  void (*load)(const void *from, size_t n);
} Part;
static const Part PART[] = {
  {"RAM ", 1, "the game's memory", ram_size, ram_save, ram_check, ram_why, ram_load},
  {"FRAM", 2, "the frame", frame_state_size, frame_state_save, frame_state_check, frame_state_why, frame_state_load},
  {"VID ", 1, "the picture", vid_state_size, vid_state_save, vid_state_check, vid_state_why, vid_state_load},
  {"CONT", 3, "the packs", content_state_size, content_state_save, content_state_check, content_state_why, content_state_load},
  {"SND ", 1, "the sound", eng_audio_state_size, eng_audio_state_save, eng_audio_state_check, eng_audio_state_why, eng_audio_state_load},
  {"TIME", 1, "the original's time", clock_state_size, clock_state_save, clock_state_check, clock_state_why, clock_state_load},
};
enum { PARTS = sizeof PART / sizeof *PART, SUM = 8 + 4 + 4 + 8 + 4, HEAD = SUM + 8, SECTION = 4 + 4 + 8 };
static const char MAGIC[8] = "YYHST03", MAGIC12[8] = "YYHST02";

/* of the header's fields and everything behind it, eight bytes at a time; one changed byte always changes it */
static uint64_t sum_of(const uint8_t *b, size_t n) {
  uint64_t h = 0xCBF29CE484222325u, w;
  for (size_t at = 8; at < n; at += 8) {
    if (at == SUM - 4) { memcpy(&w, b + at, 4); w &= 0xFFFFFFFFu; at += 4; }   /* the seed stands alone before the sum */
    else { w = 0; memcpy(&w, b + at, n - at < 8 ? n - at : 8); }
    h = (h ^ w) * 0x100000001B3u;
    h ^= h >> 32;
  }
  return h;
}
size_t game_state_size(void) {
  size_t n = HEAD;
  for (int k = 0; k < PARTS; k++) { const size_t m = PART[k].size(); if (!m) return 0; n += SECTION + m; }
  return n;
}
size_t game_state_put(uint8_t *to) {
  const uint32_t version = 1, parts = PARTS, seed = game_seed();
  const uint64_t logic = game_logic_id();
  uint8_t *p = to;
  memcpy(p, MAGIC, 8); memcpy(p + 8, &version, 4); memcpy(p + 12, &parts, 4); memcpy(p + 16, &logic, 8); memcpy(p + 24, &seed, 4);
  p += HEAD;
  for (int k = 0; k < PARTS; k++) {
    const uint64_t n = PART[k].size();
    memcpy(p, PART[k].id, 4); memcpy(p + 4, &PART[k].version, 4); memcpy(p + 8, &n, 8);
    PART[k].save(p + SECTION);
    p += SECTION + n;
  }
  const uint64_t sum = sum_of(to, (size_t)(p - to));
  memcpy(to + SUM, &sum, 8);
  return (size_t)(p - to);
}

typedef struct { const uint8_t *at[PARTS]; size_t n[PARTS]; } Found;
static int no(const char *a, const char *b) { snprintf(why, sizeof why, "%s%s%s", a, *b ? ": " : "", b); return -1; }

static int parts_of(const uint8_t *b, size_t n, Found *f) {
  uint32_t version, parts;
  if (n < HEAD) return no("the file is cut off", "");
  memcpy(&version, b + 8, 4); memcpy(&parts, b + 12, 4);
  if (version != 1) return no("it was made by a newer version of the program", "");
  size_t at = HEAD;
  for (uint32_t i = 0; i < parts; i++) {
    uint32_t v;
    uint64_t m;
    int k = 0;
    if (n - at < SECTION) return no("the file is cut off", "");
    memcpy(&v, b + at + 4, 4); memcpy(&m, b + at + 8, 8);
    while (k < PARTS && memcmp(PART[k].id, b + at, 4)) k++;
    if (k == PARTS) return no("it holds something this version of the program does not know", "");
    if (v > PART[k].version) return no("it was made by a newer version of the program", PART[k].name);
    if (f->at[k]) return no("it holds something twice", PART[k].name);
    at += SECTION;
    if (m > n - at) return no("the file is cut off", "");
    f->at[k] = b + at;
    f->n[k] = (size_t)m;
    at += (size_t)m;
  }
  if (at != n) return no("there is something behind its end", "");
  for (int k = 0; k < PARTS; k++) if (!f->at[k]) return no("something is missing in it", PART[k].name);
  uint64_t sum;
  memcpy(&sum, b + SUM, 8);
  return sum == sum_of(b, n) ? 0 : no("it is damaged: its sum is another one", "");
}
/* 1.2: sizes of picture and sound, the ticks, then the raw blocks: memory, frame, picture, sound, content. Its ticks are put behind the frame's */
static int parts_of_12(const uint8_t *b, size_t n, Found *f, uint8_t *frame) {
  const size_t g = frame_state_12();
  uint32_t vid, snd;
  if (n < 20) return no("the file is cut off", "");
  memcpy(&vid, b + 8, 4); memcpy(&snd, b + 12, 4);
  const uint64_t need = 20 + (uint64_t)sizeof game_ram + g + vid + snd;
  if (need > n) return no("the file is cut off", "");
  const uint8_t *p = b + 20;
  f->at[0] = p; f->n[0] = sizeof game_ram; p += sizeof game_ram;
  memcpy(frame, p, g); memcpy(frame + g, b + 16, 4); p += g;
  f->at[1] = frame; f->n[1] = g + 4;
  f->at[2] = p; f->n[2] = vid; p += vid;
  f->at[4] = p; f->n[4] = snd; p += snd;
  f->at[3] = p; f->n[3] = (size_t)(b + n - p);
  return 0;
}
int game_state_take(const uint8_t *b, size_t n) {
  Found f;
  uint8_t frame[64];
  memset(&f, 0, sizeof f);
  why[0] = 0;
  if (n < 8 || (memcmp(b, MAGIC, 8) && memcmp(b, MAGIC12, 8))) return no("it is no saved state of this game", "");
  if (memcmp(b, MAGIC, 8) ? parts_of_12(b, n, &f, frame) : parts_of(b, n, &f)) return -1;
  for (int k = 0; k < PARTS; k++)
    if (PART[k].check(f.at[k], f.n[k])) { snprintf(why, sizeof why, "%s: %.200s", PART[k].name, PART[k].why()); return -1; }
  for (int k = 0; k < PARTS; k++) PART[k].load(f.at[k], f.n[k]);
  return game_resume();
}

int game_state_save(FILE *f) {
  const size_t n = game_state_size();
  uint8_t *b = n ? malloc(n) : NULL;
  if (!b) return -1;
  const int ok = fwrite(b, game_state_put(b), 1, f) == 1;
  free(b);
  return ok ? 0 : -1;
}
int game_state_load(FILE *f) {
  size_t n = 0, cap = 1 << 20;
  uint8_t *b = malloc(cap);
  for (size_t k; b && (k = fread(b + n, 1, cap - n, f)) > 0;) {
    n += k;
    if (n == cap) { uint8_t *q = realloc(b, cap *= 2); if (!q) free(b); b = q; }
  }
  const int rc = !b ? no("no memory", "") : ferror(f) ? no("the file cannot be read", "") : game_state_take(b, n);
  free(b);
  if (rc) fprintf(stderr, "yyh: the saved state was not loaded: %s\n", why);
  return rc;
}
