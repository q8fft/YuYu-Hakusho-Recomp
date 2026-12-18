/* game_rt.h - what the game's logic (C made by tools/lift816/native.py) calls: its memory, routines named by the game's
 * data, waiting for the next frame or band, input, sound and content, and the picture (engine/video/vid.h).
 * Holds no game data. */
#ifndef GAME_RT_H
#define GAME_RT_H
/* What the generator writes and what the engine makes of it belong together: one more here and in tools/lift816/native.py (CONTRACT)
 * whenever the meaning of any of it changes, or logic made before would go on being used. 2: odd costs (clock.h) */
#define GAME_CONTRACT 2
#if defined GAME_CODE_H && GAME_CODE_FOR + 0 != GAME_CONTRACT      /* only the logic's own files have the first */
#error the logic in YYH_GAME_DIR was made for another engine. Make it anew: python tools/lift816/native.py build --out-dir DIR
#endif
#include "clock.h"
#include "game_mem.h"
#include "vid.h"

/* the values a routine named by data takes and gives back */
typedef struct {
  u16 a, x, y, base;
  u8 bank, c, z, n, v, mode, factor;
  u16 dividend, product, quotient;
} GameRegs;
typedef struct {
  u32 pc;                   /* the address the game's data names it by */
  u8 mode;                  /* value widths it expects (+$20 a, +$10 x and y are bytes) */
  s16 bank;                 /* its data bank, -1: any */
  int base;
  u8 exit_mode;             /* the widths it leaves; $FF: it says so itself, $FE: it does not come back */
  s16 exit_bank;
  int exit_base;
  void (*fn)(GameRegs *q);
} GameRoutine;
typedef struct {
  const GameRoutine *routines;
  int count;
  void (*boot)(void);
  void (*resume)(void);       /* the main loop, entered at its frame wait (a saved state goes on here) */
  void (*frame)(void);
  void (*band)(void);
} GameLogic;                  /* the whole of what the generator makes, linked in or loaded (app/logic_load.c) */
extern const GameLogic game_logic;
extern const u32 game_contract;       /* the number it was made for */

void game_run(u32 pc, int mode, int bank, int base, GameRegs *q);
void game_fault(int code, u32 pc) __attribute__((noreturn));
enum { WAIT_FRAME, WAIT_BAND };
void game_wait(int what, int turn);   /* the logic stops here until the next frame; the original looked again every `turn` clocks */
void game_tick_start(void);           /* the main loop goes past its frame wait */
void game_logic_end(void);            /* the tick's logic is done */
void block_move(int to_bank, int from_bank, int step, int short_index, int clocks, u16 *a, u16 *x, u16 *y);

void frame_events(u8 v);              /* which of the frame's events the game wants: +$80 its frame handler, +$20 its
                                         band programs, +1 the pads */
void band_line(u16 line);             /* the line the next band program runs at */
static inline void band_line_lo(u8 v); static inline void band_line_hi(u8 v);
extern u16 band_at;
static inline void band_line_lo(u8 v) { band_line((u16)((band_at & 0x100) | v)); }
static inline void band_line_hi(u8 v) { band_line((u16)((band_at & 0xFF) | (v & 1) << 8)); }
void frame_events_hold(int on);       /* band programs stay off until it lets them */
u16 pad_state(int n);
u8 entropy_byte(void);

extern void (*game_quiet_sound)(int channel, u8 v);   /* what it would have done, for whoever looks */
extern int game_quiet;                /* > 0: sound commands do nothing (content looks at an original scene) */
void snd_command(int channel, u8 v);
u8 snd_port(int channel);             /* what the sound side shows there, with the original's time; fast: 0 */
u16 snd_ports(void);                  /* channels 0 and 1 */
u16 song_from(u8 bank, u16 at);       /* with the original's time: a pack may have the song come from elsewhere: its place there .. */
extern u32 song_shift_now;            /* .. and how much further its bank is */
static inline u32 song_shift(void) { return song_shift_now; }
void snd_load(u8 bank, u16 at);       /* a sound data list: blocks for the sound bank, then the sequencer starts */

/* ---- content (engine/content; its frame and saved state: content.h) ---------------------------------------------------------------------------------------- */
/* the game's tables with a row per fighter, where they stand now (tables.def, space.h) */
enum {
#define TAB(name, at, size, rows, key) TAB_##name,
#include "tables.def"
#undef TAB
  TAB_COUNT
};
extern u32 game_table[TAB_COUNT];
u16 fighter_kind(u16 number);         /* the original fighter a fighter comes from: where the game names one by number */
u16 fighter_cell(u16 number);         /* the select screen's cell a pick stands in */
u8 move8(u32 at);                     /* a value of a fighter's move block */
u16 move16(u32 at);
int content_run(u16 entry, GameRegs *q);   /* an operation or effect the engine added */
/* places in the logic that ask the engine (tools/lift816/overrides/content.json names each): 0 the game goes on as it
 * is, 1 the engine did this step, 2 the values changed. `at`: the address the step works on */
int on_pick(u32 at, GameRegs *q);
int on_unpick(u32 at, GameRegs *q);
int on_select_step(u32 at, GameRegs *q);
int on_enter(u32 at, GameRegs *q);
int on_block(u32 at, GameRegs *q);
int on_pad_fresh(u32 at, GameRegs *q);
int on_command(u32 at, GameRegs *q);
int on_commit(u32 at, GameRegs *q);
int on_scene(u32 at, GameRegs *q);
int do_stance(u32 at, GameRegs *q);
int on_hit_apply(u32 at, GameRegs *q);
int do_message(u32 at, GameRegs *q);
int on_pieces(u32 at, GameRegs *q);
int on_com_press(u32 at, GameRegs *q);
int on_menu_top(u32 at, GameRegs *q);
int on_stage(u32 at, GameRegs *q);
int on_song(u32 at, GameRegs *q);
int on_exit_main(u32 at, GameRegs *q);
int on_exit_sub(u32 at, GameRegs *q);

#endif
