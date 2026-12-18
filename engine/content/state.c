/* state.c - what of the packs a saved state holds (content.h), and how a running game goes on when the packs are loaded afresh. Everything
 * is written by name - a fighter, a move, a scene, a counter - never by its place or its address, for those are another one's as soon as
 * a pack changes. Read back, a state either fits the packs that are loaded, every name in it found and what it was in the middle of
 * still the same, or it is refused with the reason and nothing has changed. Holds no game data. */
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ct.h"
#include "song.h"
#include "sprites.h"
#include "wav.h"

static const char MAGIC[8] = "YYCT003";
enum { SELECT = 0x24E, SELECT_N = 10, TEXT_AT = 0x476, NAMES = RECS + RECS + SELECT_N };   /* the two teams' fighters stand there by number */
static const u16 SCENE_AT[4] = {0x410, 0x1090, 0x1210, 0x47A};       /* where the game keeps a scene's address: on the screen, either record's, the one it goes over into */
static char why[400];
const char *content_state_why(void) { return why; }

/* ---- what it holds --------------------------------------------------------------------------------------------------------------------------- */
typedef struct { const char *move; int kind, link, need, text; uint64_t sum; } SceneRef;   /* need: the battle plays it or is about to; text: how far its text list is read, -1: no text is left */
typedef struct {
  int on, npack, ncounter, nbuff;
  const char **pack, **counter;
  uint64_t *pack_sum, song_sum, step_sum;
  u8 *pack_used;
  float (*value)[RECS];
  Buff *buff;
  Split *split;
  Shake *shake;
  Flash *flash;
  int nsplit, nshake, nflash;
  CtState ct;                                              /* the numbers in it; what is a place in a list comes from the names: */
  const char *who[RECS], *move[RECS], *armed[RECS], *number[NAMES], *shown[18], *battle, *stage, *song, *song_next, *chapter, *run_battle, *edit, *edit_say, *picked, *given, *entry;
  int number_was[NAMES], origin[NAMES], code[2 * RECS], stage_from, menu, at_is;   /* the original one a fighter came from; the command a move stands on; was the select screen on; is scene.at the one on the screen */
  SceneRef scene[4];
  int npicture;
  struct { const char *who, *target, *move; Passing p; } *picture;
} State;
static void state_free(State *s) { free(s->pack); free(s->counter); free(s->pack_sum); free(s->pack_used); free(s->value); free(s->buff); free(s->split); free(s->shake); free(s->flash); free(s->picture); memset(s, 0, sizeof *s); }

/* the numbers, and between what a file may have them: X(field, least, most) */
#define ANY_LOW (-0x7FFFFFFF)
#define ANY_HIGH 0x7FFFFFFF
#define INTS(X) \
  X(exchange, 0, ANY_HIGH) X(main_was, 0, 0xFFFF) X(sub_was, 0, 0xFFFF) X(main_seen, 0, 0xFFFF) \
  X(run.state, 0, RUN_LAST) X(run.shown, 0, ANY_HIGH) X(run.step, 0, 1 << 20) X(run.over, 0, 1) X(run.picks, 0, ANY_HIGH) X(run.dark, 0, 1) \
  X(run.say.loaded, 0, 1) X(run.say.original, 0, 1) X(run.say.page, 0, ANY_HIGH - 1) X(run.say.from, 0, ANY_HIGH) X(run.say.line, 0, 4) X(run.say.shown, 0, 1 << 20) \
  X(run.say.wait, ANY_LOW, ANY_HIGH - 1) X(run.say.clear, 0, 4) X(run.say.over, 0, 1) X(run.say.told, 0, ANY_HIGH) X(run.say.begun, 0, 1) \
  X(scene.kind, -1, 0xFFFF) X(scene.from, -(1 << 24), 1 << 24) X(scene.t, ANY_LOW, ANY_HIGH) X(scene.part, 0, SCENE_KINDS - 1) X(scene.link, 0, ANY_HIGH) \
  X(scene.self, 0, 0xFFFF) X(scene.target, 0, 0xFFFF) X(scene.done, ANY_LOW, ANY_HIGH)
#define REC_INTS(X) X(number, 0, 0xFFFF) X(active, 0, 1) X(armed_as, 0, DIRS * BUTTONS) X(as, 0, DIRS * BUTTONS) X(entered, 0, 1) X(hp, 0, 0xFFFF) X(turn, 0, 0xFF) X(after, 0, 1)
#define PLAN_INTS(X) X(dir, 0, DIRS - 1) X(but, 0, BUTTONS - 1) X(ticks, 0, ANY_HIGH) X(hold, 0, ANY_HIGH)
#define SPLIT_INTS(X) X(rec, 0, RECS - 1) X(left, 0, ANY_HIGH) X(every, 1, ANY_HIGH) X(wait, 1, ANY_HIGH) X(amount, -0x7FFF, 0x7FFF)
#define SHAKE_INTS(X) X(x, ANY_LOW, ANY_HIGH) X(ticks, 0, ANY_HIGH)
#define FLASH_INTS(X) X(ticks, 0, ANY_HIGH) X(all, 1, ANY_HIGH)
#define BUFF_INTS(X) X(on, 0, 1) X(rec, 0, RECS - 1) X(what, BF_STAT, BF_TAKEN) X(index, -1, 6) X(exchanges, ANY_LOW + 1, ANY_HIGH) X(ticks, ANY_LOW + 1, ANY_HIGH) X(line, 0, ANY_HIGH) X(told, 0, 1)

/* a picture on its way: its place in the list is the game's to say and any number may stand there; picture_in() looks at them */
#define PASSING(X) X(shown) X(figure) X(of) X(second) X(number) X(target) X(part) X(link) X(n) X(in) X(colors) X(follow)
#define FIGURE(X) X(x) X(y) X(flags) X(level) X(row) X(body) X(before) X(end) X(stays)
#define PICTURE(X) X(mode) X(alpha) X(windowed) X(tint_by) X(tint[0]) X(tint[1]) X(tint[2]) X(cx) X(cy) X(ox) X(oy) X(x0) X(y0) X(x1) X(y1)

/* ---- written -------------------------------------------------------------------------------------------------------------------------------------- */
static struct { u8 *b; size_t n, cap; int bad; } out;
static void raw(const void *p, size_t n) {
  if (out.n + n > out.cap) {
    size_t c = out.cap ? out.cap : 4096;
    while (c < out.n + n) c *= 2;
    u8 *q = realloc(out.b, c);
    if (!q) { out.bad = 1; return; }
    out.b = q; out.cap = c;
  }
  memcpy(out.b + out.n, p, n);
  out.n += n;
}
static void w32(int v) { raw(&v, 4); }
static void text(const char *s) { const int n = s ? (int)strlen(s) : 0; w32(n); raw(s ? s : "", (size_t)n + 1); }
static const char *ent_id(Kind k, int place) { const Ent *e = ent_at(k, place - 1); return e ? e->id : ""; }
static const char *move_id(int place, char o[24]) {
  const Move *m = move_at(place - 1);
  if (!m) return "";
  if (m->e) return m->e->id;
  snprintf(o, 24, "@%d/%s", m->who / 2, MOVE_NAME[m->code]);
  return o;
}
static const char *song_id(int ref, char o[24]) {          /* as song_ref counts them */
  if (ref > SONGS) return ent_id(K_SONG, ref - SONGS);
  snprintf(o, 24, "@%d", ref - 1);
  return ref > 0 ? o : "";
}
static int stage_from(int place) { const char *o = place > 0 ? ent_origin(ent_at(K_STAGE, place - 1)) : NULL; return o ? atoi(o + 1) : 0; }
static const char *fighter_id(int number) { const Fighter *f = fighter_by(number); return f ? f->e->id : ""; }
static u32 number_at(int i) { return i < 2 * RECS ? (u32)(0x1000 + (i & 1) * REC_STEP + (i < RECS ? R_NUMBER : R_KIND)) : SELECT + 2u * (u32)(i - 2 * RECS); }

/* what a scene is to the game: its length, what stands behind it, its texts. Two with the same sum play alike from any tick on */
static uint64_t sum_of(uint64_t h, const void *p, size_t n) { for (const u8 *b = p; n--; b++) h = (h ^ *b) * 1099511628211ull; return h; }
enum { SUM = 0x1505 };
static uint64_t scene_sum(u32 at, int *texts) {
  uint64_t h = SUM;
  u32 a = mem16(at + 16);
  *texts = 0;
  for (u32 i = 0; i < 16; i++) { const u8 b = mem8(at + i); h = sum_of(h, &b, 1); }
  if (!a) return h;
  for (a |= at & 0xFF0000; mem8(a) && *texts < 0x8000; a += 3, *texts += 3) {
    const int id = mem16(a + 1) / 2;
    const char *s = message_text(id);
    const u8 t = mem8(a);
    h = sum_of(h, &t, 1);
    h = s ? sum_of(h, s, strlen(s)) : sum_of(h, &id, sizeof id);
  }
  return h;
}
static u32 scene_word(int i) { return (u32)(W(SCENE_AT[i] + 2) & 0xFF) << 16 | W(SCENE_AT[i]); }
static void scene_write(int i) {
  const u32 at = scene_word(i);
  char name[24];
  int move, kind, link, texts = 0;
  if (!scene_is(at, &move, &kind, &link)) { text(""); return; }
  const uint64_t sum = scene_sum(at, &texts);
  const int from = i || !W(TEXT_AT) ? -1 : (u16)(W(TEXT_AT) - mem16(at + 16));
  text(move_id(move + 1, name));
  w32(kind); w32(link); w32(W(0) == 8 && (W(SCENE_ON) || W(2))); w32(from > texts ? -1 : from);
  raw(&sum, sizeof sum);
}
/* what the sound that is on reads: the notes, and how long each recording is */
static uint64_t wav_sum(uint64_t h, const JVal *v, const Pack *p) {
  const Wav *w = v ? ct_wav(v, p, NULL) : NULL;
  if (!w) return h;
  h = sum_of(h, &w->frames, sizeof w->frames);
  h = sum_of(h, &w->channels, sizeof w->channels);
  return sum_of(h, &w->rate, sizeof w->rate);
}
static uint64_t song_sum(int place) {
  const Ent *e = ent_at(K_SONG, place - 1);
  const Pack *p = NULL;
  uint64_t h = ent_sum(e);
  const JVal *v = ent_get(e, "file", &p);
  if (v) h = wav_sum(h, v, p);
  v = ent_get(e, "instruments", &p);
  for (const JVal *i = v ? v->child : NULL; i; i = i->next) h = wav_sum(h, j_get(i, "sound"), p);
  return h;
}
static void used(const Ent *e) { for (; e; e = e->base) for (int i = 0; i < e->nlayer; i++) e->layer[i].pack->used = 1; }
static void used_fighter(int number) { const Fighter *f = fighter_by(number); if (f) used(f->e); }
static void used_move(int place) { const Move *m = move_at(place - 1); if (m) used(m->e); }
static void used_now(void) {                               /* the packs that have a hand in what is on */
  for (int i = 0; i < packs_count(); i++) ((Pack *)packs_at(i))->used = 0;
  for (int i = 0; i < NAMES; i++) if (W(number_at(i)) >= FIGHTER_NEW) used_fighter(W(number_at(i)));
  for (int r = 0; r < RECS; r++) { if (ct.rec[r].active) used_fighter(ct.rec[r].number); used_move(ct.rec[r].move); used_move(ct.rec[r].armed); }
  for (int i = 0; i < 18 && W(0) == 4; i++) used_fighter(select_shown(i));
  for (int i = 0; i < 4 && W(0) == 8 && (W(SCENE_ON) || W(2)); i++) { int m, k, l; if (scene_is(scene_word(i), &m, &k, &l)) used_move(m + 1); }
  used(ent_at(K_BATTLE, ct.battle - 1)); used(ent_at(K_STAGE, ct.stage - 1)); used(ent_at(K_SONG, ct.song - 1));
  if (ct.run.state > RUN_MENU) { used(ent_at(K_CHAPTER, ct.run.chapter - 1)); used(ent_at(K_BATTLE, ct.run.battle - 1)); }
  if (ct.run.state == RUN_EDIT) used(ent_at(K_CHAPTER, ct.run.edit_say - 1));
  used(ent_at(K_BATTLE, ct.run.edit - 1));
  if (W(0) == 8) for (int i = 0; i < ent_count(K_RULE); i++) used(ent_at(K_RULE, i));
}
static void pictures_write(void) {
  Passing p;
  char id[24];
  int n = 0, rc;
  for (int i = 0; (rc = picture_out(i, &p)); i++) n += rc > 0;
  w32(n);
  for (int i = 0; (rc = picture_out(i, &p)); i++) {
    if (rc < 0) continue;
#define X(f) w32((int)p.f);
    PASSING(X)
#undef X
    text(fighter_id(p.number)); text(fighter_id(p.target)); text(p.of == OF_SCENE ? move_id(p.move + 1, id) : "");
    w32(p.name != NULL); text(p.name); raw(&p.at, 4);
    if (p.colors) raw(p.pal, sizeof p.pal);
    if (p.follow) raw(p.rest, sizeof p.rest);
#define X(m) w32((int)p.f.m);
    if (p.figure) { FIGURE(X) }
#undef X
#define X(m) w32((int)p.p.m);
    else { PICTURE(X) raw(p.p.m, sizeof p.p.m); }
#undef X
  }
}
static void state_write(void) {
  char name[24];
  out.n = 0;
  out.bad = 0;
  raw(MAGIC, sizeof MAGIC);
  w32(ct_on);
  if (!ct_on) return;
  used_now();
  w32(packs_count());
  for (int i = 0; i < packs_count(); i++) { const Pack *p = packs_at(i); text(p->id); raw(&p->sum, sizeof p->sum); w32(p->refused ? 0 : p->used); }
#define X(f, lo, hi) w32((int)ct.f);
  INTS(X)
#undef X
  raw(ct.heard, 4); raw(&ct.rng, 4);
  for (int r = 0; r < RECS; r++) {
#define X(f, lo, hi) w32((int)ct.rec[r].f);
    REC_INTS(X)
#undef X
    raw(&ct.rec[r].live, sizeof ct.rec[r].live);
    text(ct.rec[r].active ? fighter_id(ct.rec[r].number) : "");
    const Move *m = move_at(ct.rec[r].move - 1), *n = move_at(ct.rec[r].armed - 1);
    text(move_id(ct.rec[r].move, name)); w32(m ? m->code : 0);
    text(move_id(ct.rec[r].armed, name)); w32(n ? n->code : 0);
#define X(f, lo, hi) w32((int)ct.plan[r].f);
    PLAN_INTS(X)
#undef X
  }
  for (int i = 0; i < NAMES; i++) { const int n = W(number_at(i)); const Fighter *f = fighter_by(n); text(f ? f->e->id : ""); w32(n); w32(f ? f->origin : 0); }
  w32(W(0) == 4);
  for (int i = 0; i < 18; i++) text(ct.cell_show[i] ? fighter_id(select_shown(i)) : "");
  text(ent_id(K_BATTLE, ct.battle)); text(ent_id(K_STAGE, ct.stage)); w32(stage_from(ct.stage)); text(ent_id(K_SONG, ct.song));
  text(song_id(ct.song_next, name));
  text(ct.run.state == RUN_MENU || ct.run.state == RUN_SLIDE ? run_entry(ct.run.shown) : "");
  text(ct.run.state > RUN_MENU ? ent_id(K_CHAPTER, ct.run.chapter) : ""); text(ct.run.state > RUN_MENU ? ent_id(K_BATTLE, ct.run.battle) : ""); text(ent_id(K_BATTLE, ct.run.edit)); text(ct.run.state == RUN_EDIT ? ent_id(K_CHAPTER, ct.run.edit_say) : "");
  if (ct.run.picked && ct.run.picked - 1 < FIGHTER_NEW) snprintf(name, sizeof name, "@%d", (ct.run.picked - 1) / 2);
  text(!ct.run.picked ? "" : ct.run.picked - 1 < FIGHTER_NEW ? name : fighter_id(ct.run.picked - 1));
  const uint64_t song = song_sum(ct.song), step = run_sum();
  raw(&song, sizeof song); raw(&step, sizeof step);
  text(move_id(ct.scene.move, name)); w32(ct.scene.at && ct.scene.at == scene_word(0));
  for (int i = 0; i < 4; i++) scene_write(i);
  w32(counters());
  for (int i = 0; i < counters(); i++) { float *of; text(counter_at(i, &of)); raw(of, sizeof *of * RECS); }
  w32(buffs());
  for (int i = 0; i < buffs(); i++) {
    const Buff *b = buff_at(i);
#define X(f, lo, hi) w32((int)b->f);
    BUFF_INTS(X)
#undef X
    raw(&b->mul, 4); raw(&b->add, 4);
  }
#define X(f, lo, hi) w32(q->f);
  w32(splits.n);
  EACH(Split, q, splits) { SPLIT_INTS(X) }
  w32(shakes.n);
  EACH(Shake, q, shakes) { SHAKE_INTS(X) }
  w32(flashes.n);
  EACH(Flash, q, flashes) { FLASH_INTS(X) raw(&q->rgb, 4); }
#undef X
  pictures_write();
}
size_t content_state_size(void) { state_write(); return out.bad ? 0 : out.n; }
void content_state_save(void *to) { state_write(); if (!out.bad) memcpy(to, out.b, out.n); }

/* ---- read, believing nothing ------------------------------------------------------------------------------------------------------------------------- */
typedef struct { const u8 *p, *end; int bad; } In;
static void take(In *in, void *to, size_t n) {
  if ((size_t)(in->end - in->p) < n) { in->bad = 1; memset(to, 0, n); return; }
  memcpy(to, in->p, n);
  in->p += n;
}
static int r32(In *in, int lo, int hi) {
  int v;
  take(in, &v, 4);
  if (v < lo || v > hi) { in->bad = 1; return lo > 0 ? lo : hi < 0 ? hi : 0; }
  return v;
}
static const char *name(In *in) {
  const int n = r32(in, 0, ANY_HIGH - 1);
  if ((size_t)(in->end - in->p) < (size_t)n + 1 || in->p[n] || memchr(in->p, 0, (size_t)n)) { in->bad = 1; return ""; }
  const char *s = (const char *)in->p;
  in->p += n + 1;
  return s;
}
static float number(In *in) {
  float v;
  take(in, &v, 4);
  if (!(v >= -REAL_MOST && v <= REAL_MOST)) { in->bad = 1; return 0; }
  return v;
}
static int how_many(In *in, size_t least) { const int n = r32(in, 0, ANY_HIGH); if ((size_t)n > (size_t)(in->end - in->p) / least) { in->bad = 1; return 0; } return n; }
static int state_read(State *s, const void *from, size_t n) {
  In in = {(const u8 *)from + sizeof MAGIC, (const u8 *)from + n, 0};
  memset(s, 0, sizeof *s);
  if (n < sizeof MAGIC + 4 || memcmp(from, MAGIC, sizeof MAGIC)) return -1;
  s->on = r32(&in, 0, 1);
  if (!s->on) return in.bad || in.p != in.end ? -1 : 0;
  s->npack = how_many(&in, 17);
  s->pack = calloc((size_t)s->npack + 1, sizeof *s->pack);
  s->pack_sum = calloc((size_t)s->npack + 1, sizeof *s->pack_sum);
  s->pack_used = calloc((size_t)s->npack + 1, 1);
  if (!s->pack || !s->pack_sum || !s->pack_used) return -1;
  for (int i = 0; i < s->npack && !in.bad; i++) { s->pack[i] = name(&in); take(&in, &s->pack_sum[i], 8); s->pack_used[i] = (u8)r32(&in, 0, 1); }
#define X(f, lo, hi) s->ct.f = r32(&in, lo, hi);
  INTS(X)
#undef X
  take(&in, s->ct.heard, 4); take(&in, &s->ct.rng, 4);
  for (int r = 0; r < RECS; r++) {
#define X(f, lo, hi) s->ct.rec[r].f = (__typeof__(s->ct.rec[r].f))r32(&in, lo, hi);
    REC_INTS(X)
#undef X
    take(&in, &s->ct.rec[r].live, sizeof s->ct.rec[r].live);
    s->who[r] = name(&in);
    s->move[r] = name(&in); s->code[r] = r32(&in, 0, CODES - 1);
    s->armed[r] = name(&in); s->code[RECS + r] = r32(&in, 0, CODES - 1);
#define X(f, lo, hi) s->ct.plan[r].f = r32(&in, lo, hi);
    PLAN_INTS(X)
#undef X
  }
  for (int i = 0; i < NAMES; i++) { s->number[i] = name(&in); s->number_was[i] = r32(&in, 0, 0xFFFF); s->origin[i] = r32(&in, 0, 2 * 27); }
  s->menu = r32(&in, 0, 1);
  for (int i = 0; i < 18; i++) s->shown[i] = name(&in);
  s->battle = name(&in); s->stage = name(&in); s->stage_from = r32(&in, ANY_LOW, ANY_HIGH); s->song = name(&in); s->song_next = name(&in);
  s->entry = name(&in);
  s->chapter = name(&in); s->run_battle = name(&in); s->edit = name(&in); s->edit_say = name(&in); s->picked = name(&in);
  take(&in, &s->song_sum, 8); take(&in, &s->step_sum, 8);
  s->given = name(&in); s->at_is = r32(&in, 0, 1);
  for (int i = 0; i < 4; i++) {
    SceneRef *q = &s->scene[i];
    q->move = name(&in);
    if (!*q->move) continue;
    q->kind = r32(&in, 0, SCENE_KINDS - 1); q->link = r32(&in, 0, ANY_HIGH); q->need = r32(&in, 0, 1); q->text = r32(&in, -1, 0xFFFF);
    take(&in, &q->sum, 8);
  }
  s->ncounter = how_many(&in, 5 + 4 * RECS);
  s->counter = calloc((size_t)s->ncounter + 1, sizeof *s->counter);
  s->value = calloc((size_t)s->ncounter + 1, sizeof *s->value);
  if (!s->counter || !s->value) return -1;
  for (int i = 0; i < s->ncounter && !in.bad; i++) { s->counter[i] = name(&in); for (int r = 0; r < RECS; r++) s->value[i][r] = number(&in); }
  s->nbuff = how_many(&in, 40);
  s->buff = calloc((size_t)s->nbuff + 1, sizeof *s->buff);
  if (!s->buff) return -1;
  for (int i = 0; i < s->nbuff && !in.bad; i++) {
    Buff *b = &s->buff[i];
#define X(f, lo, hi) b->f = r32(&in, lo, hi);
    BUFF_INTS(X)
#undef X
    b->mul = number(&in); b->add = number(&in);
  }
  s->nsplit = how_many(&in, 20);
  s->split = calloc((size_t)s->nsplit + 1, sizeof *s->split);
#define X(f, lo, hi) q->f = r32(&in, lo, hi);
  for (int i = 0; s->split && i < s->nsplit; i++) { Split *q = &s->split[i]; SPLIT_INTS(X) }
  s->nshake = how_many(&in, 8);
  s->shake = calloc((size_t)s->nshake + 1, sizeof *s->shake);
  for (int i = 0; s->shake && i < s->nshake; i++) { Shake *q = &s->shake[i]; SHAKE_INTS(X) }
  s->nflash = how_many(&in, 12);
  s->flash = calloc((size_t)s->nflash + 1, sizeof *s->flash);
  for (int i = 0; s->flash && i < s->nflash; i++) { Flash *q = &s->flash[i]; FLASH_INTS(X) take(&in, &q->rgb, 4); }
#undef X
  if (!s->split || !s->shake || !s->flash) return -1;
  s->npicture = in.p == in.end ? 0 : how_many(&in, 100);   /* one written before they were kept ends here: it goes on without them */
  s->picture = calloc((size_t)s->npicture + 1, sizeof *s->picture);
  if (!s->picture) return -1;
  for (int i = 0; i < s->npicture && !in.bad; i++) {
    Passing *p = &s->picture[i].p;
#define X(f) p->f = (__typeof__(p->f))r32(&in, INT_MIN, ANY_HIGH);
    PASSING(X)
#undef X
    s->picture[i].who = name(&in); s->picture[i].target = name(&in); s->picture[i].move = name(&in);
    const int named = r32(&in, 0, 1);
    p->name = name(&in);
    if (!named) p->name = NULL;
    take(&in, &p->at, 4);
    if (p->colors) take(&in, p->pal, sizeof p->pal);
    if (p->follow) take(&in, p->rest, sizeof p->rest);
#define X(m) p->f.m = r32(&in, INT_MIN, ANY_HIGH);
    if (p->figure) { FIGURE(X) }
#undef X
#define X(q) p->p.q = (__typeof__(p->p.q))r32(&in, INT_MIN, ANY_HIGH);
    else { PICTURE(X) take(&in, p->p.m, sizeof p->p.m); }
#undef X
  }
  return in.bad || in.p != in.end ? -1 : 0;
}
/* a state of 1.2: its memory as it was, with places in lists for names. It fits only where every entry is still the one in its place */
typedef struct {
  struct { int number, active, move, armed; Block live; u8 armed_as, as; int entered; u16 hp; u8 turn, after; float var[16]; } rec[RECS];
  struct { int on, rec, what, index; float mul, add; int exchanges, ticks, rule; } buff[32];
  int cell_show[18], exchange, main_was, sub_was, main_seen, battle;
  Run run;
  int stage;
  struct { int dir, but, ticks, hold; } plan[RECS];
  struct { int rec, left, every, wait, amount; } split;
  struct { int x, ticks; } shake;
  struct { u32 rgb; int ticks, all, rec; } flash;
  struct { u32 at; int kind, from, t; } scene;
  u8 heard[4];
  int song, song_next;
  u32 rng, packs;
} Old;
_Static_assert(sizeof(Old) == 1832, "as 1.2 wrote it");
static u32 old_sum(void) {
  u32 h = 2166136261u;
  for (int k = 0; k < K_KINDS; k++)
    for (int i = 0; i < ent_count((Kind)k); i++) for (const char *s = ent_at((Kind)k, i)->id; ; s++) { h = (h ^ (u8)*s) * 16777619u; if (!*s) break; }
  return h;
}

/* ---- what its names are now ------------------------------------------------------------------------------------------------------------------------- */
typedef struct { CtState ct; int number[NAMES]; u32 scene[4]; int text; } Now;
static int no(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int no(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(why, sizeof why, fmt, ap);
  va_end(ap);
  return -1;
}
static int place_of(Kind k, const char *id) { const Ent *e = *id ? ent_find(k, id, NULL) : NULL; return e ? e->index + 1 : 0; }
static int song_of(const char *id) { const int i = place_of(K_SONG, id); return i ? SONGS + i : *id == '@' ? atoi(id + 1) % SONGS + 1 : 0; }
static int move_of(const char *id) {                       /* its place + 1, without a word when it is not there */
  int who, code = -1;
  char part[24];
  const Move *m = NULL;
  if (*id == '@') { if (sscanf(id, "@%d/%23s", &who, part) == 2 && who >= 0 && who <= 27 && (code = move_code(part)) >= 0) m = move_orig(2 * who, code); }
  else if (*id && ent_find(K_MOVE, id, NULL)) m = move_get(id, NULL, 0);
  return m ? m->index + 1 : 0;
}
static int kind_of(int variant) { return variant < 0x28 ? variant : mem16(0x8BBABAu + (u32)variant - 0x28); }
/* the original scene of the command a move stood on that is gone: the game goes on with that one */
static u32 command_scene(const State *s, const Now *n, const char *move, int first) {
  for (int k = 0; k < 2 * RECS; k++) {
    const int at = k ^ first, r = at % RECS;
    if (!strcmp(move, at < RECS ? s->move[r] : s->armed[r])) return orig_header(kind_of(n->ct.rec[r].number), s->code[at]);
  }
  return orig_header(0, 0);
}
/* strict: for a saved state, all of it or nothing: -1 with the reason in `why`. Otherwise (the packs were loaded afresh under a running
 * game) what is gone gives way to the original it came from */
static int resolve(const State *s, Now *n, int strict) {
  memset(n, 0, sizeof *n);
  n->ct = s->ct;
  CtState *c = &n->ct;
  c->battle = c->stage = c->song = c->song_next = 0;
  memset(c->cell_show, 0, sizeof c->cell_show);
  if (strict)
    for (int i = 0; i < s->npack; i++)
      if (s->pack_used[i] && !pack_named(s->pack[i])) return no("it was made with the pack \"%.60s\", which is not loaded", s->pack[i]);
  for (int i = 0; i < NAMES; i++) {
    const Fighter *f = *s->number[i] ? fighter_named(s->number[i], NULL) : NULL;
    const int was = s->number_was[i], own = was >= FIGHTER_NEW;
    n->number[i] = was;
    if (strict && own && !f) return no("the fighter \"%.60s\" is in it, and no pack that is loaded has one of that name", s->number[i]);
    if (strict && f && f->origin != s->origin[i]) return no("the fighter \"%.60s\" is in it, who now comes from another one of the game's (@%d, not @%d)", s->number[i], f->origin / 2, s->origin[i] / 2);
    if (own) n->number[i] = f ? f->number : i >= RECS && i < 2 * RECS ? kind_of(s->origin[i]) : s->origin[i];
  }
  for (int r = 0; r < RECS; r++) {
    RecState *q = &c->rec[r];
    const Fighter *f = *s->who[r] ? fighter_named(s->who[r], NULL) : NULL;
    if (strict && q->active && q->number >= FIGHTER_NEW && !f) return no("the fighter \"%.60s\" is in it, and no pack that is loaded has one of that name", s->who[r]);
    if (f) q->number = f->number; else if (q->number >= FIGHTER_NEW) q->number = n->number[r], q->active = 0;
    q->move = move_of(s->move[r]);
    q->armed = move_of(s->armed[r]);
    for (int k = 0; k < 2; k++) {
      const char *id = k ? s->armed[r] : s->move[r];
      int *m = k ? &q->armed : &q->move;
      if (strict && *id && !*m) return no("the move \"%.60s\" is being made in it, and no pack that is loaded has one of that name", id);
      if (!*m || move_at(*m - 1)->code == s->code[k * RECS + r]) continue;
      if (strict) return no("the move \"%.60s\" is being made in it, which now stands on another command of the game", id);
      *m = 0;
    }
  }
  for (int i = 0; i < 18; i++) {
    const Fighter *f = *s->shown[i] ? fighter_named(s->shown[i], NULL) : NULL;
    if (strict && s->menu && *s->shown[i] && !f) return no("the select screen shows the fighter \"%.60s\" in it, and no pack that is loaded has one of that name", s->shown[i]);
    c->cell_show[i] = f ? f->number : 0;                   /* its number for now; select_show() knows the place */
  }
  static const struct { Kind k; const char *what; } OF[6] = {{K_BATTLE, "battle"}, {K_STAGE, "stage"}, {K_SONG, "song"}, {K_CHAPTER, "chapter"}, {K_BATTLE, "battle"}, {K_BATTLE, "battle"}};
  const char *id[7] = {s->battle, s->stage, s->song, s->chapter, s->run_battle, s->edit, s->edit_say};
  int *to[7] = {&c->battle, &c->stage, &c->song, &c->run.chapter, &c->run.battle, &c->run.edit, &c->run.edit_say}, gone = 0;
  for (int i = 0; i < 7; i++) {
    *to[i] = place_of(i < 6 ? OF[i].k : K_CHAPTER, id[i]);
    if (!*id[i] || *to[i]) continue;
    if (strict) return no("the %s \"%.60s\" is on in it, and no pack that is loaded has one of that name", i < 6 ? OF[i].what : "chapter", id[i]);
    gone |= i > 2;
  }
  c->song_next = song_of(s->song_next);
  if (strict && *s->song_next && !c->song_next) return no("the song \"%.60s\" comes next in it, and no pack that is loaded has one of that name", s->song_next);
  if (c->stage && stage_from(c->stage) != s->stage_from) {
    if (strict) return no("the stage \"%.60s\" is on in it, which now comes from another one of the game's", s->stage);
    c->stage = 0;
  }
  if (strict && c->song && song_sum(c->song) != s->song_sum) return no("the song \"%.60s\" is playing in it, and that song was changed since", s->song);
  const Fighter *f = *s->picked ? fighter_named(s->picked, NULL) : NULL;
  c->run.picked = f ? f->number + 1 : *s->picked == '@' ? 2 * (atoi(s->picked + 1) % 28) + 1 : 0;
  if (strict && *s->picked && !c->run.picked) return no("the fighter \"%.60s\" was chosen in it, and no pack that is loaded has one of that name", s->picked);
  if (*s->entry) {
    const int e = run_entry_of(s->entry);
    if (strict && e < 0) return no("the menu shows \"%.60s\" in it, and no pack that is loaded has one of that name", s->entry);
    if (e < 0) gone = 1; else c->run.shown = e;
  } else c->run.shown = 0;
  if (!gone && !run_fits(&c->run, s->step_sum)) {
    if (strict) return no("the chapter \"%.60s\" is on in it, and the step it stands at was changed since", c->run.state == RUN_EDIT ? s->edit_say : s->chapter);
    gone = 1;
  }
  if (gone) c->run = (Run){.state = c->run.state >= RUN_FADE && c->run.state <= RUN_SAY ? RUN_BATTLE : RUN_NONE, .over = 1};   /* when this is over, back to the menu */

  for (int i = 0; i < 4; i++) {
    const SceneRef *q = &s->scene[i];
    if (!*q->move) continue;
    const Move *m = move_at(move_of(q->move) - 1);
    const MoveScene *k = scene_at(m, q->kind, q->link);
    int texts = 0;
    const int same = k && k->header >> 16 > SPACE_SHARED && k->header >> 16 <= SPACE_LAST && scene_sum(k->header, &texts) == q->sum;
    if (strict && q->need && !same) return no("a scene of the move \"%.60s\" is playing in it, and that scene was changed since", q->move);
    n->scene[i] = same ? k->header : m ? orig_header(kind_of(m->who), m->code) : command_scene(s, n, q->move, i == 2);
    if (!i && same && q->text >= 0 && q->text <= texts && q->text % 3 == 0) n->text = (u16)(mem16(k->header + 16) + q->text);
  }
  c->scene.at = s->at_is ? n->scene[0] : 0;
  c->scene.move = move_of(s->given);
  for (int r = RECS; r-- > 0;) {                           /* between whom: both are in the records, or have left them */
    if (s->ct.scene.self == s->number_was[r]) c->scene.self = n->number[r];
    if (s->ct.scene.target == s->number_was[r]) c->scene.target = n->number[r];
  }
  return 0;
}
static void counters_put(const State *s) {
  for (int i = 0; i < s->ncounter; i++)
    for (int k = 0; k < counters(); k++) {
      float *of;
      if (!strcmp(counter_at(k, &of), s->counter[i])) memcpy(of, s->value[i], sizeof s->value[i]);
    }
  for (int i = 0; i < s->nbuff; i++) if (s->buff[i].on) { Buff *b = buff_new(); if (b) *b = s->buff[i]; }
  for (int i = 0; i < s->nsplit; i++) if (s->split[i].left) split_add(s->split[i]);
  for (int i = 0; i < s->nshake; i++) shake_add(s->shake[i].x, s->shake[i].ticks);
  for (int i = 0; i < s->nflash; i++) { flash_add(s->flash[i].rgb, s->flash[i].ticks); if (s->flash[i].ticks && flashes.n) ((Flash *)flashes.v)[flashes.n - 1].all = s->flash[i].all; }
}
/* the records as they stand in the game's memory, where a state knows nothing of the packs */
static void records_take(void) { for (int r = 0; r < RECS; r++) { ct.rec[r].number = RW(r, R_NUMBER); ct.rec[r].hp = RW(r, R_HP); } }
static void own_scenes_end(void) {                         /* no address of a pack's scene may stay that is none */
  int m, k, l;
  for (int i = 0; i < 4; i++)
    if (scene_word(i) >> 16 > SPACE_SHARED && scene_word(i) >> 16 <= SPACE_LAST && !scene_is(scene_word(i), &m, &k, &l)) {
      const u32 h = i == 3 ? 0 : orig_header(0, 0);
      W(SCENE_AT[i]) = (u16)h;
      W(SCENE_AT[i] + 2) = (u16)(h >> 16);
      if (!i) W(TEXT_AT) = 0;
      if (i == 3) W(SCENE_AT[3] + 4) = 0;
    }
}
static void block_own(int r) { RW(r, R_BLOCK) = (u16)(mem16(game_table[TAB_MOVE_BLOCK] + (u32)RW(r, R_NUMBER) % FIGHTER_NEW) - 0xF29E); }
static void put_back(const State *s, const Now *n, int same) {   /* same: the packs in play are the very ones */
  ct = n->ct;
  rules_reset();
  counters_put(s);
  for (int i = 0; i < NAMES; i++) if (s->number_was[i] >= FIGHTER_NEW && W(number_at(i)) == s->number_was[i]) W(number_at(i)) = (u16)n->number[i];
  memset(ct.cell_show, 0, sizeof ct.cell_show);
  for (int i = 0; i < 18; i++) select_show(i, n->ct.cell_show[i]);
  for (int i = 0; i < 4; i++) {
    if (!*s->scene[i].move) continue;
    const int gone = n->scene[i] >> 16 <= SPACE_SHARED;
    W(SCENE_AT[i]) = i == 3 && gone ? 0 : (u16)n->scene[i];
    W(SCENE_AT[i] + 2) = (u16)((i == 3 && gone ? 0 : n->scene[i] >> 16) | (W(SCENE_AT[i] + 2) & 0xFF00));
    if (i == 3 && gone) W(SCENE_AT[3] + 4) = 0;
    if (!i) W(TEXT_AT) = (u16)n->text;
  }
  for (int r = 0; r < RECS; r++) {
    Fighter *f = ct.rec[r].active ? fighter_by(ct.rec[r].number) : NULL;
    if (f) fighter_ready(f);
    if (s->ct.rec[r].active && !ct.rec[r].active) block_own(r);
    else if (ct.rec[r].active && !same) live_armed(r);
  }
}
/* the pictures that were on their way; the image of one is found by its name, as it is now */
static void pictures_back(State *s) {
  for (int shown = 1; shown >= 0; shown--)
    for (int i = 0; i < s->npicture; i++) {
      Passing *p = &s->picture[i].p;
      const Fighter *f = *s->picture[i].who ? fighter_named(s->picture[i].who, NULL) : NULL, *t = *s->picture[i].target ? fighter_named(s->picture[i].target, NULL) : NULL;
      if ((p->shown != 0) != shown || (*s->picture[i].who && !f) || (*s->picture[i].target && !t)) continue;
      if (f) p->number = f->number;
      if (t) p->target = t->number;
      p->move = move_of(s->picture[i].move) - 1;
      picture_in(p);
    }
  pictures_in_end();
}
static int same_packs(const State *s) {
  for (int i = 0; i < s->npack; i++) { const Pack *p = s->pack_used[i] ? pack_named(s->pack[i]) : NULL; if (s->pack_used[i] && (!p || p->sum != s->pack_sum[i])) return 0; }
  return 1;
}

/* ---- 1.2's ---------------------------------------------------------------------------------------------------------------------------------------------- */
static int old_uses(const Old *o) {
  int n = o->battle || o->stage || o->song || o->run.state;
  for (int r = 0; r < RECS; r++) n |= o->rec[r].number >= FIGHTER_NEW || o->rec[r].active || o->rec[r].move || o->rec[r].armed;
  for (int i = 0; i < 18; i++) n |= o->cell_show[i];
  return n;
}
static int old_check(const Old *o, CtState *c, int *n_buff) {
  memset(c, 0, sizeof *c);
  *n_buff = 0;
  if (o->packs != old_sum()) return old_uses(o) ? no("it was made with other packs, or with these in another order, by version 1.2") : 1;
  int ok = 1, named = 0;
  for (int r = 0; r < RECS; r++) {
    RecState *q = &c->rec[r];
    *q = (RecState){.number = o->rec[r].number, .active = o->rec[r].active, .move = o->rec[r].move, .armed = o->rec[r].armed, .live = o->rec[r].live, .armed_as = o->rec[r].armed_as,
                    .as = o->rec[r].as, .entered = o->rec[r].entered, .hp = o->rec[r].hp, .turn = o->rec[r].turn, .after = o->rec[r].after};
    ok &= q->move >= 0 && q->move <= move_count() && q->armed >= 0 && q->armed <= move_count() && (q->number < FIGHTER_NEW || fighter_by(q->number));
    c->plan[r].dir = o->plan[r].dir; c->plan[r].but = o->plan[r].but; c->plan[r].ticks = o->plan[r].ticks; c->plan[r].hold = o->plan[r].hold;
    for (int i = 0; i < 16; i++) { const float v = o->rec[r].var[i]; named |= v != 0; ok &= v > -1e30f && v < 1e30f; }
#define X(f, lo, hi) ok &= q->f >= lo && q->f <= hi;
    REC_INTS(X)
#undef X
#define X(f, lo, hi) ok &= c->plan[r].f >= lo && c->plan[r].f <= hi;
    PLAN_INTS(X)
#undef X
  }
  for (int i = 0; i < 18; i++) { c->cell_show[i] = o->cell_show[i]; ok &= o->cell_show[i] >= 0 && o->cell_show[i] <= fighter_count(); }
  c->exchange = o->exchange; c->main_was = o->main_was; c->sub_was = o->sub_was; c->main_seen = o->main_seen;
  c->battle = o->battle; c->run = o->run; c->stage = o->stage; c->song = o->song; c->song_next = o->song_next;
  c->scene.at = o->scene.at; c->scene.kind = o->scene.kind; c->scene.from = o->scene.from; c->scene.t = o->scene.t;
  memcpy(c->heard, o->heard, sizeof c->heard);
  c->rng = o->rng;
#define X(f, lo, hi) ok &= c->f >= lo && c->f <= hi;
  INTS(X)
#undef X
  const struct { int v; Kind k; } at[7] = {{c->battle, K_BATTLE}, {c->stage, K_STAGE}, {c->song, K_SONG}, {c->run.chapter, K_CHAPTER}, {c->run.battle, K_BATTLE}, {c->run.edit, K_BATTLE}, {c->run.edit_say, K_CHAPTER}};
  for (int i = 0; i < 7; i++) ok &= at[i].v >= 0 && at[i].v <= ent_count(at[i].k);
  ok &= c->song_next >= 0 && c->song_next <= SONGS + ent_count(K_SONG) && c->run.picked >= 0 && c->run.picked <= 0x8000;
  ok &= !o->split.left || (o->split.left > 0 && (o->split.rec | 1) == 1 && o->split.amount >= -0x7FFF && o->split.amount <= 0x7FFF);
  for (int i = 0; i < 32; i++) {
    Buff b = {.on = o->buff[i].on, .rec = o->buff[i].rec, .what = o->buff[i].what, .index = o->buff[i].index, .exchanges = o->buff[i].exchanges, .ticks = o->buff[i].ticks};
    if (!b.on) continue;
#define X(f, lo, hi) ok &= b.f >= lo && b.f <= hi;
    BUFF_INTS(X)
#undef X
    ok &= o->buff[i].mul > -1e30f && o->buff[i].mul < 1e30f && o->buff[i].add > -1e30f && o->buff[i].add < 1e30f;
    ++*n_buff;
  }
  if (ok) { const Run was = ct.run; ct.run = c->run; const uint64_t sum = run_sum(); ct.run = was; ok = run_fits(&c->run, sum); }
  if (!ok) return no("it is damaged, or the packs were changed since");
  if (named && counters() != 1) return no("it holds counters of rules, and version 1.2 did not write which is which");
  return 0;
}
static void old_put(const Old *o, const CtState *c) {
  ct = *c;
  rules_reset();
  if (counters() == 1) { float *of; counter_at(0, &of); for (int r = 0; r < RECS; r++) for (int i = 0; i < 16; i++) if (o->rec[r].var[i] != 0) of[r] = o->rec[r].var[i]; }
  for (int i = 0; i < 32; i++) {
    Buff *b = o->buff[i].on ? buff_new() : NULL;
    if (b) *b = (Buff){.on = 1, .rec = o->buff[i].rec, .what = o->buff[i].what, .index = o->buff[i].index, .mul = o->buff[i].mul, .add = o->buff[i].add, .exchanges = o->buff[i].exchanges, .ticks = o->buff[i].ticks};
  }
  if (o->split.left) split_add((Split){o->split.rec, o->split.left, o->split.every > 0 ? o->split.every : 1, o->split.wait > 0 ? o->split.wait : 1, o->split.amount});
  shake_add(o->shake.x, o->shake.ticks);
  flash_add(o->flash.rgb, o->flash.ticks);
  if (o->flash.ticks > 0 && o->flash.all > 0 && flashes.n) ((Flash *)flashes.v)[0].all = o->flash.all;
  for (int r = 0; r < RECS; r++) { Fighter *f = ct.rec[r].active ? fighter_by(ct.rec[r].number) : NULL; if (f) fighter_ready(f); }
}

/* ---- content.h ------------------------------------------------------------------------------------------------------------------------------------------- */
int content_state_check(const void *from, size_t n) {
  *why = 0;
  if (n == sizeof(Old) && memcmp(from, MAGIC, sizeof MAGIC)) {
    Old *o = malloc(sizeof *o);
    CtState c;
    int b;
    if (!o) return no("there is no memory for it");
    memcpy(o, from, sizeof *o);
    const int rc = old_check(o, &c, &b);
    free(o);
    return rc < 0 ? -1 : 0;
  }
  if (n >= sizeof MAGIC && !memcmp(from, MAGIC, sizeof MAGIC - 1) && memcmp(from, MAGIC, sizeof MAGIC)) return no("a newer version of the game wrote it");
  State s = {0};
  Now now;
  int rc = state_read(&s, from, n);
  if (rc) no("what it holds of the packs is damaged");
  else if (s.on) rc = resolve(&s, &now, 1);
  state_free(&s);
  return rc;
}
void content_state_reset(void) {
  memset(&ct, 0, sizeof ct);
  rules_reset();
  scenes_again();
  if (ct_on) { records_take(); own_scenes_end(); }
  song_restore();
}
void content_state_load(const void *from, size_t n) {
  State s = {0};
  Now now;
  CtState c;
  int b;
  if (n == sizeof(Old) && memcmp(from, MAGIC, sizeof MAGIC)) {
    Old *o = malloc(sizeof *o);
    if (o) memcpy(o, from, sizeof *o);
    if (!o || !ct_on || old_check(o, &c, &b)) { free(o); content_state_reset(); return; }
    old_put(o, &c);
    free(o);
  } else {
    if (!ct_on || state_read(&s, from, n) || !s.on || resolve(&s, &now, 1)) { state_free(&s); content_state_reset(); return; }
    put_back(&s, &now, same_packs(&s));
  }
  scenes_again();
  own_scenes_end();
  run_script();
  song_restore();
  pictures_back(&s);
  state_free(&s);
}

/* ---- the packs loaded afresh under a running game ---------------------------------------------------------------------------------------------------------- */
typedef struct { size_t n; u8 b[]; } Kept;
void *state_keep(void) {
  const size_t n = content_state_size();
  Kept *k = n ? malloc(sizeof *k + n) : NULL;
  if (k) { k->n = n; content_state_save(k->b); }
  return k;
}
void state_back(void *kept) {
  Kept *k = kept;
  State s = {0};
  Now *now = malloc(sizeof *now);
  if (!k || !now || state_read(&s, k->b, k->n) || !s.on) content_state_reset();
  else {
    resolve(&s, now, 0);
    put_back(&s, now, 0);
    own_scenes_end();
    if (!ct_on) { for (int r = 0; r < RECS; r++) if (s.ct.rec[r].active) block_own(r); memset(&ct, 0, sizeof ct); }
    scenes_again();
    run_script();
    song_restore();
    if (ct_on) pictures_back(&s);
  }
  state_free(&s);
  free(now);
  free(k);
}
