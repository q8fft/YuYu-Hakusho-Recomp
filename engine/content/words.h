/* words.h - the words a pack.json may hold (words.def). Holds no game data. */
#ifndef YYH_WORDS_H
#define YYH_WORDS_H
#include <stdio.h>
#include "pack.h"

enum { W_ANY, /* the places */
#define PLACE(id, what) W_##id,
#define LIST(id, what) W_##id,
#define KEY(id, word, leads)
#define NAMES(id, leads)
#include "words.def"
  W_PLACES };
/* names every word of the pack that nothing reads, with its line and the nearest word there is; calls `counter` for every counter
 * the rules name */
void words_check(const Pack *p, void (*counter)(const char *name));
void words_print(FILE *f);                                        /* the table, for tools */
#endif
