/* sprites.h - the sprites of a fighter's body: which the game has, where each one is seen, and what a pack puts in their
 * place. Holds no game data. */
#ifndef YYH_SPRITES_H
#define YYH_SPRITES_H
#include <stdio.h>
#include "ct.h"

/* a group: when a sprite is seen. The numbers stand for the names a pack writes ("art_in") */
enum { IN_ALL, IN_STANCE, IN_HURT, IN_OUTCOME, IN_SCREEN, IN_COMMAND = 0x100, IN_HURT_BY = 0x200 };   /* + direction * 6 + button; + 20 * fighter + code */
enum { SCENE_ON = 0x450 };                               /* a word of the game's: a scene stands on the battle's screen */
int group_named(const char *s);                          /* -1: there is none of that name */
const char *group_name(int group, char out[40]);
u32 sprite_named(const char *key, int number);           /* "stance/F", "MOVE/O/F", "#BBAAAA": the piece list; 0: none */
int sprite_orig(Image *im, u32 at, int number);          /* the game's own picture of it; 0 ok */
int sprite_body(u32 at, int row);                        /* the list drawn now in this row is the body of one of the two */
int scene_row(int who);                                  /* the first row of the scene on the screen in the colours of the one whose turn it is (0) or the other one, -1: none */
int orig_whose(u32 at, u16 attr);                        /* in the scene orig_open() plays: 0 the one whose turn it is, 1 the other one, -1 nobody */

void sprites_print(FILE *f, int number, const char *prefix, int all);    /* all: every scene against everybody, slower; nothing more should come of it */
void sprite_print(FILE *f, int number, const char *id, const char *group, const char *file);
void sprite_where(FILE *f, int number, const char *id, const char *group);
/* what stands on the screen now, and a stop for "run": noted while `sprites_watch` is on */
extern int sprites_watch;
void sprites_tick(void);                                 /* before a tick: none is seen yet */
void sprites_live(u32 at);
void sprites_now(FILE *f, int rec);
int sprites_stands(u32 at, int rec, int view);           /* view: a quarter of it is within the picture */
/* for tools: the next command plays this scene in place of its own, and the two stand in these poses (-1: the game's) */
extern u32 scene_next;
u32 scene_take(void);                                    /* it begins */
extern int pose_next[RECS];
void sprites_seen(FILE *f);                              /* every one seen since the watch began, with its groups */
void sprites_verify(const Pack *p);                      /* messages for addresses that are no sprite of their fighter */
void sprites_clear(void);                                /* the packs change */
#endif
