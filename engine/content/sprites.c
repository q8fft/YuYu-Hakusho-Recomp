/* sprites.c - the sprites of a fighter's body (sprites.h). Nothing is written down here: the game's own scenes are played beside
 * the running game by its own code (orig.c), his commands against others, theirs against him, what comes after them, and every
 * list of sprite pieces that has his colours is his. What a pack puts in their place is chosen here, too: art_find. Holds no
 * game data. */
#include "sprites.h"

#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "lz.h"
#include "png.h"

enum { BODIES = 20, TILES = 0x5F00, LAST_TICK = 3000, TAIL = 60 /* a battle takes 28-45 to make the next scene ready */, KEEP = 2048, PARTS = 7, SCREEN_AT = 0xE, ROWS_SET = 0x2300 };
enum { ST_COMMAND = 0xA, ST_OTHER = 0x22 };                /* a command's scene is made ready, or another one */
enum { AFTER = 0x820000 };                                 /* the bank of the scenes all have in common */
static const char *const DIR[DIRS] = {"forward", "back", "up", "down", "down2"};
static const char BUT[] = "abxylr";
static int kind_of(int n) {                                /* 0-19: whose body and scenes a fighter has */
  const Fighter *f = fighter_by(n);
  return (f ? f->kind : n < 0x28 ? n : n < FIGHTER_NEW ? mem16(0x8BBABAu + (u32)n - 0x28) : 0) / 2 % BODIES;
}

/* ---- names of groups and sprites -------------------------------------------------------------------------------------------- */
static int command_named(const char *s) {
  for (int d = 0; d < DIRS; d++) {
    const size_t n = strlen(DIR[d]);
    if (strncmp(s, DIR[d], n) || s[n] != '.' || !s[n + 1] || s[n + 2] || !strchr(BUT, s[n + 1])) continue;
    return d * BUTTONS + (int)(strchr(BUT, s[n + 1]) - BUT);
  }
  return -1;
}
int group_named(const char *s) {
  int n;
  char move[24];
  if (!*s) return IN_ALL;
  if (!strcmp(s, "stance")) return IN_STANCE;
  if (!strcmp(s, "hurt")) return IN_HURT;
  if (!strcmp(s, "outcome")) return IN_OUTCOME;
  if (!strcmp(s, "screen")) return IN_SCREEN;
  if (sscanf(s, "hurt:@%d/%23s", &n, move) == 2) return n < 0 || n > 27 || move_code(move) < 0 ? -1 : IN_HURT_BY + n * CODES + move_code(move);
  const int c = command_named(s);
  return c < 0 ? -1 : IN_COMMAND + c;
}
const char *group_name(int g, char o[40]) {
  static const char *const NAME[] = {"", "stance", "hurt", "outcome", "screen"};
  if (g >= IN_HURT_BY) snprintf(o, 40, "hurt:@%d/%s", (g - IN_HURT_BY) / CODES, MOVE_NAME[(g - IN_HURT_BY) % CODES]);
  else if (g >= IN_COMMAND) snprintf(o, 40, "%s.%c", DIR[(g - IN_COMMAND) / BUTTONS % DIRS], BUT[(g - IN_COMMAND) % BUTTONS]);
  else snprintf(o, 40, "%s", g > 0 && g < 5 ? NAME[g] : "");
  return o;
}
static int is_list(u32 at) {                               /* could a list of sprite pieces stand there? */
  const int n = (at & 0xFFFF) < 0x8000 || at >> 16 < 0x80 || at >> 16 > 0xBF ? 0 : mem8(at);
  return n > 0 && n <= 128 && (at & 0xFFFF) + 4u * (u32)n < 0x10000;
}
u32 sprite_named(const char *key, int number) {
  unsigned at;
  int n = 0;
  if (*key != '#') return orig_piece(key, number);
  return sscanf(key, "#%6x%n", &at, &n) == 1 && n == 7 && !key[7] && is_list(at) ? at : 0;
}

/* ---- the scenes of a body, played ------------------------------------------------------------------------------------------------ */
typedef struct { u32 at; int his, colors, clear; u16 rest[16]; Image im; } Pic;
typedef struct { s16 t, x, y; u16 pic; u8 turn; } Shown;
typedef struct { u16 pic; s16 t; } First;
/* he is record `rec` (0: the one whose turn it is), `user`: it is his own command */
typedef struct { u32 header; u8 rec, user, other, code; int length, lead, end, n, nshown; First *first; Shown *shown; } Play;
typedef struct { u32 at; u8 code, slot; u16 frame; } Name;
typedef struct { int pic, t, chapter, drawn; } Told;             /* seen in the story; drawn 0: a scene has it, but did not show it */
typedef struct { Pic *pic; Play **play; Name *name; Told *told; int npic, nplay, nname, ntold, all; } Body;
static Body body[BODIES];

static void *more(void *p, int n, size_t one) {            /* room for item n: doubled at every power of two */
  if (n & (n - 1)) return p;
  void *q = realloc(p, (size_t)(n ? 2 * n : 1) * one);
  if (!q) abort();
  return q;
}
static struct {                                            /* the play that runs */
  Body *b;
  Play *p;
  int on, keep, loading;
  u32 header;
  int kind[2];
  s8 row[8];
  u8 tiles[TILES];
  struct { u16 at, attr; } table[8];
} P;
/* Whose a row of colours is while a scene plays, as the game set it up: the rows 0 and 4 get those of the one whose turn it is
 * before the scene's own list of colours; the list may give a row that one's (word 0), the other one's (2) or fixed ones, which can be a
 * fighter's, too. A row the list leaves out keeps what was there: 1 and 5 stand for a second sprite of the one whose turn it is. What
 * flashes and fades do later does not matter. -> 0: whose turn it is, 1: the other one, -1: nobody's */
static int row_whose(u32 header, int row, const int kind[2]) {
  const u32 bank = header & 0xFF0000;
  const int at = 0x80 + 16 * row;
  int who = (row & 3) < 2 ? 0 : -1;
  if (!mem16(header + 8)) return who;
  for (u32 p = bank | mem16(header + 8), k = 0; mem8(p) && k < 32; p += 5, k++) {
    const int n = mem8(p);
    if (!mem8(p + 1)) p += 3;
    const int to = mem8(p + 1);
    if (at < to || at >= to + n) continue;
    const u32 from = mem16(p + 2), b = mem8(p + 4);
    who = -1;
    if (!b) { if (from <= 2) who = (int)from / 2; continue; }
    for (int i = 1; i >= 0; i--) {
      const u32 own = mem24(0x81858Cu + 3u * (u32)kind[i]);
      int same = 1;
      for (u32 c = 1; c < 16 && same; c++) same = mem16((b << 16 | from) + 2 * ((u32)(at - to) + c)) == mem16(own + 2 * c);
      if (same) who = i;
    }
  }
  return who;
}
/* a fighter's poses stand in a table of his own, so one of them tells whose it is whatever the colours say -> as above, or BOTH:
 * it is no pose, or the two have it in common */
enum { BOTH = -2, POSES = 10 };
static u32 pose_at(int k, int f) { return 0x880000u | mem16((0x880000u | mem16(game_table[TAB_BODY_FRAMES] + 2u * (u32)k)) + 2 * (u32)f); }
static int stance_of(u32 at, const int kind[2]) {
  int in = 0, any = 0;
  if (at >> 16 != 0x88) return BOTH;
  for (int k = 0; k < BODIES; k++)
    for (int f = 0; f < POSES; f++)
      if (pose_at(k, f) == at) { any = 1; in |= (k == kind[0]) | (k == kind[1]) << 1; }
  return !any || in == 3 ? BOTH : in - 1;
}
static u32 on_screen(void) { return (u32)(W(0x412) & 0xFF) << 16 | W(0x410); }
static int turned(void) { const u16 t = W(0x4E); return t == 0xA129 ? 1 : t == 0xA1D4 ? 2 : t == 0xA27F ? 3 : 0; }
static int pic_add(Body *b, Pic p) {                       /* -1: nothing of it is to be seen */
  u32 used = 0;
  for (int i = 0; i < p.im.w * p.im.h; i++) { p.im.index[i] &= 15; used |= 1u << p.im.index[i]; p.clear += !p.im.index[i]; }
  for (int i = 1; i < 16; i++) p.colors += used >> i & 1;
  if (!p.colors) { image_free_now(&p.im); return -1; }
  b->pic = more(b->pic, b->npic, sizeof *b->pic);
  b->pic[b->npic] = p;
  return b->npic++;
}
static int pic_of(Body *b, u32 at, u16 attr, int his, int row, const u8 *tiles, size_t n) {
  for (int i = 0; i < b->npic; i++) if (b->pic[i].at == at) { if (his) b->pic[i].his = 1; return i; }
  Pic p = {.at = at, .his = his};
  if (b->npic == KEEP || orig_list(&p.im, at, attr, tiles, n)) return -1;
  memcpy(p.rest, game_ram + 0x900 + 32 * row, 32);
  return pic_add(b, p);
}
static void note_first(Play *p, int pic, int t) {
  for (int i = 0; i < p->n; i++) if (p->first[i].pic == pic) return;
  p->first = more(p->first, p->n, sizeof *p->first);
  p->first[p->n++] = (First){(u16)pic, (s16)t};
}
static int row_of(u32 at, u16 attr) { return ((mem16(at + 3) & 0xCFFF) + attr) >> 9 & 7; }
static int anew(void) {                                    /* another scene stands there now, with tiles of its own; the last of them come while its first sprites stand there */
  const u32 h = on_screen();
  const int loading = REC16(0, 0) == ST_OTHER, same = h == P.header;
  if (same && loading == P.loading) return 0;
  P.header = h;
  P.loading = loading;
  if (same && loading) return 0;                           /* the next one is made ready now */
  memcpy(P.tiles, game_ram + 0x1A000, TILES);
  memset(P.table, 0, sizeof P.table);
  return !same;
}
/* every frame the objects in view have, shown or not: f(its list, the object's word) once for each table. For the story only, where a
 * frame may wait for a line of text; in a battle a frame no scene shows has the tiles of somebody else */
static void tables(void (*f)(u32 at, u16 attr)) {
  OrigObject o[8];
  orig_objects(o);
  for (int s = 0; s < 8; s++) {
    if (!o[s].on || !o[s].table || (P.table[s].at == (u16)o[s].table && P.table[s].attr == (u16)o[s].attr)) continue;
    P.table[s].at = (u16)o[s].table; P.table[s].attr = (u16)o[s].attr;
    const u32 t = (P.header & 0xFF0000) | (u32)o[s].table;
    for (int i = 0; i < o[s].frames; i++) {
      const u32 at = (u32)mem8(t + 1) << 16 | mem16(t + 2 + 2 * (u32)i);
      if (is_list(at)) f(at, (u16)o[s].attr);
    }
  }
}
static void on_list(u32 at) {
  if (!P.on || !is_list(at) || !(on_screen() & 0xFFFF)) return;
  if (anew()) for (int r = 0; r < 8; r++) P.row[r] = (s8)row_whose(P.header, r, P.kind);
  const int row = row_of(at, W(0x44)), t = REC16(0, R_TICKS);
  const int pose = stance_of(at, P.kind), whose = pose > BOTH ? pose : P.row[row];
  if (whose == (P.p->rec ^ 1) || (whose < 0 && !P.p->user)) return;
  const int i = pic_of(P.b, at, W(0x44), whose == P.p->rec, row, P.tiles, TILES);
  if (i < 0) return;
  note_first(P.p, i, t);
  if (!P.keep) return;
  Play *p = P.p;
  p->shown = more(p->shown, p->nshown, sizeof *p->shown);
  p->shown[p->nshown++] = (Shown){(s16)t, (s16)W(0x40), (s16)W(0x42), (u16)i, (u8)turned()};
}
static Play *play_of(int k, u32 header, int rec, int user, int other, int code) {
  Body *b = &body[k];
  for (int i = 0; i < b->nplay; i++) { Play *p = b->play[i]; if (p->header == header && p->rec == rec && p->user == user && p->other == other) return p; }
  Play *p = calloc(1, sizeof *p);
  if (!p) abort();
  *p = (Play){.header = header, .rec = (u8)rec, .user = (u8)user, .other = (u8)other, .code = (u8)code, .length = mem16(header)};
  b->play = more(b->play, b->nplay, sizeof *b->play);
  b->play[b->nplay++] = p;
  memset(&P, 0, sizeof P);
  P.b = b; P.p = p; P.keep = user;
  P.kind[rec] = k; P.kind[rec ^ 1] = other;
  orig_whole = 1;                                          /* with the scenes it goes over into */
  orig_pieces = on_list;
  P.on = 1;                                                /* its first sprites stand there while the rest of it is made ready */
  if (!orig_open(rec ? 2 * other : 2 * k, rec ? 2 * k : 2 * other, header, code, 0)) {
    p->lead = REC16(0, R_TICKS);
    while (orig_step() && REC16(0, R_TICKS) < LAST_TICK) {}
    p->end = REC16(0, R_TICKS);
    const int n = p->n;
    for (int i = 0; i < TAIL && orig_on(); i++) {}
    for (int i = n; i < p->n; i++) if (p->first[i].t + 8 > p->end) p->end = p->first[i].t + 8;
  }
  orig_pieces = NULL;
  orig_whole = 0;
  orig_close();
  return p;
}

/* a command has up to seven scenes: on the ground and in the air, and what it is at the other one; what comes after it where
 * the fighter has one of his own; and the one in which the other one answers it */
enum { PART_SCENE, PART_AIR, PART_ARRIVE, PART_ARRIVE_AIR, PART_HIT, PART_MISS, PART_ANSWERED, PART_OUTCOME, PART_VERSUS, PART_STORY };
static const char *const PART_NAME[] = {"scene", "air", "scene_arrive", "arrive_air", "scene_hit", "scene_miss", "answered", "outcome", "versus", "story"};
enum { LANDED = 0x81C067, MISSED = 0x81C17F };
static u32 header_of(int k, int code, int part) {
  if (part <= PART_ARRIVE_AIR) return mem24(mem24(game_table[TAB_MOVE_SCENES] + 3u * (u32)k) + 3u * (u32)(code + 20 * part));
  if (part == PART_ANSWERED) return code < 12 ? 0 : mem24(game_table[TAB_HIT_SCENES] + 24u * (u32)k + 3u * (u32)(code - 12));
  int i = code >= 10 ? code - 9 : code - 8;
  if (i >= 7) i -= 4;
  return i < 0 ? 0 : AFTER | mem16((part == PART_HIT ? LANDED : MISSED) + 14u * (u32)k + 2u * (u32)i);
}
static int fits(u32 h, int a, int b);
u32 orig_part(int who, int code, const char *part) {
  char name[16];
  int chain = 0;
  if (sscanf(part, "%15[a-z_]%d", name, &chain) < 1) return 0;
  static const struct { const char *name; int part; } P_[] = {{"strike", PART_SCENE}, {"air", PART_AIR}, {"arrive", PART_ARRIVE}, {"arrive_air", PART_ARRIVE_AIR}, {"hit", PART_HIT}, {"miss", PART_MISS}, {"answered", PART_ANSWERED}};
  for (size_t i = 0; i < sizeof P_ / sizeof *P_; i++) {
    if (strcmp(P_[i].name, name)) continue;
    u32 h = header_of(kind_of(who), code, P_[i].part);
    if (!(h & 0xFFFF) || chain < 2) return h & 0xFFFF ? h : 0;
    /* what it goes over into: its program says it some time. It is played from the command on, for a scene may need what the one
     * before it left */
    const int air = P_[i].part == PART_AIR || P_[i].part == PART_ARRIVE_AIR, first = P_[i].part <= PART_AIR;
    u32 next = 0;
    orig_whole = 1;
    if (!orig_open(who, who == 4 ? 0 : 4, header_of(kind_of(who), code, air ? PART_AIR : PART_SCENE), code, 0)) {
      if (!first) { while (orig_step()) {} orig_follow(h); }
      for (int t = 0, n = 1; t < LAST_TICK && orig_step(); t++) {
        const u32 now = orig_now();
        if (now == h || !(now & 0x8000)) continue;
        h = now;
        if (++n == chain) { next = h; break; }
      }
      orig_close();
    }
    orig_whole = 0;
    return next;
  }
  return 0;
}
/* the scene of a's command with k at the other end; 0: none */
static u32 theirs(int a, int code, int part, int k) {
  const u32 h = header_of(a, code, part);
  return (h & 0xFFFF) && (part == PART_ANSWERED ? fits(h, k, a) : fits(h, a, k)) ? h : 0;
}
/* what comes after commands, the same scenes for every fighter: lists of them, and single ones the logic names */
static const struct { u32 at; int n; } LISTS[] = {{0x81B45A, 8}, {0x81B46A, 12}, {0x81B97B, 3}, {0x81B9C3, 10}, {0x81BA69, 24}, {0x81BBA5, 15}, {0x81BD41, 3}, {0x81BD83, 2}};
static const u16 ONE[] = {0x9FE1, 0x9B98, 0xA01A, 0xA0DB, 0xA208, 0x9C08, 0xB140, 0xB039, 0xAD43, 0xB67C, 0xB629, 0xB5C8, 0xB7C6, 0xA448, 0x8D95,
                          0x8F00, 0x8FE4, 0x90E5, 0x91C3, 0x9274, 0xD12C, 0xF0A8};
static u32 outcome_header(int i) {                         /* 0: there are no more */
  for (size_t l = 0; l < sizeof LISTS / sizeof *LISTS; l++) { if (i < LISTS[l].n) return AFTER | mem16(LISTS[l].at + 2u * (u32)i); i -= LISTS[l].n; }
  return i < (int)(sizeof ONE / sizeof *ONE) ? AFTER | ONE[i] : 0;
}
/* Some stand in such a list for certain fighters only: a trick one answers a blow with (two scenes each, chosen by whose it is), and
 * what one does with a thing he holds (five each, by who it is). h: may it play when it is a's turn against b? */
static int fits(u32 h, int a, int b) {
  static const u8 WHOSE[] = {3, 6, 11, 14, 16};
  for (u32 i = 0; i < 2 * sizeof WHOSE; i++) if ((AFTER | mem16(0x81B9C3u + 2 * i)) == h) return b == WHOSE[i / 2];
  int in = 0;
  for (u32 i = 0; i < 10; i++)
    if ((AFTER | mem16(0x81B46Au + 2 * i)) == h) { in = 1; if (i % 5 == (a == 18 ? 0u : a < 4 ? (u32)a : 4u)) return 1; }
  return !in;
}
static int usual(int k) { return k == 2 ? 0 : 2; }          /* the other one, as pictures by name have him */
/* his own one against others: where two others show different sprites, against all */
static void against(int k, u32 h, int rec, int code, int all) {
  int o1 = usual(k), o2 = k == 3 ? 1 : 3;
  while (o1 < BODIES && !(rec ? fits(h, o1, k) : fits(h, k, o1))) o1++;
  if (o1 == BODIES) for (o1 = 0; o1 < BODIES && !(rec ? fits(h, o1, k) : fits(h, k, o1)); o1++) {}
  if (o1 == BODIES) return;
  if (!(rec ? fits(h, o2, k) : fits(h, k, o2))) o2 = o1;
  const Play *a = play_of(k, h, rec, 1, o1, code), *b = play_of(k, h, rec, 1, o2, code);
  int same = a->n == b->n && !all;
  for (int i = 0; i < b->n && same; i++) { int in = 0; for (int j = 0; j < a->n; j++) in |= a->first[j].pic == b->first[i].pic; same = in; }
  for (int o = 0; o < BODIES && !same; o++) if (rec ? fits(h, o, k) : fits(h, k, o)) play_of(k, h, rec, 1, o, code);
}
static void names(int k) {
  Body *b = &body[k];
  if (b->nname) return;
  for (int c = 0; c < CODES; c++) {
    if (orig_show(2 * k, 2 * usual(k), c)) continue;
    OrigObject o[8];
    orig_objects(o);
    for (int s = 0; s < 8; s++)
      for (int f = 0; o[s].table && f < o[s].frames && f < 64; f++) {
        char key[40];
        snprintf(key, sizeof key, "%s/%d/%d", MOVE_NAME[c], s, f);
        const u32 at = orig_piece(key, 2 * k);
        if (!is_list(at)) continue;
        b->name = more(b->name, b->nname, sizeof *b->name);
        b->name[b->nname++] = (Name){at, (u8)c, (u8)s, (u16)f};
      }
  }
  orig_close();
}
static int stance_pic(int k, int f) {
  Body *b = &body[k];
  const u32 at = pose_at(k, f);
  for (int i = 0; i < b->npic; i++) if (b->pic[i].at == at) { b->pic[i].his = 1; return i; }
  Pic p = {.at = at, .his = 1};
  return orig_stance(&p.im, 2 * k, f) ? -1 : pic_add(b, p);
}
/* what a leap draws around him in his colours: the lines of its speed, with tiles a battle always has */
static const u32 LEAP[] = {0x81958A, 0x81962B}, LEAP_TILES = 0x9F8000;
static int leap(u32 at) { return at == LEAP[0] || at == LEAP[1]; }
static int leap_pic(int k, int i) {
  Body *b = &body[k];
  for (int j = 0; j < b->npic; j++) if (b->pic[j].at == LEAP[i]) return j;
  static u8 t[0x1000];
  Pic p = {.at = LEAP[i], .his = 1};
  const size_t z = lz_unpack(LEAP_TILES, t, sizeof t);
  return orig_list(&p.im, p.at, 0, t, z) ? -1 : pic_add(b, p);
}
/* ---- other screens he stands on: the story's scenes, and the pose before a battle ------------------------------------------- */
enum { CHAPTERS_AT = 0x81F9B5, CHAPTERS = 48, VERSUS_AT = 0x8BB919, VERSUS_N = 28, QUIET = 1000 };
static struct { int done, chapter, t, quiet; s8 row[8]; } T;
static int body_of_row(int row) {                          /* whose colours the scene put there, * 2 + 1 for his second ones; -1: nobody's */
  enum { ENOUGH = 10 };                                    /* in other light or other clothes some of the 15 differ; people's skin alone is 5 */
  const u32 at = ROWS_SET + 32u * (u32)row;
  int best = -1, most = ENOUGH - 1;
  for (int i = 0; i < 2 * BODIES && most < 15; i++) {
    const u32 own = mem24(0x81858Cu + 3u * (u32)(i / 2)) + 32u * (u32)(i & 1);
    int n = 0;
    for (u32 c = 1; c < 16 && n + 15 >= most + (int)c; c++) n += W(at + 2 * c) == mem16(own + 2 * c);
    if (n > most) { most = n; best = i; }
  }
  return best;
}
static void told_scene(void) {
  const int was = P.loading;
  if (anew()) {
    T.quiet = 0;
    for (int r = 0; r < 8; r++) T.row[r] = (s8)body_of_row(r);
  } else if (!was || P.loading) return;
  SET_REC16(0, 0x94, mem16(P.header));                     /* the scene before may have ended this one while it was loaded */
}
static void told_as(u32 at, u16 attr, int drawn) {
  if (!P.on || !is_list(at) || !(on_screen() & 0xFFFF)) return;
  told_scene();
  const int row = row_of(at, attr), k = T.row[row] / 2;
  if (T.row[row] < 0) return;
  Body *b = &body[k];
  const int n = b->npic, i = pic_of(b, at, attr, 1, row, P.tiles, TILES);
  if (i < 0) return;
  for (int j = 0; j < b->ntold; j++)
    if (b->told[j].pic == i) { if (drawn && !b->told[j].drawn) b->told[j] = (Told){i, T.t, T.chapter, 1}; return; }
  if (n != b->npic) T.quiet = 0;
  b->told = more(b->told, b->ntold, sizeof *b->told);
  b->told[b->ntold++] = (Told){i, T.t, T.chapter, drawn};
}
static void told_now(u32 at) { told_as(at, W(0x44), 1); }
static void told(u32 at, u16 attr) { told_as(at, attr, 0); }
/* All the chapters, one scene after the other: a scene waits for its text, so it goes on when nothing new came for longer than
 * its longest wait. Once for all the fighters */
static void tell(void) {
  if (T.done) return;
  T.done = 1;
  for (T.chapter = 0; T.chapter < CHAPTERS; T.chapter++) {
    memset(&P, 0, sizeof P);
    orig_whole = 1;
    orig_story = 2;
    orig_pieces = told_now;
    T.t = T.quiet = 0;
    P.on = 1;
    if (!orig_open(0, 2, mem24(CHAPTERS_AT + 3u * (u32)T.chapter), 0, 0)) {
      while (orig_step() && T.quiet < 4 * QUIET) {
        orig_story = P.loading || T.quiet < QUIET / 2 ? 2 : 1;       /* first they talk: a mouth whose text is over never moves again */
        T.t++;
        told_scene();
        tables(told);
        if (++T.quiet >= QUIET) orig_next();
      }
    }
    orig_pieces = NULL;
    orig_whole = orig_story = 0;
    orig_close();
  }
}
static u32 versus_of(int number) { return 0x8B0000u | mem16(VERSUS_AT + 2u * (u32)(number < 2 * VERSUS_N ? number / 2 : kind_of(number))); }
static int versus_pic(int number) {                        /* the story's own ones have theirs, too */
  static u8 t[0x4000];
  Body *b = &body[kind_of(number)];
  const u32 e = versus_of(number), at = mem24(e + 6);
  for (int i = 0; i < b->npic; i++) if (b->pic[i].at == at) return i;
  Pic p = {.at = at, .his = 1};
  const size_t z = lz_unpack(mem24(e + 3), t, sizeof t);
  return orig_list(&p.im, at, 0, t, z) ? -1 : pic_add(b, p);
}
static void scan(int k, int all) {
  Body *b = &body[k];
  tell();
  if (b->all > all) return;
  b->all = all + 1;
  for (int f = 0; f < POSES; f++) stance_pic(k, f);
  for (int i = 0; i < 2; i++) leap_pic(k, i);
  names(k);
  for (int c = 0; c < CODES; c++)
    for (int p = 0; p < PARTS; p++) {
      const u32 h = header_of(k, c, p);
      if (h & 0xFFFF) against(k, h, p == PART_ANSWERED, c, all);
    }
  u32 h;
  for (int i = 0; (h = outcome_header(i)); i++) against(k, h, 0, 0, all);
  for (int a = 0; a < BODIES; a++)
    for (int c = 0; c < CODES; c++)
      for (int p = 0; p < PARTS; p++) {
        const u32 h = theirs(a, c, p, k);
        if (h) play_of(k, h, p != PART_ANSWERED, 0, a, c);
      }
  for (int i = 0; (h = outcome_header(i)); i++) {
    int o = usual(k);
    if (!fits(h, o, k)) for (o = 0; o < BODIES && !fits(h, o, k); o++) {}
    if (o < BODIES) play_of(k, h, 1, 0, o, 0);
  }
}
/* one sprite without playing everything: the scenes that stand nearest to it in the cartridge first */
typedef struct { u32 header; int far; u8 rec, user, other, code; } Try;
static int nearer(const void *a, const void *b) { const Try *p = a, *q = b; return p->far != q->far ? (p->far > q->far) - (p->far < q->far) : (p->header > q->header) - (p->header < q->header); }
static int pic_at(int k, u32 at) {
  Body *b = &body[k];
  for (int i = 0; i < b->npic; i++) if (b->pic[i].at == at) return i;
  for (int f = 0; f < POSES; f++) { const int i = stance_pic(k, f); if (i >= 0 && b->pic[i].at == at) return i; }
  if (leap(at)) return leap_pic(k, at == LEAP[1]);
  if (b->all || !is_list(at)) return -1;
  static Try t[(BODIES + 1) * CODES * PARTS];
  int n = 0, found = -1;
  for (int a = 0; a <= BODIES; a++)
    for (int c = 0; c < CODES; c++)
      for (int p = 0; p < PARTS; p++) {
        const int own = a == BODIES;
        const u32 h = own ? header_of(k, c, p) : theirs(a, c, p, k);
        if (h & 0xFFFF) t[n++] = (Try){h, abs((int)h - (int)at) + (own ? 0 : 0x100), (u8)((p == PART_ANSWERED) == own), (u8)own, (u8)(own ? usual(k) : a), (u8)c};
      }
  qsort(t, (size_t)n, sizeof *t, nearer);
  for (int i = 0; i < n && found < 0; i++) {
    play_of(k, t[i].header, t[i].rec, t[i].user, t[i].other, t[i].code);
    for (int j = 0; j < b->npic; j++) if (b->pic[j].at == at) found = j;
  }
  if (found >= 0) return found;
  scan(k, 0);                                              /* what comes after commands, the story, the pose before a battle */
  versus_pic(2 * k);
  for (int i = 0; i < b->npic; i++) if (b->pic[i].at == at) return i;
  return -1;
}
static int pic_image(Image *im, const Pic *p, int number, int second) {
  *im = p->im;
  im->index = malloc((size_t)(im->w * im->h));
  if (!im->index) return -1;
  memcpy(im->index, p->im.index, (size_t)(im->w * im->h));
  im->body = p->his ? 0 : -1;
  u16 t[16];
  const u16 *c = p->his ? fighter_colors(number, second, t) : p->rest;
  for (int i = 1; i < 16; i++) im->pal[i] = color5(c[i]);
  return 0;
}
int sprite_orig(Image *im, u32 at, int number) {
  const int k = kind_of(number), i = pic_at(k, at);
  return i < 0 ? -1 : pic_image(im, &body[k].pic[i], number, 0);
}

/* ---- what a pack puts there ----------------------------------------------------------------------------------------------------------- */
void art_clear(Fighter *f) {
  for (int i = 0; i < f->nart; i++) image_free(&f->art[i].im);
  free(f->art);
  f->art = NULL;
  f->nart = -1;
}
/* the colours a sprite of an effect has when nothing happens to them, while its scene is open: those of its row */
static int rest_of(u32 at, u16 rest[16]) {
  OrigObject o[8];
  orig_objects(o);
  for (int s = 0; s < 8; s++) {
    if (!o[s].table) continue;
    const u32 t = (u32)(W(0x412) & 0xFF) << 16 | (u32)o[s].table;
    for (int f = 0; f < o[s].frames; f++)
      if (((u32)mem8(t + 1) << 16 | mem16(t + 2 + 2 * (u32)f)) == at) {
        memcpy(rest, game_ram + 0x900 + 32 * (((mem16(at + 3) & 0xCFFF) + o[s].attr) >> 9 & 7), 32);
        return 1;
      }
  }
  return 0;
}
static void art_add(Fighter *f, const JVal *list, int in, const Ent *e, const Pack *p) {
  for (const JVal *v = list ? list->child : NULL; v; v = v->next) {
    const u32 piece = sprite_named(v->key, f->number);
    struct Art a = {.piece = piece, .in = in, .e = e, .pack = p, .v = v};
    int i = 0;
    if (!piece) { ct_error(p, v->line, "\"%s\" is no sprite of %s: \"stance/0\", \"down.b/2/0\" or an address \"#88C1FC\"", v->key, e->id); continue; }
    if (*v->key != '#' && strncmp(v->key, "stance/", 7)) a.known = rest_of(piece, a.rest);
    while (i < f->nart && (f->art[i].piece != piece || f->art[i].in != in)) i++;
    if (i < f->nart || image_make(&a.im, v, p, f->number, f->number)) continue;
    f->art = more(f->art, f->nart, sizeof *f->art);
    f->art[f->nart++] = a;
  }
}
/* "art": {"stance/F", "MOVE/O/F" or "#BBAAAA": picture}: the game's animation goes on as it is, with these pictures for the
 * sprites named; "art_in": {GROUP: {the same}}: only while that plays. From the newest change back to the base; the first one
 * that names a sprite gives it */
void art_ready(Fighter *f) {
  if (f->nart >= 0) return;
  f->nart = 0;
  for (const Ent *e = f->e; e; e = e->base)
    for (int l = e->nlayer - 1; l >= 0; l--) {
      const Pack *p = e->layer[l].pack;
      const JVal *in = j_get(e->layer[l].v, "art_in");
      for (const JVal *g = in ? in->child : NULL; g; g = g->next) {
        const int n = group_named(g->key);
        if (n <= IN_ALL) ct_error(p, g->line, "\"art_in\" of %s: there is no \"%s\"; it knows stance, a command (\"down.b\"), hurt, \"hurt:@4/down.b\", outcome and screen", e->id, g->key);
        else art_add(f, g, n, e, p);
      }
      art_add(f, j_get(e->layer[l].v, "art"), IN_ALL, e, p);
    }
  orig_close();
}

/* ---- who stands there, and while what ------------------------------------------------------------------------------------------------------ */
enum { R_THEN = 8, THEN_ANSWERED = 0x1C };
static int outcome_scene(u32 h) { u32 o; for (int i = 0; (o = outcome_header(i)); i++) if (o == h) return 1; return 0; }
static int own_scene(int r, u32 h) {
  if (h >> 16 >= SPACE_FIRST) return 1;
  for (int p = 0; p < PARTS; p++) if (RW(r, R_CODE) < CODES && header_of(kind_of(RW(r, R_NUMBER)), RW(r, R_CODE), p) == h) return 1;
  return 0;
}
u32 scene_next;
int pose_next[RECS] = {-1, -1};
static u32 scene_shown;                                    /* the last one a tool asked for */
static struct { u32 scene; int group, number, rec; } asked;  /* what `where` said last: shown in the place of another command, it still is what it was asked as */
u32 scene_take(void) { scene_shown = scene_next; scene_next = 0; return scene_shown; }
/* whose command the scene on the screen is; kept from the moment it is put there, for the next one is loaded while it plays */
static int scene_user(int *after) {
  const int s = rec_of(W(0x416));
  RecState *c = &ct.rec[0];
  if (s < 0) return -1;
  const int st = RW(s, R_STATE);
  int u = st == ST_OTHER && RW(s, R_THEN) == THEN_ANSWERED ? s ^ 1 : s;
  if (!c->turn || ((st == ST_COMMAND || st == ST_OTHER) && RW(s, R_STEP) >= SCREEN_AT)) {
    const u32 h = on_screen();
    if (scene_shown == h && !own_scene(s, h) && own_scene(s ^ 1, h)) u = s ^ 1;
    c->turn = (u8)((u + 1) | s << 2);
    if (own_scene(u, h)) c->after = 0; else if (outcome_scene(h)) c->after = 1; else if (st == ST_COMMAND) c->after = 0;   /* else: one of them goes on */
  }
  *after = c->after;
  return (c->turn & 3) - 1;
}
static int groups_now(int r, int g[2]) {                   /* the most exact one first */
  int after = 0;
  if (W(0) != 8) { g[0] = IN_SCREEN; return 1; }
  if (!W(SCENE_ON)) { g[0] = IN_STANCE; return 1; }
  const int u = scene_user(&after), code = u < 0 ? 0 : RW(u, R_CODE);
  if (u < 0) return 0;
  if (scene_shown && scene_shown == on_screen() && asked.scene == scene_shown && asked.rec == r && asked.number == RW(r, R_NUMBER)) { g[0] = asked.group; g[1] = IN_HURT; return 1 + (asked.group >= IN_HURT_BY); }
  const Move *m = move_at(ct.rec[u].move - 1);
  if (u == r) {
    g[0] = IN_COMMAND + (m && ct.rec[u].as ? ct.rec[u].as - 1 : code / 4 * BUTTONS + code % 4);
    g[1] = IN_OUTCOME;
    return 1 + after;
  }
  const Fighter *f = fighter_by(RW(u, R_NUMBER));
  const int who = m ? m->who : f ? f->origin : RW(u, R_NUMBER);
  g[0] = IN_HURT_BY + who / 2 * CODES + (m ? m->code : code);
  g[1] = IN_HURT;
  return 2;
}
static int whose_now(u32 at, int row) {                    /* the one it belongs to; -1: nobody, an effect */
  if (!W(SCENE_ON)) {
    const int kind[2] = {kind_of(RW(stance_rec, R_NUMBER)), -1};
    if (at >> 16 == 0x88) return stance_of(at, kind) == BOTH || stance_of(at, kind) == 0 ? stance_rec : -1;   /* else of the one before him in his team */
    return row < RECS ? row : -1;
  }
  int after;
  if (scene_user(&after) < 0) return -1;
  const int s = ct.rec[0].turn >> 2 & 1, kind[2] = {kind_of(RW(s, R_NUMBER)), kind_of(RW(s ^ 1, R_NUMBER))}, pose = stance_of(at, kind), w = pose > BOTH ? pose : row_whose(on_screen(), row, kind);
  return w < 0 ? -1 : s ^ w;
}
int sprite_body(u32 at, int row) { return whose_now(at, row) >= 0; }
int scene_row(int who) {
  int after;
  if (scene_user(&after) < 0) return -1;
  const int s = ct.rec[0].turn >> 2 & 1, kind[2] = {kind_of(RW(s, R_NUMBER)), kind_of(RW(s ^ 1, R_NUMBER))};
  for (int r = 0; r < 8; r++) if (row_whose(on_screen(), r, kind) == who) return r;
  return -1;
}
int orig_whose(u32 at, u16 attr) {
  const int kind[2] = {kind_of(REC16(0, R_NUMBER)), kind_of(REC16(0x180, R_NUMBER))}, pose = stance_of(at, kind);
  return pose > BOTH ? pose : row_whose(on_screen(), row_of(at, attr), kind);
}
static struct Art *art_of(const Fighter *f, u32 at, const int *g, int n) {
  struct Art *a = NULL;
  int best = n + 1;
  for (int i = 0; i < f->nart; i++) {
    if (f->art[i].piece != at) continue;
    int k = f->art[i].in == IN_ALL ? n : n + 1;
    for (int j = 0; j < n; j++) if (g[j] == f->art[i].in) k = j;
    if (k < best) { best = k; a = &f->art[i]; }
  }
  return a;
}
/* Where no battle is: the two who are about to fight stand in the rows 0 and 1, each with the pose of his entry; a scene of the story
 * has the originals, known by the colours it set up -> his number, -1: nobody; rec: -1 in the story; second: in his second colours */
enum { MAIN_SELECT = 4, MAIN_LEAVE = 6, MAIN_BATTLE = 8, MAIN_STORY = 12 };
static struct { u32 header; s8 row[8]; } told_row;         /* of the scene that stands there: the next one's colours are set up while its sprites still do */
static void story_rows(void) {
  if (W(0) != MAIN_STORY || told_row.header == on_screen()) return;
  told_row.header = on_screen();
  for (int r = 0; r < 8; r++) told_row.row[r] = (s8)body_of_row(r);
}
static int whose_screen(u32 at, int row, int *rec, int *second) {
  *rec = -1;
  if (W(0) == MAIN_STORY) {
    story_rows();
    const int i = told_row.row[row];
    *second = i & 1;
    return i < 0 ? -1 : i & ~1;
  }
  if ((W(0) != MAIN_SELECT && W(0) != MAIN_LEAVE) || row >= RECS) return -1;
  const int n = RW(row, R_NUMBER);
  if ((n & 1) || (n >= 2 * VERSUS_N && !fighter_by(n)) || mem24(versus_of(n) + 6) != at) return -1;
  *second = RW(row, R_SECOND) != 0;
  *rec = row;
  return n;
}
static void follow(void) {                                 /* every tick: a scene may begin without a sprite */
  int after;
  if (W(0) == MAIN_BATTLE && W(SCENE_ON)) scene_user(&after);
  if (W(0) != MAIN_STORY) told_row.header = 0; else story_rows();
}
void art_screens(void) {
  follow();
  if (W(0) == MAIN_STORY) { for (int i = 0; i < fighter_count(); i++) if (fighter_at(i)->number < 2 * BODIES) art_ready(fighter_at(i)); return; }
  for (int r = 0; r < RECS && (W(0) == MAIN_SELECT || W(0) == MAIN_LEAVE); r++) { Fighter *f = fighter_by(RW(r, R_NUMBER)); if (f) art_ready(f); }
}
static int screen_find(u32 at, int row, ArtPick *o) {
  static u16 rest[16];
  const int g = IN_SCREEN;
  int rec, second;
  const int n = whose_screen(at, row, &rec, &second);
  const Fighter *f = n < 0 ? NULL : fighter_by(n);
  struct Art *a = f && f->nart > 0 ? art_of(f, at, &g, 1) : NULL;
  if (!a) return 0;
  *o = (ArtPick){&a->im, f->pal[0], rec, f, second};
  if (rec < 0) {                                          /* the story has the colours of the cartridge */
    for (u32 i = 0; i < 16; i++) rest[i] = mem16(mem24(0x81858Cu + 3u * (u32)(n / 2)) + (a->im.second && second ? 32u : 0u) + 2 * i);
    o->rest = rest;
  }
  return 1;
}
/* The game draws the list of sprite pieces `at` in the colours of `row`: the picture a pack has for it, of the fighter it belongs
 * to; a sprite in nobody's colours (an effect) is whoever's names it, the one whose turn it is first */
int art_find(u32 at, int row, ArtPick *o) {
  if (W(0) != MAIN_BATTLE) return screen_find(at, row, o);
  const int first = rec_of(W(0x416)) == 1, whose = whose_now(at, row);
  for (int k = 0; k < RECS; k++) {
    const int r = first ^ k;
    const Fighter *f = (whose < 0 || r == whose) && ct.rec[r].active ? fighter_by(ct.rec[r].number) : NULL;
    if (!f || f->nart < 1) continue;
    int g[2];
    struct Art *a = art_of(f, at, g, groups_now(r, g));
    if (!a) continue;
    *o = (ArtPick){&a->im, whose >= 0 ? f->pal[0] : a->known ? a->rest : NULL, r, f, RW(r, R_SECOND) != 0};
    return 1;
  }
  return 0;
}

/* ---- what stands on the screen, for tools ------------------------------------------------------------------------------------------------------ */
int sprites_watch;
typedef struct { u32 at; int number, rec, of, x, y, turn, group; const struct Art *art; } Live;   /* rec -1: an effect, in the scene of record `of` */
typedef struct { u32 at; int number, group, main, sub, tick, body, colors; u32 scene; } Seen;
static Live live[128];
static Seen *had;
static int nlive, nhad;
enum { WINDOW_TOP = 16, WINDOW_END = 111 };                /* where a battle shows its scenes */
static int in_view(const Live *l, int any) {               /* a quarter of it is; any: a part of it */
  int x0 = 999, y0 = 999, x1 = -999, y1 = -999;
  for (u32 i = 0, n = mem8(l->at); i < n; i++) {
    const int x = (s8)mem8(l->at + 1 + 4 * i), y = (s8)mem8(l->at + 2 + 4 * i);
    if (x < x0) x0 = x;
    if (y < y0) y0 = y;
    if (x + 16 > x1) x1 = x + 16;
    if (y + 16 > y1) y1 = y + 16;
  }
  if (l->art) { const Image *m = &l->art->im; x0 = -(int)m->gx; y0 = -(int)m->gy; x1 = x0 + (int)m->gw; y1 = y0 + (int)m->gh; }
  if (l->turn & 1) { const int x = x0; x0 = -x1; x1 = -x; }
  if (l->turn & 2) { const int y = y0; y0 = -y1; y1 = -y; }
  const int top = W(0) == MAIN_BATTLE ? WINDOW_TOP : 0, end = W(0) == MAIN_BATTLE ? WINDOW_END : 224, all = (x1 - x0) * (y1 - y0);
  x0 += l->x; x1 += l->x; y0 += l->y; y1 += l->y;
  const int w = (x1 < 256 ? x1 : 256) - (x0 > 0 ? x0 : 0), h = (y1 < end ? y1 : end) - (y0 > top ? y0 : top);
  return w > 0 && h > 0 && (any || 4 * w * h >= all);
}
void sprites_tick(void) { nlive = 0; follow(); }
void sprites_live(u32 at) {
  if (!is_list(at) || nlive == 128) return;
  const int row = row_of(at, W(0x44));
  Live l = {.at = at, .rec = -1, .of = -1, .number = -1, .x = (s16)W(0x40), .y = (s16)W(0x42), .turn = turned(), .group = IN_SCREEN};
  if (W(0) == 8) {
    int g[2], after, r = l.rec = whose_now(at, row);
    if (r < 0) l.of = r = W(SCENE_ON) ? scene_user(&after) : -1;
    if (r < 0) return;
    const int n = groups_now(r, g);
    l.number = RW(r, R_NUMBER);
    l.group = n ? g[n > 1 && g[1] == IN_OUTCOME] : IN_ALL;
  } else {
    int second;
    if ((l.number = whose_screen(at, row, &l.rec, &second)) < 0) return;
  }
  ArtPick a;
  const Fighter *f = fighter_by(l.number), *g = W(0) == MAIN_BATTLE && l.rec < 0 ? fighter_by(RW(l.of ^ 1, R_NUMBER)) : NULL;
  if (art_find(at, row, &a)) {
    for (int i = 0; f && i < f->nart; i++) if (&f->art[i].im == a.im) l.art = &f->art[i];
    for (int i = 0; g && i < g->nart; i++) if (&g->art[i].im == a.im) l.art = &g->art[i];
  }
  live[nlive++] = l;
  if (sprites_watch < 2) return;
  Seen s = {at, l.number, l.group, W(0), W(2), (int)game_ticks(), l.rec >= 0 || W(0) != MAIN_BATTLE, -1, W(0) == MAIN_BATTLE && !W(SCENE_ON) ? 0 : on_screen()};
  for (int i = 0; i < 2 * RECS && W(0) == MAIN_BATTLE && s.colors < 0 && in_view(&l, 1); i++) {
    u16 t[16];
    if (!memcmp(game_ram + 0x902 + 32 * row, fighter_colors(RW(i / 2, R_NUMBER), i & 1, t) + 1, 30)) s.colors = RW(i / 2, R_NUMBER);
  }
  for (int i = 0; i < nhad; i++) if (had[i].at == at && had[i].number == s.number && had[i].group == s.group && had[i].body == s.body && had[i].colors == s.colors) return;
  had = more(had, nhad, sizeof *had);
  had[nhad++] = s;
}
int sprites_stands(u32 at, int rec, int view) {
  for (int i = 0; i < nlive; i++) if (live[i].at == at && (!view || in_view(&live[i], 0)) && (rec < 0 || live[i].rec == rec || (live[i].rec < 0 && live[i].of == rec))) return 1;
  return 0;
}

static void text(FILE *f, const char *s) {
  fputc('"', f);
  for (; s && *s; s++) { if (*s == '"' || *s == '\\') fputc('\\', f); if ((u8)*s >= 32) fputc(*s, f); }
  fputc('"', f);
}
static void by_whom(FILE *f, const struct Art *a) {        /* "pack:id" */
  char s[140];
  if (a && a->pack && strncmp(a->e->id, a->pack->id, strlen(a->pack->id))) snprintf(s, sizeof s, "%s:%s", a->pack->id, a->e->id);
  else snprintf(s, sizeof s, "%s", a ? a->e->id : "");
  text(f, s);
}
void sprites_now(FILE *f, int rec) {
  char name[40];
  fprintf(f, "{\"ok\":true,\"sprites\":[");
  for (int i = 0, n = 0; i < nlive; i++) {
    const Live *l = &live[i];
    if (rec >= 0 && l->rec != rec) continue;
    fprintf(f, "%s{\"id\":\"#%06X\",\"rec\":%d,\"who\":%d,\"x\":%d,\"y\":%d,\"flip\":%d,\"group\":\"%s\",\"art\":", n++ ? "," : "", (unsigned)l->at, l->rec, l->number, l->x, l->y, l->turn, group_name(l->group, name));
    by_whom(f, l->art);
    fputc('}', f);
  }
  fprintf(f, "]}\n");
}
void sprites_seen(FILE *f) {                               /* [who, sprite, group, screen, its part, tick, 1: his body, 0: an effect of his scene,
                                                            * whose colours its row has at that moment; -1: neither one's or out of the picture, the scene] */
  char name[40];
  fprintf(f, "\"seen\":[");
  for (int i = 0; i < nhad; i++) fprintf(f, "%s[%d,\"#%06X\",\"%s\",%d,%d,%d,%d,%d,\"#%06X\"]", i ? "," : "", had[i].number, (unsigned)had[i].at, group_name(had[i].group, name), had[i].main, had[i].sub, had[i].tick, had[i].body, had[i].colors, (unsigned)had[i].scene);
  fputc(']', f);
  nhad = 0;
}

/* ---- the catalogue ---------------------------------------------------------------------------------------------------------------------------------- */
/* where a group shows a sprite first: the play, its part, and whose command it is */
enum { UNSEEN = -2 };                                      /* of the story: a scene has it, but was not seen to show it */
typedef struct { int pic, part, t; const Play *p; int who, code; } Src;
typedef struct { int group, n, nplay; Src *src; struct { const Play *p; int part; } play[24]; const Move *m; char own[80]; int mwho, mcode; } Grp;
typedef struct { int number, k, n; Grp g[DIRS * BUTTONS + 8]; } Cat;
static Cat cat = {.number = -1};
static Grp *grp(int group) {
  for (int i = 0; i < cat.n; i++) if (cat.g[i].group == group) return &cat.g[i];
  cat.g[cat.n] = (Grp){.group = group, .mwho = -1};
  return &cat.g[cat.n++];
}
static void grp_add(Grp *g, const Play *p, int part, int who, int code) {
  if (p->user && g->nplay < 24 && (p->other == usual(cat.k))) { g->play[g->nplay].p = p; g->play[g->nplay++].part = part; }
  for (int i = 0; i < p->n; i++) {
    int j = 0;
    while (j < g->n && g->src[j].pic != p->first[i].pic) j++;
    if (j < g->n) continue;
    g->src = more(g->src, g->n, sizeof *g->src);
    g->src[g->n++] = (Src){p->first[i].pic, part, p->first[i].t, p, who, code};
  }
}
static void plays_of(Grp *g, u32 h, int rec, int user, int part, int who, int code) {        /* all the others it was played against */
  const Body *b = &body[cat.k];
  for (int i = 0; i < b->nplay; i++) if (b->play[i]->header == h && b->play[i]->rec == rec && b->play[i]->user == user) grp_add(g, b->play[i], part, who, code);
}
static void command_add(const Move *m, int who, int code, int group) {
  static const int KIND[PARTS] = {SCENE_STRIKE, -1, SCENE_ARRIVE, -1, SCENE_HIT, SCENE_MISS, SCENE_ARRIVE};
  Grp *g = grp(group);
  if (g->mwho < 0) { g->m = m; g->mwho = who; g->mcode = code; }
  for (int p = 0; p < PARTS; p++) {
    const MoveScene *s = m && KIND[p] >= 0 ? &m->scene[KIND[p]] : NULL;
    if (s && s->v && !p) {                                /* written in the pack: no sprites of the game's */
      const JVal *v = ent_get(m->e, "scene", NULL);
      const char *key = strchr(m->e->id, ':');
      snprintf(g->own, sizeof g->own, "%s%s", v && v->type == J_STR ? v->str : key ? key + 1 : m->e->id, v && v->type == J_STR ? "" : ".scene");
    }
    if (s && (s->v || s->header)) continue;
    const u32 h = p ? header_of(cat.k, code, p) : orig_header(who, code);   /* a borrowed command has the other one's scene, and his own for the rest */
    if (!(h & 0xFFFF)) continue;
    if (!p && who / 2 != cat.k) against(cat.k, h, 0, code, 0);
    plays_of(g, h, p == PART_ANSWERED, 1, p, who, code);
  }
}
static void cat_drop(void) { for (int i = 0; i < cat.n; i++) free(cat.g[i].src); cat.n = 0; cat.number = -1; }
static int cat_make(int number, int all) {
  if (number < 0 || (number & 1) || (number >= 56 && !fighter_by(number))) return -1;
  if (cat.number == number && !all) return 0;
  const Fighter *f = fighter_by(number);
  cat_drop();
  cat.number = number;
  cat.k = kind_of(number);
  scan(cat.k, all);
  Grp *g = grp(IN_STANCE);
  for (int i = 0; i < POSES; i++) {
    const int p = stance_pic(cat.k, i);
    if (p < 0) continue;
    g->src = more(g->src, g->n, sizeof *g->src);
    g->src[g->n++] = (Src){.pic = p, .part = -1, .t = i, .who = number, .code = -1};
  }
  for (int i = 0; i < 2; i++) {
    const int p = leap_pic(cat.k, i);
    if (p < 0) continue;
    g->src = more(g->src, g->n, sizeof *g->src);
    g->src[g->n++] = (Src){.pic = p, .part = -1, .t = POSES + i, .who = number, .code = -1};
  }
  for (int d = 0; d < DIRS; d++)
    for (int b = 0; b < BUTTONS; b++) {
      const int group = IN_COMMAND + d * BUTTONS + b;
      if (!f) { if (b < 4) command_add(NULL, number, d * 4 + b, group); continue; }
      Move *m[16];
      const int n = fighter_command(f, d, b, m, 16);
      for (int i = 0; i < n; i++) command_add(m[i], m[i]->who, m[i]->code, group);
    }
  g = grp(IN_OUTCOME);
  u32 h;
  for (int i = 0; (h = outcome_header(i)); i++) plays_of(g, h, 0, 1, PART_OUTCOME, number, -1);
  g = grp(IN_HURT);
  for (int a = 0; a < BODIES; a++)
    for (int c = 0; c < CODES; c++)
      for (int p = 0; p < PARTS; p++)
        if ((h = theirs(a, c, p, cat.k))) grp_add(g, play_of(cat.k, h, p != PART_ANSWERED, 0, a, c), p, 2 * a, c);
  for (int i = 0; (h = outcome_header(i)); i++) plays_of(g, h, 1, 0, PART_OUTCOME, -1, -1);
  g = grp(IN_SCREEN);
  const Body *b = &body[cat.k];
  const int v = versus_pic(number);
  if (v >= 0) { g->src = more(g->src, g->n, sizeof *g->src); g->src[g->n++] = (Src){.pic = v, .part = PART_VERSUS, .who = number, .code = -1}; }
  for (int i = 0; i < b->ntold; i++) {
    if (b->told[i].pic == v) continue;
    g->src = more(g->src, g->n, sizeof *g->src);
    g->src[g->n++] = (Src){.pic = b->told[i].pic, .part = PART_STORY, .t = b->told[i].t, .who = b->told[i].chapter, .code = b->told[i].drawn ? -1 : UNSEEN};
  }
  return 0;
}
void sprites_clear(void) {                                 /* what the packs say is gone; what the game has stays as it is */
  cat_drop();
  nlive = nhad = 0;
  scene_next = scene_shown = 0;
  pose_next[0] = pose_next[1] = -1;
}
static int after_any(int pic) {                            /* seen where another one's command is over */
  const Body *b = &body[cat.k];
  for (int i = 0; i < b->nplay; i++) if (b->play[i]->rec && !b->play[i]->user && outcome_scene(b->play[i]->header)) for (int j = 0; j < b->play[i]->n; j++) if (b->play[i]->first[j].pic == pic) return 1;
  return 0;
}
static int placed(int pic) { for (int i = 0; i < cat.n; i++) for (int j = 0; j < cat.g[i].n; j++) if (cat.g[i].src[j].pic == pic) return 1; return 0; }
/* a play tick by tick: [[sprite, x, y, turned (1: left-right, 2: upside down)], ...], the one in front first */
static void ticks_print(FILE *f, const Play *p) {
  fprintf(f, "\"length\":%d,\"lead\":%d,\"ticks\":[", p->length, p->lead);
  for (int t = 0, i = 0; t <= p->end; t++) {
    fprintf(f, "%s[", t ? "," : "");
    for (int n = 0; i < p->nshown && p->shown[i].t <= t; i++) {
      const Shown *s = &p->shown[i];
      fprintf(f, "%s[\"#%06X\",%d,%d,%d]", n++ ? "," : "", (unsigned)body[cat.k].pic[s->pic].at, s->x, s->y, s->turn);
    }
    fputc(']', f);
  }
  fputc(']', f);
}
static int names_print(FILE *f, int pic, int first) {      /* every name a pack can write for it, or the first one */
  const Body *b = &body[cat.k];
  int n = 0;
  for (int i = 0; i < cat.g[0].n; i++) if (cat.g[0].src[i].pic == pic && cat.g[0].src[i].t < POSES) { fprintf(f, "%s\"stance/%d\"", n++ ? "," : "", cat.g[0].src[i].t); if (first) return 1; }
  for (int i = 0; i < b->nname; i++) if (b->name[i].at == b->pic[pic].at) { fprintf(f, "%s\"%s/%d/%d\"", n++ ? "," : "", MOVE_NAME[b->name[i].code], b->name[i].slot, b->name[i].frame); if (first) return 1; }
  if (!n && first) fprintf(f, "\"#%06X\"", (unsigned)b->pic[pic].at);
  return n;
}
static int save(const char *path, const Image *im) {
  u8 *o = malloc((size_t)im->w * (size_t)im->h * 4);
  if (!o) return -1;
  for (int i = 0; i < im->w * im->h; i++) {
    if (!im->index) { memcpy(o + 4 * i, im->rgba + 4 * i, 4); continue; }
    const u32 v = im->pal[im->index[i]];
    for (int k = 0; k < 3; k++) { const u32 c = v >> 8 * k & 0xFF; o[4 * i + k] = (u8)(im->pal_bits == 5 ? c << 3 | c >> 2 : c); }
    o[4 * i + 3] = im->index[i] ? 255 : 0;
  }
  const int rc = png_save(path, o, im->w, im->h);
  free(o);
  return rc;
}
static void fail(FILE *f, const char *why) { fprintf(f, "{\"ok\":false,\"error\":\"%s\"}\n", why); }
void sprites_print(FILE *f, int number, const char *prefix, int all) {
  char path[700], name[40];
  if (cat_make(number, all)) { fail(f, "no such fighter"); return; }
  const Body *b = &body[cat.k];
  Fighter *me = fighter_by(number);
  if (me) art_ready(me);
  fprintf(f, "{\"ok\":true,\"who\":%d,\"origin\":%d,\"sprites\":[", number, me ? me->origin : number);
  int other = 0, n = 0;
  for (int i = 0; i < b->npic; i++) {
    const Pic *p = &b->pic[i];
    const int in = placed(i);
    Image im;
    if (!in && !p->his) continue;                         /* an effect of a command this fighter does not have */
    if (!in) other++;
    if (pic_image(&im, p, number, 0)) continue;
    snprintf(path, sizeof path, "%s_%06X.png", prefix, (unsigned)p->at);
    save(path, &im);
    image_free_now(&im);
    fprintf(f, "%s{\"id\":\"#%06X\",\"key\":", n++ ? "," : "", (unsigned)p->at);
    names_print(f, i, 1);
    fprintf(f, ",\"keys\":[");
    names_print(f, i, 0);
    fprintf(f, "],\"file\":"); text(f, path);
    fprintf(f, ",\"w\":%d,\"h\":%d,\"ox\":%d,\"oy\":%d,\"body\":%d,\"part\":\"%s\",\"colors\":%d,\"clear\":%d,\"uses\":[", im.w, im.h, im.ox, im.oy, p->his ? 0 : -1, p->his && !leap(p->at) ? "body" : "effect", p->colors, p->clear);
    int u = 0;
    for (int g = 0; g < cat.n; g++) for (int j = 0; j < cat.g[g].n; j++) if (cat.g[g].src[j].pic == i) fprintf(f, "%s\"%s\"", u++ ? "," : "", group_name(cat.g[g].group, name));
    if (!in) fprintf(f, "\"other\"");
    fprintf(f, "],\"art\":{");
    for (int a = 0, k = 0; me && a < me->nart; a++) if (me->art[a].piece == p->at) { fprintf(f, "%s\"%s\":", k++ ? "," : "", group_name(me->art[a].in, name)); by_whom(f, &me->art[a]); }
    fprintf(f, "}}");
  }
  fprintf(f, "],\"groups\":[{\"id\":\"stance\",\"kind\":\"stance\",\"frames\":[");
  for (int i = 0; i < cat.g[0].n; i++) if (cat.g[0].src[i].t < POSES) fprintf(f, "%s[\"#%06X\",8]", i ? "," : "", (unsigned)b->pic[cat.g[0].src[i].pic].at);
  fprintf(f, "],\"ids\":[");
  for (int i = 0; i < cat.g[0].n; i++) fprintf(f, "%s\"#%06X\"", i ? "," : "", (unsigned)b->pic[cat.g[0].src[i].pic].at);
  fprintf(f, "]}");
  for (int i = 1; i < cat.n; i++) {
    const Grp *g = &cat.g[i];
    const int move = g->group >= IN_COMMAND;
    if (!g->n && !*g->own) continue;
    fprintf(f, ",{\"id\":\"%s\",\"kind\":\"%s\",\"ids\":[", group_name(g->group, name), move ? "move" : name);
    for (int j = 0; j < g->n; j++) fprintf(f, "%s\"#%06X\"", j ? "," : "", (unsigned)b->pic[g->src[j].pic].at);
    fputc(']', f);
    if (move) {
      fprintf(f, ",\"move\":\"@%d/%s\"", g->mwho / 2, MOVE_NAME[g->mcode]);
      const char *s = g->m && g->m->e ? ent_str(g->m->e, "name", NULL, NULL) : NULL;
      if (g->m && g->m->e) { fprintf(f, ",\"entry\":"); text(f, g->m->e->id); }
      if (s) { fprintf(f, ",\"name\":"); text(f, s); }
      if (*g->own) { fprintf(f, ",\"own\":"); text(f, g->own); }
      int main = -1;
      for (int j = 0; j < g->nplay && main < 0; j++) if (g->play[j].part == PART_SCENE) main = j;
      if (main >= 0) { fputc(',', f); ticks_print(f, g->play[main].p); } else fprintf(f, ",\"length\":0,\"lead\":0,\"ticks\":[]");
      fprintf(f, ",\"parts\":[");
      for (int j = 0, k = 0; j < g->nplay; j++) {
        if (j == main || !g->play[j].p->n) continue;
        fprintf(f, "%s{\"part\":\"%s\",", k++ ? "," : "", PART_NAME[g->play[j].part]);
        ticks_print(f, g->play[j].p);
        fputc('}', f);
      }
      fputc(']', f);
    }
    if (g->group == IN_HURT) {                            /* by whose command: the sprites of each */
      int k = 0;
      fprintf(f, ",\"of\":{");
      for (int a = 0; a < BODIES; a++)
        for (int c = 0; c < CODES; c++) {
          u8 in[KEEP / 8] = {0};
          int m = 0;
          for (int p = 0; p < PARTS; p++) {
            const u32 h = theirs(a, c, p, cat.k);
            if (!h) continue;
            const Play *q = play_of(cat.k, h, p != PART_ANSWERED, 0, a, c);
            for (int x = 0; x < q->n; x++) {
              const int y = q->first[x].pic;
              if (in[y / 8] >> y % 8 & 1) continue;
              in[y / 8] |= (u8)(1 << y % 8);
              if (!m++) fprintf(f, "%s\"@%d/%s\":[", k++ ? "," : "", a, MOVE_NAME[c]);
              fprintf(f, "%s\"#%06X\"", m > 1 ? "," : "", (unsigned)b->pic[y].at);
            }
          }
          if (m) fputc(']', f);
        }
      fprintf(f, "},\"after\":[");                         /* and after anybody's */
      for (int j = 0, n = 0; j < g->n; j++) if (g->src[j].part == PART_OUTCOME || after_any(g->src[j].pic)) fprintf(f, "%s\"#%06X\"", n++ ? "," : "", (unsigned)b->pic[g->src[j].pic].at);
      fprintf(f, "],\"moves\":[");
      k = 0;
      for (int a = 0; a < BODIES; a++)
        for (int c = 0; c < CODES; c++) {
          int m = 0;
          for (int p = 0; p < PARTS; p++) { const u32 h = theirs(a, c, p, cat.k); if (h) m += play_of(cat.k, h, p != PART_ANSWERED, 0, a, c)->n; }
          if (m) fprintf(f, "%s\"@%d/%s\"", k++ ? "," : "", a, MOVE_NAME[c]);
        }
      fputc(']', f);
    }
    fputc('}', f);
  }
  if (other) {
    int k = 0;
    fprintf(f, ",{\"id\":\"other\",\"kind\":\"other\",\"ids\":[");
    for (int i = 0; i < b->npic; i++) if (b->pic[i].his && !placed(i)) fprintf(f, "%s\"#%06X\"", k++ ? "," : "", (unsigned)b->pic[i].at);
    fprintf(f, "]}");
  }
  fprintf(f, "]}\n");
}
static int in_group(const char *s) { return !s || !*s || !strcmp(s, "other") ? IN_ALL : group_named(s); }
/* what stands there: the pack's picture as its file has it, or the game's own */
void sprite_print(FILE *f, int number, const char *id, const char *group, const char *file) {
  if (number < 0 || (number & 1) || (number >= 56 && !fighter_by(number))) { fail(f, "no such fighter"); return; }
  const int g = in_group(group), k = kind_of(number);
  const u32 at = sprite_named(id, number);
  orig_close();
  if (g < 0) { fail(f, "no such group"); return; }
  Fighter *me = fighter_by(number);
  const struct Art *a = NULL;
  if (me) {
    const int list[2] = {g, g >= IN_HURT_BY ? IN_HURT : g};
    art_ready(me);
    a = art_of(me, at, list, g == IN_ALL ? 0 : 2);
  }
  const int i = at ? pic_at(k, at) : -1;
  if (i < 0 && !a) { fail(f, "no such sprite"); return; }
  Image im;
  if (!a && pic_image(&im, &body[k].pic[i], number, 0)) { fail(f, "no memory"); return; }
  const Image *q = a ? &a->im : &im;
  if (*file) save(file, q);
  fprintf(f, "{\"ok\":true,\"w\":%d,\"h\":%d,\"ox\":%d,\"oy\":%d,\"size\":[%g,%g],\"origin\":[%g,%g],\"body\":%d,\"art\":", q->w, q->h, q->ox, q->oy,
          a ? q->gw : q->w, a ? q->gh : q->h, a ? q->gx : q->ox, a ? q->gy : q->oy, q->body);
  by_whom(f, a);
  fprintf(f, "}\n");
  if (!a) image_free_now(&im);
}
enum { LEAP_CODE = 10 };                                   /* up.x */
static int a_command(int k) {                              /* one he has, to play another scene in its place */
  for (int i = 0; i < CODES; i++) { const int c = (i + 13) % CODES; if (c / 4 != 1 && c != LEAP_CODE && (header_of(k, c, PART_SCENE) & 0xFFFF)) return c; }
  return 0;
}
/* how to bring a sprite up in the game: whose command against whom (`move` is the one of the two who owns it: `by`), in which of its
 * scenes and at which tick of it; `scene` is for "show", as the rules of the battle may not lead there. `rec`: where he stands then */
void sprite_where(FILE *f, int number, const char *id, const char *group) {
  char name[40];
  const u32 at = cat_make(number, 0) ? 0 : sprite_named(id, number);
  const int want = in_group(group);
  orig_close();
  if (want < 0) { fail(f, "no such group"); return; }
  for (int i = 0; at && i < cat.n; i++) {
    const Grp *g = &cat.g[i];
    const int by = want >= IN_HURT_BY && g->group == IN_HURT;
    if (want != IN_ALL && g->group != want && !by) continue;
    for (int j = 0; j < g->n; j++) {
      Src s = g->src[j];
      if (body[cat.k].pic[s.pic].at != at) continue;
      if (by) {                                           /* in this one's command, not in the first that shows it */
        const int a = (want - IN_HURT_BY) / CODES % BODIES, c = (want - IN_HURT_BY) % CODES;
        int in = 0;
        for (int p = 0; p < PARTS && !in; p++) {
          const u32 h = theirs(a, c, p, cat.k);
          if (!h) continue;
          const Play *q = play_of(cat.k, h, p != PART_ANSWERED, 0, a, c);
          for (int x = 0; x < q->n && !in; x++) if (q->first[x].pic == s.pic) { s = (Src){s.pic, p, q->first[x].t, q, 2 * a, c}; in = 1; }
        }
        if (!in && !after_any(s.pic)) continue;       /* what comes after commands comes after this one, too */
        if (!in) { s.who = 2 * a; s.code = c; }
      }
      const int second = s.p && s.p->rec, them = s.p ? 2 * s.p->other : 2 * usual(cat.k), first = second ? them : number;
      fprintf(f, "{\"ok\":true,\"group\":\"%s\",\"part\":\"%s\"", group_name(by ? want : g->group, name), s.part < 0 ? "stance" : PART_NAME[s.part]);
      if (s.part < 0 && s.t < POSES) fprintf(f, ",\"pose\":%d", s.t);
      if (s.part == PART_STORY) fprintf(f, ",\"story\":%d,\"tick\":%d,\"shown\":%d", s.who, s.t, s.code != UNSEEN);
      if (s.p) {
        if (s.code < 0 || s.code / 4 == 1 || s.code == LEAP_CODE) { s.who = first; s.code = a_command(kind_of(first)); }   /* guards and the leap begin no turn: another command's place */
        asked.scene = s.p->header; asked.group = by ? want : g->group; asked.number = number; asked.rec = second;
        fprintf(f, ",\"move\":\"@%d/%s\",\"by\":\"%s\"", s.who / 2, MOVE_NAME[s.code], s.part == PART_ANSWERED ? "target" : "attacker");
        if (g->group >= IN_COMMAND) fprintf(f, ",\"command\":\"%s\"", group_name(g->group, name));
        fprintf(f, ",\"attacker\":%d,\"target\":%d,\"rec\":%d,\"scene\":\"#%06X\",\"tick\":%d", first, second ? number : them, second, (unsigned)s.p->header, s.t);
      }
      fprintf(f, "}\n");
      return;
    }
  }
  fail(f, at ? "this sprite is not in this group" : "no such sprite");
}
/* names no scene can prove while a pack is loaded: an address that is no sprite of the fighter */
void sprites_verify(const Pack *p) {
  for (int i = 0; i < fighter_count(); i++) {
    const Fighter *f = fighter_at(i);
    for (int l = 0; l < f->e->nlayer; l++) {
      if (f->e->layer[l].pack != p) continue;
      const JVal *in = j_get(f->e->layer[l].v, "art_in");
      for (const JVal *g = j_get(f->e->layer[l].v, "art"), *next = in ? in->child : NULL; g || next; g = next, next = next ? next->next : NULL)
        for (const JVal *v = g ? g->child : NULL; v; v = v->next) {
          const u32 at = *v->key == '#' ? sprite_named(v->key, f->number) : 0;
          if (at && pic_at(f->kind / 2, at) < 0) ct_error(p, v->line, "\"%s\" is no sprite of %s", v->key, f->e->id);
        }
    }
  }
}
