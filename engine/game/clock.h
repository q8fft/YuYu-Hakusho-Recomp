/* clock.h - the original's time (option pace = original). The generated logic says what each of its steps took
 * (CLOCK, game_clock +=); the engine lets the frame, the band programs and the per-line effects fall where they fell:
 * a step boundary at or after the event's time, with the logic going on afterwards. With pace = fast no event is ever
 * due (game_edge stays at its end), so the same program runs a tick at once.
 * Times: game_clock counts what the program did; now() adds what its memory's upkeep took (clock.c). Holds no game data. */
#ifndef ENG_CLOCK_H
#define ENG_CLOCK_H
#include <stddef.h>
#include <stdint.h>

extern int game_pace;                      /* 0 fast: a tick a frame; 1 original */
extern uint64_t game_clock, game_edge;     /* the time now; the next event's, UINT64_MAX: none */
void clock_walk(const uint8_t *steps, int n);
/* a stretch of steps: the first number passes, then an event may fall, then the next, .. the last one just passes.
 * A step takes an even number; one more says that the step that ends with it spoke to a device (not counted in `all`) */
#define CLOCK(all, ...) do { \
    if (__builtin_expect(game_clock + (all) < game_edge, 1)) game_clock += (all); \
    else { static const uint8_t s_[] = {__VA_ARGS__}; clock_walk(s_, (int)sizeof s_); } } while (0)
/* what a byte or word at an address takes that only the moment knows */
uint32_t clocks_high(uint32_t a);          /* from bank $C0 on (game_rt.c): fast memory; in a bank a pack uses the work memory is slow as in the program's banks */
static inline uint32_t clocks8(uint32_t a) {
  const uint32_t b = a >> 16 & 0xFF, w = a & 0xFFFF;
  if (w >= 0x8000) return b >= 0x80 ? 6 : 8;
  if (w < 0x2000 || (b & 0x40)) return b >= 0xC0 ? clocks_high(a) : 8;
  return w < 0x4000 ? 6 : w < 0x4200 ? 12 : w < 0x6000 ? 6 : 8;
}
static inline uint32_t clocks16(uint32_t a) { return clocks8(a) + clocks8((a & 0xFF0000) | ((a + 1) & 0xFFFF)); }
static inline uint32_t page_left(uint32_t low, uint32_t index) { return low + index > 0xFF ? 6 : 0; }

extern int clock_on;                       /* pace = original, and the clock does not stand aside: else all is answered as with pace = fast */
static inline int clock_runs(void) { return clock_on; }
void clock_beam(void);
static inline void at_beam(void) { if (clock_on) clock_beam(); }    /* the picture's lines above this moment are settled */
uint8_t clock_state_now(void);
void clock_look(int clocks);
extern uint8_t clock_line_seen;
static inline uint8_t beam_state(void) { return clock_on ? clock_state_now() : 0; }   /* +$40 past a line's end, +1 the pads are being read */
static inline void beam_look(int clocks) { if (clock_on) clock_look(clocks); }
static inline uint8_t beam_line(void) { return clock_line_seen; }    /* the line at the last look; fast: 0 */

/* what content does in the logic's place has no time of the original's: until the last aside(0) the clock stands and nothing falls */
void clock_aside_set(int on);
static inline void clock_aside(int on) { if (game_pace) clock_aside_set(on); }

/* ---- the engine's side (game_rt.c) */
typedef struct {
  void (*frame)(void), (*band)(void);      /* the logic's handlers */
  void (*shown)(void);                     /* a frame begins: its picture is made, the host's turn */
  void (*pads)(void);                      /* and the pads are read */
} ClockWork;
void clock_start(int pace, const ClockWork *w);
void clock_events_set(uint8_t events, uint16_t line);   /* what the game wants of a frame changed (game_rt.h) */
void clock_hold(int on);                   /* it keeps band programs off for a while */
void clock_idle(int turn, int for_frame);  /* it waits in a loop of that many clocks, for a frame or for a band program */
void clock_tick(void);                     /* the main loop starts a tick */
int clock_at_rest(void);                   /* between two frames: the logic stands in its frame wait and holds nothing */
void clock_resume(uint8_t events, uint16_t line);   /* after a load: the logic starts again at its main loop */
size_t clock_state_size(void);
void clock_state_save(void *to);
int clock_state_check(const void *from, size_t n);   /* 0 sane; 0 bytes: a file without it. After the sound's check: the two must tell one time */
const char *clock_state_why(void);
void clock_state_load(const void *from, size_t n);
extern uint16_t clock_echo[4];             /* a sound command a pack took over: the game still sees its echo ($100 + value, 0 none) */
uint64_t clock_sound(void);                /* the sound's time now: cycles of its processor since the start */
uint64_t clock_master(void);               /* the console's clock now, its memory's upkeep included */
uint32_t clock_frames(void);               /* frames begun */
#endif
