/* move.c - moves as entities: what a pack gives them on top of the original move they come from (ct.h).
 * Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ct.h"

static Move **mv;
static int nmv, capmv;

Move *move_at(int i) { return i >= 0 && i < nmv ? mv[i] : NULL; }
int move_count(void) { return nmv; }
void moves_clear(void) {
  for (int i = 0; i < nmv; i++) { for (int k = 0; k < SCENE_KINDS; k++) scene_free(&mv[i]->scene[k]); free(mv[i]); }
  free(mv);
  mv = NULL;
  nmv = capmv = 0;
}

/* ---- the block of move values: what a class and an effect have 11 places for, the rest 20 ------------------------------ */
enum { B_CLASS = 0, B_EFFECT = 0xB, B_COST = 0x16, B_POWER = 0x2A, B_DAMAGE = 0x3E, B_STUN = 0x52 };
static int head(int code) { return code == 8 || code == 9 ? code - 8 : code >= 0xB ? code - 9 : -1; }
static u8 clamp(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
void block_orig(Block *b, int who) {
  const u32 at = 0x880000u | mem16(game_table[TAB_MOVE_BLOCK] + (u32)who);
  for (u32 i = 0; i < BLOCK_N; i++) b->b[i] = mem8(at + i);
}
void block_put(Block *b, int code, const Move *m) {
  const int h = head(code);
  if (h >= 0 && m->cls >= 0) { b->b[B_CLASS + h] = clamp(m->cls); b->b[B_EFFECT + h] = clamp(m->effect); }
  b->b[B_COST + code] = clamp(m->cost);
  b->b[B_POWER + code] = clamp(m->power);
  b->b[B_DAMAGE + code] = clamp(m->damage);
  b->b[B_STUN + code] = clamp(m->stun);
}

static Move *move_new(int who, int code) {
  if (nmv == capmv) {
    const int c = capmv ? capmv * 2 : 256;
    Move **q = realloc(mv, (size_t)c * sizeof *q);
    if (!q) return NULL;
    mv = q;
    capmv = c;
  }
  Move *m = calloc(1, sizeof *m);
  if (!m) return NULL;
  Block b;
  block_orig(&b, who);
  const int h = head(code);
  *m = (Move){.who = who, .code = code, .cls = h < 0 ? -1 : b.b[B_CLASS + h], .effect = h < 0 ? 0 : b.b[B_EFFECT + h],
              .cost = b.b[B_COST + code], .power = b.b[B_POWER + code], .damage = b.b[B_DAMAGE + code],
              .stun = b.b[B_STUN + code], .index = nmv};
  return mv[nmv++] = m;
}
/* "@N/down.b" */
static int orig_ref(const char *s, int *who, int *code) {
  char name[40];
  int n;
  if (sscanf(s, "@%d/%39s", &n, name) != 2 || n < 0 || n > 27) return -1;
  *who = 2 * n;
  return (*code = move_code(name)) < 0 ? -1 : 0;
}
static int value_of(const Ent *e, const char *name, int was) {
  const double d = ent_num(e, name, was);
  const int v = d > 1e6 ? 1000000 : d < -1e6 ? -1000000 : (int)d;
  if (v < 0 || v > 255) {                                  /* the game holds each in one byte; -1 stays for a class there is none of */
    const Pack *p = NULL;
    const JVal *at = ent_get(e, name, &p);
    if (at) ct_warn(p, at->line, "%s: \"%s\" comes to %g; the game holds 0 to 255, so it is %d", e->id, name, d, v < 0 ? 0 : 255);
  }
  return v;
}
static void fill(Move *m, const Ent *e) {
  const Pack *p = NULL;
  m->e = e;
  m->cls = value_of(e, "class", m->cls);
  m->effect = value_of(e, "effect", m->effect);
  m->cost = value_of(e, "cost", m->cost);
  m->power = value_of(e, "power", m->power);
  m->damage = value_of(e, "damage", m->damage);
  m->stun = value_of(e, "stun", m->stun);
  for (int k = 0; k < SCENE_KINDS; k++) {
    static const char *const NAME[SCENE_KINDS] = {"scene", "scene_arrive", "scene_hit", "scene_miss"};
    const JVal *s = ent_get(e, NAME[k], &p);
    if (s && s->type == J_STR && *s->str == '@') {      /* one of the game's, as it is */
      m->scene[k] = (MoveScene){.header = scene_orig(s->str, p, s->line)};
      if (m->scene[k].header) continue;
      s = NULL;
    }
    if (s && s->type == J_STR) {                        /* a scene of its own name */
      const Ent *q = ent_find(K_SCENE, s->str, p);
      if (!q) { ct_error(p, s->line, "%s: there is no scene \"%s\"", e->id, s->str); s = NULL; }
      else { p = q->layer[q->nlayer - 1].pack; s = q->layer[q->nlayer - 1].v; }
    }
    if (!s && !(k == SCENE_ARRIVE && m->scene[SCENE_STRIKE].v)) continue;
    m->scene[k] = (MoveScene){.v = s, .pack = p};
    scene_header(m, k);
  }
}
Move *move_orig(int who, int code) {
  for (int i = 0; i < nmv; i++) if (mv[i]->who == who && mv[i]->code == code && (!mv[i]->e || *mv[i]->e->id == '@')) return mv[i];
  char id[60];
  snprintf(id, sizeof id, "@%d/%s", who / 2, MOVE_NAME[code]);
  Move *m = move_new(who, code);
  const Ent *e = ent_find(K_MOVE, id, NULL);
  if (m && e) fill(m, e);
  return m;
}
Move *move_get(const char *ref, const Pack *from, int line) {
  int who, code;
  if (*ref == '@') {
    if (orig_ref(ref, &who, &code)) { ct_error(from, line, "\"%s\" is no original move (\"@0/down.b\")", ref); return NULL; }
    return move_orig(who, code);
  }
  const Ent *e = ent_find(K_MOVE, ref, from);
  if (!e) { ct_error(from, line, "there is no move \"%s\"", ref); return NULL; }
  for (int i = 0; i < nmv; i++) if (mv[i]->e == e) return mv[i];
  const char *o = ent_origin(e);
  if (!o || orig_ref(o, &who, &code)) {
    ct_error(e->layer[0].pack, e->layer[0].v->line, "%s needs a \"base\" that leads to an original move (\"@0/down.b\")", e->id);
    return NULL;
  }
  Move *m = move_new(who, code);
  if (m) fill(m, e);
  return m;
}
