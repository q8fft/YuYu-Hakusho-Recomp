/* select.c - the select screen's new fighters: L and R on a cell change the fighter that stands in it (the original has the
 * same idea: its password mode gives a cell's other fighter). The portraits, marks, order and name plates stay the
 * game's own; a fighter with a face or a plate of its own shows it in their places. Holds no game data. */
#include <string.h>
#include <stdlib.h>
#include "ct.h"
#include "text.h"
#include "vid.h"

enum { PAD_LEFT_TOP = 0x20, PAD_RIGHT_TOP = 0x10, CELLS = 18, FACE = 32, PLATE_W = 64, PLATE_H = 16, PLATE_COLOR = 0x7B6B6B };
static Image face[CELLS], plate[CELLS];
static const Fighter *face_of[CELLS], *plate_of[CELLS], *on_screen[CELLS];
static int skinned;

/* the fighters of a cell: 0 the original, then the packs' in order */
static const Fighter *in_cell(int cell, int n) {
  for (int i = 0; i < fighter_count(); i++) {
    const Fighter *f = fighter_at(i);
    if (f->number >= FIGHTER_NEW && f->cell == cell && n-- == 1) return f;
  }
  return NULL;
}
static int cell_size(int cell) { int n = 1; while (in_cell(cell, n)) n++; return n; }
static const Fighter *shown(int cell) { return cell >= 0 && cell < CELLS && ct.cell_show[cell] ? in_cell(cell, ct.cell_show[cell]) : NULL; }
int select_shown(int cell) { const Fighter *f = shown(cell); return f ? f->number : 0; }
void select_show(int cell, int number) {                   /* 0: the original */
  ct.cell_show[cell] = 0;
  for (int n = 1; number && n < cell_size(cell); n++) if (in_cell(cell, n)->number == number) ct.cell_show[cell] = n;
}

u16 fighter_cell(u16 n) {
  const Fighter *f = n >= FIGHTER_NEW ? fighter_by(n) : NULL;
  return f ? (u16)(f->cell < 0 ? 0 : 2 * f->cell) : n;
}
int on_pick(u32 at, GameRegs *q) {
  (void)at;
  const int other = ct_on ? run_picked() : -1;
  if (other >= 0) { q->a = (u16)other; return 2; }          /* so the versus screen shows him, too */
  const Fighter *f = ct_on ? shown(q->a / 2) : NULL;
  if (!f) return 0;
  q->a = (u16)f->number;
  return 2;
}
int on_unpick(u32 at, GameRegs *q) {
  (void)at;
  if (!ct_on) return 0;
  for (int y = (s16)q->y; y >= 0; y -= 2) {
    const u16 v = W(W(0x52) + (u32)y);
    if (v >= FIGHTER_NEW && fighter_cell(v) == q->a) { q->a = v; return 2; }
  }
  return 0;
}
int on_select_step(u32 at, GameRegs *q) {
  (void)at;
  if (!ct_on) return 0;
  if (run_picks_for_com()) { q->a = 0x80; return 2; }      /* the battle says who the other one is */
  const int cell = W(W(0x50)) / 2, step = (q->a & PAD_RIGHT_TOP) ? 1 : (q->a & PAD_LEFT_TOP) ? -1 : 0;
  if (!step || cell >= CELLS) return 0;
  const int n = cell_size(cell);
  if (n < 2 || (W(0x5A) != 2 && mem16((mem16(mem16(game_table[TAB_CELL] + 2u * (u32)cell) | 0x8B0000u) | 0x8B0000u) + 0x18))) return 0;
  ct.cell_show[cell] = (ct.cell_show[cell] + step + n) % n;
  W(0x228) = 0x20;                                       /* what the game does when a cursor moves */
  return 0;
}

/* a fighter without a face picture of its own: the head of its first stance, in its colours */
static int face_of_stance(Image *im, const Fighter *f) {
  Image s;
  if (orig_stance(&s, f->number, 0)) return -1;
  int top = -1, sum = 0, n = 0;
  for (int y = 0; y < s.h && (top < 0 || y < top + 40); y++)
    for (int x = 0; x < s.w; x++) if (s.index[y * s.w + x]) { if (top < 0) top = y; sum += x; n++; }
  *im = (Image){.w = FACE, .h = FACE, .body = 0, .pal_bits = 5, .index = calloc(FACE, FACE)};
  if (n && im->index) {
    const int x0 = sum / n - FACE / 2, y0 = top + 20;
    for (int y = 0; y < FACE; y++)
      for (int x = 0; x < FACE; x++) {
        const int a = x0 + x, b = y0 + y, edge = !x || !y || x == FACE - 1 || y == FACE - 1;
        const u8 c = a >= 0 && b >= 0 && a < s.w && b < s.h ? s.index[b * s.w + a] : 0;
        im->index[y * FACE + x] = edge ? 17 : c ? c : 16;
      }
    for (int i = 1; i < 16; i++) im->pal[i] = color5(f->pal[0][i]);
    im->pal[16] = 8 | 8 << 8 | 14 << 16;
    im->pal[17] = 31 | 31 << 8 | 31 << 16;
  }
  image_free_now(&s);
  return 0;
}
/* ... and its name on the plate, in the plate's own colours */
static int plate_of_name(Image *im, const Fighter *f) {
  const Pack *p = NULL;
  const JVal *v = ent_get(f->e, "name", &p);
  const char *s = !v ? NULL : v->type == J_STR ? v->str : j_str(v, "en", v->child && v->child->str ? v->child->str : NULL);
  if (!s || *f->e->id == '@') return -1;
  u8 bits[PLATE_W / 8 * PLATE_H] = {0};
  int w = 0;
  const int n = text_measure(p, s, 0, &w, NULL), x = w < PLATE_W ? (PLATE_W - w) / 2 : 0;
  text_draw(p, s, n, bits, PLATE_W / 8, PLATE_W, PLATE_H, x, 0, -1, x + w);
  *im = (Image){.w = PLATE_W, .h = PLATE_H, .body = -1, .pal_bits = 8, .index = calloc(PLATE_W, PLATE_H)};
  if (!im->index) return -1;
  for (int i = 0; i < PLATE_W * PLATE_H; i++) im->index[i] = bits[i / 8] >> (7 - i % 8) & 1 ? 2 : 1;
  im->pal[1] = PLATE_COLOR;
  im->pal[2] = 0xFFFFFF;
  return 0;
}
static Image *picture(Image *im, const Fighter **of, const Fighter *f, const char *name) {
  if (*of != f) {
    const Pack *p = NULL;
    const JVal *v = f ? ent_get(f->e, name, &p) : NULL;
    image_free(im);
    memset(im, 0, sizeof *im);
    const int own = f && f->number >= FIGHTER_NEW;
    if (v ? image_make(im, v, p, f->number, f->number) : !own ? 0 : *name == 'p' && name[1] == 'o' ? face_of_stance(im, f) : plate_of_name(im, f)) memset(im, 0, sizeof *im);
    orig_close();
    *of = f;
  }
  return f && (im->index || im->rgba) ? im : NULL;
}
/* a picture that does not have the pixels of its place: it covers the place, as fine as it is, the middle of it when the two are not alike */
static int whole(Image *im, int w, int h) { return (im->sized || (im->w >= w && im->h >= h && (im->w > w || im->h > h))) && image_fill(im, w, h); }
void select_reset(void) {
  for (int c = 0; c < CELLS; c++) { image_free(&face[c]); image_free(&plate[c]); face_of[c] = plate_of[c] = NULL; }
  memset(on_screen, 0, sizeof on_screen);
  skinned = 0;
  vid_skins_clear();
}
enum { SEL_MAIN = 4, SEL_ONE = 0x24, SEL_ORDER = 0x2E, SEL_ORDER_TWO = 0x32 /* the order of the teams */, STEP_PICTURES = 10, STEP_BOARD = 2, PLATE_MAP = 0x5C00 };
/* the versus screen shows the two in the colours of the fighters they come from: rows 8 and 9 get their own */
enum { SUB_VERSUS = 0x2C, SUB_VERSUS_TWO = 0x30, SUB_TEAM = 0x36 /* the board of a team's battles */, SUB_TEAM_LAST = 0x4A /* a team's battles */, COLORS = 0x800 };
static void versus_colors(void) {
  for (int r = 0; r < RECS; r++) {
    const Fighter *f = fighter_by(RW(r, R_NUMBER));
    u16 *c = (u16 *)(void *)(game_ram + COLORS + 0x100 + 32 * r);
    for (u32 s = 0; s < 2 && f; s++) {
      const u32 from = mem24(0x81858Cu + (u32)f->kind / 2 * 3) + 32 * s;
      int same = 1;
      for (u32 i = 1; i < 16; i++) same &= c[i] == mem16(from + 2 * i);
      if (!same) continue;
      memcpy(c + 1, f->pal[s] + 1, 30);
      if (W(0xBC) > 0x100 + 32 * r) W(0xBC) = (u16)(0x100 + 32 * r);      /* the part of the colours to send */
      if (W(0xBE) < 0x120 + 32 * r) W(0xBE) = (u16)(0x120 + 32 * r);
      break;
    }
  }
}
void select_frame(void) {
  if (W(0) == SEL_MAIN && (W(2) == SUB_VERSUS || W(2) == SUB_VERSUS_TWO || (W(2) >= SUB_TEAM && W(2) <= SUB_TEAM_LAST))) versus_colors();
  const int here = W(0) == SEL_MAIN && (W(2) == SEL_ORDER || W(2) == SEL_ORDER_TWO || (W(2) == SUB_TEAM && W(4) >= STEP_BOARD) || (W(2) >= SEL_ONE && W(2) < SUB_VERSUS && W(4) >= STEP_PICTURES));
  if (!here) { if (skinned) { vid_skins_clear(); skinned = 0; } return; }
  int same = skinned;
  for (int c = 0; c < CELLS; c++) { const Fighter *f = shown(c); same &= on_screen[c] == f; on_screen[c] = f; }
  if (same) return;
  skinned = 1;
  /* the skins let go of the faces before picture() gives any up: a skin stays as long as the screen does, longer than a given-up picture waits.
   * No route of the guard builds changes a face while it is shown (hd_check select with the faces given up at once and this order turned: held) */
  vid_skins_clear();
  for (int c = 0; c < CELLS; c++) {
    const Fighter *f = on_screen[c];
    Image *im = picture(&face[c], &face_of[c], f, "portrait");
    if (im && whole(im, FACE, FACE)) vid_skin_sprites_fine((c / 4) * 0x20 + (c % 4) * 8, image_fill(im, FACE, FACE));
    else if (im && im->w >= FACE && im->h >= FACE) vid_skin_sprites((c / 4) * 0x20 + (c % 4) * 8, im->index, im->rgba, im->w, im->pal, im->pal_bits);
    im = picture(&plate[c], &plate_of[c], f, "plate");
    if (im && whole(im, PLATE_W, PLATE_H)) vid_skin_tiles_fine(PLATE_MAP, c * 16 + 0x230, image_fill(im, PLATE_W, PLATE_H));
    else if (im && im->w >= PLATE_W && im->h >= PLATE_H) vid_skin_tiles(PLATE_MAP, c * 16 + 0x230, im->index, im->rgba, im->w, im->pal, im->pal_bits);
  }
}
