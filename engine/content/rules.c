/* rules.c - battle rules a pack writes: "rules": [{"on": TRIGGER, "if": {...}, "do": [...]}] of a fighter, a move in use or
 * the battle (docs/CONTENT_FORMAT.md). The state they change is the game's own (record fields) or ct's, so a rule works in
 * every mode and stays in saved states. Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ct.h"

/* ---- the counters of the packs, by name ---------------------------------------------------------------------------------------------- */
static struct { char *name; float of[RECS]; } *counter;
static int ncounter, capcounter;
static int counter_of(const char *s) {                     /* where the name stands, or where it belongs: ~place */
  int a = 0, b = ncounter;
  while (a < b) {
    const int m = (a + b) / 2, c = strcmp(s, counter[m].name);
    if (!c) return m;
    if (c < 0) b = m; else a = m + 1;
  }
  return ~a;
}
void counter_name(const char *s) {                         /* a rule of a pack names it: it has a place from now on */
  int i = counter_of(s);
  if (i >= 0) return;
  i = ~i;
  if (ncounter == capcounter) {
    const int c = capcounter ? 2 * capcounter : 16;
    void *q = realloc(counter, (size_t)c * sizeof *counter);
    if (!q) return;
    counter = q;
    capcounter = c;
  }
  char *t = malloc(strlen(s) + 1);
  if (!t) return;
  strcpy(t, s);
  memmove(counter + i + 1, counter + i, (size_t)(ncounter - i) * sizeof *counter);
  ncounter++;
  memset(&counter[i], 0, sizeof *counter);
  counter[i].name = t;
}
int counters(void) { return ncounter; }
const char *counter_at(int i, float **of) { *of = counter[i].of; return counter[i].name; }
float *counter_by(const char *name, int r) {
  static float none;
  const int i = counter_of(name);
  if (i >= 0) return &counter[i].of[r];
  none = 0;
  return &none;
}
/* ---- what rules do for a while ------------------------------------------------------------------------------------------------------------ */
static Buff *buff;
static int nbuff;
int buffs(void) { return nbuff; }
Buff *buff_at(int i) { return &buff[i]; }
Buff *buff_new(void) {                                     /* the first free place: the order they were made in is the order they count in */
  int i = 0;
  while (i < nbuff && buff[i].on) i++;
  if (i == nbuff) {
    const int c = nbuff ? 2 * nbuff : 32;
    Buff *q = realloc(buff, (size_t)c * sizeof *q);
    if (!q) { ct_error(NULL, 0, "out of memory: what a rule does for a while is left out"); return NULL; }
    buff = q;
    memset(buff + nbuff, 0, (size_t)(c - nbuff) * sizeof *q);
    nbuff = c;
  }
  return &buff[i];
}
void buffs_end(int r) { for (int i = 0; i < nbuff; i++) if (buff[i].rec == r) buff[i].on = 0; }
Grow splits, shakes, flashes;
static void *add(Grow *g, size_t size) {
  if (g->n == g->cap) {
    const int c = g->cap ? 2 * g->cap : 16;
    void *q = realloc(g->v, (size_t)c * size);
    if (!q) { ct_error(NULL, 0, "out of memory: something that lasts a while is left out"); return NULL; }
    g->v = q;
    g->cap = c;
  }
  return (u8 *)g->v + (size_t)g->n++ * size;
}
void split_add(Split s) { Split *p = add(&splits, sizeof s); if (p) *p = s; }
void shake_add(int x, int ticks) { Shake *p = ticks > 0 ? add(&shakes, sizeof *p) : NULL; if (p) *p = (Shake){x, ticks}; }
void flash_add(u32 rgb, int ticks) { Flash *p = ticks > 0 ? add(&flashes, sizeof *p) : NULL; if (p) *p = (Flash){rgb, ticks, ticks}; }
void lasting_sweep(void) {
  int n = 0;
  EACH(Split, s, splits) if (s->left) ((Split *)splits.v)[n++] = *s;
  splits.n = n;
  n = 0;
  EACH(Shake, s, shakes) if (s->ticks) ((Shake *)shakes.v)[n++] = *s;
  shakes.n = n;
  n = 0;
  EACH(Flash, s, flashes) if (s->ticks) ((Flash *)flashes.v)[n++] = *s;
  flashes.n = n;
}
void rules_reset(void) {                                   /* nothing is on; the names stay */
  splits.n = shakes.n = flashes.n = 0;
  for (int i = 0; i < ncounter; i++) memset(counter[i].of, 0, sizeof counter[i].of);
  memset(buff, 0, (size_t)nbuff * sizeof *buff);
}
void rules_clear(void) {
  for (int i = 0; i < ncounter; i++) free(counter[i].name);
  free(counter);
  free(buff);
  free(splits.v); free(shakes.v); free(flashes.v);
  splits = shakes = flashes = (Grow){0};
  counter = NULL; buff = NULL;
  ncounter = capcounter = nbuff = 0;
}

/* ---- the words of rules (words.def) --------------------------------------------------------------------------------------------------------- */
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define COND(id, word, leads) C_##id,
enum {
#include "words.def"
  CONDS };
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define COND(id, word, leads) word,
static const char *const COND_WORD[CONDS] = {
#include "words.def"
};
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define ACT(id, word, leads) A_##id,
enum {
#include "words.def"
  ACTS };
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define ACT(id, word, leads) word,
static const char *const ACT_WORD[ACTS] = {
#include "words.def"
};
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define ON(id, word) word,
static const char *const ON_WORD[ON_COUNT] = {
#include "words.def"
};
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define STAT(word) word,
static const char *const STAT_WORD[7] = {
#include "words.def"
};
static const char *const VALUE_WORD[4] = {"cost", "power", "damage", "stun"};
static int index_in(const char *const *list, int n, const char *s) {
  for (int i = 0; s && i < n; i++) if (!strcmp(list[i], s)) return i;
  return -1;
}

int ct_chance(double percent) {
  ct.rng = ct.rng * 1664525u + 1013904223u + W(0xC0);
  return (ct.rng >> 8) % 10000 < percent * 100;
}
static double hp_percent(int r) { return 100.0 * (u16)RW(r, R_HP) / HP_FULL; }

int cond_ok(const JVal *c, int r) {
  if (!c || c->type != J_OBJ) return 1;
  for (const JVal *v = c->child; v; v = v->next) {
    const double n = v->num;
    const int o = r ^ 1, k = index_in(COND_WORD, CONDS, v->key), t = k == C_TARGET_FIGHTER || k == C_TARGET_MOVE;
    int ok = 1;
    switch (k) {
      case C_HP_BELOW: ok = hp_percent(r) < n; break;
      case C_HP_ABOVE: ok = hp_percent(r) > n; break;
      case C_TARGET_HP_BELOW: ok = hp_percent(o) < n; break;
      case C_TARGET_HP_ABOVE: ok = hp_percent(o) > n; break;
      case C_POWER_ABOVE: ok = RW(r, R_UP) > n; break;
      case C_POWER_BELOW: ok = RW(r, R_UP) < n; break;
      case C_SPIRIT_ABOVE: ok = RW(r, R_DOWN) > n; break;
      case C_SPIRIT_BELOW: ok = RW(r, R_DOWN) < n; break;
      case C_CHARGE_ABOVE: ok = 100.0 * RW(r, R_CHARGE) / HP_FULL > n; break;
      case C_EXCHANGE_ABOVE: ok = ct.exchange > n; break;
      case C_EVERY: ok = n >= 1 && ct.exchange % int_of(n) == 0; break;
      case C_CHANCE: ok = ct_chance(n); break;
      case C_COMPUTER: ok = (RW(r, R_COM) != 0) == (n != 0); break;
      case C_SIDE: ok = r + 1 == int_of(n); break;
      case C_FIGHTER: case C_TARGET_FIGHTER: {
        const int num = ct.rec[t ? o : r].number;
        const Fighter *f = fighter_named(v->str ? v->str : "", NULL);
        ok = v->str && (f ? f->number == num : orig_number(v->str) == num);
        break;
      }
      case C_ATTACKED: ok = ((s16)W(0x414) >= 0) == (n != 0); break;
      case C_STAGE: ok = stage_named(v, NULL) == (ct.stage ? ORIG_STAGES + ct.stage - 1 : W(0x128)); break;
      case C_BATTLE: { const Ent *b = run_battle(); ok = b && v->str && !strcmp(b->id, v->str); break; }
      case C_MOVE: case C_TARGET_MOVE: {
        const int u = t ? o : r;
        const Move *m = move_at(ct.rec[u].move - 1);
        ok = v->str && (m && m->e ? !strcmp(m->e->id, v->str) : !strcmp(MOVE_NAME[RW(u, R_CODE) % CODES], v->str));
        break;
      }
      case C_VAR:
        for (const JVal *q = v->child; q; q = q->next) {
          const double x = *counter_by(q->key, r);
          ok &= q->type == J_ARR ? x >= num_of(j_at(q, 0), 0) && x <= num_of(j_at(q, 1), 1e9) : x >= q->num;
        }
        break;
      case C_NOT: ok = !cond_ok(v, r); break;
      case C_ANY: ok = 0; for (const JVal *q = v->child; q; q = q->next) ok |= cond_ok(q, r); break;
      case C_ALL: for (const JVal *q = v->child; q; q = q->next) ok &= cond_ok(q, r); break;
      default: ok = 0;                                     /* a word nobody knows counts as not met; its line was named when the pack was read */
    }
    if (!ok) return 0;
  }
  return 1;
}

/* ---- changes that last --------------------------------------------------------------------------------------------------------- */
double buff_apply(int r, int what, int index, double v) {
  for (int i = 0; i < nbuff; i++) {
    const Buff *b = &buff[i];
    if (b->on && b->rec == r && b->what == what && (b->index == index || b->index < 0)) v = v * b->mul + b->add;
  }
  return v == v ? v : 0;                                  /* past the largest number and back */
}
static void by_of(const JVal *v, float *mul, float *add) {
  *add = real_of(num_of(v, 0));
  *mul = real_of(num_of(v, 1) - num_of(v, 0));
}
static void stats_write(int r) {
  const int n = ct.rec[r].number, team = W(0x202) == 4 || W(0x202) == 6 || W(0x202) == 0xA;
  const u32 at = 0x810000u | mem16(game_table[team ? TAB_STATS_TEAM : TAB_STATS] + (u32)n);
  for (int i = 0; i < 7; i++) {
    const double v = buff_apply(r, BF_STAT, i, mem8(at + (u32)i));
    RB(r, R_STATS + 2 * i) = (u8)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5);
  }
}
static void buff_add(int r, int what, int index, const JVal *a, const JVal *by) {
  Buff *b = buff_new();
  if (!b) return;
  *b = (Buff){.on = 1, .rec = r, .what = what, .index = index, .exchanges = j_int(a, "exchanges", 0), .ticks = int_of(60 * j_num(a, "seconds", 0)), .line = a->line};
  by_of(by, &b->mul, &b->add);
}
void buff_taken(int r, double mul) {
  Buff *b = buff_new();
  if (b) *b = (Buff){.on = 1, .rec = r, .what = BF_TAKEN, .index = -1, .mul = real_of(mul)};
}
void gauge_set(int r, int off, double x) {
  x = x < 0 ? 0 : x > 20 ? 20 : x;
  RW(r, off) = (u16)x;
  GameRegs q = {.y = (u16)(r * REC_STEP)};
  game_run(off == R_UP ? 0x81EB6F : 0x81EB9F, 0, 0x81, 0, &q);   /* the game's own gauge drawing */
}
static void gauge(int r, int off, const JVal *v) { gauge_set(r, off, v->type == J_NUM ? RW(r, off) + v->num : num_of(v, RW(r, off))); }
static void transform(int r, const JVal *v, const Pack *p) {
  if (v->type != J_STR) return;
  const Fighter *f = fighter_named(v->str, p);
  const int n = f ? f->number : orig_number(v->str);
  if (n < 0) { ct_error(p, v->line, "there is no fighter \"%s\" to change into", v->str); return; }
  if (f) fighter_ready(fighter_by(n));
  ct.rec[r].number = n;
  ct.rec[r].active = 1;
  ct.rec[r].move = ct.rec[r].armed = 0;
  RW(r, R_NUMBER) = (u16)n;
  RW(r, R_KIND) = (u16)(n >= FIGHTER_NEW ? n : n < 0x28 ? n : mem16(0x8BBABAu + (u32)n - 0x28));
  RW(r, R_BLOCK) = (u16)(0x4000 * (1 + r));
  live_update(r);
  stats_write(r);
  fighter_dress(r);
  if (W(0) == 8 && W(2) == 2) { body_load(); body_show(r); }   /* the two stand there; after a scene the game loads them itself */
  else RW(r, R_POSE) = 0xFFFF;
  scene_prepare();
}

static void action(const JVal *a, const Pack *p, int r, double amount) {
  const char *who = j_str(a, "who", "self");
  const int t = !strcmp(who, "target") ? r ^ 1 : r;
  for (const JVal *v = a->child; v; v = v->next) {
    const int k = index_in(ACT_WORD, ACTS, v->key);
    switch (k) {
      case A_HEAL: pending_add(t, -(v->num * HP_FULL / 100)); break;
      case A_HURT: pending_add(t, v->num * HP_FULL / 100); break;
      case A_DRAIN: pending_add(t, -(v->num * amount / 100)); break;   /* % of the hit */
      case A_POWER: gauge(t, R_UP, v); break;
      case A_SPIRIT: gauge(t, R_DOWN, v); break;
      case A_STAT: { const int i = index_in(STAT_WORD, 7, v->str); if (i >= 0) { buff_add(t, BF_STAT, i, a, j_get(a, "by")); stats_write(t); } break; }
      case A_VALUE: { const int i = index_in(VALUE_WORD, 4, v->str); if (i >= 0) { buff_add(t, BF_BLOCK, i, a, j_get(a, "by")); live_update(t); } break; }
      case A_DEALT: buff_add(t, BF_DEALT, -1, a, v); break;
      case A_TAKEN: buff_add(t, BF_TAKEN, -1, a, v); break;
      case A_VAR: for (const JVal *q = v->child; q; q = q->next) { float *x = counter_by(q->key, t); *x = real_of(num_of(q, *x)); } break;
      case A_TRANSFORM: transform(t, v, p); break;
      case A_SOUND: ct_sound(v, p, t); break;
      case A_SHAKE: shake_add(j_int(a, "shake", 0), j_int(a, "ticks", 20)); break;
      case A_FLASH: {
        unsigned c = 0xFFFFFF;
        if (v->str) sscanf(v->str + (*v->str == '#'), "%x", &c);
        flash_add(c >> 16 | (c & 0xFF00) | (c & 0xFF) << 16, j_int(a, "ticks", 16));
        break;
      }
      default: break;                                      /* who, by, how long; or a word nobody knows, named when the pack was read */
    }
  }
}
static void run(const JVal *rules, const Pack *p, int on, int r, double amount) {
  if (!rules || rules->type != J_ARR) return;
  for (const JVal *q = rules->child; q; q = q->next) {
    if (strcmp(j_str(q, "on", ""), ON_WORD[on]) || !cond_ok(j_get(q, "if"), r)) continue;
    const JVal *d = j_get(q, "do");
    if (d && d->type == J_OBJ) action(d, p, r, amount);
    for (const JVal *a = d && d->type == J_ARR ? d->child : NULL; a; a = a->next) action(a, p, r, amount);
  }
}
void rules_fire(int on, int r, double amount) {
  static int deep;
  if (!ct_on || deep > 4) return;
  deep++;
  const Pack *p = NULL;
  const Fighter *f = fighter_by(ct.rec[r].number);
  if (f) { const JVal *v = ent_get(f->e, "rules", &p); run(v, p, on, r, amount); }
  const Move *m = move_at(ct.rec[r].move - 1);
  if (m && m->e) { const JVal *v = ent_get(m->e, "rules", &p); run(v, p, on, r, amount); }
  const Ent *in = run_battle();
  if (in) { const JVal *v = ent_get(in, "rules", &p); run(v, p, on, r, amount); }
  for (int i = 0; i < ent_count(K_RULE); i++) {           /* rules of their own: for every battle, or the named one */
    const Ent *e = ent_at(K_RULE, i);
    const char *b = ent_str(e, "battle", NULL, &p);
    const Ent *be = b ? ent_find(K_BATTLE, b, p) : NULL;
    if (b && (!be || be->index + 1 != ct.battle)) continue;
    const JVal *v = ent_get(e, "rules", &p);
    run(v, p, on, r, amount);
  }
  deep--;
}
double rules_damage(int from, int to, double d) {
  d = buff_apply(from, BF_DEALT, -1, d);
  return buff_apply(to, BF_TAKEN, -1, d);
}
static void expire(int i) {
  const Buff b = buff[i];
  buff[i].on = 0;
  if (b.what == BF_STAT) stats_write(b.rec);
  if (b.what == BF_BLOCK) live_update(b.rec);
}
void rules_tick(void) {
  for (int i = 0; i < nbuff; i++) if (buff[i].on && buff[i].ticks && !--buff[i].ticks) expire(i);
}
void rules_exchange(void) {
  for (int i = 0; i < nbuff; i++) if (buff[i].on && buff[i].exchanges && !--buff[i].exchanges) expire(i);
}
