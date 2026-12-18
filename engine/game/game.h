/* game.h - the game as the engine runs it: start, one frame at a time, saved states. Holds no game data. */
#ifndef ENG_GAME_H
#define ENG_GAME_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

void game_set_logic(const void *logic);       /* a GameLogic (game_rt.h), before game_start */
int game_start(void);                         /* after the ROM data is there (eng_rom.h); 0 ok */
void game_stop(void);
/* pace = original (game_pace 1, before game_start): one frame of the original, which may hold a tick, a part of one, or
 * none; game_on_tick (may be NULL) is called where the main loop starts a tick. pace = fast: */
extern int game_pace;
extern void (*game_on_tick)(void);
/* one frame: the logic to its frame wait, the band programs and per-line effects down the picture, the frame handler.
 * 0 ok; 1 the game stopped on a fault (game_fault_text says which and where) */
int game_tick(void);
uint32_t game_ticks(void);
int game_at_rest(void);                       /* a state can be saved now. pace = original: not while a tick goes on over several frames */
uint16_t game_pad(int n);                     /* the pad as the game last took it */
const char *game_fault_text(void);            /* "" while all is well */
extern void (*game_sound_asked)(int channel, int value);   /* a command to the sound side, or (-1, address) sound data loaded (checks) */
extern uint8_t (*game_stray)(uint32_t a, int write);   /* a read or write where the game has nothing (checks) */
void game_set_entropy(uint32_t seed, int first);   /* the start value of the game's random numbers: seed 0: always the
                                                      same; first >= 0: exactly this value (checks) */
/* saved states (taken between frames): the game's memory, the picture, the sound and the engine's own content state */
int game_state_save(FILE *f);
int game_state_load(FILE *f);                 /* 0 ok, -1 refused: said on stderr, nothing changed (game_state.h) */
#endif
