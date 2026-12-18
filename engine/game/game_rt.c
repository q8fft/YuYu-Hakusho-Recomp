/* game_rt.c - the engine under the game's logic (game_rt.h, game.h): memory, routines by address, the logic's own
 * thread of execution, the frame. Holds no game data. */
#ifndef _WIN32
#error "game_rt.c: the logic runs on a Windows fiber"
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eng_audio.h"
#include "eng_rom.h"
#include "eng_rt.h"
#include "content.h"
#include "clock.h"
#include "game.h"
#include "game_rt.h"
#include "game_state.h"
#include "space.h"

u8 game_ram[0x20000];
const u8 *game_bank[256];
u16 band_at;
typedef struct { u8 events; u16 pad[4]; u8 entropy_second; u16 entropy; } Frame;
static Frame G;
static uint32_t ticks;
static char fault[200];
static int in_logic, dead;
static const char *where = "start";
static void *main_fiber, *logic_fiber;
static int converted;
static jmp_buf frame_out;                      /* a fault in the frame work (on the main fiber) */
static void (*logic_entry)(void);

/* ---- memory ---------------------------------------------------------------------------------------------------------- */
/* addresses where the game has nothing: reading gives 0, writing does nothing; the first of each is worth a line */
u8 (*game_stray)(u32 a, int write);            /* checks (app/against.c): hears of each, says what a read gives */
static void stray(const char *what, u32 a) {
  static int said;
  if (said < 8) { said++; fprintf(stderr, "yyh: %s at %06X, where the game has nothing (frame %u)\n", what, (unsigned)a, (unsigned)ticks); }
}
u8 mem8_far(u32 a) {
  int ok;
  const u8 v = space_read(a, &ok);
  if (ok) return v;
  if (a > 0xFFFFFF) return mem8(a & 0xFFFFFF);
  if ((a & 0x408000) == 0x400000 && game_bank[a >> 16]) return game_bank[a >> 16][a & 0x7FFF];   /* from bank $40 on the cartridge answers in both halves */
  stray("a read", a);
  return game_stray ? game_stray(a, 0) : 0;
}
uint32_t clocks_high(uint32_t a) { return (a & 0xFFFF) < 0x2000 && space_at((a & 0xFF0000) | 0x2000) ? 8 : 6; }
void set8_far(u32 a, u8 v) {
  if (space_write(a, v)) return;
  if (a > 0xFFFFFF) { set8(a & 0xFFFFFF, v); return; }
  stray("a write", a);
  if (game_stray) game_stray(a, 1);
}

void block_move(int to, int from, int step, int short_index, int clocks, u16 *a, u16 *x, u16 *y) {
  const u16 m = short_index ? 0xFF : 0xFFFF;
  u16 n = *a, s = *x, d = *y;
  do {                                         /* each byte a step of its own: an event may come between two */
    CLOCK(0, 0, 0);
    game_clock += (unsigned)clocks + clocks8((u32)to << 16 | d) + clocks8((u32)from << 16 | s);
    set8((u32)to << 16 | d, mem8((u32)from << 16 | s));
    s = (u16)((s + step) & m);
    d = (u16)((d + step) & m);
  } while (n--);
  *a = 0xFFFF;
  *x = s;
  *y = d;
}

/* ---- faults ----------------------------------------------------------------------------------------------------------- */
static const char *const FAULT[] = {"?", "a jump into memory that holds no program", "a stack use that has no meaning here",
  "restored widths that were never saved", "decimal arithmetic", "a jump through an unknown pointer",
  "a value outside its jump table", "a routine that left other widths than its caller expects",
  "a place the program never reaches", "a return from an event outside one", "an operation the game does not have",
  "a return with values still saved", "a routine the data names that does not exist", "a wait outside the logic",
  "an inconsistency in the generated program"};
const char *game_fault_text(void) { return fault; }
void game_fault(int code, u32 pc) {
  if (code < 0 || code >= (int)(sizeof FAULT / sizeof *FAULT)) code = 0;
  snprintf(fault, sizeof fault, "%s (at %06X, frame %u, in the %s)", FAULT[code], (unsigned)pc, (unsigned)ticks, where);
  fprintf(stderr, "yyh: the game stopped: %s\n", fault);
  dead = 1;
  if (in_logic) for (;;) { in_logic = 0; SwitchToFiber(main_fiber); }
  longjmp(frame_out, 1);
}

static const GameLogic *logic;
void game_set_logic(const void *l) { logic = l; }

/* ---- routines the game's data names -------------------------------------------------------------------------------------- */
void game_run(u32 pc, int mode, int bank, int base, GameRegs *q) {
  const u32 key = pc & 0x7FFFFF;
  if ((pc & 0xFFFF) < 0x8000 && content_run(pc & 0xFFFF, q)) return;   /* an entry content added to a jump table */
  int lo = 0, hi = logic->count;
  while (lo < hi) {
    const int m = (lo + hi) / 2;
    if (logic->routines[m].pc < key) lo = m + 1; else hi = m;
  }
  if (bank < 0) bank = q->bank;
  if (base < 0) base = q->base;
  const GameRoutine *best = 0;
  for (; lo < logic->count && logic->routines[lo].pc == key; lo++) {
    const GameRoutine *r = &logic->routines[lo];
    if (r->mode != mode || (r->bank >= 0 && r->bank != bank) || (r->base >= 0 && r->base != base)) continue;
    if (!best || (r->bank >= 0) + (r->base >= 0) > (best->bank >= 0) + (best->base >= 0)) best = r;
  }
  if (!best) game_fault(12, pc);
  q->bank = (u8)bank;
  q->base = (u16)base;
  const int outside = !in_logic;               /* a tool looks at the game's work: it takes no time */
  if (outside) clock_aside(1);
  best->fn(q);
  if (outside) clock_aside(0);
  if (best->exit_mode != 0xFF) q->mode = best->exit_mode;
  if (best->exit_bank >= 0) q->bank = (u8)best->exit_bank;
  if (best->exit_base >= 0) q->base = (u16)best->exit_base;
}

/* ---- the logic's thread --------------------------------------------------------------------------------------------------- */
static void CALLBACK logic_proc(void *p) {
  (void)p;
  in_logic = 1;
  logic_entry();
  game_fault(8, 0);
}
/* GetCurrentFiber() reads the thread block through %gs; GCC takes that for an out-of-bounds read */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
static void *current_fiber(void) { return GetCurrentFiber(); }
#pragma GCC diagnostic pop

static int logic_start(void (*entry)(void)) {
  if (logic_fiber) DeleteFiber(logic_fiber);
  logic_fiber = NULL;
  if (!main_fiber) {
    if (IsThreadAFiber()) main_fiber = current_fiber();
    else { main_fiber = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH); converted = main_fiber != NULL; }
    if (!main_fiber) return -1;
  }
  logic_entry = entry;
  logic_fiber = CreateFiberEx(64 * 1024, 4 * 1024 * 1024, FIBER_FLAG_FLOAT_SWITCH, logic_proc, NULL);
  dead = 0;
  fault[0] = 0;
  return logic_fiber ? 0 : -1;
}
static void give_way(void) {
  in_logic = 0;
  SwitchToFiber(main_fiber);
  in_logic = 1;
}
void game_wait(int what, int turn) {
  if (!in_logic) game_fault(13, 0);
  /* fast: a band or a frame: both have run when the next frame's logic starts */
  if (game_pace) clock_idle(turn, what == WAIT_FRAME); else give_way();
}
void (*game_on_tick)(void);
void game_tick_start(void) {
  if (!game_pace) return;
  clock_tick();
  content_tick();
  ticks++;
  if (game_on_tick) game_on_tick();
}
void game_logic_end(void) {                    /* fast: game_tick does it */
  if (!game_pace) return;
  clock_aside(1);
  content_frame();
  clock_aside(0);
}

/* ---- events, input, chance ------------------------------------------------------------------------------------------------- */
enum { EV_PADS = 0x01, EV_BAND = 0x20, EV_FRAME = 0x80, LINES = 262, LINE_END = 225 };
void frame_events(u8 v) { G.events = v; clock_events_set(v, band_at); }
void band_line(u16 line) { band_at = line & 0x1FF; clock_events_set(G.events, band_at); }
void frame_events_hold(int on) { clock_hold(on); }
u16 pad_state(int n) { return n >= 0 && n < 4 ? G.pad[n] : 0; }
uint16_t game_pad(int n) { return pad_state(n); }

static uint32_t seed, seed_given;
static int seed_first = -1;
void game_set_entropy(uint32_t s, int first) { seed = seed_given = s; seed_first = first; if (first >= 0) seed = 1; }
uint32_t game_seed(void) { return seed_given; }
/* the two bytes the game starts its random numbers from: a value from 0 to 339, low byte first */
u8 entropy_byte(void) {
  if (!seed) return 0;
  if (!G.entropy_second) {
    seed = seed * 1103515245u + 12345u;
    G.entropy = seed_first >= 0 ? (u16)seed_first : (u16)((seed >> 8) % 340);
  }
  G.entropy_second ^= 1;
  return G.entropy_second ? (u8)G.entropy : (u8)(G.entropy >> 8);
}

/* ---- sound -------------------------------------------------------------------------------------------------------------------- */
int game_quiet;
void (*game_quiet_sound)(int channel, u8 v);
void (*game_sound_asked)(int channel, int value);
void snd_command(int channel, u8 v) {
  if (game_quiet) { if (game_quiet_sound) game_quiet_sound(channel, v); return; }
  if (game_sound_asked) game_sound_asked(channel, v);
  const int at_ports = clock_runs();   /* the game itself speaks, and its words take their time */
  if (channel && content_sound(channel, v)) { if (at_ports) clock_echo[channel] = (u16)(0x100 | v); return; }
  if (at_ports) { clock_echo[channel] = 0; eng_audio_port_write_at(channel, v, clock_sound()); return; }
  if (channel == 0 && v >= 0xFE) eng_audio_stop();                  /* the game's word before it loads sound data */
  else eng_audio_command(channel, v);
}
u8 snd_port(int channel) {
  return !clock_runs() ? 0 : clock_echo[channel] ? (u8)clock_echo[channel] : eng_audio_port_read_at(channel, clock_sound());
}
u16 snd_ports(void) { const u8 lo = snd_port(0); return (u16)(lo | snd_port(1) << 8); }
u32 song_shift_now;
u16 song_from(u8 bank, u16 at) {
  u8 b = bank;
  content_song(&b, &at);
  song_shift_now = (u32)(b - bank) << 16;
  return at;
}
void snd_load(u8 bank, u16 at) {
  static u8 block[0x10000];
  if (game_quiet) return;
  if (game_sound_asked) game_sound_asked(-1, bank << 16 | at);
  content_song(&bank, &at);
  u32 a = (u32)bank << 16 | at;
  for (;;) {
    u8 h[4];
    for (int i = 0; i < 4; i++) { h[i] = mem8(a); a = (a & 0xFFFF) == 0xFFFF ? a + 0x8001 : a + 1; }
    const u32 n = (u32)h[0] | (u32)h[1] << 8;
    const u16 to = (u16)(h[2] | h[3] << 8);
    if (!n) { eng_audio_start(); return; }
    for (u32 i = 0; i < n; i++) { block[i] = mem8(a); a = (a & 0xFFFF) == 0xFFFF ? a + 0x8001 : a + 1; }
    eng_audio_bank_put(to, block, n);
  }
}

/* ---- the frame ------------------------------------------------------------------------------------------------------------------- */
static void take_pads(void) { if (G.events & EV_PADS) for (int n = 0; n < 4; n++) G.pad[n] = eng_input.pad[n]; }
static void frame_shown(void) { eng_audio_run_to(clock_sound()); give_way(); }
static void on_frame(void) { where = "frame handler"; logic->frame(); where = "logic"; }
static void on_band(void) { where = "band programs"; logic->band(); where = "logic"; }

int game_tick(void) {
  if (dead || !logic_fiber) return 1;
  if (game_pace) {                             /* to where the next frame begins, wherever the logic stands */
    SwitchToFiber(logic_fiber);
    return dead;
  }
  where = "logic";
  vid_at_line(1);
  SwitchToFiber(logic_fiber);
  if (dead) return 1;
  content_frame();
  if (setjmp(frame_out)) { where = "host"; return 1; }
  where = "band programs";
  for (int prev = -1; G.events & EV_BAND;) {                 /* as many as the game asks for: the line only goes down the picture */
    const int line = band_at;
    if (line <= prev || line >= LINES) break;
    vid_run_lines(line);
    vid_at_line(line < LINE_END ? line + 1 : 1);
    logic->band();
    prev = line;
  }
  where = "frame handler";
  vid_frame_end();
  take_pads();
  if (G.events & EV_FRAME) logic->frame();
  where = "host";
  ticks++;
  return 0;
}
uint32_t game_ticks(void) { return ticks; }

int game_start(void) {
  memset(game_ram, 0, sizeof game_ram);
  memset(&G, 0, sizeof G);
  band_at = 0x1FF;
  ticks = 0;
  for (int b = 0; b < 256; b++) game_bank[b] = eng_rom_bank(b);
  if (vid_init(mem8) != 0) return -1;
  clock_start(game_pace, &(ClockWork){on_frame, on_band, frame_shown, take_pads});
  eng_audio_timed(game_pace);
  vid_on_sprites = game_pace ? content_shown : NULL;
  return logic_start(logic->boot);
}
void game_stop(void) {
  if (in_logic) return;
  if (logic_fiber) DeleteFiber(logic_fiber);
  logic_fiber = NULL;
  if (converted && main_fiber) ConvertFiberToThread();
  converted = 0;
  main_fiber = NULL;
}

/* ---- what a saved state keeps of this (game_state.c) ----------------------------------------------------------------------------- */
typedef struct __attribute__((packed)) { u8 g[sizeof G]; u16 band_at; uint32_t ticks; uint32_t seed; int32_t seed_first; } FrameState;   /* 1.2 had no seed in it */
enum { OLD = offsetof(FrameState, seed) };
size_t frame_state_size(void) { return sizeof(FrameState); }
size_t frame_state_12(void) { return offsetof(FrameState, ticks); }
void frame_state_save(void *to) {
  FrameState s = {.band_at = band_at, .ticks = ticks, .seed = seed, .seed_first = seed_first};
  memcpy(s.g, &G, sizeof G);
  memcpy(to, &s, sizeof s);
}
const char *frame_state_why(void) { return "its values make no sense"; }
int frame_state_check(const void *from, size_t n) {
  FrameState s;
  if (n != sizeof s && n != OLD) return -1;
  memcpy(&s, from, OLD);
  return s.band_at > 0x1FF || s.g[offsetof(Frame, entropy_second)] > 1 ? -1 : 0;
}
void frame_state_load(const void *from, size_t n) {
  FrameState s;
  memcpy(&s, from, n);
  memcpy(&G, s.g, sizeof G);
  band_at = s.band_at;
  ticks = s.ticks;
  if (n == sizeof s) { seed = s.seed; seed_first = s.seed_first; }
}
int game_at_rest(void) { return clock_at_rest(); }
int game_resume(void) { clock_resume(G.events, band_at); return logic_start(logic->resume); }   /* between frames the logic stands at its frame wait, holding nothing */
uint64_t game_logic_id(void) {
  uint64_t h = 0xCBF29CE484222325u;
  for (int i = 0; logic && i < logic->count; i++) {
    const GameRoutine *r = &logic->routines[i];
    const int v[] = {(int)r->pc, r->mode, r->bank, r->base, r->exit_mode, r->exit_bank, r->exit_base};
    for (size_t k = 0; k < sizeof v; k++) h = (h ^ ((const u8 *)v)[k]) * 0x100000001B3u;
  }
  return h;
}
