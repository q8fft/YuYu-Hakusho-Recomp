/* options.c - the options of the program (options.h): yyh.cfg and the command line, read by the one table options.def.
 * Holds no game data. */
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "options.h"

enum { FLAG, INT, NUM, WORD, TEXT };
enum { SHOW, HOST, LOGIC };
static const char *const TYPE[] = {"FLAG", "INT", "NUM", "WORD", "TEXT"}, *const TOUCH[] = {"SHOW", "HOST", "LOGIC"};
static const struct { const char *key; int type; const char *low, *high, *column[2]; int touches; const char *help; } T[OPT_COUNT] = {
#define OPT(id, key, type, low, high, classic, enhanced, touches, help) {key, type, #low, #high, {#classic, #enhanced}, touches, help},
#include "options.def"
};
static const struct { const char *name, *value, *help; } SW[] = {
#define SWITCH(name, value, help) {name, value, help},
#include "options.def"
};
enum { SWITCHES = sizeof SW / sizeof *SW, CLASSIC = 0, ENHANCED = 1 };

typedef struct { char *text; double num; } Value;
static Value now[OPT_COUNT], base[OPT_COUNT];               /* base: the mode's own */
static int given[OPT_COUNT], settled;
typedef struct { int id, by; char *text, *where; } Said;    /* by: as opt_given */
static Said *said;
static int nsaid;

int opt_quiet;
#define SAY(...) do { if (!opt_quiet) fprintf(stderr, __VA_ARGS__); } while (0)

static void *must(void *p) { if (!p) { fprintf(stderr, "yyh: no memory\n"); exit(4); } return p; }
static char *copy(const char *s, size_t n) { char *p = must(malloc(n + 1)); memcpy(p, s, n); p[n] = 0; return p; }

/* ---- values ------------------------------------------------------------------------------------------------------------ */
static char *trim(char *s) {
  while (isspace((unsigned char)*s)) s++;
  size_t n = strlen(s);
  while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
  if (n >= 2 && (*s == '"' || *s == '\'') && s[n - 1] == *s) { s[n - 1] = 0; s++; }
  return s;
}
static int word_at(const char *list, const char *w) {       /* its place in a|b|c, -1 */
  const size_t n = strlen(w);
  for (int k = 0; *list; k++) {
    const size_t m = strcspn(list, "|");
    if (n == m && !strncmp(list, w, n)) return k;
    list += m + (list[m] != 0);
  }
  return -1;
}
/* 0 good; else -1 and what stands there counts as much as it did before there was this table: the number it begins with, or nothing */
static int value_of(int id, const char *s, Value *to) {
  static const char *const YES[] = {"yes", "on", "true", "1"}, *const NO[] = {"no", "off", "false", "0"};
  char t[40];
  char *e;
  double v = 0;
  int rc = 0;
  switch (T[id].type) {
    case TEXT: to->text = copy(s, strlen(s)); to->num = 0; return 0;
    case FLAG:
      for (size_t k = 0; k < 4; k++) {
        if (!strcmp(s, YES[k])) { to->text = copy("yes", 3); to->num = 1; return 0; }
        if (!strcmp(s, NO[k])) { to->text = copy("no", 2); to->num = 0; return 0; }
      }
      return -1;
    case WORD:
      if (word_at(T[id].low, s) < 0) return -1;
      to->num = word_at(T[id].low, s);
      to->text = copy(s, strlen(s));
      return 0;
  }
  if (!strcmp(s, "auto") && !strcmp(T[id].column[ENHANCED], "auto")) { to->text = copy(s, 4); to->num = 0; return 0; }
  if (T[id].type == INT) v = (double)strtol(s, &e, 10); else v = strtod(s, &e);
  if (e == s || !isfinite(v) || fabs(v) > 2e9 || (*T[id].low && v < atof(T[id].low)) || (*T[id].high && v > atof(T[id].high))) return -1;
  if (*e) rc = -2;                                          /* something behind the number */
  snprintf(t, sizeof t, "%.15g", v);
  to->text = copy(t, strlen(t));
  to->num = v;
  return rc;
}
static void takes(int id, char *o, size_t n) {              /* what it takes, in words */
  const char *lo = T[id].low, *hi = T[id].high, *also = strcmp(T[id].column[ENHANCED], "auto") ? "" : ", or auto";
  switch (T[id].type) {
    case FLAG: snprintf(o, n, "yes or no"); return;
    case WORD: snprintf(o, n, "one of %s", lo); return;
    case TEXT: snprintf(o, n, "text"); return;
  }
  const char *k = T[id].type == INT ? "a whole number" : "a number";
  if (*lo && *hi) snprintf(o, n, "%s from %s to %s%s", k, lo, hi, also);
  else if (*lo) snprintf(o, n, "%s, %s or more%s", k, lo, also);
  else snprintf(o, n, "%s%s", k, also);
}
static void column(int c) {
  for (int id = 0; id < OPT_COUNT; id++) {
    char *t = copy(T[id].column[c], strlen(T[id].column[c]));
    free(now[id].text); free(base[id].text);
    value_of(id, trim(t), &now[id]);
    value_of(id, trim(t), &base[id]);
    free(t);
  }
}
static void ready(void) { if (!settled) opt_settle(); }
int opt_i(int id) { ready(); return (int)now[id].num; }
double opt_f(int id) { ready(); return now[id].num; }
const char *opt_s(int id) { ready(); return now[id].text; }
int opt_given(int id) { return given[id]; }
int opt_set(int id, const char *value) {
  Value v;
  ready();
  const int rc = value_of(id, value, &v);
  if (rc == -1) return -1;
  if (rc) { free(v.text); return -1; }
  free(now[id].text);
  now[id] = v;
  return 0;
}

/* ---- names ------------------------------------------------------------------------------------------------------------- */
static int same(const char *a, const char *b, size_t n) {   /* a switch may be written with - for _ */
  for (size_t k = 0; k < n; k++) if (!a[k] || (a[k] != b[k] && !(a[k] == '_' && b[k] == '-'))) return 0;
  return !a[n];
}
static int key_at(const char *s, size_t n, int dashes) {
  for (int id = 0; id < OPT_COUNT; id++) if (dashes ? same(T[id].key, s, n) : strlen(T[id].key) == n && !strncmp(T[id].key, s, n)) return id;
  return -1;
}
static int apart(const char *a, const char *b) {            /* letters to change, add or drop to make b of a */
  enum { MOST = 40 };
  int row[MOST + 1];
  const int n = (int)strlen(a), m = (int)strlen(b);
  if (n > MOST || m > MOST) return MOST;
  for (int j = 0; j <= m; j++) row[j] = j;
  for (int i = 1; i <= n; i++) {
    int up = row[0];
    row[0] = i;
    for (int j = 1; j <= m; j++) {
      const int was = row[j], put = up + (tolower((unsigned char)a[i - 1]) != tolower((unsigned char)b[j - 1]));
      row[j] = put < was + 1 ? put : was + 1;
      if (row[j - 1] + 1 < row[j]) row[j] = row[j - 1] + 1;
      up = was;
    }
  }
  return row[m];
}
static const char *nearest(const char *s, int switches) {   /* NULL: nothing is like it */
  const char *best = NULL;
  int d = (int)strlen(s) / 3 + 2;                           /* so far apart they are not alike */
  for (int id = 0; id < OPT_COUNT; id++) { const int k = apart(s, T[id].key); if (k < d) { d = k; best = T[id].key; } }
  for (int i = 0; switches && i < SWITCHES; i++) { const int k = apart(s, SW[i].name + 2); if (k < d) { d = k; best = SW[i].name + 2; } }
  return best;
}
static void unknown(const char *where, const char *dash, const char *name) {
  const char *b = nearest(name, *dash != 0);
  SAY("yyh: %s: there is no option \"%s%s\"", where, dash, name);
  if (b) SAY("; did you mean \"%s%s\"?", dash, b);
  SAY("\n");
}

/* ---- what was said ------------------------------------------------------------------------------------------------------ */
static void say(int id, int by, const char *text, const char *where) {
  said = must(realloc(said, sizeof *said * (size_t)(nsaid + 1)));
  said[nsaid++] = (Said){id, by, copy(text, strlen(text)), copy(where, strlen(where))};
}
static void put(const Said *s) {
  char w[300];
  Value v;
  const int rc = value_of(s->id, s->text, &v);
  if (rc == -1) v = (Value){copy(base[s->id].text, strlen(base[s->id].text)), base[s->id].num};   /* it still counts more than what was said before it */
  free(now[s->id].text);
  now[s->id] = v;
  given[s->id] = s->by;
  if (!rc) return;
  takes(s->id, w, sizeof w);
  SAY("yyh: %s: %s = %s cannot be used, it takes %s; %s is taken\n", s->where, T[s->id].key, s->text, w, now[s->id].text);
}
void opt_settle(void) {
  int c = ENHANCED;
  settled = 1;
  memset(given, 0, sizeof given);
  column(c);
  for (int k = 0; k < nsaid; k++) if (said[k].by == 1 && said[k].id == OPT_mode) put(&said[k]);
  for (int k = nsaid - 1; k >= 0; k--) if (said[k].by == 2 && said[k].id == OPT_mode) put(&said[k]);
  if (opt_i(OPT_mode) == 0) c = CLASSIC;
  const int by = given[OPT_mode];
  char *mode = copy(now[OPT_mode].text, strlen(now[OPT_mode].text));
  column(c);
  opt_set(OPT_mode, mode);
  given[OPT_mode] = by;
  free(mode);
  for (int k = 0; k < nsaid; k++) if (said[k].by == 1 && said[k].id != OPT_mode) put(&said[k]);
  for (int k = nsaid - 1; k >= 0; k--) if (said[k].by == 2 && said[k].id != OPT_mode) put(&said[k]);
  for (int k = 0; k < nsaid; k++) { free(said[k].text); free(said[k].where); }
  free(said);
  said = NULL;
  nsaid = 0;
}

/* a line up to its end, of any length; NULL at the end of the file */
static char *line_of(FILE *f) {
  size_t n = 0, cap = 256;
  char *b = must(malloc(cap));
  int c;
  while ((c = fgetc(f)) != EOF && c != '\n') {
    if (n + 1 == cap) b = must(realloc(b, cap *= 2));
    b[n++] = (char)c;
  }
  if (c == EOF && !n) { free(b); return NULL; }
  b[n] = 0;
  return b;
}
/* '#' begins a comment wherever it stands, as it always did, but not inside a value in quotes: from the quote behind '=' to the next one
 * like it, when nothing or a comment follows that */
static void uncomment(char *s) {
  char *h = strchr(s, '#'), *eq = strchr(s, '=');
  if (!h) return;
  if (eq && eq < h) {
    char *q = eq + 1;
    while (isspace((unsigned char)*q)) q++;
    char *e = *q == '"' || *q == '\'' ? strchr(q + 1, *q) : NULL;
    if (e) {
      char *r = e + 1;
      while (isspace((unsigned char)*r)) r++;
      if (!*r || *r == '#') { *r = 0; return; }
    }
  }
  *h = 0;
}
int opt_file(const char *path) {
  FILE *f = fopen(path, "r");
  if (!f) return -1;
  const char *a = strrchr(path, '/'), *b = strrchr(path, '\\'), *name = a > b ? a + 1 : b ? b + 1 : path;
  char *s, where[160];
  for (int n = 1; (s = line_of(f)); free(s), n++) {
    snprintf(where, sizeof where, "%.100s, line %d", name, n);
    char *l = n == 1 && !strncmp(s, "\xEF\xBB\xBF", 3) ? s + 3 : s;   /* the mark some editors put before the first line */
    uncomment(l);
    char *eq = strchr(l, '=');
    if (!eq) { l = trim(l); if (*l) SAY("yyh: %s: \"%s\" is not of the form key = value\n", where, l); continue; }
    *eq = 0;
    char *k = trim(l), *v = trim(eq + 1);
    const int id = key_at(k, strlen(k), 0);
    if (id < 0) unknown(where, "", k); else say(id, 1, v, where);
  }
  fclose(f);
  return 0;
}
void opt_args(int argc, char **argv) {
  static const char W[] = "the command line";
  for (int k = 1; k < argc; k++) {
    const char *a = argv[k];
    if (strncmp(a, "--", 2)) {
      const size_t n = strlen(a);
      if (!strcmp(a, "-h") || (n > 4 && (!_stricmp(a + n - 4, ".smc") || !_stricmp(a + n - 4, ".sfc")))) continue;
      SAY("yyh: %s: nothing is done with \"%s\"\n", W, a);
      continue;
    }
    const size_t n = strcspn(a + 2, "=");
    const char *v = a[2 + n] ? a + 3 + n : NULL, *next = k + 1 < argc && strncmp(argv[k + 1], "--", 2) ? argv[k + 1] : NULL;
    const int id = key_at(a + 2, n, 1);
    int sw = 0;
    while (sw < SWITCHES && (strlen(SW[sw].name) != 2 + n || strncmp(SW[sw].name, a, 2 + n))) sw++;
    if (id >= 0) {
      Value t = {NULL, 0};
      const int is = !v && next && value_of(id, next, &t) == 0;   /* --pace original, but --pace alone; a FLAG may stand alone too */
      free(t.text);
      if (v || is || (next && sw == SWITCHES && T[id].type != FLAG)) { say(id, 2, v ? v : next, W); k += !v; continue; }
      if (T[id].type == FLAG) { say(id, 2, "yes", W); continue; }
      if (sw == SWITCHES) { SAY("yyh: %s: --%s needs a value\n", W, T[id].key); continue; }
    }
    if (sw == SWITCHES) { char *t = copy(a + 2, n); unknown(W, "--", t); free(t); if (!v && next && next[0] != '-') k++; continue; }
    if (*SW[sw].value && !v) { if (next) k++; else SAY("yyh: %s: %s needs a value: %s\n", W, a, SW[sw].value); }
  }
}

/* ---- in words ------------------------------------------------------------------------------------------------------------ */
static int differs(int id) { return id != OPT_mode && T[id].touches != HOST && (now[id].num != base[id].num || (T[id].type == TEXT && strcmp(now[id].text, base[id].text))); }
const char *opt_mode(int touched) {
  ready();
  const int m = opt_i(OPT_mode);
  for (int id = 0; id < OPT_COUNT; id++) touched |= differs(id);
  return m == 2 || touched ? "custom" : m ? "enhanced" : "classic";
}
size_t opt_text(char *to, size_t room, int touched) {
  size_t n = 0;
#define PUT(...) do { const int k = snprintf(to + n, room - n, __VA_ARGS__); if (k > 0) n = n + (size_t)k < room ? n + (size_t)k : room - 1; } while (0)
  ready();
  const char *m = opt_mode(touched), *from = opt_i(OPT_mode) ? "enhanced" : "classic", *sep = " with ";
  if (!room) return 0;
  PUT("yyh: mode %s", m);
  if (!strcmp(m, "custom")) {
    PUT(": %s", from);
    if (touched) { PUT("%spacks", sep); sep = ", "; }
    for (int id = 0; id < OPT_COUNT; id++) if (differs(id)) { PUT("%s%s = %s", sep, T[id].key, now[id].text); sep = ", "; }
  }
  PUT("\n");
#undef PUT
  return n;
}
void opt_say(FILE *f, int touched) { static char t[16000]; opt_text(t, sizeof t, touched); fputs(t, f); }
void opt_help(FILE *f) {
  char w[300];
  fprintf(f, "usage: yyh [your copy of the game: FILE.smc] [--OPTION VALUE ...] [--SWITCH ...]\n\nOptions (in yyh.cfg as: OPTION = VALUE)\n");
  for (int id = 0; id < OPT_COUNT; id++) {
    takes(id, w, sizeof w);
    fprintf(f, "  %s: %s\n      %s", T[id].key, w, T[id].help);
    if (!strcmp(T[id].column[0], T[id].column[1])) { if (*T[id].column[0]) fprintf(f, " [%s]", T[id].column[0]); }
    else if (id == OPT_mode) fprintf(f, " [%s]", T[id].column[1]);
    else fprintf(f, " [classic %s, enhanced %s]", T[id].column[0], T[id].column[1]);
    fputc('\n', f);
  }
  fprintf(f, "\nSwitches (this one run)\n");
  for (int i = 0; i < SWITCHES; i++) fprintf(f, "  %s%s%s\n      %s\n", SW[i].name, *SW[i].value ? " " : "", SW[i].value, SW[i].help);
}
void opt_table(FILE *f) {
  ready();
  for (int id = 0; id < OPT_COUNT; id++)
    fprintf(f, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n", T[id].key, TYPE[T[id].type], T[id].low, T[id].high, T[id].column[0], T[id].column[1], TOUCH[T[id].touches], now[id].text);
}
