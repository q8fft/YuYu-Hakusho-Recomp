/* content.h - the engine's content: packs (docs/CONTENT_FORMAT.md) whose fighters, moves, scenes, battles, songs and
 * rules run inside the game's own systems. Without packs nothing here acts and the original game runs unchanged.
 * Holds no game data. */
#ifndef YYH_CONTENT_H
#define YYH_CONTENT_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* after game_start: every pack folder of dir; the number of errors (yc_messages() says them). Again: loads afresh */
int yc_load(const char *dir, const char *extra);          /* extra: one more pack.json as text, or NULL */
void yc_unload(void);
const char *yc_messages(void);               /* one JSON object per line */
/* "SIDE=ID" (side 1 or 2): the next fighter that enters on that side (checks, the studio's preview) */
int yc_force(const char *spec);
void yc_report(FILE *f);
extern void (*content_pads_taken)(uint16_t record);   /* a fighter has just taken his pad (checks: app/against.c) */

/* from the engine's frame (game_rt.c): after the logic's tick, before the picture is drawn */
void content_frame(void);
void content_shown(void);
void content_tick(void);
int content_sound(int channel, uint8_t v);        /* the game starts one of its sounds: 1: a pack's was played instead */
void content_song(uint8_t *bank, uint16_t *at);   /* the game loads sound data from there: its songs may be changed */
/* the packs' part of a saved state (state.c): which packs, with what contents, and what of them is on, all by name */
size_t content_state_size(void);                  /* asked right before content_state_save: it may be another one each time; 0: no memory */
void content_state_save(void *to);
int content_state_check(const void *from, size_t n);   /* 0: it fits the packs that are loaded; -1: not, and nothing was changed */
const char *content_state_why(void);              /* ... the reason, one sentence about "it", the state */
void content_state_load(const void *from, size_t n);   /* only after the check said 0, and after the game's memory is the state's */
void content_state_reset(void);                   /* the game starts anew: nothing of the packs is on */
#endif
