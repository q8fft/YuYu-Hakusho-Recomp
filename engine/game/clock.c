/* clock.c - the original's time (clock.h).
 *
 * All numbers are master clocks (21,477,270 a second) since the start. A line is 1364, a frame 262 lines; frame F begins
 * with line 225 at F x 357,368 + 306,900. Memory upkeep: 40 clocks after every 1364 the program used, so a time has one
 * place in game_clock and back (since, until). Checked against the recorded original during development.
 * Events are taken at the first step boundary at or after their time and cost nothing themselves. A handler is not
 * interrupted: what comes due in it comes at its end. Holds no game data. */
#include "clock.h"
#include <stdio.h>
#include <string.h>
#include "eng_audio.h"
#include "vid.h"

enum { LINE = 1364, LINES = 262, FRAME = LINE * LINES, FIRST = 306900, SHOWN = 225, EFFECTS_AT = 1104, SIDE_AT = 1024,
       PADS_READ = 4224, UPKEEP = 40, EVERY = LINE, UPKEEP_FROM = 14, EV_BAND = 0x20, EV_FRAME = 0x80,
       SOUND_FRAME = 17088, SOUND_FIRST = 20, SOUND_LATE = 16107 };
#define NEVER UINT64_MAX

int game_pace, clock_on;
uint64_t game_clock, game_edge = NEVER;
uint8_t clock_line_seen;
uint16_t clock_echo[4];
static ClockWork work;
static struct {
  uint64_t frame;                          /* the next frame to begin */
  int64_t field;                           /* the frame whose picture is being made, -1: the one before the first */
  uint16_t band;                           /* the line the game wants its band program at */
  uint8_t events, changed, held, off, frame_due, woke;
  uint8_t resting, resume;                 /* in the frame wait; loaded, and not there yet */
  uint16_t turn, rest;                     /* the wait's loop: clocks of a turn, and what was left of the last one when the frame began */
  uint64_t turn_at, step_at, go_on_at;     /* where that turn began, the last event's step, the saved moment */
  uint8_t aside;                           /* content is at work, so many calls deep */
  uint64_t clock_kept;                     /* the time meanwhile */
  uint64_t band_at, band_from;             /* when; not before */
  uint64_t sound_m, sound_s;               /* the last frame's begin, and the sound's time there */
  uint64_t unpaid_at, unpaid;              /* the time here lacks so much upkeep: the next step pays it */
} K;

static uint64_t since(uint64_t x) { return x < UPKEEP_FROM ? x : x + UPKEEP * ((x - UPKEEP_FROM) / EVERY); }
static uint64_t until(uint64_t t) {        /* the least game_clock whose time is t or later */
  if (t <= UPKEEP_FROM) return t;
  const uint64_t d = t - UPKEEP_FROM, k = d / (EVERY + UPKEEP), r = d % (EVERY + UPKEEP);
  return UPKEEP_FROM + k * EVERY + (r < EVERY ? r : EVERY);
}
static uint64_t now(void) { return since(game_clock) - (game_clock == K.unpaid_at ? K.unpaid : 0); }
static uint64_t begin_of(int64_t frame) { return (uint64_t)(frame * FRAME + FIRST); }

typedef struct { int64_t field; int line, dot; } Place;
static Place place(uint64_t m) {
  const uint64_t q = m + FRAME - FIRST;
  const uint32_t w = (uint32_t)(q % FRAME);
  return (Place){(int64_t)(q / FRAME) - 1, (int)((SHOWN + w / LINE) % LINES), (int)(w % LINE)};
}
static uint64_t point_time(int p) {        /* 0: the per-line effects open (line 0 begins), 1 ..: line p - 1's */
  const uint64_t top = begin_of(K.field) + (LINES - SHOWN) * LINE;
  return p ? top + (uint64_t)(p - 1) * LINE + EFFECTS_AT : top;
}

/* the next per-line effects. They took the program's time too, but the upkeep that falls due by them waits for its next step */
static void point(void) {
  const uint64_t before = game_clock, owed = before == K.unpaid_at ? K.unpaid : 0, upkeep = since(before) - before;
  game_clock += (uint64_t)vid_run_point();
  K.unpaid = owed + since(game_clock) - game_clock - upkeep;
  K.unpaid_at = game_clock;
}
/* the picture's lines up to a time */
static void picture_to(uint64_t m) {
  const Place at = place(m);
  for (; K.field < at.field; K.field++) {
    while (vid_next_point() >= 0) point();
    vid_frame_end();
  }
  if (K.field > at.field || at.line >= SHOWN) return;
  for (int p; (p = vid_next_point()) >= 0 && point_time(p) <= m;) point();
  vid_run_lines(at.line + (at.dot >= EFFECTS_AT));
  vid_at_line(at.line + 1);
}
void clock_beam(void) { picture_to(now()); }

static void arm(void) {
  uint64_t t = K.held ? NEVER : begin_of(K.frame);
  if (!K.held && !K.off && K.band_at < t) t = K.band_at;
  const int p = vid_next_point();
  if (p >= 0 && point_time(p) < t) t = point_time(p);
  game_edge = t == NEVER ? NEVER : until(t);
}
static void run(void (*handler)(void)) { K.held = 1; arm(); handler(); K.held = 0; }

static uint64_t band_after(uint64_t from) {
  if (!(K.events & EV_BAND) || K.band >= LINES) return NEVER;
  const int64_t f = place(from).field;
  const uint64_t t = begin_of(f) + (uint64_t)((K.band + LINES - SHOWN) % LINES) * LINE + 1;
  return t < from ? t + FRAME : t;
}
static void frame_begins(uint64_t m) {
  if (K.frame <= SOUND_FIRST) K.sound_s = K.frame < SOUND_FIRST ? 0 : SOUND_FIRST * SOUND_FRAME - SOUND_LATE;
  else {
    const uint64_t d = (m - K.sound_m) * SOUND_FRAME / FRAME;
    K.sound_s += d > SOUND_FRAME ? d : SOUND_FRAME;
  }
  K.sound_m = m;
  K.frame++;                               /* a long upload may have passed the next one's begin too: its turn comes next */
  K.frame_due = (K.events & EV_FRAME) != 0;
  work.shown();
  work.pads();
}

/* a step boundary at or after game_edge. spoke: the step that ends here spoke to a device. The original settles such a step's
 * time itself, effects and all, and pays the upkeep they made due before the next step; after any other the next step pays it */
static void event(int spoke) {
  K.woke = 1;
  if (!K.held) K.step_at = game_clock;
  if (K.changed) { K.changed = 0; K.band_from = now(); K.band_at = band_after(K.band_from); }
  for (;;) {
    for (int p; (p = vid_next_point()) >= 0 && point_time(p) <= now();) point();
    if (spoke) { spoke = 0; K.unpaid = 0; continue; }
    if (K.held) break;
    const uint64_t m = now();
    if (m >= begin_of(K.frame)) { picture_to(begin_of(K.frame)); frame_begins(m); }
    else if (K.frame_due) { K.frame_due = K.resting = 0; run(work.frame); }
    else if (K.band_at <= m && !K.off) {
      K.band_from = K.band_at + 1;
      K.band_at = NEVER;
      run(work.band);
      K.band_at = band_after(K.band_from);
    } else break;
  }
  arm();
}
void clock_walk(const uint8_t *steps, int n) {
  for (int i = 0; i < n; i++) {
    game_clock += steps[i] & ~1u;
    if (i < n - 1 && game_clock >= game_edge) event(steps[i] & 1);
  }
}

void clock_events_set(uint8_t events, uint16_t line) {
  K.events = events;
  K.band = line;
  if (game_pace) { K.changed = 1; if (!K.aside) game_edge = 0; }    /* from the end of this step on */
}
void clock_hold(int on) {
  K.off = (uint8_t)on;
  if (game_pace && !K.aside) game_edge = 0;
}
void clock_aside_set(int on) {
  if (on ? K.aside++ : --K.aside) return;
  clock_on = !on;
  if (on) { K.clock_kept = game_clock; game_edge = NEVER; }
  else { game_clock = K.clock_kept; game_edge = 0; }                /* the next step boundary looks what is due */
}
void clock_idle(int turn, int for_frame) { /* whole turns in which nothing can happen; after an event it looks once more first */
  if (K.resume) {                          /* back where the state was saved: the frame has begun, its handler has not run */
    K.resume = 0;
    game_clock = K.go_on_at;
    work.pads();
    event(0);
    game_clock += K.rest;
    return;
  }
  if (!K.woke && game_edge > game_clock) game_clock += (game_edge - 1 - game_clock) / (unsigned)turn * (unsigned)turn;
  K.woke = 0;
  K.resting = (uint8_t)for_frame;
  K.turn = (uint16_t)turn;
  K.turn_at = game_clock;
}
void clock_tick(void) { K.resting = 0; }
int clock_at_rest(void) { return !game_pace || K.resting; }

/* ---- what the program asks of the moment */
uint8_t clock_state_now(void) {
  const uint64_t m = now();
  const Place at = place(m);
  return (uint8_t)((at.line >= SHOWN) << 7 | (at.dot >= SIDE_AT) << 6 | (m - begin_of(at.field) < PADS_READ));
}
void clock_look(int clocks) {              /* the look is the step's last access, 2 clocks into its 6 */
  clock_line_seen = (uint8_t)place(now() + (uint64_t)clocks - 4).line;
}
uint64_t clock_sound(void) { return K.sound_s + (K.frame > SOUND_FIRST ? (now() - K.sound_m) * SOUND_FRAME / FRAME : 0); }
uint64_t clock_master(void) { return now(); }
uint32_t clock_frames(void) { return (uint32_t)K.frame; }      /* for logs */

/* ---- uploads: 8 clocks a byte from a place on an 8-clock raster, 8 more a slot; the program stands still meanwhile */
static uint64_t upload_from, upload_next;
static void upload_at(uint32_t clocks) {
  const uint64_t m = upload_from + clocks;
  if (m < upload_next) return;
  picture_to(m);
  const uint64_t line = m - (uint64_t)place(m).dot;
  upload_next = m < line + EFFECTS_AT ? line + EFFECTS_AT : line + LINE;
}
static void upload(uint32_t clocks) {
  const uint64_t from = now();
  uint64_t start = from + 30;
  const Place at = place(from);
  const uint64_t line = from - (uint64_t)at.dot, top = at.line == 0 ? line : at.line == LINES - 1 ? line + LINE : 0;
  if (top) {                               /* beside the place where the per-line effects open */
    const uint64_t e = top + 12 + (top & 7);
    if (e > start - 18 && e <= start - 6) start += 6;
    else if (e > start - 6 && e <= start) start += 12;
  }
  const uint32_t wait = 8 - (uint32_t)(start & 7) + 8, all = wait + clocks;
  upload_from = from + wait;
  upload_next = 0;
  game_clock += all + 6 - all % 6;
}

void clock_start(int pace, const ClockWork *w) {
  game_pace = clock_on = pace;
  work = *w;
  memset(&K, 0, sizeof K);
  K.field = -1;
  K.band = 0x1FF;
  K.band_at = NEVER;
  memset(clock_echo, 0, sizeof clock_echo);
  game_clock = 0;
  game_edge = NEVER;
  clock_line_seen = 0;
  vid_on_clock(pace ? upload : NULL, upload_at);
  if (pace) arm();
}

/* ---- what a saved state keeps of this (game_state.c) */
typedef struct __attribute__((packed)) {
  uint64_t clock, band_at, band_from, sound_m, sound_s, frame;
  uint16_t band, rest, echo[4];
  uint8_t pace, events, off, frame_due, line_seen;
} Saved;
size_t clock_state_size(void) { return sizeof(Saved); }
void clock_state_save(void *to) {
  Saved s;
  memset(&s, 0, sizeof s);
  if (game_pace) {
    s = (Saved){.clock = game_clock, .band_at = K.band_at, .band_from = K.band_from, .sound_m = K.sound_m, .sound_s = K.sound_s, .frame = K.frame,
                .band = K.band, .rest = K.turn ? (uint16_t)((K.turn - (K.step_at - K.turn_at) % K.turn) % K.turn) : 0,
                .pace = 1, .events = K.events, .off = K.off, .frame_due = K.frame_due, .line_seen = clock_line_seen};
    memcpy(s.echo, clock_echo, sizeof s.echo);
  }
  memcpy(to, &s, sizeof s);
}
static const char *state_why = "";
const char *clock_state_why(void) { return state_why; }
int clock_state_check(const void *from, size_t n) {
  Saved s;
  if (!n) return 0;
  state_why = "its times make no sense";
  if (n != sizeof s) return -1;
  memcpy(&s, from, sizeof s);
  if (!s.pace) return 0;
  const uint64_t m = since(s.clock);
  if (s.pace > 1 || !s.frame || s.frame >> 40 || s.clock > m || m < begin_of((int64_t)s.frame - 1) || m >= begin_of(s.frame) || s.sound_m > m ||
      s.sound_m < begin_of((int64_t)s.frame - 1) || s.band > 0x1FF || s.rest > 255 || s.off > 1 || s.frame_due > 1) return -1;
  const uint64_t heard = eng_audio_state_time();       /* a state is made where a frame has just begun: the sound side was run to that very moment */
                                                       /* it speaks of the state the sound looked at last: "SND " stands before "TIME" in game_state.c */
  state_why = "the sound stands at another time";
  return heard && heard != s.sound_s ? -1 : 0;
}
void clock_state_load(const void *from, size_t n) {
  Saved s = {.pace = 0};
  if (!game_pace) return;                  /* made with the original's time, played without: the game stands in its frame wait and goes on */
  const ClockWork w = work;
  clock_start(1, &w);
  if (n) memcpy(&s, from, sizeof s);
  if (!s.pace) {                           /* made without: a frame has just begun, the only place such a state is made at, and its handler has run */
    static int said;
    if (!said++) fprintf(stderr, "yyh: this saved state was made with pace = fast: the original's time starts anew here. Only a game played from the "
                                 "start, or from a state made with pace = original, is equal to the original\n");
    K.frame = SOUND_FIRST + 2;
    K.field = SOUND_FIRST + 1;
    K.sound_m = begin_of(K.field);
    K.sound_s = (uint64_t)K.field * SOUND_FRAME;
    game_clock = until(K.sound_m);
    return;
  }
  K.frame = s.frame;
  K.field = (int64_t)s.frame - 1;
  K.events = s.events; K.band = s.band; K.band_at = s.band_at; K.band_from = s.band_from; K.off = s.off;
  K.frame_due = s.frame_due; K.rest = s.rest;
  K.sound_m = s.sound_m; K.sound_s = s.sound_s;
  K.go_on_at = s.clock;
  K.resume = 1;
  clock_line_seen = s.line_seen;
  memcpy(clock_echo, s.echo, sizeof clock_echo);
}
void clock_resume(uint8_t events, uint16_t line) {
  if (K.resume) { game_clock = K.go_on_at; game_edge = NEVER; }     /* its way back to the wait takes no time */
  else clock_events_set(events, line);
}
