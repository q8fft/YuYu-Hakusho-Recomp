/* sound_log.c - hashes of what the mixer makes, at its own 32,000 samples a second and before anything is done to it for
 * the device: the base line of a version's sound. The engine's code is taken as it is; the linker
 * hands every sample over (-Wl,--wrap=aud_mix_sample). Holds no game data, and writes none: only hashes.
 *
 *     sound_log bank ROM OUT [--plant] [--as-1.2]        the game's songs, effects and voices, one after the other
 *     sound_log run OUT [--plant] ARGS...     the program itself with ARGS (a route's pads, as the checks give them)
 *     sound_log against LOG OUT [--late] ARGS...   the same with pace = original in ARGS, held against the original's recorded run
 *     sound_log turn ROM                      pace = original across 2^32 samples (37 hours of play)
 *
 * turn: a song that plays is taken over into the original's pace, once at a time far from the turn and once a second before it, and
 * goes on for three seconds; in the middle the state is saved and loaded. Both must give the same samples.
 *
 * against: LOG is a recorded log of both sides of the sound ports (recorded during development; not part of this source).
 * Compared in order, each with its cycle of the sound clock: every access of the game to the ports (read or write, port, value), and
 * every write of the engine's sound side to the registers of the sound chip. OUT gets the samples' hashes, ten seconds each
 * (during development they were held against those of the original's own writes). --late: from the first second on the game's writes come a
 * cycle late (it must be found). Exit 0 equal, 1 not.
 *
 * Lines: "NAME FROM-SECOND SAMPLES HASH PEAK". --plant: one sample in the middle is one step off (the check must see it).
 * --events FILE: what was written to the chip's registers and what the mixer heard, by sample. It holds what a song does:
 * for a temporary folder only.
 * --as-1.2: without the registers that the chip reads a sample early (aud_mix.c): the wave of release 1.2. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aud_internal.h"
#include "eng_rom.h"
#include "game.h"
#include "game_rt.h"
#include "yyh_app.h"

enum { RATE = 32000, BOOT = 0xB78000, FIGHTERS = 20 };
static FILE *out;
static char name[64];
static uint32_t hash, from, every, peak;
static uint32_t count, most;                       /* most: turn: more than these cannot be right */
static int plant;
static uint64_t total;

static void line(void) {
  if (count) fprintf(out, "%s %u %u %08x %u\n", name, (unsigned)(from / RATE), (unsigned)count, (unsigned)hash, (unsigned)peak);
  from += count;
  count = peak = 0;
  hash = 2166136261u;
}
static void begin(const char *n, uint32_t seconds) {
  snprintf(name, sizeof name, "%s", n);
  every = seconds * RATE;
  from = count = peak = 0;
  hash = 2166136261u;
}
/* ---- --events: each change of the chip's registers, as the sequencer wrote it ('W') and as the mixer heard it ('H'), and the keys ('K' on,
 * 'k' off: the voices), with the sample it stood in first. Eight bytes each: the sample, the kind, the register, the value, 0 */
static FILE *events;
static uint32_t made;                              /* samples of the game's own sound so far */
static void event(int kind, int reg, int v) {
  const uint8_t e[8] = {(uint8_t)made, (uint8_t)(made >> 8), (uint8_t)(made >> 16), (uint8_t)(made >> 24), (uint8_t)kind, (uint8_t)reg, (uint8_t)v, 0};
  if (fwrite(e, 8, 1, events) != 1) { fprintf(stderr, "sound_log: the events cannot be written\n"); exit(2); }
}
static void changes(int kind, uint8_t *was, const uint8_t *now) {
  if (!memcmp(was, now, 128)) return;
  for (int i = 0; i < 128; i++) if (was[i] != now[i]) event(kind, i, now[i]);
  memcpy(was, now, 128);
}
static void written(uint8_t *reg) {
  const aud_seq *s = aud_p;
  memset(reg, 0, 128);
  for (int c = 0; c < 8; c++) {
    if (c < s->n) aud_vout_regs(&s->vo[c], reg + 16 * c);
    reg[16 * c + 15] = (uint8_t)s->fir[c];
  }
  reg[0x0C] = (uint8_t)s->dsp_mvol_l; reg[0x1C] = (uint8_t)s->dsp_mvol_r; reg[0x2C] = (uint8_t)s->dsp_evol_l; reg[0x3C] = (uint8_t)s->dsp_evol_r;
  reg[0x6C] = s->dsp_flg; reg[0x0D] = (uint8_t)s->dsp_efb; reg[0x3D] = (uint8_t)s->dsp_non; reg[0x4D] = (uint8_t)s->dsp_eon;
  reg[0x5D] = s->dir_page; reg[0x6D] = s->dsp_esa; reg[0x7D] = s->dsp_edl;
}
void __real_aud_mix_keyon(uint32_t mask);
void __wrap_aud_mix_keyon(uint32_t mask);
void __wrap_aud_mix_keyon(uint32_t mask) { if (events && aud_cur == aud_p) event('K', 0x4C, (int)(mask & 255)); __real_aud_mix_keyon(mask); }
void __real_aud_mix_keyoff(uint32_t mask);
void __wrap_aud_mix_keyoff(uint32_t mask);
void __wrap_aud_mix_keyoff(uint32_t mask) { if (events && aud_cur == aud_p) event('k', 0x5C, (int)(mask & 255)); __real_aud_mix_keyoff(mask); }

void __real_aud_mix_sample(int32_t *l, int32_t *r);
void __wrap_aud_mix_sample(int32_t *l, int32_t *r);
void __wrap_aud_mix_sample(int32_t *l, int32_t *r) {
  static uint8_t wrote[128], heard[128];
  uint8_t now[128];
  const int note = events && aud_cur == aud_p;
  if (note) { written(now); changes('W', wrote, now); }
  __real_aud_mix_sample(l, r);
  if (note) { aud_mix_heard(now); changes('H', heard, now); made++; }
  const int32_t v[2] = {*l + (plant && ++total == 500000), *r};
  if (aud_cur != aud_p) return;                  /* a pack's song: not the game's own sound */
  for (int k = 0; k < 2; k++) {
    const uint32_t a = (uint32_t)(v[k] < 0 ? -v[k] : v[k]);
    if (a > peak) peak = a;
    for (int b = 0; b < 2; b++) hash = (hash ^ (uint8_t)((uint32_t)v[k] >> 8 * b)) * 16777619u;
  }
  if (++count == every) line();
  if (most && count > most) { printf("more samples than the time holds: it goes on for ever\nDIFFER\n"); exit(1); }
}

/* ---- against the original's recorded run ---- */
typedef struct { uint64_t t; uint8_t kind, at, v; } Ev;       /* kind: 'R', 'W' the game's accesses, 'E' a register */
typedef struct { Ev *e; size_t n, cap, at, late, wrong, untimed; uint64_t last; const char *what; } Run;
static Run ports = {.what = "accesses of the game to the ports"}, regs = {.what = "writes to the sound chip"};
static int against, late;
static void keep(Run *r, uint64_t t, int kind, unsigned at, unsigned v) {
  if (r->n == r->cap) {
    r->cap = r->cap ? 2 * r->cap : 1u << 20;
    if (!(r->e = realloc(r->e, r->cap * sizeof *r->e))) { fprintf(stderr, "sound_log: out of memory\n"); exit(2); }
  }
  r->e[r->n++] = (Ev){t, (uint8_t)kind, (uint8_t)at, (uint8_t)v};
}
/* The two bytes of one 16-bit access have the same cycle, and the recorder wrote them down the other way round: neither side of the ports can
 * tell which came first, so what has one cycle is put in order of kind and port, in the log and here. */
static int before(const Ev *a, const Ev *b) { return a->t == b->t && (a->kind != b->kind ? a->kind < b->kind : a->at < b->at); }
static void in_order(Ev *e, size_t n) {
  for (size_t i = 1; i < n; i++)
    for (size_t k = i; k > 0 && before(&e[k], &e[k - 1]); k--) { const Ev x = e[k]; e[k] = e[k - 1]; e[k - 1] = x; }
}
static int read_log(const char *path) {
  char ln[256];
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  while (fgets(ln, sizeof ln, f)) {
    unsigned long long m, t;
    unsigned v, at;
    if (strncmp(ln, "[pl] ", 5)) continue;
    if (ln[5] == 'C' && sscanf(ln + 7, "%x %llu %llu %u", &v, &m, &t, &at) == 4) keep(&ports, t, ln[6], at, v);
    else if (ln[5] == 'S' && ln[6] == 'E' && sscanf(ln + 7, "%x %llu %x", &v, &t, &at) == 3) keep(&regs, t, 'E', at, v);
    else continue;
  }
  fclose(f);
  in_order(ports.e, ports.n);
  return ports.n && regs.n ? 0 : -1;
}
static void seen(Run *r, uint64_t t, int kind, unsigned at, unsigned v) {
  r->last = t;
  if (r->at >= r->n) { r->at++; return; }            /* the run goes on after the log's end */
  const Ev *e = &r->e[r->at++];
  if (e->kind == kind && e->at == at && e->v == (uint8_t)v && e->t == t) return;
  const int other = e->kind != kind || e->at != at || e->v != (uint8_t)v;
  if (!other && !e->t) { r->untimed++; return; }      /* the recorder's sound clock stood still until the first write: no time to compare */
  if (other) r->wrong++; else r->late++;
  if (r->wrong + r->late <= 12)
    printf("  %s #%zu: the engine %c %02X = %02X at %llu, the original %c %02X = %02X at %llu (%+lld)\n", r->what, r->at - 1, kind, at, v,
           (unsigned long long)t, e->kind, e->at, e->v, (unsigned long long)e->t, (long long)(t - e->t));
}
static Ev wait_[64];
static size_t nwait;
static void out_of_wait(void) {
  in_order(wait_, nwait);
  for (size_t i = 0; i < nwait; i++) seen(&ports, wait_[i].t, wait_[i].kind, wait_[i].at, wait_[i].v);
  nwait = 0;
}
static void access_(uint64_t t, int kind, unsigned at, unsigned v) {
  if (nwait && (wait_[0].t != t || nwait == sizeof wait_ / sizeof *wait_)) out_of_wait();
  wait_[nwait++] = (Ev){t, (uint8_t)kind, (uint8_t)at, (uint8_t)v};
}
static int told(const Run *r) {
  /* short: the run did not come to every event of the log. Not by the log's last time: that is the later of both kinds, and the game can leave
   * the ports alone for longer than the sound program leaves the chip */
  const int short_ = r->at < r->n;
  printf("%zu of %zu %s: %zu others, %zu at another time, %zu without a time in the record%s; ", r->at < r->n ? r->at : r->n, r->n, r->what, r->wrong, r->late, r->untimed, short_ ? ", THE RUN ENDS BEFORE THE LOG" : "");
  return !r->wrong && !r->late && !short_;
}
void __real_eng_audio_port_write_at(int port, uint8_t v, uint64_t t);
void __wrap_eng_audio_port_write_at(int port, uint8_t v, uint64_t t);
void __wrap_eng_audio_port_write_at(int port, uint8_t v, uint64_t t) {
  if (against) access_(t, 'W', (unsigned)port, v);
  __real_eng_audio_port_write_at(port, v, t + (late && t > 1024000u));
}
uint8_t __real_eng_audio_port_read_at(int port, uint64_t t);
uint8_t __wrap_eng_audio_port_read_at(int port, uint64_t t);
uint8_t __wrap_eng_audio_port_read_at(int port, uint64_t t) {
  const uint8_t v = __real_eng_audio_port_read_at(port, t + (late && t > 1024000u));
  if (against) access_(t, 'R', (unsigned)port, v);
  return v;
}
void __real_aud_mix_post(uint8_t reg, uint8_t v, uint64_t cycle);
void __wrap_aud_mix_post(uint8_t reg, uint8_t v, uint64_t cycle);
void __wrap_aud_mix_post(uint8_t reg, uint8_t v, uint64_t cycle) {
  if (against) seen(&regs, cycle, 'E', reg, v);
  __real_aud_mix_post(reg, v, cycle);
}

static void play(double seconds) {
  static float b[2 * 320];
  for (int n = (int)(seconds * 100); n > 0; n--) eng_audio_render_internal(b, 320);
}
static void fresh(void) {
  static const eng_audio_config c = {48000, 32000.0, 8};
  if (eng_audio_init(&c)) exit(1);
  snd_load(BOOT >> 16, BOOT & 0xFFFF);
}
static void load(u32 a) { snd_load((u8)(a >> 16), (u16)a); }
/* an effect is as loud as the running song says: song 2 of the first data is a rest that never ends */
static void quiet_song(void) { snd_command(0, 2); play(0.5); }
static u32 entry(u32 table, int n) { return (u32)mem8(table + 3u * n) | (u32)mem8(table + 3u * n + 1) << 8 | (u32)mem8(table + 3u * n + 2) << 16; }

/* the places of the songs' data (engine/content/song.c) */
static const u32 SONG[] = {
  0xBFB842, 0xB6EBD0, 0xBEFE6E, 0xBFC3EF, 0xBFA4C6, 0xBFC15F, 0xBDF614, 0xBEF645, 0xBFA035, 0xBED890, 0xBFB105, 0xBEEDF1,
  0xB88000, 0xB6D868, 0xB98000, 0xBFD25B, 0xBFDBE8, 0xBFDAB1, 0xBFD8F8, 0xBFBECD, 0xB6F2F2, 0xBF8000, 0xB9F157, 0xBEE3AC,
  0xBFCB5F, 0xB6F18F, 0xB6E522, 0xB6E9A6, 0xB6F52B, 0xB6F364};
/* a fighter's sounds: the samples, the directories of side 1 and 2, the notes, the starts of side 1 and 2
 * (as worked out from the original); side 2 reads the same samples and notes from their inner head, 4 bytes on */
enum { T_SAMPLES = 0x80ADEC, T_DIR1 = 0x80AE28, T_DIR2 = 0x80AE64, T_NOTES = 0x80AEF3, T_START1 = 0x80AF32, T_START2 = 0x80AF71 };

static int bank(const char *rom) {
  EngRomInfo info;
  char err[300], n[64];
  if (eng_rom_open(rom, &info, err, sizeof err)) { fprintf(stderr, "sound_log: %s\n", err); return 77; }
  for (int b = 0; b < 256; b++) game_bank[b] = eng_rom_bank(b);
  for (int mode = 0; mode < 2; mode++)            /* all 8 voices to the song; then as in a battle, 5 and the effects */
    for (int s = 0; s < (int)(sizeof SONG / sizeof *SONG); s++) {
      fresh();
      snprintf(n, sizeof n, "song-%02d-%s", s, mode ? "battle" : "full");
      snd_command(0, 0xFF);
      load(SONG[s]);
      snd_command(0, mode ? 0x84 : 0x83);
      snd_command(0, 1);
      begin(n, 10);
      play(mode ? 30 : 120);
      line();
    }
  for (int ch = 1; ch <= 3; ch++)
    for (int e = 1; e < 32; e++) {
      fresh();
      quiet_song();
      snprintf(n, sizeof n, "effect-%02d-%d", e, ch);
      begin(n, 4);
      snd_command(ch, (u8)e);
      play(3);
      snd_command(ch, 0);                          /* and its stop */
      play(1);
      line();
    }
  for (int f = 0; f < FIGHTERS; f++)
    for (int ch = 1; ch <= 3; ch++) {
      for (int v = 0x20; v < 0x40; v++) {
        fresh();
        snd_command(0, 0xFF); load(entry(T_SAMPLES, f));
        snd_command(0, 0xFF); load(entry(T_SAMPLES, f) + 4);
        snd_command(0, 0xFF); load(entry(T_DIR1, f));
        snd_command(0, 0xFF); load(entry(T_DIR2, f));
        snd_command(0, 0xFF); load(entry(T_NOTES, f));
        snd_command(0, 0xFF); load(entry(T_NOTES, f) + 4);
        snd_command(0, 0xFF); load(entry(T_START1, f));
        snd_command(0, 0xFF); load(entry(T_START2, f));
        quiet_song();
        snprintf(n, sizeof n, "voice-%02d-%02X-%d", f, v, ch);
        begin(n, 1000);
        snd_command(ch, (u8)v);
        play(1.5);
        line();
      }
    }
  eng_audio_shutdown();
  eng_rom_close();
  return 0;
}

static uint32_t heard_from(const uint8_t *state, size_t n, uint64_t sample) {
  static const eng_audio_config c = {48000, 32000.0, 8};
  static float b[2 * 1000];
  eng_audio_init(&c);
  eng_audio_timed(1);
  if (eng_audio_state_check(state, n)) { printf("the state is refused: %s\n", eng_audio_state_why()); return 0; }
  eng_audio_state_load(state, n);
  uint64_t t = sample * 32 + 3;
  begin("turn", 0);
  most = 200000;
  for (int k = 0; k < 180; k++) {
    eng_audio_run_to(t += 17088);
    eng_audio_render(b, 798);
    if (k == 59 || k == 90) {
      const size_t m = eng_audio_state_size();
      uint8_t *s = malloc(m);
      eng_audio_state_save(s);
      if (eng_audio_state_check(s, m)) { printf("after %d frames the state is refused: %s\n", k, eng_audio_state_why()); free(s); return 0; }
      eng_audio_state_load(s, m);
      free(s);
    }
  }
  printf("from sample %llu: %u samples, hash %08x, peak %u\n", (unsigned long long)sample, (unsigned)count, (unsigned)hash, (unsigned)peak);
  fflush(stdout);
  return peak ? hash : 0;
}
static int turn(const char *rom) {
  EngRomInfo info;
  char err[300];
  if (eng_rom_open(rom, &info, err, sizeof err)) { fprintf(stderr, "sound_log: %s\n", err); return 77; }
  for (int b = 0; b < 256; b++) game_bank[b] = eng_rom_bank(b);
  fresh();
  snd_command(0, 0xFF); load(SONG[0]); snd_command(0, 0x84); snd_command(0, 1);
  play(2);
  const size_t n = eng_audio_state_size();
  uint8_t *state = malloc(n);
  eng_audio_state_save(state);
  const uint32_t far_ = heard_from(state, n, 1000000), near_ = heard_from(state, n, 0xFFFFFFFFu - 32000u);
  free(state);
  printf("%s\n", far_ && far_ == near_ ? "EQUAL" : "DIFFER");
  return !(far_ && far_ == near_);
}

int main(int argc, char **argv) {
  if (argc == 3 && !strcmp(argv[1], "turn")) return turn(argv[2]);
  const int songs = argc > 3 && !strcmp(argv[1], "bank"), run = argc > 3 && !strcmp(argv[1], "run");
  against = argc > 4 && !strcmp(argv[1], "against");
  if (against) {
    if (read_log(argv[2])) { printf("no log %s (exit 77)\n", argv[2]); return 77; }
    argv++; argc--;
  }
  if (!songs && !run && !against) { fprintf(stderr, "usage: sound_log bank ROM OUT [--plant] | run OUT [--plant] ARGS... | against LOG OUT [--late] ARGS... | turn ROM\n"); return 2; }
  int at = songs ? 4 : 3;
  for (; at < argc; at++)
    if (!strcmp(argv[at], "--plant")) plant = 1;
    else if (!strcmp(argv[at], "--late")) late = 1;
    else if (!strcmp(argv[at], "--as-1.2")) aud_mix_as_1_2 = 1;
    else if (!strcmp(argv[at], "--events") && at + 1 < argc) {
      if (!(events = fopen(argv[++at], "wb"))) { fprintf(stderr, "sound_log: cannot write %s\n", argv[at]); return 2; }
    }
    else break;
  out = fopen(argv[songs ? 3 : 2], "w");
  if (!out) { fprintf(stderr, "sound_log: cannot write %s\n", argv[songs ? 3 : 2]); return 2; }
  int rc;
  if (songs) rc = bank(argv[2]);
  else {
    begin("route", against ? 10 : 30);
    game_set_logic(&game_logic);
    argv[at - 1] = argv[0];
    /* the program sets aud_mix_as_1_2 from its own switch at its start (yyh_app.c): --as-1.2 is handed over as that switch */
    static char *args[256];
    int n = 0;
    for (int i = at - 1; i < argc && n < 254; i++) args[n++] = argv[i];
    if (aud_mix_as_1_2) args[n++] = (char *)"--sound-as-1.2";
    rc = yyh_run(n, args, NULL);
    line();
  }
  fclose(out);
  if (events) { event('.', 0, 0); if (fclose(events)) { fprintf(stderr, "sound_log: the events cannot be written\n"); return 2; } }   /* '.': the run's end */
  if (against && !rc) {
    out_of_wait();
    const int a = told(&ports), b = told(&regs);
    printf("%u commands lost - %s\n", eng_audio_count()->commands_lost, a && b ? "EQUAL" : "DIFFER");
    rc = !(a && b);
  }
  return rc;
}
