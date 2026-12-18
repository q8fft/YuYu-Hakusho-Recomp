/* yyh_app.c - the yyh program (yyh_app.h): configuration, the player's ROM, content packs, sound, the frame
 * and the host. Holds no game data. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "clock.h"
#include "content.h"
#include "eng_audio.h"
#include "eng_rom.h"
#include "eng_rt.h"
#include "game.h"
#include "game_mem.h"
#include "options.h"
#include "pack.h"
#include "report.h"
#include "yyh_app.h"
#include "against.h"
#include "vid.h"

/* --input FILE: scripted pads instead of the keyboard (checks without a person at the keys). Lines "TICK PAD0 [PAD1]"
 * in hex hold from that tick on, in rising order, "#" begins a remark; the pads set during tick k are taken at its end and read by
 * tick k + 1. A line that says anything else is an error: a damaged file would otherwise be another route. */
static uint32_t (*in_tab)[3];
static size_t in_n, in_pos;
static uint32_t ticks_run;
extern int aud_mix_as_1_2;                              /* audio/aud_mix.c: a check beside release 1.2 */
static int hash_sound, no_sound;
static const char *dump_what;
static int load_input(const char *path) {
  FILE *f = fopen(path, "r");
  if (!f) { fprintf(stderr, "yyh: cannot read input script %s\n", path); return -1; }
  char ln[256];
  size_t cap = 0;
  for (unsigned at = 1; fgets(ln, sizeof ln, f); at++) {
    const int whole = strchr(ln, '\n') || feof(f);
    unsigned long v[3] = {0, 0, 0};
    int n = 0;
    char *p = ln + strspn(ln, " \t"), *end;
    if (whole && strchr("#\r\n", *p)) continue;
    for (; n < 3; n++, p = end + strspn(end, " \t")) { v[n] = strtoul(p, &end, n ? 16 : 10); if (end == p || *p == '-' || !strchr(" \t\r\n#", *end)) break; }
    const unsigned long t = v[0], a = v[1], b = v[2];
    const char *why = !whole || n < 2 || !strchr("\r\n#", *p) ? "is not TICK PAD0 [PAD1]" : a > 0xFFFF || b > 0xFFFF ? "holds a pad of more than 16 bits" :
                      in_n && t < in_tab[in_n - 1][0] ? "goes back in time" : NULL;
    if (why) { fprintf(stderr, "yyh: %s: line %u %s\n", path, at, why); fclose(f); return -1; }
    if (in_n == cap) {
      cap = cap ? cap * 2 : 1024;
      void *q = realloc(in_tab, cap * sizeof *in_tab);
      if (!q) { fclose(f); return -1; }
      in_tab = q;
    }
    in_tab[in_n][0] = t;
    in_tab[in_n][1] = a;
    in_tab[in_n][2] = b;
    in_n++;
  }
  fclose(f);
  return 0;
}

/* ---- sound: rendered per tick on the engine thread into the ring the host drains --------------------------------- */
enum { AUDIO_RATE = 48000 };
static uint32_t snd_fnv = 2166136261u;               /* a running hash of every rendered sample (checks) */
static int sound_start(void) {
  eng_audio_config ac = {AUDIO_RATE, opt_f(OPT_audio_internal_rate), 8};
  if (eng_audio_init(&ac) != 0 || eng_audio_ring_init(AUDIO_RATE, AUDIO_RATE / 4) != 0) return -1;
  eng_audio_state_also(&eng_audio_tick_left, sizeof eng_audio_tick_left);
  eng_audio_state_also(&eng_audio_gain, sizeof eng_audio_gain);
  eng_audio_out_set(opt_i(OPT_limiter), opt_i(OPT_volume));
  return 0;
}
static void sound_tick(void) {
  static float buf[2 * AUDIO_RATE / 30];
  int n = eng_audio_frames_for_tick();
  if (n > AUDIO_RATE / 30) n = AUDIO_RATE / 30;
  eng_audio_render(buf, (size_t)n);
  if (hash_sound)
    for (size_t k = 0; k < (size_t)n * 2 * sizeof(float); k++) snd_fnv = (snd_fnv ^ ((const uint8_t *)buf)[k]) * 16777619u;
  eng_audio_out(buf, n, eng_audio_foreign());
}

/* --digest-out FILE [--digest-every N] (long runs): a line "D tick frame_fnv wram_fnv" every N ticks (default 3600)
 * and one at the end, so two runs of one script can be compared summary by summary */
static FILE *digest_f;
static uint32_t digest_every = 3600;
static uint32_t wram_fnv(void) {
  uint32_t h = 2166136261u;
  for (uint32_t a = 0; a < 0x20000u; a++) h = (h ^ game_ram[a]) * 16777619u;
  return h;
}
static void digest_line(const char *tag) {
  if (digest_f) fprintf(digest_f, "%s %u %08x %08x\n", tag, (unsigned)ticks_run, eng_frame_fnv(eng_frame()), wram_fnv());
}

/* --tick-log FILE: after every tick a line "T tick 0 pads 0" and a line "W" with every work RAM byte that changed
 * (address, value), the format of the recorded original's tick logs; --frame-log FILE:
 * "tick picture-hash sound-hash" per tick */
static FILE *tlog_f, *flog_f, *flog_was;                /* --frame-log-after: another run's frame log; the sound of each tick is summed from that run's sum of the tick before */
static uint8_t tlog_prev[0x20000];
static void frame_log(void) {
  unsigned h;
  if (flog_f) fprintf(flog_f, "%u %08x %08x\n", (unsigned)ticks_run, eng_frame_fnv(eng_frame()), snd_fnv);
  if (flog_was && fscanf(flog_was, "%*u %*x %x", &h) == 1) snd_fnv = h;
}
static void tick_log(void) {
  if (!tlog_f) return;
  fprintf(tlog_f, "T %u %u %04X%04X 0000\nW", (unsigned)(game_pace ? game_ticks() : ticks_run), (unsigned)(game_pace ? clock_frames() - 1 : 0),
          game_pad(0), game_pad(1));
  for (uint32_t a = 0; a < 0x20000u; a++)
    if (game_ram[a] != tlog_prev[a]) { fprintf(tlog_f, " %05X%02X", (unsigned)a, game_ram[a]); tlog_prev[a] = game_ram[a]; }
  fputc('\n', tlog_f);
}

static int write_ppm(const char *path) {
  const EngFrame *fr = eng_frame();
  FILE *f = fopen(path, "wb");
  if (!f) { fprintf(stderr, "yyh: cannot write %s\n", path); return -1; }
  fprintf(f, "P6\n%d %d\n255\n", fr->w, fr->h);
  for (int i = 0; i < fr->w * fr->h; i++) fwrite(fr->rgba + (size_t)i * 4, 1, 3, f);
  fclose(f);
  return 0;
}
/* --shots PREFIX --shot-frames A,B,C..: the frames with these numbers as PREFIX_NNNNNN.ppm, with --shot-wram the work RAM
 * too, as PREFIX_NNNNNN.wram (local checks) */
static const char *shots_pre, *shots_at;
static int shots_wram;
static void shots(void) {
  while (shots_at && *shots_at) {
    char *e;
    unsigned long n = strtoul(shots_at, &e, 10);
    if (n > ticks_run) return;
    if (n == ticks_run) {
      char p[700];
      snprintf(p, sizeof p, "%s_%06lu.ppm", shots_pre, n);
      write_ppm(p);
      if (shots_wram) {
        snprintf(p, sizeof p, "%s_%06lu.wram", shots_pre, n);
        FILE *f = fopen(p, "wb");
        if (f) { fwrite(game_ram, 1, 0x20000, f); fclose(f); }
      }
    }
    shots_at = *e == ',' ? e + 1 : "";
  }
}

/* --test-fault KIND@TICK: the reports' own check needs something to report. early-KIND: before the tick's logic has run */
static const char *test_fault;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winfinite-recursion"
static int deeper(volatile int *p) { volatile int here[512]; here[0] = *p; return deeper(here) + here[0]; }
#pragma GCC diagnostic pop
static int fault_now(int early) {                          /* 1: the game stopped */
  const char *at = strchr(test_fault, '@'), *kind = test_fault + 6 * early;
  volatile int low = 16;
  if (!at || strtoul(at + 1, NULL, 10) != ticks_run || early != !strncmp(test_fault, "early-", 6)) return 0;
  if (!strncmp(kind, "heap", 4)) HeapLock(GetProcessHeap());                          /* as in a fault of malloc itself */
  if (!strncmp(kind, "print", 5)) fprintf(stderr, "%s", (const char *)(uintptr_t)low);   /* with the log's own lock held */
  if (!strncmp(kind, "memory", 6) || !strncmp(kind, "heap", 4)) *(volatile int *)(uintptr_t)low = 1;
  if (!strncmp(kind, "stack", 5)) low = deeper(&low);
  if (!strncmp(kind, "abort", 5)) abort();
  if (!strncmp(kind, "byte", 4)) game_ram[0x1FF00] ^= 1;
  if (!strncmp(kind, "long", 4)) for (const time_t t = time(NULL) + 5; time(NULL) < t;) {}
  return !strncmp(kind, "stop", 4);
}

/* --state-save FRAME:FILE writes the first state from that frame on at which the logic is at rest; --state-load FRAME:FILE, in another run, goes on
 * from it. Checked during development: the rest must be what the original does */
static const char *state_to;
static void state_write(void) {
  if (ticks_run < strtoul(state_to, NULL, 10) || !game_at_rest()) return;
  FILE *f = strchr(state_to, ':') ? fopen(strchr(state_to, ':') + 1, "wb") : NULL;
  const int bad = !f || game_state_save(f);
  if (f) fclose(f);
  fprintf(stderr, bad ? "yyh: state not saved in frame %u\n" : "yyh: state saved in frame %u\n", (unsigned)ticks_run);
  state_to = NULL;
}
static int state_read(const char *from) {
  FILE *f = strchr(from, ':') ? fopen(strchr(from, ':') + 1, "rb") : NULL;
  const int bad = !f || game_state_load(f);
  if (f) fclose(f);
  ticks_run = (uint32_t)strtoul(from, NULL, 10);
  return bad;
}

static int frame_run(void);
static int frame_fn(void *ctx) {
  (void)ctx;
  int rc = frame_run();
  if (test_fault && fault_now(0)) rc = 6;
  report_step_end();
  if (shots_pre) shots();
  return rc;
}
static void tick_begins(void) {                         /* pace = original: where the main loop starts a tick */
  against_tick(game_ticks(), (long long)clock_frames() - 1);
  tick_log();
}
static int frame_run(void) {
  ticks_run++;
  if (in_tab) {
    while (in_pos < in_n && in_tab[in_pos][0] <= ticks_run + 1) in_pos++;
    eng_input.pad[0] = in_pos ? (uint16_t)in_tab[in_pos - 1][1] : 0;
    eng_input.pad[1] = in_pos ? (uint16_t)in_tab[in_pos - 1][2] : 0;
  }
  report_step_begin(ticks_run + 1);
  if (test_fault && fault_now(1)) return 6;
  if (game_tick()) return 6;
  if (!no_sound) sound_tick();
  if (!game_pace) against_tick(ticks_run, -1);
  rows_tick(ticks_run);
  states_tick(ticks_run);
  if (dump_what) memory_dump(ticks_run, dump_what);
  if (digest_f && ticks_run % digest_every == 0) digest_line("D");
  frame_log();
  if (state_to) state_write();
  if (!game_pace) tick_log();                          /* else where the tick begins (game_on_tick) */
  return 0;
}

static const char *arg_value(int argc, char **argv, const char *name) {
  size_t n = strlen(name);
  for (int k = 1; k < argc; k++) {
    if (!strcmp(argv[k], name) && k + 1 < argc) return argv[k + 1];
    if (!strncmp(argv[k], name, n) && argv[k][n] == '=') return argv[k] + n + 1;
  }
  return NULL;
}
static int has_flag(int argc, char **argv, const char *name) {
  for (int k = 1; k < argc; k++) if (!strcmp(argv[k], name)) return 1;
  return 0;
}

static void load_options(int argc, char **argv) {
  const char *p = arg_value(argc, argv, "--cfg");
  if (p) { if (opt_file(p) && !opt_quiet) fprintf(stderr, "yyh: no config file %s\n", p); }
  else if (opt_file("yyh.cfg") && argc > 0 && argv[0]) {   /* next to the exe */
    const char *s1 = strrchr(argv[0], '/'), *s2 = strrchr(argv[0], '\\'), *s = s1 > s2 ? s1 : s2;
    const size_t n = s ? (size_t)(s + 1 - argv[0]) : 0;
    char *path = n ? malloc(n + sizeof "yyh.cfg") : NULL;
    if (path) { memcpy(path, argv[0], n); memcpy(path + n, "yyh.cfg", sizeof "yyh.cfg"); opt_file(path); }
    free(path);
  }
  opt_args(argc, argv);
  opt_settle();
}

const char *yyh_rom_named(int argc, char **argv) {
  opt_quiet = 1;
  load_options(argc, argv);
  opt_quiet = 0;
  return eng_rom_path_from_args(argc, argv);
}

int yyh_run(int argc, char **argv, EngHostStats *stats) {
  report_open(NULL, "development build");                /* unless the delivered program has done it */
  if (has_flag(argc, argv, "--help") || has_flag(argc, argv, "-h")) {
    opt_help(stdout);
    return 0;
  }
  load_options(argc, argv);
  if (has_flag(argc, argv, "--options")) { opt_table(stdout); return 0; }
  EngRomInfo rom;
  const char *path = eng_rom_path_from_args(argc, argv);
  if (!path) {
    fprintf(stderr, "yyh: needs your %s ROM: yyh --rom PATH, or \"rom = PATH\" in yyh.cfg\n", eng_rom_title());
    return 2;
  }
  char rerr[400];
  const int rrc = eng_rom_open(path, &rom, rerr, sizeof rerr);
  if (rrc != ENG_ROM_OK) {
    fprintf(stderr, "yyh: ROM refused: %s\n", rerr);
    return rrc == ENG_ROM_E_OPEN ? 2 : 3;
  }
  game_pace = opt_i(OPT_pace);
  game_on_tick = tick_begins;
  if (sound_start() != 0 || game_start() != 0) {
    fprintf(stderr, "yyh: the engine did not start\n");
    game_stop();
    eng_rom_close();
    return 4;
  }
  const char *packs = opt_s(OPT_packs);                 /* content packs (engine/content): every folder of it */
  if (*packs) yc_load(packs, NULL);
  opt_say(stderr, opt_i(OPT_mode) == 0 && packs_count() > 0);
  for (int k = 1; k + 1 < argc; k++)
    if (!strcmp(argv[k], "--fighter") && yc_force(argv[k + 1])) {
      fprintf(stderr, "yyh: --fighter %s: no such fighter\n", argv[k + 1]);
      game_stop();
      eng_rom_close();
      return 8;
    }
  const char *v, *given = arg_value(argc, argv, "--stray-value");
  if ((v = arg_value(argc, argv, "--stray-log")) != NULL && strays_open(v, given ? (int)strtol(given, NULL, 0) : 0)) fprintf(stderr, "yyh: cannot write %s\n", v);
  aud_mix_as_1_2 = has_flag(argc, argv, "--sound-as-1.2");      /* before --serve: the checks that drive it compare with 1.2 too */
  if (has_flag(argc, argv, "--serve")) {                /* the studio's engine: commands on the standard input */
    const int src = yyh_serve();
    yc_unload();
    game_stop();
    eng_rom_close();
    return src;
  }
  if (has_flag(argc, argv, "--studio")) {               /* the studio in the player's browser */
    const char *at = arg_value(argc, argv, "--port");
    const int src = yyh_studio(argv[0], *packs ? packs : "packs", arg_value(argc, argv, "--pages"), at ? atoi(at) : 0, !has_flag(argc, argv, "--no-open"));
    yc_unload();
    game_stop();
    eng_rom_close();
    return src;
  }
  EngHostCfg cfg;
  memset(&cfg, 0, sizeof cfg);
  char title[96];
  snprintf(title, sizeof title, "%s", eng_rom_title());
  cfg.title = title;
  cfg.headless = has_flag(argc, argv, "--headless");
  cfg.hidden = has_flag(argc, argv, "--hidden");
  cfg.no_audio = has_flag(argc, argv, "--no-audio");
  cfg.digest = stats != NULL;
  eng_detail(opt_i(OPT_detail));
  v = arg_value(argc, argv, "--frames");
  if (v) cfg.max_frames = strtoull(v, NULL, 10);
  v = arg_value(argc, argv, "--hz");                    /* pacing rate; a large value runs unpaced (checks) */
  if (v) cfg.hz = atof(v);
  cfg.scale = opt_i(OPT_scale);
  const char *inp = arg_value(argc, argv, "--input");
  if (inp && load_input(inp) != 0) {
    game_stop();
    eng_rom_close();
    return 2;
  }
  /* a varying boot seed for the game's random numbers in interactive play; checks (--input, --headless) keep 0 */
  uint32_t seed = !inp && !cfg.headless && !has_flag(argc, argv, "--fixed-seed") ? (uint32_t)time(NULL) | 1u : 0;
  int first = -1;
  if ((v = arg_value(argc, argv, "--seed")) != NULL) seed = (uint32_t)strtoul(v, NULL, 0);
  if ((v = arg_value(argc, argv, "--boot-count")) != NULL) first = (int)strtol(v, NULL, 0);
  game_set_entropy(seed, first);
  shots_pre = arg_value(argc, argv, "--shots");
  shots_at = arg_value(argc, argv, "--shot-frames");
  shots_wram = has_flag(argc, argv, "--shot-wram");
  const char *dg = arg_value(argc, argv, "--digest-out");
  if (dg) {
    digest_f = fopen(dg, "w");
    if (!digest_f) fprintf(stderr, "yyh: cannot write %s\n", dg);
    if ((v = arg_value(argc, argv, "--digest-every")) != NULL && atoi(v) > 0) digest_every = (uint32_t)atoi(v);
  }
  if ((v = arg_value(argc, argv, "--tick-log")) != NULL && !(tlog_f = fopen(v, "w"))) fprintf(stderr, "yyh: cannot write %s\n", v);
  if ((v = arg_value(argc, argv, "--frame-log")) != NULL && !(flog_f = fopen(v, "w"))) fprintf(stderr, "yyh: cannot write %s\n", v);
  if ((v = arg_value(argc, argv, "--frame-log-after")) != NULL && !(flog_was = fopen(v, "r"))) { fprintf(stderr, "yyh: cannot read %s\n", v); game_stop(); eng_rom_close(); return 2; }
  hash_sound = flog_f != NULL;
  /* advance without a picture and without sound: the game computes the same */
  vid_drawing(!has_flag(argc, argv, "--no-draw"));
  no_sound = has_flag(argc, argv, "--no-sound");
  if ((v = arg_value(argc, argv, "--row-log")) != NULL && rows_open(v)) fprintf(stderr, "yyh: cannot write %s\n", v);
  if ((v = arg_value(argc, argv, "--state-log")) != NULL && states_open(v)) fprintf(stderr, "yyh: cannot write %s\n", v);
  dump_what = arg_value(argc, argv, "--memory-dump");
  if ((v = arg_value(argc, argv, "--sound-log")) != NULL && sounds_open(v)) fprintf(stderr, "yyh: cannot write %s\n", v);
  /* against a recorded log of the original (used during development) */
  const char *against = arg_value(argc, argv, "--against"), *differs = arg_value(argc, argv, "--against-out");
  if (against && game_pace && !has_flag(argc, argv, "--against-free")) fprintf(stderr, "yyh: --against at pace = original needs --against-free: a log does not say where in the frame a tick began\n"), differs = NULL;
  if (against && (!differs || against_open(against, differs, arg_value(argc, argv, "--against-leave"), arg_value(argc, argv, "--against-late"), !has_flag(argc, argv, "--against-free")))) {
    game_stop();
    eng_rom_close();
    return 2;
  }
  state_to = arg_value(argc, argv, "--state-save");
  if ((v = arg_value(argc, argv, "--state-load")) != NULL) {
    if (state_read(v)) { fprintf(stderr, "yyh: state not loaded: %s\n", v); game_stop(); eng_rom_close(); return 2; }
    against_resumed();
  }
  test_fault = arg_value(argc, argv, "--test-fault");
  EngHostStats local;
  int rc = eng_host_run(&cfg, frame_fn, NULL, stats ? stats : &local);
  if (rc == 6) report_write(game_fault_text());
  const EngAudioOut so = eng_audio_out_count();
  const eng_audio_counts *sc = eng_audio_count();
  if ((!cfg.no_audio && !cfg.headless && (so.empty || so.lost_frames)) || sc->commands_lost || sc->tracks_stopped || sc->clips_missing)
    fprintf(stderr, "yyh: sound: the device found too little %u times (%.0f ms), %.0f ms had no room; %u commands left out, %u songs stopped, %u sounds of a state not found\n",
            (unsigned)so.empty, so.empty_frames / (AUDIO_RATE / 1000.0), so.lost_frames / (AUDIO_RATE / 1000.0), sc->commands_lost, sc->tracks_stopped, sc->clips_missing);
  if (digest_f) {
    digest_line(rc == 0 ? "END" : "STOP");
    if (*game_fault_text()) fprintf(digest_f, "FAULT %s\n", game_fault_text());
    fclose(digest_f);
    digest_f = NULL;
  }
  if (tlog_f) { fclose(tlog_f); tlog_f = NULL; }
  if (flog_f) { fclose(flog_f); flog_f = NULL; }
  if (flog_was) { fclose(flog_was); flog_was = NULL; }
  rows_close();
  states_close();
  strays_close();
  sounds_close();
  if (against && against_close() && rc == 0) rc = 7;        /* the log was not held to its end */
  if (has_flag(argc, argv, "--pace")) {
    const EngHostStats *ps = stats ? stats : &local;
    fprintf(stderr, "pace: %llu frames in %.1f s (%.2f Hz), work p50 %.2f ms p99 %.2f ms max %.2f ms, late %llu\n",
            (unsigned long long)ps->frames, ps->seconds, ps->rate_hz, ps->work_p50_ms, ps->work_p99_ms, ps->work_max_ms,
            (unsigned long long)ps->late_frames);
  }
  const char *crep = arg_value(argc, argv, "--content-report");
  if (crep) {
    FILE *cf = fopen(crep, "w");
    if (cf) { fprintf(cf, "ticks %u\n", (unsigned)ticks_run); yc_report(cf); fclose(cf); }
    else fprintf(stderr, "yyh: cannot write %s\n", crep);
  }
  yc_unload();
  game_stop();
  eng_rom_close();
  const char *shot = arg_value(argc, argv, "--shot");   /* the last presented frame as a PPM (local checks) */
  if (shot && rc >= 0) write_ppm(shot);
  if (rc < 0) return 5;
  return rc;
}
