/* scene.c - the scenes of moves with a scene of their own, and fighters' own stance pictures. A move's scene is a header
 * in the form the game's own scenes have, so the game loads, times and ends it like any other: its length is its own, its
 * background and colours are named by reference; its object list is empty, and the engine plays the actors, sounds and
 * effects from the pack's timeline, on the scene's own clock, in the colours of the fighters on the screen. Positions are
 * those of the original scenes: the user stands on the right and faces left; for side 1 the game turns the scene around,
 * and so does this. Holds no game data. */
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ct.h"
#include "eng_rt.h"
#include "sprites.h"
#include "vid.h"

enum { SCENE_TOP = 16, SCENE_END = 111, ST_COMMAND = 0xA, ST_OTHER = 0x22, GO_ON = 0x47E, PIECES_END = 128 + 16 /* the game leaves out pieces that begin at line 128 or below */ };
typedef struct { int t; double x, y, sx, sy, rot, alpha, qx, qy; int flip, ease, tint_by, hide, level, row; u8 tint[3]; } Key;   /* qx, qy: it trembles: so far off every other tick */
typedef struct { int t, first, n, every; long long last; } Shots;   /* from t on: n pictures of the actor's list, each `every` ticks long, again and again; last: after so many the one that stands stays */
typedef struct { Key *k; Shots *f; int *img; int n, nf, nimg, who, mode, front; } Actor;
typedef struct { int t, t1, layer; double x, y; const JVal *v; } Event;
typedef struct {
  const JVal *v;
  const Pack *pack;
  int self, target, nimg, nact, nev, bad;
  const char **name;
  Image *img;
  Actor *act;
  Event *ev;
} Inst;
static Inst **inst;
static int ninst;
static Space low;                                          /* unused bytes of the header banks are handed out below */
static int bank_rom[256];                                  /* a content bank that shows an original one: its number + 1 */
static u32 bank_at[256];

/* ---- headers -------------------------------------------------------------------------------------------------------------- */
static u32 header_put(int rom_bank, const u8 *h, size_t n) {
  for (int b = SPACE_SHARED + 1; b <= SPACE_LAST; b++) {
    if (bank_rom[b] && bank_rom[b] != rom_bank + 1) continue;
    if (!bank_rom[b]) {
      Space s = space_banks(b, b);
      if (!space_put(&s, NULL, 1)) return 0;
      bank_rom[b] = rom_bank + 1;
      bank_at[b] = 0x2000;
      space_alias(b, rom_bank);
    }
    if (bank_at[b] + n > 0x8000) continue;
    const u32 a = (u32)b << 16 | bank_at[b];
    memcpy(space_place(a, n), h, n);
    bank_at[b] += (u32)n;
    return a;
  }
  return 0;
}
/* messages: "message": N (one of the game's, for the whole scene), "text", or [{"t": from, "ticks": long, "text": "..."}] */
enum { TEXT_AFTER = 16, TICKS_MOST = 255, NUMBER_MOST = 0x7FFF, ROOM_T = 1 << 24 };   /* a text of a pack that nothing follows is over so long after the scene's length: what comes then takes none away */
typedef struct { u8 *b; size_t n, cap; int bad; } Bytes;
static void record(Bytes *o, int ticks, int id) {          /* as the game reads it: ticks, twice the number; 0 ticks end the list */
  if (o->n + 3 > o->cap) {
    const size_t c = o->cap ? 2 * o->cap : 256;
    u8 *q = realloc(o->b, c);
    if (!q) { o->bad = 1; return; }
    o->b = q;
    o->cap = c;
  }
  o->b[o->n++] = (u8)ticks;
  if (!ticks) return;
  o->b[o->n++] = (u8)(2 * id);
  o->b[o->n++] = (u8)(2 * id >> 8);
}
static void records(Bytes *o, int ticks, int id) {         /* one that lasts ticks + 1: the game takes a tick to read a record. A longer one is said again */
  while (ticks > 0 && !o->bad) {
    const int n = ticks < TICKS_MOST ? ticks : ticks == TICKS_MOST + 1 ? TICKS_MOST - 1 : TICKS_MOST;   /* never 0 left over: that would be the end */
    record(o, n, id);
    ticks -= n + 1;
  }
}
/* the text list of a scene. Its place is 24 KiB of one bank: past that it fails, with the line of the text that is too much */
static void messages_put(Bytes *o, const JVal *v, const Pack *p, int length, int last) {
  enum { ROOM = 0x6000 };
  int t = 0, now = 0;                                      /* where the one before it ends as the pack says, and as the game will have it */
  if (!v) return;
  for (const JVal *i = v->type == J_ARR ? v->child : v; i && !o->bad; i = v->type == J_ARR ? i->next : NULL) {
    const JVal *x = i->type == J_OBJ ? (j_get(i, "text") ? j_get(i, "text") : j_get(i, "message")) : i, *more = v->type == J_ARR ? i->next : NULL;
    const double said = j_num(i, "t", t), most = length + TEXT_AFTER - (said > t ? said : t);
    const int at = said > t ? said > ROOM_T ? ROOM_T : (int)said : t, long_ = j_int(i, "ticks", length - at);
    int ticks = last && x && x->type == J_STR && long_ > most ? most < 1 ? 1 : (int)most : long_ < 1 ? 1 : long_ > ROOM_T ? ROOM_T : long_;
    const int id = !x ? 0 : x->type == J_STR ? message_new(x->str, p) : int_of(x->num);
    if (id < 0 || id > NUMBER_MOST) { ct_error(p, i->line, "a battle message has no number left: the game counts to %d, and so many texts are there", NUMBER_MOST); o->bad = 1; return; }
    if (((at - now) / TICKS_MOST + ticks / TICKS_MOST) * 3 + (int)o->n > ROOM) { ct_error(p, i->line, "the texts of this scene do not fit the 24 KiB the game has for them, from the one at tick %d on", at); o->bad = 1; return; }
    if (at > now) { records(o, at - now, 0); now = at + 1; }   /* number 0: an empty strip */
    t = at + ticks;
    const double next = more ? j_num(more, "t", t) : 0;
    if (more && next <= now + ticks) { const int n = (next > t ? (int)next : t) - now - 1; ticks = n < 1 ? 1 : n; }   /* the next one comes at its time */
    records(o, ticks, id);
    now += ticks + 1;
  }
  record(o, 0, 0);
}
/* "@N/MOVE" is the move itself, "@N/MOVE/PART" a scene that follows it: arrive hit miss air arrive_air answered, or strike; a number
 * after it is the one it goes over into (arrive2) */
u32 scene_orig(const char *ref, const Pack *p, int line) {
  char name[24], part[24] = "strike";
  int n, code;
  u32 h = 0;
  if (sscanf(ref, "@%d/%23[^/]/%23s", &n, name, part) >= 2 && n >= 0 && n <= 27 && (code = move_code(name)) >= 0) h = orig_part(2 * n, code, part);
  if (!h) ct_error(p, line, "\"%s\" is no scene of the game (\"@0/down.x\", \"@0/down.x/arrive\")", ref);
  return h;
}
void scene_free(MoveScene *k) {
  if (!k->then) return;
  scene_free(k->then);
  free(k->then);
  k->then = NULL;
}
static int effects_of(const JVal *v, const Pack *p) {
  static const char *const NAME[] = {"layers", "sprites", "sounds"};
  if (!v || (v->type == J_BOOL && !v->num) || (v->type == J_STR && !strcmp(v->str, "none"))) return 0;
  if (v->type == J_BOOL || (v->type == J_STR && !strcmp(v->str, "all"))) return EFFECTS_LAYERS | EFFECTS_SPRITES | EFFECTS_SOUNDS;
  int e = EFFECTS_LAYERS;
  for (const JVal *i = v->type == J_ARR ? v->child : v; i; i = v->type == J_ARR ? i->next : NULL) {
    int k = 0;
    while (k < 3 && (i->type != J_STR || strcmp(NAME[k], i->str))) k++;
    if (k == 3) ct_error(p, i->line, "\"effects\" is \"all\", \"none\" or a list of layers, sprites, sounds"); else e |= 1 << k;
  }
  return e;
}
enum { HEAD = 18, LENGTH_MOST = 0xFFFF };
static const MoveScene *scene_last(const MoveScene *k) { while (k->then) k = k->then; return k; }
/* an actor's keys are played in the order they are written: one with an earlier tick after a later one is not where its tick says */
static void keys_check(const JVal *s, const Pack *p) {
  const JVal *a = j_get(s, "actors");
  for (const JVal *i = a && a->type == J_ARR ? a->child : NULL; i; i = i->next) {
    const JVal *k = j_get(i, "keys");
    int t = INT_MIN;
    for (const JVal *q = k && k->type == J_ARR ? k->child : NULL; q; q = q->next) {
      const int at = j_int(q, "t", t == INT_MIN ? 0 : t);
      if (at < t) ct_warn(p, q->line, "this key's tick %d comes before the one of the key above it (%d): keys are played in the order they are written, so it does not stand at tick %d", at, t, at);
      if (at > t) t = at;
    }
  }
}
static void header_make(Move *m, MoveScene *k, const MoveScene *base, int depth) {
  const JVal *s = k->v;                                   /* none: the picture of `base` stays until the outcome */
  const char *bg = j_str(base->v, "background", NULL);
  u32 o = bg && *bg == '@' ? scene_orig(bg, base->pack, base->v->line) : 0;
  if (!o) o = orig_header(fighter_kind((u16)m->who) == m->who ? m->who : mem16(0x8BBABAu + (u32)m->who - 0x28), m->code);
  k->effects = s ? effects_of(j_get(s, "effects"), k->pack) : 0;
  if (!bg || sscanf(bg, "@%d", &k->whose) != 1) k->whose = -1;
  Bytes b = {malloc(256), HEAD, 256, 0};
  u8 *h = b.b;
  if (!h) return;
  for (u32 i = 0; i < HEAD; i++) h[i] = mem8(o + i);
  k->length = s ? j_int(s, "length", h[0] | h[1] << 8) : 2;
  if (k->length < 1) {
    ct_warn(k->pack, j_get(s, "length") ? j_get(s, "length")->line : s->line, "\"length\" is %d ticks; a scene lasts a tick at least, so it is one tick long", k->length);
    k->length = 1;
  }
  keys_check(s, k->pack);
  if (k->length > LENGTH_MOST) {
    ct_error(k->pack, j_get(s, "length")->line, "\"length\" is %d ticks; the game counts a scene's ticks to %d (18 minutes), so it is that long", k->length, LENGTH_MOST);
    k->length = LENGTH_MOST;
  }
  h[0] = (u8)k->length;
  h[1] = (u8)(k->length >> 8);
  if (!k->effects) { memset(h + 6, 0, 2); memset(h + 10, 0, 6); }   /* no objects and no programs of the original */
  memset(h + 16, 0, 2);
  messages_put(&b, j_get(s, "message"), k->pack, k->length, !j_get(s, "then"));
  const size_t n = b.bad ? 0 : b.n - HEAD;                 /* without its texts, if they cannot be; it was said */
  const u32 a = header_put((int)(o >> 16), b.b, HEAD + n);
  free(b.b);
  if (!a) { ct_error(base->pack, base->v->line, "there is no room for another scene: those with a background of the game's bank $%02X fill what the game can reach", (unsigned)(o >> 16)); return; }
  if (n) { space_at(a)[16] = (u8)(a + 18); space_at(a)[17] = (u8)((a + 18) >> 8); }
  k->header = a;
  const JVal *t = j_get(s, "then");                       /* the scene it goes over into: a name, a scene, or one of the game's */
  if (!t || (t->type != J_STR && t->type != J_OBJ)) return;
  if (depth == 8) { ct_error(k->pack, t->line, "more than eight scenes go over into one another"); return; }
  MoveScene z = {.v = t, .pack = k->pack};
  if (t->type == J_STR && *t->str == '@') { z.v = NULL; if (!(z.header = scene_orig(t->str, k->pack, t->line))) return; }
  else if (t->type == J_STR) {
    const Ent *q = ent_find(K_SCENE, t->str, k->pack);
    if (!q) { ct_error(k->pack, t->line, "there is no scene \"%s\"", t->str); return; }
    z.pack = q->layer[q->nlayer - 1].pack; z.v = q->layer[q->nlayer - 1].v;
  }
  if (!(k->then = malloc(sizeof z))) return;
  *k->then = z;
  if (z.v) header_make(m, k->then, k->then, depth + 1);
}
void scene_header(const Move *cm, int kind) {
  Move *m = move_at(cm->index);
  MoveScene *k = &m->scene[kind];
  const MoveScene *last = scene_last(&m->scene[SCENE_STRIKE]);
  if (!k->v && !last->v) { k->header = 0; return; }       /* it ends in one of the game's: what follows is the game's, too */
  header_make(m, k, k->v ? k : last, 0);
}
const MoveScene *scene_at(const Move *m, int kind, int link) {
  const MoveScene *s = m && kind >= 0 && kind < SCENE_KINDS ? &m->scene[kind] : NULL;
  while (s && link-- > 0) s = s->then;
  return s && s->header ? s : NULL;
}
int scene_is(u32 at, int *move, int *kind, int *link) {
  if (at >> 16 <= SPACE_SHARED || at >> 16 > SPACE_LAST) return 0;
  for (int i = 0; i < move_count(); i++)
    for (int k = 0; k < SCENE_KINDS; k++) {
      *link = 0;
      for (const MoveScene *s = &move_at(i)->scene[k]; s; s = s->then, ++*link) if (s->header == at) { *move = i; *kind = k; return 1; }
    }
  return 0;
}
/* the own scene whose header stands on the screen; the parts of one move are told apart by `kind`, those that go over into one
 * another by `link`; stays: it has none of its own there, the picture of the last one before it stays */
typedef struct { const MoveScene *m; int move, kind, link, stays; } On;
static int on_screen_now(On *o) {
  if (!scene_is((u32)W(0x412) << 16 | W(0x410), &o->move, &o->kind, &o->link)) return 0;
  const MoveScene *s = scene_at(move_at(o->move), o->kind, o->link);
  o->m = s->v ? s : scene_last(&move_at(o->move)->scene[SCENE_STRIKE]);
  o->stays = !s->v;
  return o->m->v != NULL;
}
int scene_silent(void) {
  On o;
  return W(0) == 8 && on_screen_now(&o) && o.m->effects && !(o.m->effects & EFFECTS_SOUNDS);
}

/* ---- a scene made ready for two fighters ---------------------------------------------------------------------------------------- */
static void inst_free(Inst *s) {
  for (int i = 0; i < s->nimg; i++) image_free(&s->img[i]);
  for (int i = 0; i < s->nact; i++) { free(s->act[i].k); free(s->act[i].f); free(s->act[i].img); }
  free(s->img); free(s->name); free(s->act); free(s->ev); free(s);
}
static void pictures_drop(void);
static void try_over(void);
void scenes_clear(void) {
  try_over();
  for (int i = 0; i < ninst; i++) inst_free(inst[i]);
  free(inst);
  inst = NULL;
  ninst = 0;
  pictures_drop();
  memset(bank_rom, 0, sizeof bank_rom);
  memset(&low, 0, sizeof low);
}
static int img_named(const Inst *s, const char *n) {
  for (int i = 0; i < s->nimg; i++) if (s->name[i] && !strcmp(s->name[i], n)) return i;
  return -1;
}
static int img_of(Inst *s, const JVal *v, const JVal *images, const Pack *p) {
  const char *n = v->type == J_STR ? v->str : NULL;
  int i = n ? img_named(s, n) : -1;
  if (i >= 0) return i;
  const JVal *def = n ? j_get(images, n) : NULL;
  if (!def) def = v;
  Image *q = realloc(s->img, (size_t)(s->nimg + 1) * sizeof *q);
  if (!q) return -1;
  s->img = q;
  const char **m = realloc(s->name, (size_t)(s->nimg + 1) * sizeof *m);
  if (!m) return -1;
  s->name = m;
  if (image_make(&s->img[s->nimg], def, p, s->self, s->target)) { s->bad = 1; return -1; }
  s->name[s->nimg] = n;
  return s->nimg++;
}
static int hexc(const char *s, u8 c[3]) {
  unsigned v;
  if (!s || sscanf(s + (*s == '#'), "%6x", &v) != 1) return -1;
  c[0] = (u8)(v >> 16); c[1] = (u8)(v >> 8); c[2] = (u8)v;
  return 0;
}
static const char *const EASE[] = {"linear", "hold", "in", "out", "inout"};
static void key_read(Key *k, const JVal *v) {
  const JVal *q;
  k->x = num_of(j_get(v, "x"), k->x);
  k->y = num_of(j_get(v, "y"), k->y);
  if ((q = j_get(v, "scale"))) { if (q->type == J_ARR) { k->sx = num_of(j_at(q, 0), 1); k->sy = num_of(j_at(q, 1), 1); } else k->sx = k->sy = q->num; }
  if ((q = j_get(v, "tremble"))) { k->qx = q->type == J_ARR ? num_of(j_at(q, 0), 0) : q->num; k->qy = q->type == J_ARR ? num_of(j_at(q, 1), 0) : 0; }
  k->rot = num_of(j_get(v, "rotate"), k->rot);
  k->alpha = num_of(j_get(v, "alpha"), k->alpha);
  if ((q = j_get(v, "flip"))) k->flip = q->str ? (strchr(q->str, 'h') != NULL) | (strchr(q->str, 'v') != NULL) << 1 : 0;
  if ((q = j_get(v, "hide"))) k->hide = q->num != 0;
  k->level = j_int(v, "level", k->level);                 /* among the layers of its scene, and in which row of its colours */
  k->row = j_int(v, "row", k->row);
  if ((q = j_get(v, "ease")) && q->str) for (int i = 0; i < 5; i++) if (!strcmp(EASE[i], q->str)) k->ease = i;
  if ((q = j_get(v, "tint"))) k->tint_by = hexc(q->str, k->tint) ? 0 : int_of(255 * j_num(v, "tint_by", 0.5));
}
static Key *key_add(Actor *a, const Key *k) {
  Key *q = realloc(a->k, (size_t)(a->n + 1) * sizeof *q);
  if (!q) return NULL;
  a->k = q;
  a->k[a->n] = *k;
  return &a->k[a->n++];
}
/* from t on, n pictures (the last ones of the actor's list), each `every` ticks, `times` times over */
static int shots_add(Actor *a, int t, int n, int every, int times) {
  long long last = (long long)n * times - 1;
  int first = a->nimg - n;
  if (every < 0) { const long long at = t + every * last; t = at < INT_MIN ? INT_MIN : (int)at; first = a->nimg - 1; n = 1; last = 0; }   /* backwards: only the last one is ever seen */
  while (a->nf && a->f[a->nf - 1].t >= t) a->nf--;          /* a later key ends a run of pictures */
  Shots *q = realloc(a->f, (size_t)(a->nf + 1) * sizeof *q);
  if (!q) return -1;
  a->f = q;
  a->f[a->nf++] = (Shots){t, first, n, every, last};
  return 0;
}
static int shot_img(const Actor *a, int t) {               /* the picture at tick t, -1: none yet */
  int f = -1;
  while (f + 1 < a->nf && a->f[f + 1].t <= t) f++;
  if (f < 0) return -1;
  const Shots *s = &a->f[f];
  const long long k = s->every > 0 ? ((long long)t - s->t) / s->every : 0;
  return a->img[s->first + (int)((k < s->last ? k : s->last) % s->n)];
}
static int img_add(Actor *a, int img) {
  int *q = img < 0 ? NULL : realloc(a->img, (size_t)(a->nimg + 1) * sizeof *q);
  if (!q) return -1;
  a->img = q;
  a->img[a->nimg++] = img;
  return 0;
}
/* which picture stands there and how it moves are two tracks: a key that only names pictures does not stop a movement */
static void actor_read(Inst *s, Actor *a, const JVal *v, const JVal *images, const Pack *p) {
  const char *who = j_str(v, "who", "self"), *mode = j_str(v, "blend", "mix");
  a->who = !strcmp(who, "target") ? 1 : 0;
  a->front = j_int(v, "front", 0);
  a->mode = !strcmp(mode, "add") ? ER_ADD : !strcmp(mode, "subtract") ? ER_SUB : !strcmp(mode, "multiply") ? ER_MUL : ER_MIX;
  Key k = {.sx = 1, .sy = 1, .alpha = 1, .x = 128, .y = 64, .level = 2, .row = -1};
  key_read(&k, v);
  const JVal *keys = j_get(v, "keys");
  if (!keys) { ct_error(p, v->line, "an actor needs \"keys\""); s->bad = 1; return; }
  for (const JVal *q = keys->child; q; q = q->next) {
    k.t = j_int(q, "t", k.t);
    const JVal *f = j_get(q, "frame");
    int moves = !a->n;
    for (const JVal *c = q->child; c; c = c->next) moves |= strcmp(c->key, "t") && strcmp(c->key, "frame") && strcmp(c->key, "every") && strcmp(c->key, "times");
    key_read(&k, q);
    if (moves && !key_add(a, &k)) return;
    const int every = f && f->type == J_ARR ? j_int(q, "every", 6) : 0, times = every ? j_int(q, "times", 1) : 1;   /* "frame": ["a", "b"], "every": 6, "times": 2 */
    int n = 0;
    for (const JVal *i = !f || times < 1 ? NULL : every ? f->child : f; i; i = every ? i->next : NULL, n++) if (img_add(a, img_of(s, i, images, p))) return;
    if (n && shots_add(a, k.t, n, every, times)) return;
  }
}
static Inst *inst_make(const MoveScene *m, int self, int target) {
  Inst *s = calloc(1, sizeof *s), **l = realloc(inst, (size_t)(ninst + 1) * sizeof *l);
  if (l) inst = l;
  if (!s || !l) { free(s); return NULL; }
  *s = (Inst){.v = m->v, .pack = m->pack, .self = self, .target = target};
  inst[ninst++] = s;
  const JVal *v = m->v, *images = j_get(v, "images"), *a = j_get(v, "actors"), *e = j_get(v, "events");
  s->act = calloc((size_t)(a ? a->count : 0) + 1, sizeof *s->act);
  s->ev = calloc((size_t)(e ? e->count : 0) + 1, sizeof *s->ev);
  if (!s->act || !s->ev) { s->bad = 1; return s; }
  for (const JVal *i = a ? a->child : NULL; i; i = i->next) actor_read(s, &s->act[s->nact++], i, images, m->pack);
  for (const JVal *i = e ? e->child : NULL; i; i = i->next)
    s->ev[s->nev++] = (Event){.t = j_int(i, "t", 0), .t1 = j_int(i, "to", 1 << 30), .v = i, .layer = j_int(i, "scroll", -1), .x = j_num(i, "x", 0), .y = j_num(i, "y", 0)};
  orig_close();
  return s;
}
static struct { const JVal *of; JDoc doc; } try_on;
static const JVal *tried;                                  /* what a tool wrote in place of the scene, when its events were the last given */
static void inst_drop(const JVal *v) {
  int n = 0;
  pictures_drop();                                        /* the next frame's may be among them */
  for (int i = 0; i < ninst; i++) if (inst[i]->v == v) inst_free(inst[i]); else inst[n++] = inst[i];
  ninst = n;
}
static void try_over(void) {
  if (!try_on.of) return;
  inst_drop(try_on.doc.root);
  j_free(&try_on.doc);
  memset(&try_on, 0, sizeof try_on);
  if (tried) ct.scene.move = 0;
  tried = NULL;
}
void scenes_again(void) { pictures_drop(); tried = NULL; }
int scene_try(const char *id, const char *text) {
  char err[200];
  try_over();
  const Ent *e = text ? ent_find(K_SCENE, id, NULL) : NULL;
  if (!e) return text ? -1 : 0;
  JDoc d;
  if (j_parse(&d, text, strlen(text), err, sizeof err)) return -1;
  try_on.of = e->layer[e->nlayer - 1].v;
  try_on.doc = d;
  return 0;
}
static Inst *inst_of(const MoveScene *m, int self, int target) {
  if (try_on.of && m->v == try_on.of) { MoveScene k = *m; k.v = try_on.doc.root; for (int i = 0; i < ninst; i++) if (inst[i]->v == k.v && inst[i]->self == self && inst[i]->target == target) return inst[i]; return inst_make(&k, self, target); }
  for (int i = 0; i < ninst; i++) if (inst[i]->v == m->v && inst[i]->self == self && inst[i]->target == target) return inst[i];
  return inst_make(m, self, target);
}
static void move_prepare(const Move *m, int r) {
  for (int k = 0; m && k < SCENE_KINDS; k++)
    for (const MoveScene *s = &m->scene[k]; s; s = s->then) if (s->v) inst_of(s, ct.rec[r].number, ct.rec[r ^ 1].number);
}
/* before the exchange: the pictures of every own scene the two can play, so that no press waits for them */
void scene_prepare(void) {
  if (!RW(0, R_STATE) && !RW(1, R_STATE)) return;
  for (int r = 0; r < RECS; r++) {
    const Fighter *f = fighter_by(ct.rec[r].number);
    if (!f) continue;
    art_ready(fighter_by(ct.rec[r].number));
    for (int d = 0; d < DIRS; d++)
      for (int b = 0; b < BUTTONS; b++) {
        char name[40];
        const Pack *p = NULL;
        snprintf(name, sizeof name, "moves.%s.%c", d == 0 ? "forward" : d == 1 ? "back" : d == 2 ? "up" : d == 3 ? "down" : "down2", "abxylr"[b]);
        const JVal *v = ent_get(f->e, name, &p);
        for (const JVal *i = v && v->type == J_ARR ? v->child : v; i; i = v->type == J_ARR ? i->next : NULL) {
          const char *s = i->type == J_STR ? i->str : j_str(i, "use", NULL);
          const Move *m = s && *s ? move_get(s, p, i->line) : NULL;
          move_prepare(m, r);
        }
        if (!v && b < 4) move_prepare(move_orig(f->origin, d * 4 + b), r);
      }
  }
}

/* ---- pictures of the next frame --------------------------------------------------------------------------------------------------- */
/* sprites the logic makes in a tick are on the screen one frame later; these pictures keep step with them */
typedef struct { ErPicture *p; u32 (*pal)[256]; int n, cap, nfig; VidFigure fig[VID_FIGURES]; u32 figpal[VID_FIGURES][256]; } List;
static List list[2];
static int now;
static struct { Image *im; int rec; } posed;             /* the fighter's own standing picture that the next stance pieces are */
static void pictures_drop(void) { vid_pictures_drop(); posed.im = NULL; for (int i = 0; i < 2; i++) list[i].n = list[i].nfig = 0; }
void picture_next(const ErPicture *p) {
  List *l = &list[now];
  if (l->n == l->cap) {
    const int c = l->cap ? l->cap * 2 : 32;
    ErPicture *q = realloc(l->p, (size_t)c * sizeof *q);
    if (q) l->p = q;
    u32 (*w)[256] = realloc(l->pal, (size_t)c * sizeof *w);
    if (w) l->pal = w;
    if (!q || !w) return;
    l->cap = c;
  }
  l->p[l->n] = *p;
  if (p->pal) memcpy(l->pal[l->n], p->pal, sizeof l->pal[0]);
  l->n++;
}
int pictures_hold(const void *p) {
  for (int k = 0; k < 2; k++) {
    for (int i = 0; i < list[k].n; i++) if (list[k].p[i].rgba == p || list[k].p[i].index == p || list[k].p[i].src == p) return 1;
    for (int i = 0; i < list[k].nfig; i++) if (list[k].fig[i].tiles == p || list[k].fig[i].src == p) return 1;
  }
  return 0;
}
void figure_next(const VidFigure *f) {
  List *l = &list[now];
  if (l->nfig == VID_FIGURES) return;
  l->fig[l->nfig] = *f;
  if (!f->src) memcpy(l->figpal[l->nfig], f->pal, sizeof l->figpal[0]);
  l->nfig++;
}
/* The game draws a list of sprite pieces. Where the fighter it belongs to has a picture of its own for this frame, that one
 * stands there: the same place, turn, level and turn in the list, so the game's own animation moves it. */
enum { TURN_NONE = 0xA085, TURN_H = 0xA129, TURN_V = 0xA1D4, TURN_BOTH = 0xA27F, NOWHERE = 0x800 };
int stance_rec;
void stance_of_record(int r) { stance_rec = r; posed.im = NULL; }
/* An own scene over the play of its background: that one's objects move as they do there, but the two bodies are the own actors',
 * and its effects show where the scene asks for them */
static int of_background(u32 at, int row) {
  On o;
  if (W(0) != 8 || !W(SCENE_ON) || !on_screen_now(&o) || !o.m->effects) return 0;
  int its = 0;                                            /* drawn by one of the scene's objects, not by the bars and faces around it */
  for (u32 i = 0; i < 8 && !its; i++) {
    const u32 s = 0x600 + 0x40 * i, t = (u32)W(0x412) << 16 | W(s + 0x1A);
    its = (W(s) & 0x80) && W(s + 0x1A) && W(s + 8) == W(0x40) && ((u32)mem8(t + 1) << 16 | mem16(t + 2 + 2u * W(s + 0x1C))) == at;
  }
  return its && (!(o.m->effects & EFFECTS_SPRITES) || sprite_body(at, row));
}
int on_pieces(u32 at, GameRegs *q) {
  if (game_quiet && orig_pieces) orig_pieces(at);
  const u16 attr = (u16)((mem16(at + 3) & 0xCFFF) + W(0x44));
  const int row = attr >> 9 & 7;
  if (!ct_on || game_quiet) { if (sprites_watch && !game_quiet) sprites_live(at); return 0; }
  if (of_background(at, row)) { W(0x42) = NOWHERE; q->a = 1; return 1; }
  if (sprites_watch) sprites_live(at);
  run_pieces(at);
  ArtPick a = {0};
  if (posed.im && W(0) == 8 && at >> 16 == 0x88 && stance_rec == posed.rec) {
    const Fighter *f = fighter_by(ct.rec[posed.rec].number);
    a = (ArtPick){posed.im, f ? f->pal[0] : NULL, posed.rec, f, RW(posed.rec, R_SECOND) != 0};
    posed.im = NULL;
  } else if (!art_find(at, row, &a)) return 0;
  Image *im = a.im;
  const u16 t = W(0x4E);
  const int fx = t == TURN_H || t == TURN_BOTH, fy = t == TURN_V || t == TURN_BOTH, x = (s16)W(0x40), y = (s16)W(0x42);
  VidFigure g = {.x = x, .y = y, .flags = (fx ? ER_HFLIP : 0) | (fy ? ER_VFLIP : 0), .level = attr >> 12 & 3, .row = row, .before = W(0xC6), .end = PIECES_END};
  u32 pal[256];
  if (im->second && a.second) { im = im->second; if (a.f && a.rest == a.f->pal[0]) a.rest = a.f->pal[1]; }
  if (im->sized || im->rgba) {                            /* any resolution, any colours: it follows what the game does to the row */
    if (!(g.src = image_source(im, a.rest))) return 0;
  } else {
    if (!image_tiles(im)) return 0;
    for (int i = 0; i < 256; i++) pal[i] = im->pal_bits == 8 ? im->pal[i] >> 3 & 0x1F1F1F : im->pal[i];
    g.tiles = im->tiles; g.pal = pal; g.body = im->body;
    g.w = (im->w + 7) & ~7; g.h = (im->h + 7) & ~7;
    g.x = fx ? x + im->ox - g.w : x - im->ox;
    g.y = fy ? y + im->oy - g.h : y - im->oy;
  }
  figure_next(&g);
  W(0x42) = NOWHERE;                                      /* one piece, out of view, in place of the game's */
  q->a = 1;
  return 1;
}
/* The pictures the two fighters may show next are made ready ahead, one a tick, so that no move waits for its drawings */
static void art_ahead(void) {
  enum { MOST = 256 << 20 };
  double finest = 1;
  Image *next = NULL;
  const u16 *rest = NULL;
  if (W(0) != 8 || er_fine_held() > MOST) return;
  for (int r = 0; r < RECS; r++) {
    Fighter *f = ct.rec[r].active ? fighter_by(ct.rec[r].number) : NULL;
    for (int i = 0; f && i < f->nart; i++) {
      Image *im = &f->art[i].im;
      const int two = im->second && RW(r, R_SECOND);
      if (two) im = im->second;
      if (!im->sized && !im->rgba) continue;
      const double x = im->w / im->gw, y = im->h / im->gh;
      if (x > finest) finest = x;
      if (y > finest) finest = y;
      if (next || (im->src && im->src->at && im->src->at->k)) continue;
      u16 t[16];
      const int effect = f->art[i].known && memcmp(f->art[i].rest + 1, fighter_colors(f->origin, 0, t) + 1, 30);
      next = im;
      rest = effect ? f->art[i].rest : f->pal[two];
    }
  }
  if (next && image_source(next, rest)) er_fine(next->src, eng_detail_for(finest));
}
static void pictures_show(void) {
  List *l = &list[now ^ 1];                               /* those of the tick before; shown until the next frame ends */
  for (int i = 0; i < l->n; i++) { if (l->p[i].pal) l->p[i].pal = l->pal[i]; vid_add_picture(&l->p[i]); }
  for (int i = 0; i < l->nfig; i++) { l->fig[i].pal = l->figpal[i]; vid_add_figure(&l->fig[i]); }
  l->n = l->nfig = 0;
  now ^= 1;
}
/* with the original's time: the game uploads the sprites of the tick that is done, and with them goes what stands for some of them */
void content_shown(void) {
  images_cleared();                                       /* the game's upload has just cleared the screen's pictures */
  now ^= 1;
  pictures_show();
  now ^= 1;
}
void content_tick(void) { list[now].n = list[now].nfig = 0; }   /* it begins a new list: one it never uploaded is gone */
const u32 *body_palette(const Image *im, int number, int second, u32 *out) {
  memcpy(out, im->pal, 256 * sizeof *out);
  if (im->body < 0) return out;
  u16 t[16];
  const u16 *c = fighter_colors(number, second, t);
  for (int i = 1; i < 16; i++) {
    u32 v = color5(c[i]);
    if (im->pal_bits == 8) v = (v << 3 & 0xF8F8F8) | (v >> 2 & 0x070707);
    out[im->body + i] = v;
  }
  return out;
}
/* a picture with a size of its own, drawn over the scene: its 16 colours as record r has them */
static int fine_pal(ErPicture *e, Image **im, int r, const u16 *now, u32 pal[256]) {
  Image *q = *im;
  u16 t[16], z[16];
  const int second = RW(r, R_SECOND) != 0, two = second && q->second;
  if (two) *im = q = q->second;
  if (!q->sized) return 0;
  const u16 *rest = fighter_colors(ct.rec[r].number, two, t);
  if (!(e->src = image_source(q, rest))) return 0;
  e->fine = er_source_scale(e->src) > 1.001;
  if (!now) now = fighter_colors(ct.rec[r].number, second, z);
  if (q->index && !e->src->smooth) {
    memcpy(pal, q->pal, 256 * sizeof *pal);
    for (int i = 1; i < 16 && q->body >= 0; i++) pal[q->body + i] = q->pal_bits == 8 ? (color5(now[i]) << 3 & 0xF8F8F8) | (color5(now[i]) >> 2 & 0x070707) : color5(now[i]);
  } else for (int i = 0; i < 16; i++) pal[i] = color5(now[i]);
  e->pal = pal;
  return 1;
}
static int64_t step_of(double v) { return v > 1e18 ? (int64_t)1e18 : v > -1e18 ? llround(v) : -(int64_t)1e18; }
static void place(ErPicture *e, const Image *im, double x, double y, double sx, double sy, double rot, int flip, int turned) {
  const double a = rot * 3.14159265358979 / 180, c = cos(a), s = sin(a), big = 65536;
  if (fabs(sx) < 0.004) sx = 0.004;
  if (fabs(sy) < 0.004) sy = 0.004;
  if (flip & 1) sx = -sx;
  if (flip & 2) sy = -sy;
  const double t = turned ? -1 : 1;
  e->w = im->w; e->h = im->h; e->index = im->index; e->rgba = im->rgba;
  e->pal_bits = (u8)im->pal_bits;
  e->cx = int_of(round((turned ? 255 - x : x) * 256));
  e->cy = int_of(round(y * 256));
  const double u = im->sized ? im->w / im->gw : 1, v = im->sized ? im->h / im->gh : 1;   /* its pixels for one of the game's */
  e->ox = im->sized ? int_of(round(im->gx * u * 256)) : int_of(im->ox * 256.0);
  e->oy = im->sized ? int_of(round(im->gy * v * 256)) : int_of(im->oy * 256.0);
  e->m[0] = step_of(t * c / sx * u * big);
  e->m[1] = step_of(s / sx * u * big);
  e->m[2] = step_of(t * -s / sy * v * big);
  e->m[3] = step_of(c / sy * v * big);
}
static double ease(int e, double t) {
  return e == 1 ? 0 : e == 2 ? t * t : e == 3 ? t * (2 - t) : e == 4 ? t * t * (3 - 2 * t) : t;
}
/* A background of another fighter's may turn the colours of his body round in their row, as his hair or his fire shines; for this one
 * they are only moved to wrong places. Whatever else happens to the row (it darkens, it flashes) is everybody's. */
static int row_turns(const MoveScene *m, int number, int second, int row) {
  if (!m || m->whose < 0 || fighter_kind((u16)number) == fighter_kind((u16)(2 * m->whose))) return 0;
  u16 t[16], is[16], has[16];
  const u16 *c = fighter_colors(number, second, t);
  memcpy(is, game_ram + 0x900 + 32 * row, sizeof is);
  memcpy(has, c, sizeof has);
  for (int i = 1; i < 16; i++) {
    int j = i;
    while (j < 16 && has[j] != is[i]) j++;
    if (j == 16) return 0;
    const u16 v = has[i]; has[i] = has[j]; has[j] = v;
  }
  return 1;
}
/* an actor as a sprite of the scene itself, among its layers and effects, in the colours its row has now: whenever nothing is asked
 * for that a sprite cannot do. They stand in the list in the order they are given here: the first one is in front */
/* nothing of it can reach the screen from there: it is not seen, and no sum about its place leaves an int */
static int out_of_view(const Image *im, double x, double y) {
  const double reach = 1024.0 + im->w + im->h + fabs((double)im->ox) + fabs((double)im->oy) + fabs(im->gw) + fabs(im->gh) + fabs(im->gx) + fabs(im->gy);
  return !(fabs(x) < reach && fabs(y) < reach);
}
static int actor_figure(const Actor *a, const Key *k, Image *im, const MoveScene *m, int side, int x, int y) {
  if (a->mode != ER_MIX || k->rot || k->sx != 1 || k->sy != 1 || k->alpha < 1 || k->tint_by) return 0;
  if (out_of_view(im, x, y)) return 1;
  const int r = side ^ a->who, second = RW(r, R_SECOND) != 0, fx = (k->flip & 1) ^ (side == 0), fy = k->flip >> 1 & 1;
  const int own = scene_row(r ^ (rec_of(W(0x416)) == 1)), row = k->row >= 0 && k->row < 8 ? k->row : own < 0 ? 0 : own, two = second && im->second;
  if (two) im = im->second;
  u16 t[16];
  VidFigure g = {.x = x, .y = y, .flags = (fx ? ER_HFLIP : 0) | (fy ? ER_VFLIP : 0), .level = k->level & 3, .row = row, .before = a->front ? 0 : 128, .end = PIECES_END};
  g.stays = k->row < 0 && own >= 0 && row_turns(m, ct.rec[r].number, two, row);
  u32 pal[256];
  if (im->sized || im->rgba) {
    if (!(g.src = image_source(im, fighter_colors(ct.rec[r].number, two, t)))) return 0;
  } else {
    if (!image_tiles(im)) return 0;
    body_palette(im, ct.rec[r].number, second, pal);
    if (im->pal_bits == 8) for (int i = 0; i < 256; i++) pal[i] = pal[i] >> 3 & 0x1F1F1F;
    g.tiles = im->tiles; g.pal = pal; g.body = k->row >= 0 || own >= 0 ? im->body : -1;
    g.w = (im->w + 7) & ~7; g.h = (im->h + 7) & ~7;
    g.x = fx ? x + im->ox - g.w : x - im->ox;
    g.y = fy ? y + im->oy - g.h : y - im->oy;
  }
  figure_next(&g);
  return 1;
}
static void actor_draw(const Inst *s, const Actor *a, int t, int side, int shake, const MoveScene *figure) {
  int i = -1;
  const int f = shot_img(a, t);
  while (i + 1 < a->n && a->k[i + 1].t <= t) i++;
  if (i < 0 || f < 0 || a->k[i].hide) return;
  Key k = a->k[i];
  if (i + 1 < a->n && !a->k[i + 1].hide) {
    const Key *n = &a->k[i + 1];
    const double q = n->t > k.t ? ease(k.ease, ((double)t - k.t) / ((double)n->t - k.t)) : 0;
    k.x += (n->x - k.x) * q; k.y += (n->y - k.y) * q; k.sx += (n->sx - k.sx) * q; k.sy += (n->sy - k.sy) * q;
    k.rot += (n->rot - k.rot) * q; k.alpha += (n->alpha - k.alpha) * q; k.tint_by += int_of(((double)n->tint_by - k.tint_by) * q);
  }
  if (t & 1) { k.x += k.qx; k.y += k.qy; }
  Image *im = &s->img[f];
  if (figure && actor_figure(a, &k, im, figure, side, int_of(floor(side ? k.x + shake : 256 - k.x + shake)), int_of(floor(k.y)))) return;
  u32 pal[256] = {0};
  ErPicture e = {.mode = (u8)a->mode, .windowed = 1, .alpha = (u8)(255 * (k.alpha > 1 ? 1 : k.alpha > 0 ? k.alpha : 0)),
                 .tint = {k.tint[0], k.tint[1], k.tint[2]}, .tint_by = (u8)k.tint_by, .x0 = 0, .x1 = VID_W, .y0 = SCENE_TOP, .y1 = SCENE_END};
  const int r = side ^ a->who;
  if (!fine_pal(&e, &im, r, NULL, pal) && im->index) e.pal = body_palette(im, ct.rec[r].number, RW(r, R_SECOND) != 0, pal);
  place(&e, im, k.x + shake, k.y, k.sx, k.sy, k.rot, k.flip, side == 0);
  picture_next(&e);
}

/* ---- the running scene ------------------------------------------------------------------------------------------------------------------ */
static u8 one = 1;
/* a layer's 16-bit place moved by so many pixels: it goes round, for any number a pack gives (speed x ticks may leave every int) */
static u16 moved(u16 at, double by) {
  const double d = trunc(by);
  return (u16)(at + (int)(isfinite(d) ? fmod(d, 65536.0) : 0));   /* past every double: a multiple of 65,536 */
}
static Image dot = {.w = 1, .h = 1, .index = &one, .pal_bits = 8};
static void flat(u32 rgb, int alpha, int mode, int y0, int y1, int windowed) {
  static u32 pal[256];
  pal[1] = rgb;
  picture_next(&(ErPicture){.w = 1, .h = 1, .index = &one, .pal = pal, .pal_bits = 8, .mode = (u8)mode, .alpha = (u8)alpha, .windowed = (u8)windowed,
                            .m = {0, 0, 0, 0}, .ox = 128, .oy = 128, .x0 = 0, .x1 = VID_W, .y0 = (s16)y0, .y1 = (s16)y1});
}
static const JVal *scene_given(void) {                     /* the scene whose events were last given */
  const Move *m = ct.scene.move ? move_at(ct.scene.move - 1) : NULL;
  const MoveScene *s = scene_at(m, ct.scene.part, ct.scene.link);
  return !s ? NULL : s->v ? s->v : scene_last(&m->scene[SCENE_STRIKE])->v;
}
void scene_frame(void) {
  const int r = rec_of(W(0x416));
  const u32 at = (u32)W(0x412) << 16 | W(0x410);
  On o;
  int shake = 0;
  EACH(Shake, q, shakes) if (q->ticks) { const long long v = (long long)shake + (q->ticks & 1 ? (long long)q->x : -(long long)q->x); shake = v > INT_MAX ? INT_MAX : v < -INT_MAX ? -INT_MAX : (int)v; q->ticks--; }   /* many: the nearest int */
  ct.scene.kind = -1;
  if (W(0) == 8 && r >= 0 && W(SCENE_ON) && at >> 16 > SPACE_SHARED && at >> 16 <= SPACE_LAST) {
    const MoveScene *m = on_screen_now(&o) ? o.m : NULL;
    int t = RW(r, R_TICKS), u = m && o.kind && RW(r, 8) == 0x1C ? r ^ 1 : r;   /* u: the one whose move it is; answered: it plays on the other one's turn */
    if (m && o.stays) t += m->length;
    if (ct.scene.at != at || t < ct.scene.from) { ct.scene.at = at; ct.scene.from = t; }
    if (m && (o.kind || o.link) && !o.stays) t -= ct.scene.from - 1;   /* the game's clock goes on from the strike; a scene has its own */
    ct.scene.kind = m ? o.kind | o.link << 4 : -1;
    ct.scene.t = t;
    if (m && !o.stays && RW(r, R_STATE) == ST_OTHER && !RW(r, R_STEP) && RW(r, 0x90) == W(GO_ON - 4) && (u8)RW(r, 0x92) == (u8)W(GO_ON - 2) && (RW(r, 0x90) || RW(r, 0x92))) {
      /* it ends now, and in this very tick its background's program has named what that one goes over into */
      if (m->then && m->then->header) { RW(r, 0x90) = (u16)m->then->header; RW(r, 0x92) = (u16)(m->then->header >> 16); }
      else { RW(r, R_STATE) = RW(r, 8); RW(r, 0x94) = 1; RW(r, 0x90) = W(0x410); RW(r, 0x92) = W(0x412); }   /* its last tick once more, then as the game goes on */
      W(GO_ON - 4) = (u16)RW(r, 0x90); W(GO_ON - 2) = (u16)RW(r, 0x92);
      if (!m->then) W(GO_ON - 4) = W(GO_ON - 2) = 0;
      W(GO_ON) = 0;
    } else if (m && !o.stays && RW(r, 0x90) == W(0x410) && (u8)RW(r, 0x92) == (u8)W(0x412)) {   /* what it goes over into, whatever its background's program says; not while that one is being loaded */
      W(GO_ON) = m->then && m->then->header ? 1 : 0;
      W(GO_ON - 4) = W(GO_ON) ? (u16)m->then->header : 0;
      W(GO_ON - 2) = W(GO_ON) ? (u16)(m->then->header >> 16) : 0;
    }
    Inst *s = m && t ? inst_of(m, ct.rec[u].number, ct.rec[u ^ 1].number) : NULL;
    const JVal *last = tried ? tried : scene_given();
    const int fresh = s && (s->v != last || ct.scene.self != s->self || ct.scene.target != s->target || t != ct.scene.done);   /* the events of this tick were not given yet */
    if (s && !s->bad) {
      if (m->effects) for (int i = s->nact - 1; i >= 0; i--) actor_draw(s, &s->act[i], t, u, shake, m);   /* a later one stands over those before it */
      else for (int i = 0; i < s->nact; i++) actor_draw(s, &s->act[i], t, u, shake, NULL);
      for (int i = 0; i < s->nev; i++) {
        const Event *e = &s->ev[i];
        if (e->layer >= 0) {
          if (t < e->t) continue;
          const int k = (t < e->t1 ? t : e->t1) - e->t, o = e->layer ? 0xAA : 0xA2;
          W(o) = moved(W(o), (u ? 1 : -1) * e->x * k);
          W(o + 4) = moved(W(o + 4), e->y * k);
        } else if (fresh && t == e->t) {
          const JVal *q;
          if ((q = j_get(e->v, "sound"))) ct_sound(q, m->pack, u);
          if ((q = j_get(e->v, "shake"))) shake_add(j_int(e->v, "shake", 0), j_int(e->v, "ticks", 12));
          if ((q = j_get(e->v, "flash"))) {
            u8 c[3] = {255, 255, 255};
            hexc(q->str, c);
            flash_add(c[0] | (u32)c[1] << 8 | (u32)c[2] << 16, j_int(e->v, "ticks", 10));
          }
        }
      }
    }
    ct.scene.move = s ? o.move + 1 : 0;
    if (s) { ct.scene.part = o.kind; ct.scene.link = o.link; ct.scene.self = s->self; ct.scene.target = s->target; ct.scene.done = t; }
    tried = s && s->v != m->v ? s->v : NULL;
    if (shake) W(0xA2) = (u16)(W(0xA2) + (unsigned)shake);
  }
  EACH(Flash, q, flashes) if (q->ticks) { flat(q->rgb, (int)(255LL * q->ticks / q->all), ER_MIX, SCENE_TOP, SCENE_END, 1); q->ticks--; }
  if (run_dark()) flat(0, 255, ER_MIX, 0, 224, 0);
  art_ahead();
  if (!game_pace) pictures_show();
}

/* ---- the stance ------------------------------------------------------------------------------------------------------------------------------ */
/* "stance": {"0": image, "1": [image, image, ...], "every": 8}: the ten poses of the fighter between the exchanges */
typedef struct { int number, pose, n; Image im[16]; } Stance;
static Stance *stance[64];
static Stance *stance_of(const Fighter *f, int pose) {
  int free_at = -1;
  for (int i = 0; i < 64; i++) {
    if (!stance[i]) { if (free_at < 0) free_at = i; continue; }
    if (stance[i]->number == f->number && stance[i]->pose == pose) return stance[i];
  }
  if (free_at < 0) {                                      /* old fighters' pictures go */
    for (int i = 0; i < 64; i++)
      if (stance[i]->number != ct.rec[0].number && stance[i]->number != ct.rec[1].number) {
        for (int k = 0; k < stance[i]->n; k++) image_free(&stance[i]->im[k]);
        free(stance[i]);
        stance[i] = NULL;
        free_at = i;
      }
    if (free_at < 0) return NULL;
  }
  Stance *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->number = f->number;
  s->pose = pose;
  char name[20];
  const Pack *p = NULL;
  snprintf(name, sizeof name, "stance.%d", pose);
  const JVal *v = ent_get(f->e, name, &p);
  if (!v) ;                                               /* not his own: the game draws it, and on_pieces() what stands for it */
  else if (v->type == J_ARR) { for (const JVal *q = v->child; q && s->n < 16; q = q->next) if (!image_make(&s->im[s->n], q, p, f->number, f->number)) s->n++; }
  else if (!image_make(&s->im[0], v, p, f->number, f->number)) s->n = 1;
  orig_close();
  return stance[free_at] = s;
}
void stance_clear(void);
void stance_clear(void) {
  for (int i = 0; i < 64; i++)
    if (stance[i]) { for (int k = 0; k < stance[i]->n; k++) image_free(&stance[i]->im[k]); free(stance[i]); stance[i] = NULL; }
}
int stance_draw(int r, int pose, int x, int y) {
  const Fighter *f = fighter_by(ct.rec[r].number);
  if (!f || !f->own_stance || pose < 0 || pose > 9) return 0;
  Stance *s = stance_of(f, pose);
  if (!s || !s->n) return 0;
  const int every = int_of(ent_num(f->e, "stance.every", 8));
  Image *im = &s->im[W(0xA) / (every > 0 ? every : 8) % s->n];
  Image *shown = im->second && RW(r, R_SECOND) ? im->second : im;
  if (shown->sized) { posed.im = im; posed.rec = r; return 0; }    /* the game goes on and draws its pieces: on_pieces() puts it there */
  im = shown;
  u32 pal[256];
  ErPicture e = {.alpha = 255, .windowed = 1, .x0 = 0, .x1 = VID_W, .y0 = 0, .y1 = VID_H};
  if (im->index) {
    memcpy(pal, im->pal, sizeof pal);
    if (im->body >= 0)                                    /* the colours on the screen now, with the game's own flashes */
      for (int i = 1; i < 16; i++) {
        u32 v = vid_palette()[128 + 16 * r + i];
        if (im->pal_bits == 8) v = (v << 3 & 0xF8F8F8) | (v >> 2 & 0x070707);
        pal[im->body + i] = v;
      }
    e.pal = pal;
  }
  x = (s16)(u16)(x << 7) >> 7;                            /* 9 bits on the screen, from the left edge for side 1 */
  place(&e, im, 255 - x, y, 1, 1, 0, 0, r == 0);
  picture_next(&e);
  return 1;
}

/* ---- the pictures on their way to the screen, for a saved state ------------------------------------------------------------------------------ */
/* What a tick makes is on the screen one picture later. A state is written in between, so it takes them along, each with the name of its
 * image: without them the first picture after a load would lack every one of them. */
static int holds(Image *im, const void *key, Passing *o) {
  for (int k = 0; im && k < 2; k++, im = im->second)
    if (key == im->src || key == im->tiles || key == im->index || key == im->rgba) { o->second = k; return 1; }
  return 0;
}
static int image_from(const void *key, Passing *o) {
  if (!key) return 0;
  if (holds(&dot, key, o)) { o->of = OF_FLAT; return 1; }
  for (int i = 0; i < fighter_count(); i++) {
    const Fighter *f = fighter_at(i);
    for (int k = 0; k < f->nart; k++)
      if (holds(&f->art[k].im, key, o)) { o->of = OF_ART; o->number = f->number; o->at = f->art[k].piece; o->in = f->art[k].in; return 1; }
  }
  for (int i = 0; i < 64; i++)
    for (int k = 0; stance[i] && k < stance[i]->n; k++)
      if (holds(&stance[i]->im[k], key, o)) { o->of = OF_STANCE; o->number = stance[i]->number; o->in = stance[i]->pose; o->n = k; return 1; }
  for (int i = 0; i < ninst; i++)
    for (int k = 0; k < inst[i]->nimg; k++) {
      if (!holds(&inst[i]->img[k], key, o)) continue;
      o->of = OF_SCENE; o->number = inst[i]->self; o->target = inst[i]->target; o->n = k; o->name = inst[i]->name[k];
      for (o->move = 0; o->move < move_count(); o->move++)
        for (o->part = 0; o->part < SCENE_KINDS; o->part++) {
          o->link = 0;
          for (const MoveScene *s = &move_at(o->move)->scene[o->part]; s; s = s->then, o->link++) if (s->v == inst[i]->v) return 1;
        }
      return 0;                                           /* one that a tool tries */
    }
  int what = -1, attr = 0;
  if (!holds(run_button(&what, &attr), key, o)) return 0;
  o->of = OF_BUTTON; o->n = what; o->in = attr;
  return 1;
}
static Image *image_by(const Passing *q) {
  Fighter *f = q->of == OF_ART || q->of == OF_STANCE ? fighter_by(q->number) : NULL;
  if (q->of == OF_FLAT) return &dot;
  if (q->of == OF_BUTTON && q->n >= 0) { int what = q->n, attr = q->in; return run_button(&what, &attr); }
  if (q->of == OF_ART && f) {
    art_ready(f);
    for (int i = 0; i < f->nart; i++) if (f->art[i].piece == q->at && f->art[i].in == q->in) return &f->art[i].im;
  }
  if (q->of == OF_STANCE && f && q->in >= 0 && q->in <= 9) {
    Stance *s = stance_of(f, q->in);
    return s && q->n >= 0 && q->n < s->n ? &s->im[q->n] : NULL;
  }
  if (q->of == OF_SCENE) {
    const MoveScene *m = scene_at(move_at(q->move), q->part, q->link);
    Inst *s = m && m->v ? inst_of(m, q->number, q->target) : NULL;
    const int n = !s || s->bad ? -1 : q->name ? img_named(s, q->name) : q->n >= 0 && q->n < s->nimg && !s->name[q->n] ? q->n : -1;
    return n >= 0 ? &s->img[n] : NULL;
  }
  return NULL;
}
int picture_out(int i, Passing *o) {
  const ErPicture *p;
  const VidFigure *f;
  const List *l = &list[game_pace ? now : now ^ 1];
  int nf, n = vid_pictures(&p, &f, &nf);
  if (!game_pace) n = nf = 0;                             /* every picture begins without any */
  memset(o, 0, sizeof *o);
  o->shown = i < n + nf;
  if (!o->shown) { i -= n + nf; p = l->p; n = l->n; f = l->fig; nf = l->nfig; }
  if (i >= n + nf) return 0;
  o->figure = i >= n;
  const u32 *pal;
  const ErSource *src;
  if (o->figure) { i -= n; o->f = f[i]; src = f[i].src; pal = src ? NULL : o->shown ? f[i].pal : l->figpal[i]; }
  else { o->p = p[i]; src = p[i].src; pal = p[i].pal && !o->shown ? l->pal[i] : p[i].pal; }
  if ((o->colors = pal != NULL)) memcpy(o->pal, pal, sizeof o->pal);
  if (src && (o->follow = src->follow)) memcpy(o->rest, src->rest, sizeof o->rest);
  return image_from(src ? (const void *)src : o->figure ? (const void *)o->f.tiles : o->p.index ? (const void *)o->p.index : (const void *)o->p.rgba, o) ? 1 : -1;
}
void picture_in(const Passing *q) {                        /* what it says comes from a file: nothing of it may lead out of a list */
  if (q->shown && !game_pace) return;
  Image *im = image_by(q);
  if (im && q->second) im = im->second;
  if (!im) return;
  const int numbers = q->figure ? !im->sized && !im->rgba : !im->sized, whole = !q->figure && im->pal_bits == 8 && (numbers || (im->src ? !im->src->smooth : im->smooth < 1));
  if (!numbers && !im->src && !image_source(im, NULL)) return;
  if (!numbers) er_source_rest(im->src, q->follow && !im->own ? q->rest : NULL);
  u32 pal[256];
  for (int i = 0; i < 256; i++) pal[i] = whole ? q->pal[i] : q->pal[i] & 0x1F1F1F;
  const int other = q->shown || !game_pace;
  now ^= other;
  if (q->figure) {
    VidFigure f = q->f;
    f.src = numbers ? NULL : im->src;
    f.tiles = numbers ? image_tiles(im) : NULL;
    f.pal = numbers ? pal : NULL;
    if (numbers) { f.w = (im->w + 7) & ~7; f.h = (im->h + 7) & ~7; f.body = f.body < 0 || f.body > 240 ? -1 : f.body; }
    f.flags &= ER_HFLIP | ER_VFLIP; f.level &= 3; f.row &= 7; f.end = f.end < 0 || f.end > VID_H ? 0 : f.end; f.stays = f.stays != 0;
    if (!out_of_view(im, f.x, f.y) && (!numbers || (f.tiles && q->colors))) figure_next(&f);
  } else {
    ErPicture p = q->p;
    int ok = p.mode <= ER_MUL && (q->colors || !im->index);
    p.w = im->w; p.h = im->h; p.index = im->index; p.rgba = im->rgba; p.pal_bits = (u8)im->pal_bits;
    p.src = numbers ? NULL : im->src;
    p.fine = p.src && er_source_scale(p.src) > 1.001;
    p.pal = q->colors ? pal : NULL;
    if (ok) picture_next(&p);
  }
  now ^= other;
}
void pictures_in_end(void) { if (game_pace) { pictures_show(); now ^= 1; } }   /* those that were there are there again, the others wait for the game's upload */
