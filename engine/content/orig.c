/* orig.c - looks into the player's own game for a pack: an original scene is set up and played by the game's own code on
 * the game's memory, which is put back afterwards; its objects and their tiles are read from there. Holds no game
 * data. */
#include "image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game_rt.h"
#include "lz.h"
#include "vid.h"

const char *const MOVE_NAME[20] = {"forward.a", "forward.b", "forward.x", "forward.y", "back.a", "back.b", "back.x", "back.y",
  "up.a", "up.b", "up.x", "up.y", "down.a", "down.b", "down.x", "down.y", "down2.a", "down2.b", "down2.x", "down2.y"};
int move_code(const char *s) {
  for (int i = 0; i < 20; i++) if (!strcmp(MOVE_NAME[i], s)) return i;
  return -1;
}
uint32_t color5(u16 c) { return (uint32_t)(c & 31) | (uint32_t)(c >> 5 & 31) << 8 | (uint32_t)(c >> 10 & 31) << 16; }
static int kind_row(int who) { return who < 0x28 || who >= 64 ? who : mem16(0x8BBABAu + (u32)who - 0x28); }   /* 20-27: a story form of another one */

u32 orig_header(int who, int code) {
  const u32 r = game_table[TAB_MOVE_SCENES] + (u32)kind_row(who) / 2 * 3, list = mem24(r);
  const u32 e = list + (u32)code * 3;
  return mem24(e);
}

/* ---- the scene's play -------------------------------------------------------------------------------------------------- */
static struct { u8 *ram, *vid; int open, self, target, code, sub, held; } S = {NULL, NULL, 0, -1, -1, -1, 0, 0};
enum { SUB_LAYERS = 4, SUB_COLORS = 0xA, SUB_SHUT = 0xE, SUB_PLAY = 0x10, STATE_LOAD = 0x22, STATE_PLAY = 0x18 };
void (*orig_seen)(void);
void (*orig_pieces)(u32 at);
int orig_whole, orig_story;

int orig_open(int self, int target, u32 header, int code, int stage) {
  if (S.open) orig_close();
  if (!S.ram) { S.ram = malloc(sizeof game_ram); S.vid = malloc(vid_state_size()); }
  if (!S.ram || !S.vid || !(header & 0xFFFF)) return -1;
  memcpy(S.ram, game_ram, sizeof game_ram);
  vid_look_begin(S.vid);
  S.open = 1;
  S.sub = S.held = 0;
  game_quiet++;
  memset(game_ram, 0, sizeof game_ram);
  W(0x0000) = 8; W(0x0002) = 6;
  W(0x8E) = 0x8620;
  W(0x128) = (u16)stage;
  W(0x402) = 0x180;
  for (u32 y = 0; y < 0x300; y += 0x180) {
    const int n = y ? target : self;
    SET_REC16(y, 0x1A, (u16)n);
    SET_REC16(y, 0x18, (u16)kind_row(n));
    SET_REC16(y, 0x1C, y ? 2 : 0);
    if (orig_whole && y && self == target) SET_REC16(y, 0x12, 1);       /* two alike: the second has the second colours */
    SET_REC16(y, 0x64, (u16)code);
    SET_REC16(y, 0x00, y ? 2 : 0x22);
  }
  for (u16 y = 0; y < 0x300; y = (u16)(y + 0x180)) { GameRegs q = {.y = y, .bank = 0x81}; game_run(0x818500, 0, 0x81, 0, &q); }   /* both fighters' colours */
  memcpy(game_ram + 0x2600, game_ram + 0x900, 0x100);       /* where a scene takes them from */
  SET_REC16(0, 0x90, (u16)header);
  SET_REC16(0, 0x92, (u16)(header >> 16));
  if (orig_whole) SET_REC16(0, 8, STATE_PLAY);             /* what follows the loading: its last steps count, the scenes after it begin by the tick */
  for (int k = 0; k < 600; k++) {
    if (!orig_step()) break;
    if (orig_whole ? REC16(0, 0) == STATE_PLAY : REC16(0, 2) >= SUB_PLAY) {    /* all is there: on it goes as after an exchange, up to its last tick */
      SET_REC16(0, 0, STATE_PLAY);
      W(0x422) = W(0x430) = W(0x432) = 0;
      if (!orig_whole) W(0x47E) = 0;                       /* nor on to the scene it would go over into */
      W(0x43A) = 0xFFFF;
      return 0;
    }
  }
  orig_close();
  return -1;
}
int orig_next(void) {                                      /* its text would end it now: on to the scene it goes over into, if any */
  if (!S.open || REC16(0, 0) != STATE_PLAY || !W(0x47E)) return 0;
  SET_REC16(0, 0x94, 1);
  return 1;
}
int orig_on(void) {
  if (!S.open) return 0;
  SET_REC16(0, 0, STATE_PLAY); SET_REC16(0, 0x94, 0xFF);
  W(0x47E) = 0;
  return orig_step();
}
void orig_follow(u32 header) {
  if (!S.open) return;
  SET_REC16(0, 0x90, (u16)header);
  SET_REC16(0, 0x92, (u16)(header >> 16));
  SET_REC16(0, 0, STATE_LOAD);
  SET_REC16(0, 2, 0);
  SET_REC16(0, 8, STATE_PLAY);
  W(0x47E) = 0;
}
u32 orig_now(void) { return S.open ? (u32)REC8(0, 0x92) << 16 | REC16(0, 0x90) : 0; }      /* the scene that plays or is being loaded */
int orig_show(int self, int target, int code) {
  if (S.open && S.self == self && S.target == target && S.code == code) return 0;
  if (orig_open(self, target, orig_header(self, code), code, 0)) return -1;
  S.self = self; S.target = target; S.code = code;
  return 0;
}
/* ... and its colours: those that are there, with the rows of its list; nobody's own come by themselves */
static void story_colors(void) {
  const u32 bank = (u32)REC8(0, 0x92) << 16;
  SET_REC16(0, 2, SUB_COLORS + 2);
  if (!REC16(0, 0x9C)) return;
  memcpy(game_ram + 0x2200, game_ram + 0x800, 0x200);
  for (u32 p = bank | REC16(0, 0x9C); mem8(p); p += 5)
    for (u32 i = 0, n = mem8(p), to = mem8(p + 1), from = (u32)mem8(p + 4) << 16 | mem16(p + 2); i < n && to + i < 0x100; i++)
      W(0x2200 + 2 * (to + i)) = mem16(from + 2 * i);
}
int orig_step(void) {
  if (!S.open || (REC16(0, 0) != STATE_LOAD && REC16(0, 0) != STATE_PLAY)) return 0;
  GameRegs q = {.bank = 0x81, .y = 0};
  W(0x450) = 0xFFFF; W(0x120) = 0; W(0x442) = 1; B(0x88) = 0; W(0xC6) = 0x16;
  if (orig_whole && REC16(0, 0) == STATE_LOAD) {           /* the old picture shuts and the new one opens while the scene begins: 2-3 and 3-5 ticks of a battle */
    if (S.sub != REC16(0, 2)) { S.sub = REC16(0, 2); S.held = 0; }
    S.held++;
    W(0x120) = (S.sub == SUB_SHUT && S.held < 3) || (S.sub == SUB_PLAY && S.held < 5);
  }
  if (orig_story) {                                        /* a scene of the story says other things about its layers, and nothing about messages: without both */
    W(0x132) = 1;
    W(0x506) = orig_story == 2 ? 0 : 0xFFFF; W(0xD1C) = 1; /* 2: somebody talks, letter after letter; 1: the text is over */
    if (REC16(0, 0) == STATE_LOAD && REC16(0, 2) == SUB_LAYERS) SET_REC16(0, 2, SUB_LAYERS + 2);
    if (REC16(0, 0) == STATE_LOAD && REC16(0, 2) == SUB_COLORS) story_colors();
  }
  game_run(0x819093, 0, 0x81, 0, &q);                 /* a fighter's tick */
  if (orig_seen) orig_seen();
  return REC16(0, 0) == STATE_LOAD || REC16(0, 0) == STATE_PLAY;
}
void orig_close(void) {
  if (!S.open) return;
  memcpy(game_ram, S.ram, sizeof game_ram);
  vid_look_end(S.vid);
  game_quiet--;
  S.open = 0;
  S.self = S.target = S.code = -1;
}
int orig_objects(OrigObject o[8]) {
  int n = 0;
  for (int i = 0; i < 8; i++) {
    const u32 s = 0x600 + 0x40u * (u32)i, b = (u32)W(0x412) << 16;
    o[i] = (OrigObject){(W(s) & 0x80) != 0, (s16)W(s + 8), (s16)W(s + 0xC), W(s + 2) & 3, W(s + 0x1A), W(s + 0x1C), W(s + 0x16), i, 0};
    if (W(s + 0x1A)) o[i].frames = mem8((b & 0xFF0000) | W(s + 0x1A));
    n += o[i].on;
  }
  return n;
}

/* ---- pictures out of tiles ------------------------------------------------------------------------------------------------ */
/* the piece list at d (count; dx, dy, word): tiles at t (4 bits a pixel, rows of 16 tiles) */
static int pieces(Image *im, u32 d, u16 attr, const u8 *t, size_t tn) {
  const int n = mem8(d);
  int x0 = 999, y0 = 999, x1 = -999, y1 = -999;
  if (!n || n > 128) return -1;
  for (int i = 0; i < n; i++) {
    const int x = (s8)mem8(d + 1 + 4 * (u32)i), y = (s8)mem8(d + 2 + 4 * (u32)i);
    if (x < x0) x0 = x;
    if (y < y0) y0 = y;
    if (x + 16 > x1) x1 = x + 16;
    if (y + 16 > y1) y1 = y + 16;
  }
  memset(im, 0, sizeof *im);
  im->w = x1 - x0; im->h = y1 - y0; im->ox = -x0; im->oy = -y0;
  im->body = -1; im->pal_bits = 5;
  im->index = calloc((size_t)im->w, (size_t)im->h);
  if (!im->index) return -1;
  for (int i = n - 1; i >= 0; i--) {                  /* the first piece is in front */
    const u32 e = d + 1 + 4 * (u32)i;
    u16 w = (u16)((mem16(e + 2) & 0xCFFF) + attr);
    if (w & 0x10) w = (u16)(w + 0x10);                /* pieces stand two tile rows high */
    const int px = (s8)mem8(e) - x0, py = (s8)mem8(e + 1) - y0, p = w >> 9 & 7;
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 16; x++) {
        const int sx = w & 0x4000 ? 15 - x : x, sy = w & 0x8000 ? 15 - y : y;
        const size_t a = (size_t)((w & 0x1FF) + (sx >> 3) + (sy >> 3) * 16) * 32 + (size_t)(sy & 7) * 2;
        if (a + 17 >= tn) continue;
        const int b = 7 - (sx & 7);
        const int v = (t[a] >> b & 1) | (t[a + 1] >> b & 1) << 1 | (t[a + 16] >> b & 1) << 2 | (t[a + 17] >> b & 1) << 3;
        if (v) im->index[(py + y) * im->w + px + x] = (u8)(p * 16 + v);
      }
  }
  return 0;
}
int orig_list(Image *im, u32 at, u16 attr, const u8 *tiles, size_t n) { return pieces(im, at, attr, tiles, n); }
/* picture `frame` of the list at t. The game asks for pictures past the count a list gives, too: a blow all fighters share for the one
 * with the fighter's own number, others for the lists that follow. What stands there must look like a picture */
static int in_list(u32 t, int frame) {
  if (frame < 0 || frame >= 64) return 0;
  if (frame < mem8(t)) return 1;
  const u32 d = (u32)mem8(t + 1) << 16 | mem16(t + 2 + 2 * (u32)frame);
  const int n = mem8(d);
  if (!(d & 0x8000) || !n || n > 64) return 0;
  for (int i = 0; i < n; i++) if (abs((s8)mem8(d + 1 + 4 * (u32)i)) > 112) return 0;
  return 1;
}
/* a list of one whose object shows a picture past it: "the first" means that one, the fighter's own */
static int own_frame(u32 s, u32 t, int frame) { return !frame && mem8(t) == 1 && W(s + 0x1C) && in_list(t, (s16)W(s + 0x1C)) ? W(s + 0x1C) : frame; }
int orig_frame(Image *im, int slot, int frame) {
  const u32 s = 0x600 + 0x40u * (u32)slot, b = (u32)(W(0x412) & 0xFF) << 16, t = b | W(s + 0x1A);
  if (!S.open || !W(s + 0x1A)) return -1;
  frame = own_frame(s, t, frame);
  if (!in_list(t, frame)) return -1;
  const u32 d = (u32)mem8(t + 1) << 16 | mem16(t + 2 + 2 * (u32)frame);
  if (pieces(im, d, W(s + 0x16), game_ram + 0x1A000, 0x5F00)) return -1;
  const u32 own = mem24(game_table[TAB_PALETTE] + REC16(0, 0x18) / 2u * 3u);
  for (int p = 0; p < 8; p++) {
    int same = 1;
    for (int c = 1; c < 16; c++) { const u16 v = W(0x900 + 32 * p + 2 * c); im->pal[p * 16 + c] = color5(v); same &= v == mem16(own + 2 * (u32)c); }
    if (!same) continue;
    for (int i = 0; i < im->w * im->h && im->body < 0; i++) if (im->index[i] >> 4 == p) im->body = p * 16;   /* only when it shows them */
  }
  return 0;
}
static u32 frame_list(int slot, int frame) {
  const u32 s = 0x600 + 0x40u * (u32)slot, t = (u32)(W(0x412) & 0xFF) << 16 | W(s + 0x1A);
  if (S.open && slot >= 0 && slot < 8 && W(s + 0x1A)) frame = own_frame(s, t, frame);
  return S.open && slot >= 0 && slot < 8 && W(s + 0x1A) && in_list(t, frame) ? (u32)mem8(t + 1) << 16 | mem16(t + 2 + 2 * (u32)frame) : 0;
}
u32 orig_list_at(int slot, int frame) { return frame_list(slot, frame); }
u32 orig_piece(const char *ref, int self) {
  char move[40];
  int a = 0, b = 0;
  const int n = sscanf(ref, "%39[^/]/%d/%d", move, &a, &b);
  if (n < 2) return 0;
  if (!strcmp(move, "stance")) return a < 0 || a > 9 ? 0 : 0x880000u | mem16((0x880000u | mem16(game_table[TAB_BODY_FRAMES] + (u32)kind_row(self))) + 2 * (u32)a);
  const int c = move_code(move);
  return n < 3 || c < 0 || orig_show(self, self == 4 ? 0 : 4, c) ? 0 : frame_list(a, b);
}
int orig_stance(Image *im, int who, int f) {
  static u8 t[0x4000];
  if (f < 0 || f > 9) return -1;
  const u32 k = (u32)kind_row(who), list = 0x810000u | mem16(game_table[TAB_BODY_LISTS] + k);
  const u32 d = 0x880000u | mem16((0x880000u | mem16(game_table[TAB_BODY_FRAMES] + k)) + 2 * (u32)f);
  const size_t n = lz_unpack(mem24(list + 3u * (mem8(0x819FA1u + (u32)f) / 2u)), t, sizeof t);
  if (pieces(im, d, 0, t, n)) return -1;
  const u32 own = mem24(game_table[TAB_PALETTE] + k / 2 * 3);
  for (int c = 1; c < 16; c++) im->pal[c] = color5(mem16(own + 2 * (u32)c));
  for (int i = 0; i < im->w * im->h; i++) im->index[i] &= 15;
  im->body = 0;
  return 0;
}

enum { STAGE_MAP = 0x818649, STAGE_TILES = 0x818652, STAGE_COLORS = 0x8184F7, STAGE_ROW = 3 };
int orig_stage(Image *im, int stage, u16 words[2048]) {
  static u8 t[0x4000], m[0x2000];
  if (stage < 0 || stage >= ORIG_STAGES) return -1;
  const size_t n = lz_unpack(mem24(STAGE_TILES + 3u * (u32)stage), t, sizeof t);
  memset(m, 0, sizeof m);
  lz_unpack(mem24(STAGE_MAP + 3u * (u32)stage), m, sizeof m);
  memset(im, 0, sizeof *im);
  im->w = 256; im->h = 512; im->body = -1; im->pal_bits = 5;
  im->index = calloc(256, 512);
  if (!im->index) return -1;
  const u32 col = mem24(STAGE_COLORS + 3u * (u32)stage);
  for (u32 i = 0; i < 48; i++) im->pal[16 * STAGE_ROW + i] = color5(mem16(col + 2 * i));
  for (int c = 0; c < 2048; c++) {
    const u16 w = (u16)(m[2 * c] | m[2 * c + 1] << 8);
    if (words) words[c] = w;
    for (int y = 0; y < 8; y++)
      for (int x = 0; x < 8; x++) {
        const size_t a = (size_t)(w & 0x3FF) * 32 + (size_t)(w & 0x8000 ? 7 - y : y) * 2;
        const int b = w & 0x4000 ? x : 7 - x;
        if (a + 17 >= n) continue;
        const int v = (t[a] >> b & 1) | (t[a + 1] >> b & 1) << 1 | (t[a + 16] >> b & 1) << 2 | (t[a + 17] >> b & 1) << 3;
        if (v) im->index[(c / 32 * 8 + y) * 256 + c % 32 * 8 + x] = (u8)((w >> 10 & 7) * 16 + v);
      }
  }
  return 0;
}
