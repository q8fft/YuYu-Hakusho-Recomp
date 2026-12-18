/* vid.h - the engine's picture: what the game says about layers, sprites, colours, windows, the turned plane, uploads
 * and per-line effects, kept as engine state and drawn by the compositor (engine/render/er.h).
 *
 * The game's own data comes in the original content's packed formats (two-value bit fields, 15-bit colours, packed
 * tiles); this module is where they are decoded. Nothing here is addressed by number from outside except the content's
 * own lists: vid_setting() and the slot codes translate the setting numbers stored in the game's data (vid_codes.h).
 *
 * Lines: vid_at_line(n) says from which picture line on the following calls count. Uploads made while lines above are
 * already decided draw those first, so a band program in the middle of the picture works on the lines below it.
 * Holds no game data. */
#ifndef ENG_VID_H
#define ENG_VID_H
#include <stddef.h>
#include <stdint.h>
#include "er.h"

enum { VID_W = 256, VID_H = 224, VID_LAYERS = 4, VID_SLOTS = 8, VID_FIGURES = 130 /* more than the game has sprites to stand in for */ };

/* ---- settings ---------------------------------------------------------------------------------------------------- */
typedef enum {                       /* one byte each; a per-line effect or a list names them */
  SET_NONE, SET_BRIGHTNESS, SET_SPRITE_SETUP, SET_SPRITE_AT_LO, SET_SPRITE_AT_HI, SET_SPRITES, SET_LAYER_MODE,
  SET_MOSAIC, SET_MAP0, SET_MAP1, SET_MAP2, SET_MAP3, SET_TILESET01, SET_TILESET23, SET_SCROLL_X0, SET_SCROLL_Y0,
  SET_SCROLL_X1, SET_SCROLL_Y1, SET_SCROLL_X2, SET_SCROLL_Y2, SET_SCROLL_X3, SET_SCROLL_Y3, SET_TILE_STEP,
  SET_TILE_AT_LO, SET_TILE_AT_HI, SET_TILES, SET_TILES_HIGH, SET_PLANE_SETUP, SET_PLANE_A, SET_PLANE_B, SET_PLANE_C,
  SET_PLANE_D, SET_PLANE_X, SET_PLANE_Y, SET_COLOR_AT, SET_PALETTE, SET_WINDOWS01, SET_WINDOWS23, SET_WINDOWS_SPRITES,
  SET_WINDOW0, SET_WINDOW0_RIGHT, SET_WINDOW1, SET_WINDOW1_RIGHT, SET_WINDOW_LOGIC, SET_WINDOW_LOGIC_SPRITES,
  SET_SHOW_MAIN, SET_SHOW_SUB, SET_MASK_MAIN, SET_MASK_SUB, SET_MATH_SOURCE, SET_MATH_MODE, SET_FIXED_COLOR,
  SET_SCREEN, SET_COUNT
} VidSetting;
void vid_set(VidSetting s, uint8_t v);
void vid_setting(uint16_t code, uint8_t v);          /* a setting by the number the game's own lists use */

void vid_brightness(uint8_t v);                      /* 0-15; +$80 the picture is off */
void vid_screen_setup(uint8_t v);
void vid_layer_mode(uint8_t v);                      /* which kinds the layers are, 16-pixel cells per layer */
void vid_layer_map(int layer, uint8_t v);            /* where a layer's map is, and its size */
void vid_layer_tiles(int pair, uint8_t v);           /* the tile sets of layers 0/1 or 2/3 */
void vid_scroll_x(int layer, uint16_t v);
void vid_scroll_y(int layer, uint16_t v);
void vid_scroll_x_part(int layer, uint8_t v);        /* the same value byte by byte, low first */
void vid_scroll_y_part(int layer, uint8_t v);
void vid_mosaic(uint8_t v);
void vid_show_main(uint8_t layers);
void vid_show_sub(uint8_t layers);
static inline void vid_show(uint16_t v) { vid_show_main((uint8_t)v); vid_show_sub((uint8_t)(v >> 8)); }
/* the turned plane: 0-3 its 2x2 matrix, 4-5 its centre */
void vid_plane_setup(uint8_t v);
void vid_plane(int i, uint16_t v);
void vid_plane_part(int i, uint8_t v);
/* windows: two spans per line, who is masked, and how the two combine */
void vid_window_edge(int edge, uint8_t v);           /* 0 left / 1 right of window 0, 2 / 3 of window 1 */
static inline void vid_window(int w, uint16_t v) { vid_window_edge(2 * w, (uint8_t)v); vid_window_edge(2 * w + 1, (uint8_t)(v >> 8)); }
void vid_window_layers(int group, uint8_t v);
static inline void vid_window_layers12(uint16_t v) { vid_window_layers(0, (uint8_t)v); vid_window_layers(1, (uint8_t)(v >> 8)); }
void vid_window_logic(int group, uint8_t v);
void vid_mask_main(uint8_t layers);
void vid_mask_sub(uint8_t layers);
/* blending */
void vid_math_source(uint8_t v);
void vid_math_mode(uint8_t v);
void vid_fixed_color(uint8_t v);                     /* 5-bit level, +$20 red, +$40 green, +$80 blue */
/* colours */
void vid_color_at(uint8_t i);
void vid_color_part(uint8_t v);
static inline void vid_color(uint16_t v) { vid_color_part((uint8_t)v); vid_color_part((uint8_t)(v >> 8)); }
/* sprites */
void vid_sprite_setup(uint8_t v);                    /* sizes and the tile sets */
void vid_sprite_at_lo(uint8_t v);
void vid_sprite_at_hi(uint8_t v);
static inline void vid_sprite_at(uint16_t v) { vid_sprite_at_lo((uint8_t)v); vid_sprite_at_hi((uint8_t)(v >> 8)); }
/* tile memory: 32,768 words of tiles and maps */
void vid_tile_step(uint8_t v);
void vid_tile_at_lo(uint8_t v);
void vid_tile_at_hi(uint8_t v);
static inline void vid_tile_at(uint16_t v) { vid_tile_at_lo((uint8_t)v); vid_tile_at_hi((uint8_t)(v >> 8)); }
void vid_put_lo(uint8_t v);
void vid_put_hi(uint8_t v);
static inline void vid_put(uint16_t v) { vid_put_lo((uint8_t)v); vid_put_hi((uint8_t)(v >> 8)); }
uint8_t vid_get_lo(void);
uint8_t vid_get_hi(void);

/* ---- transfer slots: an upload at once (vid_transfer) or a table walked line by line (vid_line_effects) --------------- */
enum { UNIT_ONE = 0, UNIT_PAIR = 1, UNIT_ONE_TWICE = 2, UNIT_PAIR_TWICE = 3, UNIT_FOUR = 4 };   /* a, ab, aa, aabb, abcd */
enum { SLOT_COPY = 0, SLOT_FILL = 1, SLOT_BACKWARD = 2, SLOT_INDIRECT = 4 };
void slot_setup(int n, VidSetting feed, int unit, int how);
void slot_feed(int n, VidSetting feed);
void slot_unit(int n, int unit, int how);
void slot_code(int n, uint16_t code);                /* unit and destination as the game's own data stores them */
void slot_unit_code(int n, uint8_t code);
void slot_feed_code(int n, uint8_t code);
void slot_address(int n, uint16_t a);
void slot_bank(int n, uint8_t bank);
void slot_data_bank(int n, uint8_t bank);
void slot_size(int n, uint16_t bytes);               /* 0: 65,536 */
void vid_transfer(uint8_t slots);
void vid_line_effects(uint8_t slots);

/* ---- the frame (engine side) --------------------------------------------------------------------------------------- */
int vid_init(uint8_t (*read)(uint32_t addr));        /* how slots read the game's memory; 0 ok */
void vid_at_line(int line);                          /* 1-224: what follows counts from this picture line on */
void vid_run_lines(int upto);                        /* per-line effects of lines 0 .. upto - 1 */
/* the same step by step, for a caller with a clock: the next step (0 the tables open, 1 .. line 0 ..; -1 none left), and
 * running it, which returns what it takes in the original's clocks. vid_on_clock: `starts` is told how long an upload will
 * take, `at` how far it is before each of its bytes; NULL: uploads take no time */
int vid_next_point(void);
int vid_run_point(void);
void vid_on_clock(void (*starts)(uint32_t clocks), void (*at)(uint32_t clocks));
void vid_frame_end(void);                            /* draws the rest into eng_frame(), opens the next picture */
void vid_drawing(int on);                            /* 0: the frames go by without a picture, eng_frame() keeps the last one; for the
                                                        game nothing changes. Between frames */
size_t vid_state_size(void);
void vid_state_save(void *to);
void vid_memory(const uint16_t **tile, const uint16_t **color, const uint16_t **sprite, const uint8_t **sprite_hi);
                                                     /* as the game filled them: 32,768, 256 and 256 words, 32 bytes (checks) */
int vid_state_check(const void *from, size_t n);     /* 0 sane, -1 vid_state_why() */
const char *vid_state_why(void);
void vid_state_load(const void *from, size_t n);
/* a look at an original scene in the middle of a picture (content/orig.c): the game's routines make pictures of their own
 * in between; afterwards all is as before, also the lines made so far and content's pictures. No upload in between. keep: vid_state_size() bytes */
void vid_look_begin(void *keep);
void vid_look_end(const void *keep);
const ErScene *vid_scene(void);
/* pictures of the engine's own content, over the game's layers and sprites in the order given (er.h; no count limit),
 * for the picture being made; cleared when it ends. What they point to must live until then */
void vid_add_picture(const ErPicture *p);
/* figures: content's own sprites of any size, number and colours, standing in the game's sprite list itself: in front of
 * the sprite `before` and everything after it, behind those ahead of it, at a sprite's depth among the layers, under the
 * same windows, blending, fades and brightness. For the picture being made; tiles must live until it ends */
typedef struct {
  ErSource *src;                /* a picture of any size, scale and colours (fine.h): x, y is then where its origin stands, and tiles, pal,
                                   w, h, body are not used. Its colours move with those of the row while the picture is drawn */
  const uint8_t *tiles;         /* w/8 x h/8 tiles of 64 colour numbers, row by row */
  const uint32_t *pal;          /* 256 colours, 5 bits a channel; copied */
  int w, h, x, y;               /* multiples of 8; the left top corner on the screen */
  int flags;                    /* ER_HFLIP | ER_VFLIP */
  int level, row;               /* 0-3 among the layers; the sprite colours (0-7) it belongs to */
  int body;                     /* its colours body + 1 .. body + 15 are that row's as they are now; -1: none */
  int before;                   /* 0-128 */
  int end;                      /* nothing of it stands below this line; 0: no end */
  int stays;                    /* its colours are its own whatever happens to the row's */
} VidFigure;
void vid_add_figure(const VidFigure *f);
int vid_pictures(const ErPicture **p, const VidFigure **f, int *nf);   /* those that are there now: how many pictures, and nf figures; valid until the next frame's pictures */
int vid_holds(const void *p);                         /* 1: a picture, figure, fine sprite or skin to be drawn points at p (test builds ask it) */
void vid_pictures_drop(void);                         /* those that stay are taken away: what they show is about to go */
extern void (*vid_on_sprites)(void);                  /* set: the added ones stay until the game uploads a list of sprites; then it is called to add the new ones.
                                                       * NULL: they are gone with each frame's end */
/* tiles that show the engine's own pixels wherever the game uses them, in its own order, marks and movement: 8 x 2 tiles
 * (64 x 16 pixels) of a layer map (map: the 1,024 cells from that tile memory address on), or the four 16 x 16 sprites
 * named name, +2, +4, +6 (a 32 x 32 picture). Any number of colours up to 255 each. Kept until vid_skins_clear() */
void vid_skins_clear(void);
void vid_skin_sprites(int name, const uint8_t *index, const uint8_t *rgba, int pitch, const uint32_t *pal, int pal_bits);
void vid_skin_tiles(int map, int tile, const uint8_t *index, const uint8_t *rgba, int pitch, const uint32_t *pal, int pal_bits);
/* the same with a picture of any resolution that has the size of the place (32 x 32, 64 x 16); must live as long as the skin */
void vid_skin_sprites_fine(int name, ErSource *src);
void vid_skin_tiles_fine(int map, int tile, ErSource *src);
/* a picture of any colours (256 x 512, r | g << 8 | b << 16) in place of a 32 x 64 cell layer map at `map`, wherever the map still holds
 * `words`: it scrolls, is windowed and fades as the layer does. rgb NULL: none. level: 0-256 per channel */
void vid_backdrop(int map, const uint16_t *words, const uint32_t *rgb);
void vid_backdrop_level(int r, int g, int b);
int vid_sprite_pixel(uint16_t word, int x, int y);   /* a pixel of the 16 x 16 sprite a sprite word names, not turned: 0-15 */
const uint32_t *vid_palette(void);                   /* the 256 colours, 5 bits a channel: r | g << 8 | b << 16 */
#endif
