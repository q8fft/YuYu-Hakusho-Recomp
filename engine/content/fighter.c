/* fighter.c - fighters as entities: each has its own number and rows in the game's tables, filled from the fighter it
 * comes from and what the pack changes (ct.h). Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ct.h"

static Fighter *fi;
static int nfi;
static int *fresh, nfresh;                              /* the new ones, in the order of their numbers */
static int by_number[FIGHTER_NEW / 2];                  /* originals with changes: index + 1 */
static int slot_of[SPACE_SLOTS];                        /* which fighter (index + 1) a loaded place holds */
static u32 slot_used[SPACE_SLOTS], use_count;
static u32 low81[SPACE_SLOTS], low88[SPACE_SLOTS], pal_at[SPACE_SLOTS];
static const char *const DIR[DIRS] = {"forward", "back", "up", "down", "down2"}, *const BUT[BUTTONS] = {"a", "b", "x", "y", "l", "r"};

#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define STAT(word) word,
static const char *const STAT_WORD[7] = {
#include "words.def"
};
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define COM(word, at, n) {word, at, n},
static const struct { const char *name; int at, n; } COMS[] = {    /* the computer's way to play this fighter */
#include "words.def"
};
enum { NCOMS = sizeof COMS / sizeof *COMS };

int fighter_count(void) { return nfi; }
Fighter *fighter_at(int i) { return i >= 0 && i < nfi ? &fi[i] : NULL; }
Fighter *fighter_by(int n) {
  if (n < 0 || (n & 1)) return NULL;
  if (n < FIGHTER_NEW) return by_number[n / 2] ? &fi[by_number[n / 2] - 1] : NULL;
  n = (n - FIGHTER_NEW) / 2;
  return n < nfresh ? &fi[fresh[n]] : NULL;
}
int orig_number(const char *ref) {                         /* any number a pack writes there: those past 27 are no fighter of the game */
  char *e;
  const long n = ref && *ref == '@' ? strtol(ref + 1, &e, 10) : -1;
  return n >= 0 && n <= 27 && e != ref + 1 ? (int)(2 * n) : -1;
}
Fighter *fighter_named(const char *ref, const Pack *from) {
  const Ent *e = ent_find(K_FIGHTER, ref, from);
  for (int i = 0; e && i < nfi; i++) if (fi[i].e == e) return &fi[i];
  return NULL;
}
u16 fighter_kind(u16 n) {
  if (n < FIGHTER_NEW) return n;
  const Fighter *f = fighter_by(n);
  return f ? (u16)f->kind : 0;
}
static int kind_of(int variant) { return variant < 0x28 ? variant : mem16(0x8BBABAu + (u32)variant - 0x28); }

/* ---- what a pack says ------------------------------------------------------------------------------------------------------- */
static u8 byte_of(const Ent *e, const char *name, double was, int say) {   /* the game holds it in one byte */
  const double v = ent_num(e, name, was);
  if (say && (v <= -0.5 || v >= 255.5)) {
    const Pack *p = NULL;
    const JVal *at = ent_get(e, name, &p);
    ct_warn(p, at ? at->line : 0, "%s: \"%s\" comes to %g; the game holds 0 to 255, so it is %d", e->id, name, v, v < 0 ? 0 : 255);
  }
  return (u8)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5);
}
static int hex_color(const JVal *v, u16 *out) {
  unsigned c;
  if (!v || v->type != J_STR || sscanf(v->str + (*v->str == '#'), "%6x", &c) != 1) return -1;
  *out = (u16)((c >> 19 & 31) | (c >> 11 & 31) << 5 | (c >> 3 & 31) << 10);
  return 0;
}
static void palette(const Ent *e, const char *path, u16 c[16]) {
  char name[80];
  const Pack *p;
  snprintf(name, sizeof name, "%s.swap", path);
  const char *s = ent_str(e, name, NULL, &p);
  if (s && strlen(s) == 3 && strspn(s, "rgb") == 3)     /* "brg": the new red is the old blue, ... */
    for (int i = 1; i < 16; i++) {
      const int ch[3] = {c[i] & 31, c[i] >> 5 & 31, c[i] >> 10 & 31};
      int o[3];
      for (int k = 0; k < 3; k++) o[k] = ch[s[k] == 'r' ? 0 : s[k] == 'g' ? 1 : 2];
      c[i] = (u16)(o[0] | o[1] << 5 | o[2] << 10);
    }
  for (int i = 1; i < 16; i++) {
    snprintf(name, sizeof name, "%s.%d", path, i);
    const JVal *v = ent_get(e, name, &p);
    if (v && hex_color(v, &c[i])) ct_error(p, v->line, "%s: a colour is written \"#RRGGBB\"", e->id);
  }
}
static const JVal *slot_value(const Fighter *f, int dir, int but, const Pack **p) {
  char name[40];
  snprintf(name, sizeof name, "moves.%s.%s", DIR[dir], BUT[but]);
  return ent_get(f->e, name, p);
}
static Move *one_move(const JVal *v, const Pack *p) {
  if (v->type == J_STR) return *v->str ? move_get(v->str, p, v->line) : NULL;
  const char *s = j_str(v, "use", NULL);
  if (!s) { ct_error(p, v->line, "a move entry needs \"use\""); return NULL; }
  return move_get(s, p, v->line);
}
void fighter_com(const Ent *e, const char *path, u8 prof[108], int say) {
  char name[80];
  for (int k = 0; k < NCOMS; k++)
    for (int i = 0; i < COMS[k].n; i++) {
      if (COMS[k].n > 1) snprintf(name, sizeof name, "%s.%s.%d", path, COMS[k].name, i); else snprintf(name, sizeof name, "%s.%s", path, COMS[k].name);
      prof[COMS[k].at + i] = byte_of(e, name, prof[COMS[k].at + i], say);
    }
}
void fighter_com_print(FILE *f, int number) {
  const Fighter *k = fighter_by(number);
  const u32 at = 0x880000u | mem16(0x88911Cu + (u32)(k ? k->origin : number));
  fputc('{', f);
  for (int i = 0; i < NCOMS; i++) {
    fprintf(f, "%s\"%s\":", i ? "," : "", COMS[i].name);
    for (int j = 0; j < COMS[i].n; j++) fprintf(f, "%s%d", j ? "," : COMS[i].n > 1 ? "[" : "", k ? k->com[0][COMS[i].at + j] : mem8(at + (u32)(COMS[i].at + j)));
    if (COMS[i].n > 1) fputc(']', f);
  }
  fputc('}', f);
}
static void compile(Fighter *f) {
  const Ent *e = f->e;
  const Pack *p = NULL;
  const char *o = *e->id == '@' ? e->id : ent_origin(e);
  int n = -1;
  if (!o || sscanf(o, "@%d", &n) != 1 || n < 0 || n > 27) {
    ct_error(e->layer[0].pack, e->layer[0].v->line, "the fighter %s needs a \"base\" that leads to an original one (\"@0\" to \"@27\")", e->id);
    n = 0;
  }
  f->origin = 2 * n;
  f->kind = kind_of(f->origin);
  if (f->number < 0) f->number = f->origin;
  f->slot = -1;
  const JVal *c = ent_get(e, "cell", &p);
  f->cell = f->kind / 2 < 18 ? f->kind / 2 : -1;
  if (c && c->type == J_NUM) f->cell = int_of(c->num);
  if (c && c->type == J_STR) f->cell = sscanf(c->str, "@%d", &n) == 1 ? n : -1;
  if (f->cell > 17) { ct_error(p, c ? c->line : 0, "%s: the select screen has the cells 0-17", e->id); f->cell = -1; }

  const u32 v = (u32)f->origin, st[2] = {0x81A0E6, 0x81A11E}, co[3] = {0x88911C, 0x889154, 0x88918C};
  char name[80];
  for (int t = 0; t < 2; t++)
    for (int i = 0; i < 7; i++) {
      snprintf(name, sizeof name, "stats.%s", STAT_WORD[i]);
      f->stats[t][i] = byte_of(e, name, mem8((0x810000u | mem16(st[t] + v)) + (u32)i), !t);
    }
  for (int t = 0; t < 3; t++) {
    const u32 at = 0x880000u | mem16(co[t] + v);
    for (int i = 0; i < 108; i++) f->com[t][i] = mem8(at + (u32)i);
    fighter_com(e, "com", f->com[t], !t);
  }
  const u32 pal = mem24(0x81858Cu + (u32)f->kind / 2 * 3);
  for (int s = 0; s < 2; s++) {
    for (u32 i = 0; i < 16; i++) f->pal[s][i] = mem16(pal + 32 * (u32)s + 2 * i);
    palette(e, "palette", f->pal[s]);
    if (s) palette(e, "palette.second", f->pal[s]);
  }
  f->nart = -1;
  f->own_stance = ent_get(e, "stance", NULL) != NULL;
  block_orig(&f->block, f->origin);
  for (int d = 0; d < DIRS; d++)
    for (int b = 0; b < BUTTONS; b++) {
      const JVal *s = slot_value(f, d, b, &p);
      const Move *m = NULL;
      if (!s) { if (b < 4) m = move_orig(f->origin, d * 4 + b); }
      else if (s->type == J_ARR) { for (const JVal *i = s->child; i; i = i->next) { const Move *q = one_move(i, p); if (q && !j_get(i, "if")) m = q; } }
      else m = one_move(s, p);
      if (b < 4 && m) block_put(&f->block, d * 4 + b, m);       /* the lamps and the computer read the values by button */
    }
}

/* the second group of commands down, when the game would take it and this fighter has something there */
int fighter_dir(int rec, int dir, int but) {
  const Fighter *f = fighter_by(ct.rec[rec].number);
  const Pack *p;
  return f && dir == 3 && RW(rec, R_DOWN2) && (but < 4 || slot_value(f, 4, but, &p)) ? 4 : dir;
}
/* what a press gives in this record now: NULL leaves the press to the game (an original command as it is) */
Move *fighter_move(int rec, int dir, int but) {
  const Fighter *f = fighter_by(ct.rec[rec].number);
  if (!f) return NULL;
  const Pack *p = NULL;
  const JVal *s = NULL;
  dir = fighter_dir(rec, dir, but);
  s = slot_value(f, dir, but, &p);
  if (!s) {
    if (but >= 4) return NULL;
    Move *m = move_orig(f->origin, dir * 4 + but);
    return m && m->e ? m : NULL;
  }
  if (s->type != J_ARR) return one_move(s, p);
  double sum = 0;
  Move *pick = NULL;
  for (const JVal *i = s->child; i; i = i->next) {               /* the first whose condition holds; equal weights share */
    if (i->type == J_OBJ && !cond_ok(j_get(i, "if"), rec)) continue;
    const double w = i->type == J_OBJ ? j_num(i, "weight", 0) : 0;
    if (w <= 0) { if (!pick) pick = one_move(i, p); break; }
    sum += w;
    if (ct_chance(100 * w / sum)) pick = one_move(i, p);
  }
  return pick;
}

int fighter_command(const Fighter *f, int dir, int but, Move *m[], int n) {
  const Pack *p = NULL;
  const JVal *s = slot_value(f, dir, but, &p);
  int k = 0;
  if (!s) { if (but < 4 && n > 0) m[k++] = move_orig(f->origin, dir * 4 + but); }
  else for (const JVal *i = s->type == J_ARR ? s->child : s; i && k < n; i = s->type == J_ARR ? i->next : NULL) if ((m[k] = one_move(i, p))) k++;
  return k;
}
const u16 *fighter_colors(int number, int second, u16 tmp[16]) {
  const Fighter *f = fighter_by(number);
  if (f) return f->pal[second != 0];
  const u32 a = mem24(0x81858Cu + (u32)kind_of(number & 63) / 2 * 3) + (second ? 32 : 0);
  for (u32 i = 0; i < 16; i++) tmp[i] = mem16(a + 2 * i);
  return tmp;
}

/* ---- rows and data -------------------------------------------------------------------------------------------------------------- */
static void put16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void put24(u8 *p, u32 v) { put16(p, v); p[2] = (u8)(v >> 16); }
/* Two of them have a second row of colours, of what their curses leave about the other one (the routine at $81:8500). The game knows
 * the two by their kind and reads the row in the bank of the body's colours: a pack's fighter has another number and another bank */
static const struct { u8 kind, second; u16 at; } MORE[] = {{0x1C, 0, 0xFF7E}, {0x1C, 1, 0xFF7E}, {0x0A, 0, 0xE626}, {0x0A, 1, 0xE6C6}};
u32 fighter_more_colors(int kind, int second) {
  for (int i = 0; i < 4; i++) if (MORE[i].kind == kind && MORE[i].second == (second != 0)) return (u32)mem8(0x81858Eu + (u32)kind / 2 * 3) << 16 | MORE[i].at;
  return 0;
}
/* a new fighter's rows: those of the fighter it comes from, with its own cell, so any screen can name it before its data is
 * loaded */
static void rows(const Fighter *f) {
  if (f->number < FIGHTER_NEW) return;
  for (int t = 0; t < TAB_VS_PORTRAIT; t++) memcpy(space_row(t, f->number), space_row(t, f->kind), (size_t)space_row_size(t));
  for (int t = TAB_VS_PORTRAIT; t <= TAB_COM_TEAM; t++) memcpy(space_row(t, f->number), space_row(t, f->origin), (size_t)space_row_size(t));
  put16(space_row(TAB_VARIANT_BASE, f->number - 0x28), (u32)f->number);
  put16(space_row(TAB_CELL_VARIANT, f->number), (u32)f->number);
  if (f->cell >= 0) memcpy(space_row(TAB_CELL, f->number), space_row(TAB_CELL, 2 * f->cell), 2);
}
void fighter_ready(Fighter *f) {
  const int i = (int)(f - fi);
  if (f->slot >= 0) { slot_used[f->slot] = ++use_count; return; }
  int s = 0;
  for (int k = 0; k < SPACE_SLOTS; k++) {
    int busy = 0;
    for (int r = 0; r < RECS; r++) busy |= slot_of[k] && ct.rec[r].number == fi[slot_of[k] - 1].number;
    if (!slot_of[k]) { s = k; break; }
    if (!busy && slot_used[k] < slot_used[s]) s = k;
  }
  if (slot_of[s]) { fi[slot_of[s] - 1].slot = -1; if (fi[slot_of[s] - 1].number >= FIGHTER_NEW) rows(&fi[slot_of[s] - 1]); }
  slot_of[s] = i + 1;
  slot_used[s] = ++use_count;
  f->slot = s;
  memcpy(space_at(low81[s]), f->stats, 14);
  put16(space_row(TAB_STATS, f->number), low81[s]);
  put16(space_row(TAB_STATS_TEAM, f->number), low81[s] + 7);
  memcpy(space_at(low88[s]), f->com, sizeof f->com);
  for (int t = 0; t < 3; t++) put16(space_row(TAB_COM_STORY + t, f->number), low88[s] + 108u * (u32)t);
  for (int c = 0; c < 2; c++) for (int k = 0; k < 16; k++) put16(space_at(pal_at[s]) + 32 * c + 2 * k, f->pal[c][k]);
  put24(space_row(TAB_PALETTE, f->number), pal_at[s]);
}

void fighters_clear(void) {
  for (int i = 0; i < nfi; i++) art_clear(&fi[i]);
  free(fi);
  free(fresh);
  fi = NULL;
  fresh = NULL;
  nfi = nfresh = 0;
  memset(by_number, 0, sizeof by_number);
  memset(slot_of, 0, sizeof slot_of);
  memset(slot_used, 0, sizeof slot_used);
}
int fighters_load(void) {
  fighters_clear();
  const int n = ent_count(K_FIGHTER);
  fi = calloc((size_t)n + 1, sizeof *fi);
  fresh = calloc((size_t)n + 1, sizeof *fresh);
  if (!fi || !fresh) return -1;
  enum { MOST = (0x8000 - FIGHTER_NEW) / 2 };              /* the game takes a fighter's number with its sign */
  int left_out = 0;
  for (int i = 0; i < n; i++) {
    const Ent *e = ent_at(K_FIGHTER, i);
    const int own = *e->id != '@';
    if (own && nfresh == MOST) {
      if (!left_out++) ct_error(e->layer[0].pack, e->layer[0].v->line, "%s and the new fighters after it are left out: the game can number %d, and they are there", e->id, MOST);
      continue;
    }
    nfresh += own;
    fi[nfi++] = (Fighter){.e = e, .number = own ? 0 : -1};
  }
  if (left_out) ct_error(NULL, 0, "%d new fighters are left out", left_out);
  space_tables(nfresh + 1);
  for (int i = 0, k = 0; i < nfi; i++) {
    if (fi[i].number >= 0) { fresh[k] = i; fi[i].number = FIGHTER_NEW + 2 * k++; }
    compile(&fi[i]);
    if (fi[i].number < FIGHTER_NEW) by_number[fi[i].number / 2] = i + 1;
    rows(&fi[i]);
  }
  for (int d = 0; d < 28 * CODES; d++) {                          /* original moves with changes make their fighter one of ours */
    char id[60];
    snprintf(id, sizeof id, "@%d/%s", d / CODES, MOVE_NAME[d % CODES]);
    if (!ent_find(K_MOVE, id, NULL) || by_number[d / CODES]) continue;
    ct_warn(NULL, 0, "%s is changed, but nothing about the fighter @%d is: write \"fighters\": {\"@%d\": {}} beside it", id, d / CODES, d / CODES);
  }
  Space s = space_banks(SPACE_SHARED, SPACE_SHARED);
  for (int k = 0; k < SPACE_SLOTS; k++) {
    low81[k] = space_low(0x81, NULL, 14);
    low88[k] = space_low(0x88, NULL, sizeof fi->com);
    pal_at[k] = space_put(&s, NULL, 64);
  }
  for (int i = 0; i < 4; i++) {
    u8 *to = space_place((u32)SPACE_SHARED << 16 | MORE[i].at, 32);
    const u32 from = fighter_more_colors(MORE[i].kind, MORE[i].second);
    for (u32 k = 0; to && k < 32; k++) to[k] = mem8(from + k);
  }
  return 0;
}
