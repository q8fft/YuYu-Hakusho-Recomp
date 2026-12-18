/* words.c - words.h. Holds no game data. */
#include "words.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *what; int list; } Place;
typedef struct { int place, leads; const char *word; } Word;      /* word NULL: any name */
static const Place PLACES[W_PLACES] = { [W_ANY] = {"anything", 0},
#define PLACE(id, what) [W_##id] = {what, 0},
#define LIST(id, what) [W_##id] = {what, 1},
#define KEY(id, word, leads)
#define NAMES(id, leads)
#include "words.def"
};
static const Word WORDS[] = {
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads) {W_##id, W_##leads, word},
#define NAMES(id, leads) {W_##id, W_##leads, NULL},
#include "words.def"
};
enum { NWORDS = sizeof WORDS / sizeof *WORDS };

/* A path as the engine looks values up: names that hold a dot themselves ("weight.down"), objects in one another, or both. -> where
 * it leads, PART: the beginning of a longer one, -1: nothing reads it */
enum { PART = -2 };
static int find(int place, const char *path) {
  int part = -1;
  if (place == W_ANY) return W_ANY;
  for (int i = 0; i < NWORDS; i++) {
    const Word *w = &WORDS[i];
    if (w->place != place) continue;
    if (!w->word) return w->leads;
    const size_t n = strlen(w->word), m = strlen(path);
    if (m == n && !memcmp(path, w->word, n)) return w->leads;
    if (m > n && path[n] == '.' && !memcmp(path, w->word, n)) { const int r = find(w->leads, path + n + 1); if (r != -1) return r; }
    if (n > m && w->word[m] == '.' && !memcmp(path, w->word, m)) part = PART;
  }
  return part;
}
/* how many letters must change to make one of the other (two changed places count as one change) */
static int apart(const char *a, const char *b) {
  enum { MOST = 40 };
  const int n = (int)strlen(a), m = (int)strlen(b);
  int d[3][MOST + 1];
  if (n > MOST || m > MOST) return MOST;
  for (int j = 0; j <= m; j++) d[0][j] = j;
  for (int i = 1; i <= n; i++) {
    int *now = d[i % 3], *was = d[(i + 2) % 3], *old = d[(i + 1) % 3];
    now[0] = i;
    for (int j = 1; j <= m; j++) {
      const int x = tolower((unsigned char)a[i - 1]), y = tolower((unsigned char)b[j - 1]);
      int v = was[j - 1] + (x != y);
      if (was[j] + 1 < v) v = was[j] + 1;
      if (now[j - 1] + 1 < v) v = now[j - 1] + 1;
      if (i > 1 && j > 1 && x == tolower((unsigned char)b[j - 2]) && y == tolower((unsigned char)a[i - 2]) && old[j - 2] + 1 < v) v = old[j - 2] + 1;
      now[j] = v;
    }
  }
  return d[n % 3][m];
}
static const char *nearest(int place, const char *word) {
  const char *best = NULL, *dot = strrchr(word, '.');
  int least = 1 + (int)strlen(word) / 3;
  for (int i = 0; i < NWORDS; i++) {
    if (WORDS[i].place != place || !WORDS[i].word) continue;
    const int d = apart(word, WORDS[i].word);
    if (d <= least && (!best || d < least)) { least = d; best = WORDS[i].word; }
  }
  if (!best && dot) {                                      /* "down.q": its beginning is known, its end is not */
    char head[40];
    const size_t n = (size_t)(dot - word);
    if (n >= sizeof head) return NULL;
    memcpy(head, word, n); head[n] = 0;
    const int in = find(place, head);
    if (in > 0) return nearest(in, dot + 1);
  }
  return best;
}
/* where in the pack: the entry it belongs to */
typedef struct { const Pack *p; const char *kind, *id; void (*counter)(const char *); } At;
static void say(const At *at, int line, int place, const char *word) {
  const char *n = nearest(place, word);
  char of[200] = "";
  if (at->id) snprintf(of, sizeof of, "%s \"%.60s\": ", at->kind, at->id);
  ct_warn(at->p, line, "%s\"%.80s\" is no word of %s and does nothing%s%s%s", of, word, PLACES[place].what, n ? "; the nearest one is \"" : "", n ? n : "", n ? "\"" : "");
}
static void look(At *at, const JVal *v, int place, const char *before) {
  if (place == W_ANY) return;
  if (v->type == J_STR && PLACES[place].list) { if (*v->str && find(place, v->str) < 0) say(at, v->line, place, v->str); return; }
  if (v->type == J_ARR) { for (const JVal *i = v->child; i; i = i->next) look(at, i, place, ""); return; }
  if (v->type != J_OBJ) return;
  if (place == W_RULE && !j_get(v, "on")) ct_warn(at->p, v->line, "%s \"%.60s\": a rule without \"on\" never comes into play", at->kind, at->id ? at->id : "");
  for (const JVal *i = v->child; i; i = i->next) {
    char both[200];
    snprintf(both, sizeof both, "%.100s%.90s", before, i->key);
    if (place == W_COUNTERS) { if (at->counter) at->counter(i->key); continue; }
    if (place >= W_FIGHTERS && place <= W_RULESETS) at->id = i->key;
    const int to = find(place, both);
    if (to == PART && i->type == J_OBJ) { strcat(both, "."); look(at, i, place, both); }
    else if (to < 0) say(at, i->line, place, both);
    else look(at, i, to, "");
  }
}
void words_check(const Pack *p, void (*counter)(const char *name)) {
  At at = {.p = p, .counter = counter};
  for (const JVal *i = p->doc.root ? p->doc.root->child : NULL; i; i = i->next) {
    const int to = find(W_PACK, i->key);
    at.kind = i->key;
    at.id = NULL;
    if (to < 0) say(&at, i->line, W_PACK, i->key); else look(&at, i, to, "");
  }
}

void words_print(FILE *f) {
  static const char *const ID[W_PLACES] = { [W_ANY] = "ANY",
#define PLACE(id, what) [W_##id] = #id,
#define LIST(id, what) [W_##id] = #id,
#define KEY(id, word, leads)
#define NAMES(id, leads)
#include "words.def"
  };
  fputc('{', f);
  for (int p = 1; p < W_PLACES; p++) {
    int n = 0;
    fprintf(f, "%s\"%s\":{\"list\":%d,\"words\":{", p > 1 ? "," : "", ID[p], PLACES[p].list);
    for (int i = 0; i < NWORDS; i++) if (WORDS[i].place == p) fprintf(f, "%s\"%s\":\"%s\"", n++ ? "," : "", WORDS[i].word ? WORDS[i].word : "*", ID[WORDS[i].leads]);
    fprintf(f, "}}");
  }
  fputc('}', f);
}
