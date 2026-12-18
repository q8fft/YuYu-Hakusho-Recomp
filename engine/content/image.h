/* image.h - pictures of content: from a pack's PNG files, or taken by name from the player's own game (a fighter's
 * stance, the objects of its move scenes), so a pack can build on original art without carrying any.
 *   "punch.png"                              a whole file
 *   {"file": "punch.png", "rect": [x, y, w, h], "origin": [x, y], "colors": "fighter"}
 *   {"file": "fine.png", "size": [w, h], "origin": [x, y], "smooth": true, "second": picture}      any number of pixels, shown w x h of the
 *                                            game's large; origin in the game's pixels then
 *   "WHO/stance/F"                           WHO's stance picture F (0-9)
 *   "WHO/MOVE/O/F"                           frame F of object O of the scene of WHO's move ("forward.a" ... "down2.y")
 *   "stage/N"                                the original battle stage N (0-2), 256 x 512
 *   {"ref": "WHO/...", "paint": "x.png"}     the same with the file's pixels drawn over it
 * WHO: self, target, or "@N" (original fighter N). Holds no game data. */
#ifndef YYH_IMAGE_H
#define YYH_IMAGE_H
#include "fine.h"
#include "pack.h"
#include "game_mem.h"

enum { ORIG_STAGES = 3 };
typedef struct Image {
  int w, h, ox, oy;             /* the origin: the point an object's position names */
  u8 *index;                    /* colour numbers, or NULL: rgba */
  u8 *rgba;
  uint32_t pal[256];            /* r | g << 8 | b << 16 */
  int pal_bits;                 /* 5 or 8 */
  u8 *tiles;                    /* made by image_tiles(): 8 x 8 tiles, (w + 7) / 8 a row */
  int body;                     /* colours body .. body + 15 are the fighter's own palette (-1: none): drawn in the
                                   colours of the fighter that shows it */
  double gw, gh, gx, gy;        /* its size and origin in the game's pixels; without "size": w, h, ox, oy */
  int sized, smooth, own;       /* "size" is given; "smooth" (-1: not said); "colors": "own": never moved with the fighter's */
  ErSource *src;                /* made by image_source(): how it is drawn when one pixel is not one of the game's, or it is see-through */
  struct Image *second;         /* for the fighter's second colours; NULL: worked out */
} Image;
/* a picture's pixels and source may still stand in a list for the screen (vid.h: they must live until it ends): image_free keeps them
 * until the screen's pictures have been cleared three times (images_cleared) and empties *im at once. image_free_now: one never shown */
void image_free(Image *im);
void image_free_now(Image *im);
void images_free_all(void);                                       /* when nothing can hold any: at once */
void images_cleared(void);                                        /* the screen's pictures were cleared: they hold none of before, after three */
/* the picture for drawing at any resolution; rest: the 16 colours (the game's form) it was drawn for, NULL: they do not
 * move its own. NULL: no memory */
ErSource *image_source(Image *im, const u16 *rest);
ErSource *image_fill(Image *im, int w, int h);  /* ... for a place of that size, which it covers */
const u8 *image_tiles(Image *im);             /* NULL: not a picture with numbered colours */
u32 orig_piece(const char *ref, int self);    /* which piece list of the game draws "stance/F" or "MOVE/O/F"; 0: none */
/* 0 ok; -1 with a message through ct_error. self / target: fighter numbers for the references */
int image_make(Image *im, const JVal *v, const Pack *p, int self, int target);
int image_file(Image *im, const char *path, char *err, size_t errn);
uint32_t color5(u16 c);                       /* a 15-bit colour as r | g << 8 | b << 16 */

/* ---- original scenes, played by the game's own code beside the running game (orig.c) ---- */
typedef struct { int on, x, y, flip, table, frame, attr, index, frames; } OrigObject;
int orig_open(int self, int target, u32 header, int code, int stage);    /* sets the scene up; 0 ok */
int orig_show(int self, int target, int code);   /* the same for a move's own scene; nothing to do when it is open */
extern void (*orig_seen)(void);             /* after every tick of it, also while it loads */
extern void (*orig_pieces)(u32 at);         /* ... and for every list of sprite pieces it draws, by its address */
extern int orig_whole;                      /* 1: with the scenes it goes over into by itself */
extern int orig_story;                      /* it is a scene of the story; 2: somebody talks, 1: the text is over */
int orig_list(Image *im, u32 at, u16 attr, const u8 *tiles, size_t n);   /* what such a list draws with these tiles */
int orig_step(void);                          /* one tick of it: 1 plays, 0 over */
int orig_next(void);                          /* a scene of the story waits for its text: 1: on to the one it goes over into */
int orig_on(void);                            /* one tick more of a scene that is over: it goes on while the next one is made ready */
int orig_objects(OrigObject o[8]);            /* those in view */
int orig_frame(Image *im, int slot, int frame);
void orig_close(void);                        /* the running game as it was */
int orig_stance(Image *im, int who, int frame);
int orig_stage(Image *im, int stage, u16 words[2048]);   /* a battle stage (0-2), 256 x 512; words: its layer map */
u32 orig_header(int who, int code);           /* a move's own scene (code 0-19) */
u32 orig_part(int who, int code, const char *part);   /* one of the scenes that follow it: "arrive" "hit" "miss" "air" "arrive_air" "answered", with a number the one it goes
                                               * over into ("arrive2"); 0: there is none */
void orig_follow(u32 header);                 /* this scene comes after the one that is open, and what stood there stays where it was */
u32 orig_now(void);
u32 orig_list_at(int slot, int frame);        /* the piece list of a picture of an object, 0: none */
int move_code(const char *name);              /* "forward.a" ... "down2.y": 0-19, -1 unknown */
extern const char *const MOVE_NAME[20];
#endif
