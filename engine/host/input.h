/* input.h - keys, gamepads and who holds what: each player's twelve buttons from the sources the options give them (p1_up ... p2_select).
 * Holds no game data. */
#ifndef ENG_INPUT_H
#define ENG_INPUT_H
#include <SDL3/SDL.h>

void input_open(void);                          /* reads the options; what cannot be used is said on stderr */
void input_close(void);
int input_event(const SDL_Event *e);            /* a gamepad that came or went. 1: a player has just lost his, 2: he has one again */
void input_read(uint16_t pad[2]);               /* what both hold now, as the console's pad words */
#endif
