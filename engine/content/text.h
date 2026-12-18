/* text.h - the engine's own text: any writing a pack uses, drawn as one-colour pixels where the game draws its glyphs.
 * Letters come from the pack's fonts ("fonts": {"id": {"file": "f.png", "cell": [w, h], "chars": "..."}}: cells in rows,
 * any colour but the clear one is ink), then from every other pack's, then from the engine's own Latin and Arabic.
 * Arabic is joined and runs from the right. Holds no game data. */
#ifndef YYH_TEXT_H
#define YYH_TEXT_H
#include <stdint.h>
#include <stdio.h>
#include "pack.h"
enum { TEXT_H = 16 };
/* one line of text (to the end or to '\n'), w pixels wide at most unless w is 0; returns the number of bytes used and
 * its width in pixels. missing: the code of the first letter no font has (0: none) */
int text_measure(const Pack *p, const char *s, int w, int *width, uint32_t *missing);
/* the same line into rows of bits (bit 7 of a byte = the left pixel, `stride` bytes a row): x, y: the top left corner of a
 * 16-row line; n bytes of s; show: how many letters are there already (-1: all). Returns the letters in the line */
int text_draw(const Pack *p, const char *s, int n, uint8_t *bits, int stride, int cols, int rows, int x, int y, int show, int right);
int text_rtl(const char *s, int n);                   /* the line runs from the right */
void text_clear(void);                                /* packs unloaded */
uint32_t utf8(const char **s);
int game_letter(uint32_t code, uint16_t row[16]);     /* story.c: the game's own letters, U+E010-U+E4FF; the width, 0: none */
int story_print(FILE *f, int scene);                  /* a scene of the original story as a pack would write it */
void letters_print(FILE *f);
#endif
