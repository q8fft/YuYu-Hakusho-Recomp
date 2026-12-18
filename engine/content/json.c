/* json.c - json.h. Holds no game data. */
#include "json.h"

#include <float.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Block { struct Block *next; size_t used, size; } Block;
typedef struct { JDoc *d; const char *p, *end; int line, depth; char *err; size_t errn; int bad; } P;
enum { DEPTH_MAX = 64 };

static void *take(JDoc *d, size_t n) {
  Block *b = d->blocks;
  n = (n + 7) & ~(size_t)7;
  if (!b || b->used + n > b->size) {
    const size_t size = n > 65536 ? n : 65536;
    Block *q = malloc(sizeof *q + size);
    if (!q) return NULL;
    q->next = b; q->used = 0; q->size = size;
    d->blocks = b = q;
  }
  void *r = (char *)(b + 1) + b->used;
  b->used += n;
  return r;
}
static void *fail(P *p, const char *what) {
  if (!p->bad) snprintf(p->err, p->errn, "line %d: %s", p->line, what);
  p->bad = 1;
  return NULL;
}
static void blank(P *p) {
  while (p->p < p->end) {
    const char c = *p->p;
    if (c == '\n') p->line++;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { p->p++; continue; }
    if (c == '/' && p->p + 1 < p->end && p->p[1] == '/') { while (p->p < p->end && *p->p != '\n') p->p++; continue; }
    if (c == '/' && p->p + 1 < p->end && p->p[1] == '*') {
      for (p->p += 2; p->p + 1 < p->end && !(p->p[0] == '*' && p->p[1] == '/'); p->p++) if (*p->p == '\n') p->line++;
      p->p = p->p + 2 < p->end ? p->p + 2 : p->end;
      continue;
    }
    break;
  }
}
static int hex4(const char *s, unsigned *v) {
  *v = 0;
  for (int i = 0; i < 4; i++) {
    const char c = s[i];
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0) return -1;
    *v = *v << 4 | (unsigned)d;
  }
  return 0;
}
static const char *text(P *p) {
  const char *s = ++p->p;
  size_t n = 0;
  for (const char *q = s; q < p->end && *q != '"'; q++, n++) if (*q == '\\') q++;
  char *out = take(p->d, n * 4 + 1), *o = out;
  if (!out) return fail(p, "out of memory");
  while (p->p < p->end && *p->p != '"') {
    char c = *p->p++;
    if (c == '\n') return fail(p, "a text goes past the end of its line");
    if (c != '\\') { *o++ = c; continue; }
    if (p->p >= p->end) break;
    c = *p->p++;
    unsigned u, v;
    switch (c) {
      case 'n': *o++ = '\n'; break;
      case 't': *o++ = '\t'; break;
      case 'r': *o++ = '\r'; break;
      case 'b': *o++ = '\b'; break;
      case 'f': *o++ = '\f'; break;
      case 'u':
        if (p->end - p->p < 4 || hex4(p->p, &u)) return fail(p, "a \\u that is not four hex digits");
        p->p += 4;
        if (u >= 0xD800 && u < 0xDC00 && p->end - p->p >= 6 && p->p[0] == '\\' && p->p[1] == 'u' && !hex4(p->p + 2, &v) &&
            v >= 0xDC00 && v < 0xE000) { u = 0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00); p->p += 6; }
        if (u < 0x80) *o++ = (char)u;
        else if (u < 0x800) { *o++ = (char)(0xC0 | u >> 6); *o++ = (char)(0x80 | (u & 63)); }
        else if (u < 0x10000) { *o++ = (char)(0xE0 | u >> 12); *o++ = (char)(0x80 | (u >> 6 & 63)); *o++ = (char)(0x80 | (u & 63)); }
        else { *o++ = (char)(0xF0 | u >> 18); *o++ = (char)(0x80 | (u >> 12 & 63)); *o++ = (char)(0x80 | (u >> 6 & 63)); *o++ = (char)(0x80 | (u & 63)); }
        break;
      default: *o++ = c; break;
    }
  }
  if (p->p >= p->end) return fail(p, "a text without its closing quote");
  p->p++;
  *o = 0;
  return out;
}
static JVal *value(P *p) {
  blank(p);
  if (p->p >= p->end) return fail(p, "a value is missing");
  JVal *v = take(p->d, sizeof *v);
  if (!v) return fail(p, "out of memory");
  memset(v, 0, sizeof *v);
  v->line = p->line;
  const char c = *p->p;
  if (c == '"') { v->type = J_STR; v->str = text(p); return p->bad ? NULL : v; }
  if (c == '{' || c == '[') {
    const char close = c == '{' ? '}' : ']';
    JVal **at = &v->child;
    if (++p->depth > DEPTH_MAX) return fail(p, "too many levels");
    v->type = c == '{' ? J_OBJ : J_ARR;
    p->p++;
    for (;;) {
      const char *key = "";
      blank(p);
      if (p->p >= p->end) return fail(p, c == '{' ? "a { without its }" : "a [ without its ]");
      if (*p->p == close) { p->p++; break; }
      if (c == '{') {
        if (*p->p != '"') return fail(p, "a name in quotes is missing");
        key = text(p);
        if (!key) return NULL;
        for (const JVal *q = v->child; q; q = q->next) if (!strcmp(q->key, key)) return fail(p, "the same name twice in one object");
        blank(p);
        if (p->p >= p->end || *p->p != ':') return fail(p, "a : is missing after a name");
        p->p++;
      }
      JVal *w = value(p);
      if (!w) return NULL;
      w->key = key;
      *at = w;
      at = &w->next;
      v->count++;
      blank(p);
      if (p->p < p->end && *p->p == ',') p->p++;
      else if (p->p >= p->end || *p->p != close) return fail(p, "a , or the closing bracket is missing");
    }
    p->depth--;
    return v;
  }
  static const struct { const char *w; JType t; double n; } WORD[] = {{"true", J_BOOL, 1}, {"false", J_BOOL, 0}, {"null", J_NULL, 0}};
  for (int i = 0; i < 3; i++) {
    const size_t n = strlen(WORD[i].w);
    if ((size_t)(p->end - p->p) >= n && !memcmp(p->p, WORD[i].w, n)) { p->p += n; v->type = WORD[i].t; v->num = WORD[i].n; return v; }
  }
  char num[64];
  size_t n = 0;
  while (p->p + n < p->end && n < sizeof num - 1 && strchr("+-.0123456789eE", p->p[n]) && p->p[n]) { num[n] = p->p[n]; n++; }
  num[n] = 0;
  char *e;
  v->type = J_NUM;
  v->num = strtod(num, &e);
  if (v->num > DBL_MAX) v->num = DBL_MAX; else if (v->num < -DBL_MAX) v->num = -DBL_MAX;
  if (!n || *e) return fail(p, "a value that is no text, number, list or object");
  p->p += n;
  return v;
}

int j_parse(JDoc *d, const char *t, size_t n, char *err, size_t errn) {
  P p = {d, t, t + n, 1, 0, err, errn, 0};
  memset(d, 0, sizeof *d);
  if (n >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3)) p.p += 3;
  d->root = value(&p);
  if (d->root) { blank(&p); if (p.p < p.end) fail(&p, "something after the end"); }
  if (p.bad) { j_free(d); return -1; }
  return 0;
}
void j_free(JDoc *d) {
  for (Block *b = d->blocks, *q; b; b = q) { q = b->next; free(b); }
  d->blocks = NULL;
  d->root = NULL;
}
const JVal *j_get(const JVal *o, const char *key) {
  if (!o || o->type != J_OBJ) return NULL;
  for (const JVal *v = o->child; v; v = v->next) if (!strcmp(v->key, key)) return v;
  return NULL;
}
const JVal *j_at(const JVal *a, int i) {
  const JVal *v = a && (a->type == J_ARR || a->type == J_OBJ) ? a->child : NULL;
  while (v && i-- > 0) v = v->next;
  return v;
}
double j_num(const JVal *o, const char *key, double def) {
  const JVal *v = j_get(o, key);
  return v && (v->type == J_NUM || v->type == J_BOOL) ? v->num : def;
}
float real_of(double v) { return v >= REAL_MOST ? REAL_MOST : v > -REAL_MOST ? (float)v : -REAL_MOST; }
int int_of(double v) { return v >= INT_MAX ? INT_MAX : v > -INT_MAX ? (int)v : -INT_MAX; }
int j_int(const JVal *o, const char *key, int def) { return int_of(j_num(o, key, def)); }
const char *j_str(const JVal *o, const char *key, const char *def) {
  const JVal *v = j_get(o, key);
  return v && v->type == J_STR ? v->str : def;
}
