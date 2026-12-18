/* png.h - reads PNG pictures (all colour types, 1 to 16 bits, interlaced or not) without other libraries. An indexed file
 * keeps its colour numbers. Holds no game data. */
#ifndef YYH_PNG_H
#define YYH_PNG_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
  int w, h;
  uint8_t *rgba;                /* w * h * 4 */
  uint8_t *index;               /* w * h colour numbers of an indexed file, else NULL */
  int ncolors;
  uint8_t color[256][4];        /* an indexed file's colours, r g b a */
} Png;
int png_read(Png *p, const uint8_t *data, size_t n, char *err, size_t errn);   /* 0 ok, -1 with a sentence in err */
int png_load(Png *p, const char *path, char *err, size_t errn);
int png_check(const char *path, char *err, size_t errn);                         /* a PNG whose parts are whole, by their sums; its pixels are not read */
void png_free(Png *p);
int png_save(const char *path, const uint8_t *rgba, int w, int h);              /* 8-bit RGBA, stored; 0 ok */
#endif
