/* pack.c - pack.h. Holds no game data. */
#include "pack.h"

#include <ctype.h>
#include <float.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "files.h"
#include "words.h"

const char *const KIND_NAME[K_KINDS] = {"fighters", "moves", "scenes", "battles", "stages", "songs", "sounds", "chapters", "rules"};
static Pack **packs;
static int npacks;
static Ent **ents[K_KINDS];
static int nents[K_KINDS], capents[K_KINDS];
static char *msg;
static size_t msgn, msgcap;
static int errors;

/* ---- messages ---------------------------------------------------------------------------------------------------------- */
static void put(const char *s) {
  const size_t n = strlen(s);
  if (msgn + n + 1 > msgcap) {
    const size_t cap = (msgcap ? msgcap * 2 : 4096) + n;
    char *q = realloc(msg, cap);
    if (!q) return;
    msg = q; msgcap = cap;
  }
  memcpy(msg + msgn, s, n + 1);
  msgn += n;
}
static void say(const char *level, const Pack *p, int line, const char *fmt, va_list ap) {
  va_list again;
  va_copy(again, ap);
  const int n = vsnprintf(NULL, 0, fmt, again);
  va_end(again);
  char *t = n < 0 ? NULL : malloc((size_t)n + 1), *esc = t ? malloc(6 * (size_t)n + 1) : NULL, *o = esc, head[200];
  if (esc) {
    vsnprintf(t, (size_t)n + 1, fmt, ap);
    for (const char *s = t; *s; s++) {
      if ((unsigned char)*s < 32) { o += snprintf(o, 7, "\\u%04x", (unsigned)(unsigned char)*s); continue; }
      if (*s == '"' || *s == '\\') *o++ = '\\';
      *o++ = *s;
    }
    *o = 0;
    snprintf(head, sizeof head, "{\"level\":\"%s\",\"pack\":\"%s\",\"line\":%d,\"text\":\"", level, p ? p->id : "", line);
    put(head);
    put(esc);
    put("\"}\n");
    fprintf(stderr, "yyh: %s%s%s", level, p ? " in pack " : "", p ? p->id : "");
    if (line) fprintf(stderr, ", line %d", line);
    fprintf(stderr, ": %s\n", t);
  }
  free(t);
  free(esc);
}
void ct_error(const Pack *p, int line, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt); say("error", p, line, fmt, ap); va_end(ap);
  errors++;
}
void ct_warn(const Pack *p, int line, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt); say("warning", p, line, fmt, ap); va_end(ap);
}
const char *ct_messages(void) { return msg ? msg : ""; }
int ct_error_count(void) { return errors; }

/* ---- entries ------------------------------------------------------------------------------------------------------------- */
int ent_count(Kind k) { return nents[k]; }
Ent *ent_at(Kind k, int i) { return i >= 0 && i < nents[k] ? ents[k][i] : NULL; }
static Ent *by_id(Kind k, const char *id) {
  for (int i = 0; i < nents[k]; i++) if (!strcmp(ents[k][i]->id, id)) return ents[k][i];
  return NULL;
}
Ent *ent_find(Kind k, const char *ref, const Pack *from) {
  if (!ref) return NULL;
  if (*ref != '@' && !strchr(ref, ':') && from) {
    char id[200];
    snprintf(id, sizeof id, "%s:%s", from->id, ref);
    return by_id(k, id);
  }
  return by_id(k, ref);
}
static Ent *ent_make(Kind k, const char *id) {
  if (nents[k] == capents[k]) {
    const int c = capents[k] ? capents[k] * 2 : 32;
    Ent **q = realloc(ents[k], (size_t)c * sizeof *q);
    if (!q) return NULL;
    ents[k] = q; capents[k] = c;
  }
  Ent *e = calloc(1, sizeof *e);
  char *s = e ? malloc(strlen(id) + 1) : NULL;
  if (!s) { free(e); return NULL; }
  strcpy(s, id);
  e->kind = k; e->id = s; e->index = nents[k];
  return ents[k][nents[k]++] = e;
}
static const JVal *walk(const JVal *v, const char *path) {
  char part[80];
  while (v && *path) {
    const char *dot = strchr(path, '.');
    size_t n = dot ? (size_t)(dot - path) : strlen(path);
    const JVal *whole = j_get(v, path);                /* a name that holds dots itself ("down.r") */
    if (whole) return whole;
    if (n >= sizeof part) return NULL;
    memcpy(part, path, n); part[n] = 0;
    v = j_get(v, part);
    path += n + (dot != NULL);
  }
  return v;
}
const JVal *ent_get(const Ent *e, const char *path, const Pack **from) {
  for (; e; e = e->base)
    for (int i = e->nlayer - 1; i >= 0; i--) {
      const JVal *v = walk(e->layer[i].v, path);
      if (v) { if (from) *from = e->layer[i].pack; return v; }
    }
  return NULL;
}
const char *ent_str(const Ent *e, const char *path, const char *def, const Pack **from) {
  const JVal *v = ent_get(e, path, from);
  return v && v->type == J_STR ? v->str : def;
}
static uint64_t sum_of(uint64_t h, const void *p, size_t n) { for (const unsigned char *b = p; n--; b++) h = (h ^ *b) * 1099511628211ull; return h; }
uint64_t val_sum(uint64_t h, const JVal *v) {
  if (!v) return h;
  h = sum_of(h, &v->type, sizeof v->type);
  h = sum_of(h, &v->num, sizeof v->num);
  if (v->str) h = sum_of(h, v->str, strlen(v->str) + 1);
  for (const JVal *i = v->child; i; i = i->next) { h = sum_of(h, i->key, strlen(i->key) + 1); h = val_sum(h, i); }
  return sum_of(h, "", 1);
}
uint64_t ent_sum(const Ent *e) {
  uint64_t h = e ? 14695981039346656037ull : 0;
  for (; e; e = e->base) for (int i = 0; i < e->nlayer; i++) h = val_sum(h, e->layer[i].v);
  return h;
}
static double num_text(const JVal *v, double base) {
  const char c = *v->str;
  char *e;
  const double d = strtod(v->str + (c == 'x' || c == '=' || c == '*'), &e);
  if (*e == '%') return base * (c == '+' || c == '-' ? 1 + d / 100 : d / 100);
  if (c == 'x' || c == '*') return base * d;
  if (c == '+' || c == '-') return base + d;
  return d;
}
double num_of(const JVal *v, double base) {
  if (!v) return base;
  if (v->type == J_NUM || v->type == J_BOOL) return v->num;
  if (v->type != J_STR || !*v->str) return base;
  const double d = num_text(v, base);
  return d != d ? base : d > DBL_MAX ? DBL_MAX : d < -DBL_MAX ? -DBL_MAX : d;   /* "nan" is no number, and one too large the largest */
}
double ent_num(const Ent *e, const char *path, double base) {
  const Ent *few[16], **all = few;                        /* from the far end of its bases to itself */
  size_t n = 0, cap = 16;
  for (; e; e = e->base) {
    if (n == cap) {
      const Ent **q = malloc(2 * cap * sizeof *q);
      if (!q) break;
      memcpy(q, all, n * sizeof *q);
      if (all != few) free(all);
      all = q;
      cap *= 2;
    }
    all[n++] = e;
  }
  while (n-- > 0) for (int i = 0; i < all[n]->nlayer; i++) base = num_of(walk(all[n]->layer[i].v, path), base);
  if (all != few) free(all);
  return base;
}
const char *ent_origin(const Ent *e) {
  for (; e; e = e->base) {
    if (*e->id == '@') return e->id;
    if (!e->base) { const JVal *v = ent_get(e, "base", NULL); return v && v->type == J_STR && *v->str == '@' ? v->str : NULL; }
  }
  return NULL;
}

/* ---- files ---------------------------------------------------------------------------------------------------------------- */
char *pack_file(const Pack *p, const char *name) {
  if (!p || !name || !*name || *name == '/' || *name == '\\' || strchr(name, ':') || strstr(name, "..")) return NULL;
  return file_path(p->dir, name);
}
static int id_ok(const char *s) {
  if (!*s || strlen(s) > 60) return 0;
  for (; *s; s++) if (!isalnum((unsigned char)*s) && *s != '_' && *s != '-') return 0;
  return 1;
}
static void pack_free(Pack *p) { j_free(&p->doc); free(p->dir); free(p); }
static Pack *pack_read(const char *dir, const char *text) {
  char err[200];
  size_t n = text ? strlen(text) : 0;
  char *path = file_path(dir, "pack.json"), *t = text ? malloc(n + 1) : path ? file_read(path, &n) : NULL;
  const int unread = !t && !text && path && file_there(path);   /* there, and another program holds it, or it may not be read */
  free(path);
  if (t && text) memcpy(t, text, n + 1);
  if (!t && !unread) return NULL;                    /* a folder without pack.json is no pack */
  Pack *p = calloc(1, sizeof *p);
  if (!p || !(p->dir = malloc(strlen(dir) + 1))) { free(t); free(p); return NULL; }
  strcpy(p->dir, dir);
  const char *name = strrchr(dir, '/');
  snprintf(p->id, sizeof p->id, "%.60s", name ? name + 1 : dir);
  if (unread) { ct_error(p, 0, "%s/pack.json cannot be read (another program may hold it open); this pack is not loaded", dir); p->refused = 1; return p; }
  p->sum = 14695981039346656037ull;
  for (size_t i = 0; i < n; i++) p->sum = (p->sum ^ (unsigned char)t[i]) * 1099511628211ull;
  if (j_parse(&p->doc, t, n, err, sizeof err)) {
    int line = 0;
    if (sscanf(err, "line %d", &line) != 1) line = 0;
    ct_error(p, line, "pack.json: %s", err); p->refused = 1; free(t); return p;
  }
  free(t);
  const JVal *r = p->doc.root;
  const int v = j_int(r, "yyh_pack", 0);
  if (v != 2) { ct_error(p, 1, "pack.json has \"yyh_pack\": %d; this game reads 2 (the studio converts older packs)", v); p->refused = 1; return p; }
  const char *id = j_str(r, "id", p->id);
  if (!id_ok(id)) { ct_error(p, 1, "the pack's id may hold letters, digits, _ and - only"); p->refused = 1; return p; }
  snprintf(p->id, sizeof p->id, "%s", id);
  p->order = j_int(r, "order", 0);
  return p;
}
static Pack *pack_by(const char *id) {
  for (int i = 0; i < npacks; i++) if (!strcmp(packs[i]->id, id)) return packs[i];
  return NULL;
}
enum { RANK_OPEN = -1 };                                   /* what it requires is being looked at */
const Pack *pack_named(const char *id) { const Pack *p = pack_by(id); return p && !p->refused ? p : NULL; }
static int rank_of(Pack *p) {                              /* after everything it requires */
  if (p->rank > 0) return p->rank;
  int r = 1;
  p->rank = RANK_OPEN;
  const JVal *q = j_get(p->doc.root, "requires");
  for (const JVal *v = q ? q->child : NULL; v; v = v->next) {
    Pack *o = v->type == J_STR ? pack_by(v->str) : NULL;
    if (!o || (o->refused && o->rank != RANK_OPEN)) {
      ct_error(p, v->line, "it requires the pack \"%s\", which %s", v->type == J_STR ? v->str : "?", o ? "was refused" : "is not there");
      p->refused = 1;
      continue;
    }
    if (o->rank == RANK_OPEN) {
      ct_error(p, v->line, "it requires the pack \"%s\", which %s: a circle", o->id, o == p ? "is this one" : "in the end requires this one");
      p->refused = 1;
      continue;
    }
    const int k = rank_of(o) + 1;
    if (k > r) r = k;
    if (o->refused) { ct_error(p, v->line, "it requires the pack \"%s\", which was refused", o->id); p->refused = 1; }
  }
  return p->rank = r;
}
static int by_order(const void *a, const void *b) {
  const Pack *p = *(Pack *const *)a, *q = *(Pack *const *)b;
  return p->rank != q->rank ? p->rank - q->rank : p->order != q->order ? p->order - q->order : strcmp(p->id, q->id);
}

/* ---- two packs that change the same value ----------------------------------------------------------------------------------- */
typedef struct Path { const struct Path *before; const char *key; } Path;
static size_t path_text(const Path *w, char *o, size_t n) {
  size_t at = w->before ? path_text(w->before, o, n) : 0;
  const int k = snprintf(o + at, n - at, "%s%s", at ? "." : "", w->key);
  return k < 0 ? at : at + (size_t)k < n ? at + (size_t)k : n - 1;
}
static void conflict(const Ent *e, const JVal *a, const Pack *pa, const JVal *b, const Pack *pb, const Path *before) {
  for (const JVal *v = b->child; v; v = v->next) {
    const JVal *w = j_get(a, v->key);
    const Path here = {before, v->key};
    if (!w) continue;
    if (v->type == J_OBJ && w->type == J_OBJ) conflict(e, w, pa, v, pb, &here);
    else if (v->type != w->type || v->num != w->num || (v->type == J_STR && strcmp(v->str, w->str)) || v->type == J_ARR) {
      char path[400];
      path_text(&here, path, sizeof path);
      ct_warn(pb, v->line, "\"%s\" of %s is also set by the pack %s; the one loaded last counts (this one)", path, e->id, pa->id);
    }
  }
}
static void add_entries(Pack *p) {
  for (Kind k = 0; k < K_KINDS; k++) {
    const JVal *o = j_get(p->doc.root, KIND_NAME[k]);
    if (!o) continue;
    if (o->type != J_OBJ) { ct_error(p, o->line, "\"%s\" must be an object: \"id\": { ... }", KIND_NAME[k]); continue; }
    for (const JVal *v = o->child; v; v = v->next) {
      char id[200];
      const int there = *v->key == '@' || strchr(v->key, ':');
      if (v->type != J_OBJ) { ct_error(p, v->line, "%s \"%s\" must be an object", KIND_NAME[k], v->key); continue; }
      if (!there && !id_ok(v->key)) { ct_error(p, v->line, "the id \"%s\" may hold letters, digits, _ and - only", v->key); continue; }
      if (there) snprintf(id, sizeof id, "%s", v->key); else snprintf(id, sizeof id, "%s:%s", p->id, v->key);
      Ent *e = by_id(k, id);
      if (!e && there && *id != '@') { ct_error(p, v->line, "there is no %s \"%s\" to change", KIND_NAME[k], id); continue; }
      if (!e) e = ent_make(k, id);
      Layer *q = e ? realloc(e->layer, (size_t)(e->nlayer + 1) * sizeof *q) : NULL;
      if (!q) { ct_error(p, v->line, "out of memory"); return; }
      e->layer = q;
      for (int i = 0; i < e->nlayer; i++) if (i > 0 || *id == '@') conflict(e, q[i].v, q[i].pack, v, p, NULL);
      q[e->nlayer++] = (Layer){v, p};
    }
  }
}
static const JVal *walk_own(const Ent *e, const char *path, const Pack **from) {
  for (int i = e->nlayer - 1; i >= 0; i--) { const JVal *v = walk(e->layer[i].v, path); if (v) { *from = e->layer[i].pack; return v; } }
  return NULL;
}
static void link_bases(void) {
  for (Kind k = 0; k < K_KINDS; k++)
    for (int i = 0; i < nents[k]; i++) {
      Ent *e = ents[k][i];
      const Pack *from = NULL;
      const JVal *b = ent_get(e, "base", &from);
      if (!b) continue;
      if (b->type != J_STR) { ct_error(from, b->line, "\"base\" must be the name of an entry"); continue; }
      Ent *o = ent_find(k, b->str, from);
      if (!o && *b->str != '@') { ct_error(from, b->line, "%s: there is no %s \"%s\"", e->id, KIND_NAME[k], b->str); continue; }
      e->base = o == e ? NULL : o;
    }
  for (Kind k = 0; k < K_KINDS; k++) {                     /* an entry that comes from itself: only a circle, however long the way */
    int *on = calloc((size_t)nents[k] + 1, sizeof *on);    /* the walk that came by, + 1 */
    for (int i = 0; on && i < nents[k]; i++)
      for (Ent *e = ents[k][i]; e; e = e->base) {
        if (on[e->index] && on[e->index] != i + 1) break;  /* from there on it is known to end */
        if (!on[e->index]) { on[e->index] = i + 1; continue; }
        const Pack *from = NULL;
        const JVal *b = walk_own(e, "base", &from);
        ct_error(from, b ? b->line : 0, "%s comes from itself through its bases", e->id);
        e->base = NULL;
        break;
      }
    free(on);
  }
}

void packs_clear(void) {
  for (int k = 0; k < K_KINDS; k++) {
    for (int i = 0; i < nents[k]; i++) { free(ents[k][i]->layer); free(ents[k][i]->id); free(ents[k][i]); }
    free(ents[k]);
    ents[k] = NULL;
    nents[k] = capents[k] = 0;
  }
  for (int i = 0; i < npacks; i++) pack_free(packs[i]);
  free(packs);
  packs = NULL;
  npacks = 0;
  msgn = 0;
  if (msg) *msg = 0;
  errors = 0;
}
int packs_count(void) { return npacks; }
const Pack *packs_at(int i) { return i >= 0 && i < npacks ? packs[i] : NULL; }

typedef struct { const char *dir; const JVal *off, *order; } Folder;
static int pack_add(Pack *p) {
  Pack **q = p ? realloc(packs, (size_t)(npacks + 1) * sizeof *q) : NULL;
  if (!q) { if (p) pack_free(p); return -1; }
  packs = q;
  packs[npacks++] = p;
  return 0;
}
static void folder_one(void *to, const char *name) {
  const Folder *f = to;
  for (const JVal *v = f->off ? f->off->child : NULL; v; v = v->next) if (v->type == J_STR && !strcmp(v->str, name)) return;
  char *path = file_path(f->dir, name);
  Pack *p = path ? pack_read(path, NULL) : NULL;
  free(path);
  if (!p) return;
  int k = 0;
  for (const JVal *v = f->order ? f->order->child : NULL; v; v = v->next, k++) if (v->type == J_STR && !strcmp(v->str, name)) p->order = k - 10000;
  if (pack_by(p->id)) { ct_error(p, 1, "another pack has the id \"%s\" too", p->id); p->refused = 1; }
  pack_add(p);
}
int packs_load(const char *dir, const char *extra, void (*counter)(const char *name)) {
  packs_clear();
  char err[200];
  JDoc list = {0};
  size_t n = 0;
  char *path = file_path(dir, "packs.json"), *t = path ? file_read(path, &n) : NULL;
  free(path);
  if (t && j_parse(&list, t, n, err, sizeof err)) ct_error(NULL, 0, "packs.json: %s", err);
  free(t);
  Folder f = {dir, j_get(list.root, "off"), j_get(list.root, "order")};
  files_in(dir, folder_one, &f);
  j_free(&list);
  if (extra) {                                             /* for tools: one more, after all others, that is in no folder */
    Pack *p = pack_read(dir, extra);
    if (p) p->order = 1 << 20;
    pack_add(p);
  }
  for (int i = 0; i < npacks; i++) if (!packs[i]->refused) rank_of(packs[i]);
  qsort(packs, (size_t)npacks, sizeof *packs, by_order);
  int refused = 0;
  for (int i = 0; i < npacks; i++) { if (packs[i]->refused) refused++; else { add_entries(packs[i]); words_check(packs[i], counter); } }
  link_bases();
  return refused;
}
