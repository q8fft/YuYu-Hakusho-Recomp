/* song.h - music of packs (song.c). Holds no game data. */
#ifndef YYH_SONG_H
#define YYH_SONG_H
#include <stdio.h>
#include "json.h"
#include "pack.h"
enum { SONGS = 30 };                         /* the game's own */
void songs_load(void);
void songs_clear(void);
int song_print(FILE *f, int n);              /* song n of the game as a pack would write it */
int song_ref(const JVal *v, const Pack *p);
void song_next(int ref);                     /* the next song the game starts is this one */
void song_play(int ref);
void song_restore(void);                     /* after a saved state: the song that was on is there again */
#endif
