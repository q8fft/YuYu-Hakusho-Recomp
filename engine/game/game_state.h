/* game_state.h - what every module that has a part in a saved state gives to the container (game_state.c):
 *   size_t X_state_size(void)                      what save writes now
 *   void X_state_save(void *to)
 *   int X_state_check(const void *from, size_t n)  bytes read from a file: 0 sane, -1 refused and X_state_why() says why; changes nothing
 *   const char *X_state_why(void)
 *   void X_state_load(const void *from, size_t n)  only after a check that said 0, in the order of the table in game_state.c
 * Holds no game data. */
#ifndef GAME_STATE_H
#define GAME_STATE_H
#include <stddef.h>
#include <stdint.h>

/* the whole state in memory, the same bytes as the file (game.h: game_state_save, game_state_load) */
size_t game_state_size(void);                 /* ask right before: it changes with what plays */
size_t game_state_put(uint8_t *to);           /* bytes written */
int game_state_take(const uint8_t *from, size_t n);   /* 0 ok; -1 refused, nothing changed, game_state_why() */
const char *game_state_why(void);

/* the frame's own values (game_rt.c) */
size_t frame_state_size(void);
void frame_state_save(void *to);
int frame_state_check(const void *from, size_t n);
const char *frame_state_why(void);
void frame_state_load(const void *from, size_t n);
size_t frame_state_12(void);                  /* the size of the first part of it, all that 1.2 wrote, then its ticks */
int game_resume(void);                        /* the logic goes on from its frame wait, with the memory as it is now; 0 ok */
uint64_t game_logic_id(void);                 /* the same for the same routines, whoever compiled them */
uint32_t game_seed(void);                     /* the start of the random numbers the game was given */
#endif
