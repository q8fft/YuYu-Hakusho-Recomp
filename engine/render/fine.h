/* fine.h - pictures of any resolution and any colours for the compositor: a picture's own pixels and the size it has in the
 * game (an ErSource) made ready for a frame K times as fine as the game's (an ErFine), once for each K.
 *
 * Colours are worked with in the scene's own levels (0-31) times 256, so a colour the game can name is a whole number and goes
 * through blending and brightness exactly as the game's own pixels do; what lies between two of them keeps its place.
 * An 8-bit value and its level are the same thing seen from both sides: er_levels() and back lose nothing.
 * A pixel may move with one of 15 colours (`kin`): what the game does to that colour, it does to the pixel. Holds no
 * game data. */
#ifndef ER_FINE_H
#define ER_FINE_H
#include <stddef.h>
#include <stdint.h>

enum { ER_LEVEL = 256, ER_LEVELS = 31 * ER_LEVEL + 1, ER_MIPS = 16 };

typedef struct { uint8_t c[3], a, kin; } ErTexel;             /* kin: 1-15, 0: the colour stays as it is */
typedef struct ErFine {                                       /* a picture at K pixels for one of the game's */
  int k, x, y, w, h;                                          /* x, y: its left top pixel, seen from the origin, in 1/K */
  int32_t rest[16][3];                                        /* what the colours 1-15 are when nothing happens: whole levels */
  ErTexel *px;
} ErFine;
typedef struct ErSource {
  int w, h;
  const uint8_t *index;         /* colour numbers (0: clear) into pal, or NULL */
  const uint8_t *rgba;          /* r g b a, or NULL */
  const uint32_t *pal;          /* r | g << 8 | b << 16 */
  int pal_bits;                 /* 5 or 8 */
  int body;                     /* numbers body + 1 .. body + 15 are the 15 colours themselves; -1: none */
  double gw, gh, gx, gy;        /* its size and its origin in the game's pixels */
  int smooth;                   /* read between its pixels, or the one that stands there */
  int follow;                   /* its colours move with rest */
  uint32_t rest[16];            /* the colours 1-15 it was drawn for, 5 bits a channel */
  /* made from it */
  ErFine *at;                   /* the last one made; one made before may still be drawn (er_sources_cleared) */
  uint8_t *level[ER_MIPS];      /* r g b a at full size, a half, a quarter ...; [0] may be rgba itself */
  int lw[ER_MIPS], lh[ER_MIPS];
} ErSource;

/* the colours it was drawn for, 5 bits a channel (NULL: unknown, its colours stay); cheap when nothing changed */
void er_source_rest(ErSource *s, const uint32_t rest[16]);
double er_source_scale(const ErSource *s);                    /* its pixels for one of the game's, the finer direction */
const ErFine *er_fine(ErSource *s, int k);                    /* NULL: no memory, or nothing of it can be seen */
/* the size 1 / 2^n (r g b a); NULL: no memory, or no such size */
const uint8_t *er_source_level(ErSource *s, int n, int *w, int *h);
size_t er_fine_held(void);                                    /* bytes all ErFines take now */
void er_source_drop(ErSource *s);                             /* gives up what was made, not the pixels given */
/* What a source gives up (an ErFine a sprite list may point at, its sizes) is freed only when the screen's pictures have been cleared
 * three times since (er_sources_cleared), or all at once when nothing holds any (er_sources_free_all). held: in test builds, asked of
 * each before it is freed; a yes ends the program */
void er_sources_cleared(void);
void er_sources_free_all(void);
void er_sources_check(int (*held)(const void *p), int age);
int er_sources_most(void);                                  /* test builds: the most clears a given-up one was still held, -1: never */

const uint16_t *er_levels(void);                              /* 256 8-bit values as levels x 256 */
const uint8_t *er_near(const uint32_t rest[16]);              /* 32768 places, r | g << 5 | b << 10: the nearest of the 15 */
/* w x h pixels of r g b a into dw x dh: the middle of the pixel (i, j) reads the point (x0 + i * sx, y0 + j * sy); smooth
 * weighs everything the pixel covers by its alpha. 0 ok */
int er_resample(const uint8_t *rgba, int w, int h, uint8_t *out, int dw, int dh, double x0, double y0, double sx, double sy);
#endif
