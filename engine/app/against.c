/* against.c - the running program held against a recorded log of the original (against.h). Holds no game data. */
#include "against.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "clock.h"
#include "content.h"
#include "eng_rt.h"
#include "game.h"
#include "game_mem.h"
#include "vid.h"

enum { RAM = 0x20000, LINE = 1 << 21 };                     /* a line holds every byte of the work RAM: 8 letters each */
static FILE *in, *out, *sounds;
static char *ln;
static uint8_t log_ram[RAM], left[RAM];
static int by_step, done, resumed;
static long long frame_at, frame_was;
static unsigned seen[3];                                     /* the log's sums of the picture unit's memories, every 64 ticks */
static int seen_at;
static unsigned at;                                          /* the tick whose T line was read last, 0: the log is at its end */

static uint32_t crc(uint32_t c, const void *from, size_t n) {
  for (const uint8_t *p = from; n--; p++) { c ^= *p; for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); }
  return c;
}
/* tile memory, colours, sprite list: "P tick a b c", each 1 the log's, 2 the log's has what ours held a tick earlier, 0 neither */
static uint8_t before[0x10000 + 512 + 544];
static void memories(uint32_t tick) {
  const uint16_t *tile, *color, *sprite;
  const uint8_t *high;
  vid_memory(&tile, &color, &sprite, &high);
  if (seen_at) {
    const uint32_t now[3] = {~crc(~0u, tile, 0x10000), ~crc(~0u, color, 512), ~crc(crc(~0u, sprite, 512), high, 32)};
    static const unsigned at_[4] = {0, 0x10000, 0x10000 + 512, sizeof before};
    fprintf(out, "P %u", (unsigned)tick);
    for (int i = 0; i < 3; i++) fprintf(out, " %d", now[i] == seen[i] ? 1 : ~crc(~0u, before + at_[i], at_[i + 1] - at_[i]) == seen[i] ? 2 : 0);
    fputc('\n', out);
  }
  memcpy(before, tile, 0x10000); memcpy(before + 0x10000, color, 512); memcpy(before + 0x10200, sprite, 512); memcpy(before + 0x10400, high, 32);
}
static int next_head(void) {                                  /* to the next T line; the state lines before it into log_ram. 1: states came */
  int got = 0;
  at = 0;
  seen_at = 0;
  while (fgets(ln, LINE, in)) {
    if (ln[0] == 'W') {
      for (char *p = ln + 1; *p == ' ';) { const unsigned long v = strtoul(p + 1, &p, 16); log_ram[v >> 8 & (RAM - 1)] = (uint8_t)v; }
      got = 1;
    } else if (ln[0] == 'P') seen_at = sscanf(ln, "P %x %x %x", &seen[0], &seen[1], &seen[2]) == 3;
    else if (ln[0] == 'T') { if (sscanf(ln, "T %u %lld", &at, &frame_at) != 2) at = 0; break; }
  }
  return got;
}
static FILE *late_in;
static unsigned late[4], taken;                              /* tick, the two pads, the fighter from whom on; fighters so far */
static uint32_t in_tick = 1;
static void late_next(void) { if (!late_in || fscanf(late_in, "%u %x %x %u", &late[0], &late[1], &late[2], &late[3]) != 4) late[0] = 0; }
static void pads_late(uint16_t record) {                      /* the logic has just taken the pads for this fighter */
  if (late[0] != in_tick || taken++ < late[3]) return;
  for (int n = 0; n < 2; n++) { game_ram[0x68 + 2 * n] = (uint8_t)late[1 + n]; game_ram[0x69 + 2 * n] = (uint8_t)(late[1 + n] >> 8); }
  const unsigned from = 0x68 + (game_ram[record + 0x1C] & 2u);
  game_ram[record + 0x14] = game_ram[from];
  game_ram[record + 0x15] = game_ram[from + 1];
}
int against_open(const char *log, const char *to, const char *leave, const char *late_pads, int step) {
  for (const char *p = leave; p && *p;) {
    char *e;
    unsigned long a = strtoul(p, &e, 16), b = a;
    if (*e == '-') b = strtoul(e + 1, &e, 16);
    if (e == p || a > b || b >= RAM || (*e && *e != ',')) { fprintf(stderr, "yyh: --against-leave: cannot read %s\n", p); return -1; }
    memset(left + a, 1, b - a + 1);
    p = *e ? e + 1 : e;
  }
  by_step = step;
  if (!(ln = malloc(LINE)) || !(in = fopen(log, "r")) || !(out = fopen(to, "w"))) { fprintf(stderr, "yyh: cannot open %s or %s\n", log, to); return -1; }
  if (late_pads) {
    if (!(late_in = fopen(late_pads, "r"))) { fprintf(stderr, "yyh: cannot open %s\n", late_pads); return -1; }
    late_next();
    content_pads_taken = pads_late;
  }
  next_head();
  return at ? 0 : -1;
}
void against_tick(uint32_t tick, long long shown) {
  if (!in || done) return;
  if (late[0] == tick) late_next();
  if (resumed) {                                             /* the program goes on from a saved state: to its place in the log */
    while (at && at < tick) { frame_was = frame_at; next_head(); }
    fprintf(out, "FROM %u\n", (unsigned)tick); resumed = 0;
  }
  in_tick = tick + 1;
  taken = 0;
  if (at != tick) { fprintf(out, "ORDER tick %u, the log has %u\n", (unsigned)tick, at); done = 1; return; }
  const long long frame = frame_at;
  if (!next_head()) { fprintf(out, "ORDER tick %u has no state in the log\n", (unsigned)tick); done = 1; return; }
  memories(tick);
  if (shown >= 0 && shown != frame) fprintf(out, "F %u %lld %lld\n", (unsigned)tick, shown, frame);
  int n = 0;
  for (uint32_t a = 0; a < RAM; a += 64)
    if (memcmp(game_ram + a, log_ram + a, 64)) for (uint32_t b = a; b < a + 64; b++) n += game_ram[b] != log_ram[b] && !left[b];
  if (n || frame - frame_was != 1) {
    fprintf(out, "%u %lld %d", (unsigned)tick, frame - frame_was, n);
    for (uint32_t a = 0, k = 0; n && a < RAM && k < (by_step ? 4096u : 64u); a++)
      if (game_ram[a] != log_ram[a] && !left[a]) { fprintf(out, " %X:%02X/%02X", (unsigned)a, game_ram[a], log_ram[a]); k++; }
    fputc('\n', out);
  }
  frame_was = frame;
  if (n && by_step) for (uint32_t a = 0; a < RAM; a++) if (!left[a]) game_ram[a] = log_ram[a];
  if (!at) { fprintf(out, "END %u\n", (unsigned)tick); done = 2; }
}
void against_resumed(void) { resumed = 1; if (sounds) fprintf(sounds, "B %llu %llu\n", (unsigned long long)clock_sound(), (unsigned long long)clock_master()); }
int against_close(void) {
  if (out && !done) fprintf(out, "END %u\n", (unsigned)at - 1);     /* the run ended before the log: how far it was held */
  if (in) fclose(in);
  if (late_in) fclose(late_in);
  if (out && fclose(out)) done = 0;
  in = out = late_in = NULL;
  return done == 2 ? 0 : -1;
}

static FILE *rows;
static uint64_t weight[512 * 3];
int rows_open(const char *path) {
  for (uint64_t i = 0; i < 512 * 3; i++) {
    uint64_t z = (i + 1) * 0x9E3779B97F4A7C15u;
    z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9u;
    z = (z ^ z >> 27) * 0x94D049BB133111EBu;
    weight[i] = (z ^ z >> 31) | 1;
  }
  return (rows = fopen(path, "wb")) ? 0 : -1;
}
void rows_tick(uint32_t tick) {
  if (!rows) return;
  const EngFrame *f = eng_frame();
  const uint32_t head[2] = {tick, (uint32_t)f->w};
  uint64_t sum[ENG_FRAME_H] = {0};
  if (f->w <= 512 && f->h == ENG_FRAME_H)
    for (int y = 0; y < f->h; y++) {
      const uint8_t *p = f->rgba + (size_t)y * (size_t)f->w * 4;
      for (int x = 0; x < f->w; x++, p += 4) for (int c = 0; c < 3; c++) sum[y] += p[c] * weight[x * 3 + c];
    }
  fwrite(head, 4, 2, rows);
  fwrite(sum, 8, ENG_FRAME_H, rows);
}
void rows_close(void) { if (rows) fclose(rows); rows = NULL; }

static FILE *states;
static uint8_t *video;
static uint64_t sum_of(const uint8_t *p, size_t n) {
  uint64_t h = 0xCBF29CE484222325u, w;
  for (; n >= 8; p += 8, n -= 8) { memcpy(&w, p, 8); h = (h ^ w) * 0x100000001B3u; h ^= h >> 32; }
  for (; n; n--) h = (h ^ *p++) * 0x100000001B3u;
  return h;
}
int states_open(const char *path) { return (video = malloc(vid_state_size())) && (states = fopen(path, "w")) ? 0 : -1; }
void states_tick(uint32_t tick) {
  if (!states) return;
  vid_state_save(video);
  const uint16_t *tile, *color, *sprite;
  const uint8_t *high;
  vid_memory(&tile, &color, &sprite, &high);
  fprintf(states, "%u %016llx %016llx %016llx\n", (unsigned)tick, (unsigned long long)sum_of(game_ram, RAM), (unsigned long long)sum_of(video, vid_state_size()),
          (unsigned long long)(sum_of((const uint8_t *)tile, 0x10000) + 3 * sum_of((const uint8_t *)color, 512) + 5 * sum_of((const uint8_t *)sprite, 512) + 7 * sum_of(high, 32)));
}
void states_close(void) { if (states) fclose(states); states = NULL; free(video); video = NULL; }
void memory_dump(uint32_t tick, const char *what) {
  char *path;
  if (!what || strtoul(what, &path, 10) != tick || *path != ':') return;
  FILE *f = fopen(path + 1, "wb");
  const uint16_t *tile, *color, *sprite;
  const uint8_t *high;
  vid_memory(&tile, &color, &sprite, &high);
  if (!f) { fprintf(stderr, "yyh: cannot write %s\n", path + 1); return; }
  fwrite(tile, 2, 0x8000, f); fwrite(color, 2, 256, f); fwrite(sprite, 2, 256, f); fwrite(high, 1, 32, f);
  fclose(f);
}

static FILE *strays;
static uint8_t stray_gives;
static uint8_t stray_heard(uint32_t a, int write) {
  fprintf(strays, "%u %c %06X\n", (unsigned)game_ticks() + 1, write ? 'w' : 'r', (unsigned)a);
  return stray_gives;
}
int strays_open(const char *path, int value) {
  if (!(strays = fopen(path, "w"))) return -1;
  stray_gives = (uint8_t)value;
  game_stray = stray_heard;
  return 0;
}
void strays_close(void) { if (strays) fclose(strays); strays = NULL; game_stray = NULL; }

static void sound_written(int channel, int value) { if (channel >= 0) fprintf(sounds, "W %llu %llu %d %d %u\n", (unsigned long long)clock_sound(), (unsigned long long)clock_master(), channel, value, (unsigned)clock_frames() - 1); }
static void sound_asked(int channel, int value) { fprintf(sounds, channel < 0 ? "%u %d %06X\n" : "%u %d %d\n", (unsigned)game_ticks() + 1, channel, value); }
/* pace = original: the game sends its sound data itself, word by word over the ports. Then what counts is what the sound program read there, in the
 * form of the original's recording: "S run" a start of the program, "C run 0 channel value time frame" a value read that changed what the program knows of the port, in cycles of the sound processor since the start; and "W time clock channel value frame", every word the game wrote, by the sound processor's time and the console's clock. */
extern void (*aud_read_hook)(int k, uint8_t v, int changed);
extern uint64_t aud_t;                         /* the sound program's time */
extern uint32_t aud_code_gen;                  /* another one after each load */
static void sound_read(int k, uint8_t v, int changed) {
  static uint32_t gen; static int run = -1;
  if (run < 0 || gen != aud_code_gen) { gen = aud_code_gen; fprintf(sounds, "S %d\n", ++run); }
  if (changed) fprintf(sounds, "C %d 0 %d %d %llu %u\n", run, k, v, (unsigned long long)aud_t, (unsigned)clock_frames() - 1);
}
int sounds_open(const char *path) {
  if (!(sounds = fopen(path, "w"))) return -1;
  if (game_pace) aud_read_hook = sound_read;
  game_sound_asked = game_pace ? sound_written : sound_asked;
  return 0;
}
void sounds_close(void) { if (sounds) fclose(sounds); sounds = NULL; game_sound_asked = NULL; aud_read_hook = NULL; }
