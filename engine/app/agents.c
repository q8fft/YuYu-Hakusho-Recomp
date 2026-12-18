/* agents.c - agents.h. Requests (a definition: studio/agents/README.md):
 *   GET  /agents/list, /agents/mine/NAME.js; POST /agents/ask
 *   POST /jobs, GET /jobs, /jobs/ID?from=N, /jobs/ID/files/NAME; PUT /jobs/ID/files/NAME; POST /jobs/ID/start, /jobs/ID/stop; DELETE /jobs/ID
 *   POST /backup?pack=&label=, GET /backups, POST /restore?id=, DELETE /backups/ID
 * Only a program a definition file names is ever started, and no definition can be written through here. What takes time runs in
 * threads: the studio goes on. A program and all it starts stand in a Windows job object, which ends with the studio. Holds no game data. */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>
#include "agents.h"
#include "json.h"

enum { P = 2400, KEEP = 64 << 20, PIECE = 4 << 20, FILES_SHOWN = 4000, LIMIT = 3600, ASK_LIMIT = 60 };
typedef struct { char *b; size_t n, cap; } Buf;
typedef struct { char **a; int n; } List;
static char studio_dir[P], mine_dir[P], packs_dir[P], backups_dir[P], jobs_dir[P], ask_dir[P];
static CRITICAL_SECTION cs;                                /* jobs and waiting answers */

/* ---- texts ---------------------------------------------------------------------------------------------------------------------- */
static void put(Buf *o, const void *p, size_t n) {
  if (o->n + n + 1 > o->cap) {
    const size_t cap = 2 * o->cap + n + 1024;
    char *q = realloc(o->b, cap);
    if (!q) return;
    o->b = q;
    o->cap = cap;
  }
  if (n) memcpy(o->b + o->n, p, n);
  o->b[o->n += n] = 0;
}
static void say(Buf *o, const char *f, ...) {
  char t[P * 2];
  va_list v;
  va_start(v, f);
  const int k = vsnprintf(t, sizeof t, f, v);
  va_end(v);
  put(o, t, k < (int)sizeof t ? (size_t)k : sizeof t - 1);
}
static int letter(const unsigned char *s, size_t n) {      /* bytes of one UTF-8 letter, 0: none */
  if (*s < 0x80) return 1;
  const int k = *s >= 0xC2 && *s < 0xE0 ? 2 : (*s & 0xF0) == 0xE0 ? 3 : *s >= 0xF0 && *s < 0xF5 ? 4 : 0;
  if (!k || (size_t)k > n) return 0;
  for (int i = 1; i < k; i++) if ((s[i] & 0xC0) != 0x80) return 0;
  if ((*s == 0xE0 && s[1] < 0xA0) || (*s == 0xED && s[1] > 0x9F) || (*s == 0xF0 && s[1] < 0x90) || (*s == 0xF4 && s[1] > 0x8F)) return 0;
  return k;
}
static void quote(Buf *o, const char *t, size_t n) {       /* as a JSON text, whatever the bytes are */
  const unsigned char *s = (const unsigned char *)t;
  put(o, "\"", 1);
  for (size_t i = 0, from = 0; ; ) {
    const int k = i < n ? letter(s + i, n - i) : 0;
    if (i < n && k && s[i] >= 32 && s[i] != '"' && s[i] != '\\') { i += (size_t)k; continue; }
    put(o, t + from, i - from);
    if (i >= n) break;
    if (!k) put(o, "\xEF\xBF\xBD", 3);
    else if (s[i] == '\n') put(o, "\\n", 2);
    else if (s[i] < 32) say(o, "\\u%04x", s[i]);
    else { put(o, "\\", 1); put(o, s + i, 1); }
    from = ++i;
  }
  put(o, "\"", 1);
}
static void quoted(Buf *o, const char *name, const char *t) { say(o, "\"%s\":", name); quote(o, t, strlen(t)); }
static void value(Buf *o, const JVal *v) {                 /* a value as it was read */
  if (!v || v->type == J_NULL) put(o, "null", 4);
  else if (v->type == J_BOOL) say(o, v->num != 0 ? "true" : "false");
  else if (v->type == J_NUM) say(o, "%.17g", v->num);
  else if (v->type == J_STR) quote(o, v->str, strlen(v->str));
  else {
    put(o, v->type == J_OBJ ? "{" : "[", 1);
    for (const JVal *c = v->child; c; c = c->next) {
      if (c != v->child) put(o, ",", 1);
      if (v->type == J_OBJ) { quote(o, c->key, strlen(c->key)); put(o, ":", 1); }
      value(o, c);
    }
    put(o, v->type == J_OBJ ? "}" : "]", 1);
  }
}
static void *zeros(size_t n) { void *p = calloc(1, n); if (!p) abort(); return p; }
static void add(List *l, const char *t) {
  char **a = realloc(l->a, sizeof *a * (size_t)(l->n + 1));
  if (!a || !(a[l->n] = _strdup(t))) abort();
  l->a = a;
  l->n++;
}
static void add_all(List *l, const JVal *v) { for (const JVal *c = v && v->type == J_ARR ? v->child : NULL; c; c = c->next) if (c->type == J_STR) add(l, c->str); }
static void drop_list(List *l) { for (int i = 0; i < l->n; i++) free(l->a[i]); free(l->a); memset(l, 0, sizeof *l); }
static void unescape(char *s) {
  char *o = s;
  for (; *s; s++) {
    unsigned c;
    if (*s == '%' && sscanf(s + 1, "%2x", &c) == 1) { *o++ = (char)c; s += 2; } else *o++ = *s;
  }
  *o = 0;
}
static int query(const char *q, const char *name, char *out, size_t n) {
  const size_t k = strlen(name);
  for (*out = 0; q && *q; q = strchr(q, '&')) {
    q += *q == '&';
    if (strncmp(q, name, k) || q[k] != '=') continue;
    snprintf(out, n, "%.*s", (int)strcspn(q + k + 1, "&"), q + k + 1);
    unescape(out);
    return 1;
  }
  return 0;
}

/* ---- files: UTF-8 and / here; wide, \ and of any length for the system -------------------------------------------------------------- */
#define WIDE(s) wide_to(s, (wchar_t[P]){0})
static wchar_t *wide_to(const char *s, wchar_t *w) {
  const int at = s[0] && s[1] == ':' ? 4 : 0;
  if (at) memcpy(w, L"\\\\?\\", 4 * sizeof *w);
  if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, w + at, P - at)) *w = 0;
  if (at) for (wchar_t *c = w; *c; c++) if (*c == '/') *c = '\\';
  return w;
}
static void turn(char *s, char from, char to) { for (; *s; s++) if (*s == from) *s = to; }
static void narrow(const wchar_t *w, char *out) {
  if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, P, NULL, NULL)) *out = 0;
  turn(out, '\\', '/');
}
static void straight(char *p) {                            /* without . and .. ; p holds P bytes */
  wchar_t w[P], x[P];
  if (MultiByteToWideChar(CP_UTF8, 0, p, -1, w, P) && GetFullPathNameW(w, P, x, NULL)) narrow(x, p);
}
static DWORD marks(const char *p) { return GetFileAttributesW(WIDE(p)); }
static int is_file(const char *p) { const DWORD a = marks(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static int is_dir(const char *p) { const DWORD a = marks(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static int name_ok(const char *s) {                        /* a place below a folder, and nothing else */
  if (!*s || *s == '/' || strstr(s, "..") || strpbrk(s, ":\\*?\"<>|") || strlen(s) > 600) return 0;
  for (; *s; s++) if ((unsigned char)*s < 32 || (*s == '/' && (!s[1] || s[1] == '/'))) return 0;
  return 1;
}
static void folders(const char *path, size_t from) {       /* the folders a file stands in, below the first `from` letters */
  char p[P];
  snprintf(p, sizeof p, "%s", path);
  for (char *s = strchr(p + (from ? from : 3), '/'); s; s = strchr(s + 1, '/')) { *s = 0; CreateDirectoryW(WIDE(p), NULL); *s = '/'; }
}
static DWORD real(const char *path, wchar_t *out) {        /* where it really is, links followed */
  HANDLE h = CreateFileW(WIDE(path), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
  const DWORD n = h != INVALID_HANDLE_VALUE ? GetFinalPathNameByHandleW(h, out, P, 0) : 0;
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
  return n < P ? n : 0;
}
static int inside(const char *path, const char *dir) {     /* a link a program made may lead out of its folder */
  wchar_t a[P], b[P];
  const DWORD k = real(path, a), n = real(dir, b);
  return n && k >= n && !_wcsnicmp(a, b, n) && (!a[n] || a[n] == '\\');
}
static char *slurp(const char *path, size_t *n) {
  HANDLE f = CreateFileW(WIDE(path), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
  LARGE_INTEGER z;
  char *b = NULL;
  if (f == INVALID_HANDLE_VALUE) return NULL;
  if (GetFileSizeEx(f, &z) && z.QuadPart < 0x7fffffff && (b = malloc((size_t)z.QuadPart + 1)) != NULL) {
    DWORD k = 0;
    if (!ReadFile(f, b, (DWORD)z.QuadPart, &k, NULL)) { free(b); b = NULL; }
    else { b[k] = 0; *n = k; }
  }
  CloseHandle(f);
  return b;
}
static int spill(const char *path, const void *b, size_t n) {   /* whole or not at all */
  char t[P + 8];
  snprintf(t, sizeof t, "%s.new", path);
  HANDLE f = CreateFileW(WIDE(t), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return 0;
  int ok = 1;
  for (size_t at = 0; ok && at < n; ) {
    DWORD k = 0;
    ok = WriteFile(f, (const char *)b + at, (DWORD)(n - at > 1 << 26 ? 1 << 26 : n - at), &k, NULL) && k;
    at += k;
  }
  ok = CloseHandle(f) && ok;
  if (ok) ok = MoveFileExW(WIDE(t), WIDE(path), MOVEFILE_REPLACE_EXISTING) != 0;
  if (!ok) DeleteFileW(WIDE(t));
  return ok;
}
typedef int (*Each)(const char *dir, const char *name, const WIN32_FIND_DATAW *d, void *arg);   /* 0: go on */
static int each(const char *dir, Each fn, void *arg) {
  char p[P], u[P];
  WIN32_FIND_DATAW d;
  snprintf(p, sizeof p, "%s/*", dir);
  HANDLE h = FindFirstFileW(WIDE(p), &d);
  int rc = 0;
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    narrow(d.cFileName, u);
    if (strcmp(u, ".") && strcmp(u, "..")) rc = fn(dir, u, &d, arg);
  } while (!rc && FindNextFileW(h, &d));
  FindClose(h);
  return rc;
}
static int remove_one(const char *dir, const char *name, const WIN32_FIND_DATAW *d, void *arg) {
  char p[P];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  if (d->dwFileAttributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(WIDE(p), FILE_ATTRIBUTE_NORMAL);
  if (!(d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW(WIDE(p));
  else { if (!(d->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) each(p, remove_one, arg); RemoveDirectoryW(WIDE(p)); }   /* a link goes, not what it leads to */
  return 0;
}
static int remove_tree(const char *dir, int tries) {       /* an ended program lets go of its files a little later */
  while (tries--) {
    each(dir, remove_one, NULL);
    if (RemoveDirectoryW(WIDE(dir)) || marks(dir) == INVALID_FILE_ATTRIBUTES) return 1;
    if (tries) Sleep(150);
  }
  return 0;
}

/* ---- answers that take time ------------------------------------------------------------------------------------------------------------ */
typedef struct Wait { struct Wait *next; unsigned id; int ready, gone; AgReply r; } Wait;
static Wait *waits;
static unsigned wait_no;
static const char JSON[] = "application/json; charset=utf-8";
static void fill(AgReply *r, int code, const char *type, const Buf *o) { *r = (AgReply){code, type, o->b, o->n, 0}; }
static void tell(AgReply *r, int code, const char *f, ...) {
  char t[P];
  va_list v;
  va_start(v, f);
  vsnprintf(t, sizeof t, f, v);
  va_end(v);
  Buf o = {0};
  put(&o, t, strlen(t));
  fill(r, code, "text/plain; charset=utf-8", &o);
}
static void done(unsigned id, const AgReply *r) {
  EnterCriticalSection(&cs);
  for (Wait **at = &waits; *at; at = &(*at)->next) if ((*at)->id == id) {
    Wait *w = *at;
    if (w->gone) { *at = w->next; free(r->b); free(w); } else { w->r = *r; w->ready = 1; }
    break;
  }
  LeaveCriticalSection(&cs);
}
static void later(AgReply *r, LPTHREAD_START_ROUTINE fn, void *arg, unsigned *id) {   /* arg is the thread's; its ticket goes into *id, within arg */
  Wait *w = zeros(sizeof *w);
  EnterCriticalSection(&cs);
  if (!++wait_no) ++wait_no;
  const unsigned no = w->id = *id = wait_no;
  w->next = waits;
  waits = w;
  LeaveCriticalSection(&cs);
  *r = (AgReply){.wait = no};
  HANDLE t = CreateThread(NULL, 0, fn, arg, 0, NULL);
  if (t) CloseHandle(t); else { AgReply a; tell(&a, 500, "no thread"); done(no, &a); }
}
int agents_ready(unsigned id, AgReply *r) {
  int ok = 0;
  EnterCriticalSection(&cs);
  for (Wait **at = &waits; *at; at = &(*at)->next) if ((*at)->id == id) {
    Wait *w = *at;
    if (w->ready) { *r = w->r; *at = w->next; free(w); ok = 1; }
    break;
  }
  LeaveCriticalSection(&cs);
  return ok;
}
void agents_forget(unsigned id) {
  AgReply r;
  EnterCriticalSection(&cs);
  for (Wait *w = waits; w; w = w->next) if (w->id == id) w->gone = 1;
  if (agents_ready(id, &r)) free(r.b);
  LeaveCriticalSection(&cs);
}

/* ---- definitions ------------------------------------------------------------------------------------------------------------------------- */
typedef struct { JDoc doc; const JVal *v; int mine; const char *dir; char file[300], err[300]; } Def;
typedef struct { Def *d; const char *id; Buf *o; int n; List seen; } Defs;
static int def_each(const char *dir, const char *name, const WIN32_FIND_DATAW *w, void *arg);
static int def_read(Def *d) {
  char p[P];
  size_t n = 0;
  snprintf(p, sizeof p, "%s/%s", d->dir, d->file);
  char *t = slurp(p, &n);
  if (!t) snprintf(d->err, sizeof d->err, "the file cannot be read");
  else if (!j_parse(&d->doc, t, n, d->err, sizeof d->err)) {
    d->v = d->doc.root;
    const char *id = j_str(d->v, "id", "");
    const JVal *w = j_get(d->v, "programs");
    if (!*id || strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") != strlen(id)) snprintf(d->err, sizeof d->err, "\"id\" must be a name of letters and digits");
    else if (!w || w->type != J_ARR) snprintf(d->err, sizeof d->err, "\"programs\" is missing");
  }
  free(t);
  if (!*d->err) return 1;
  j_free(&d->doc);
  d->v = NULL;
  return 0;
}
static int def_find(const char *id, Def *d) {              /* the user's own come first */
  Defs q = {.d = d, .id = id};
  return each(mine_dir, def_each, &q) || each(studio_dir, def_each, &q);
}

/* ---- where a program is -------------------------------------------------------------------------------------------------------------------- */
static int is_batch(const char *p) { const char *e = strrchr(p, '.'); return e && (!_stricmp(e, ".cmd") || !_stricmp(e, ".bat")); }
static int with_ending(const char *path, char *out) {
  static const char *const E[] = {".exe", ".com", ".cmd", ".bat"};
  const char *dot = strrchr(path, '.');
  for (int i = 0; i < 4 && dot; i++) if (!_stricmp(dot, E[i])) { snprintf(out, P, "%s", path); return is_file(out); }
  for (int i = 0; i < 4; i++) { snprintf(out, P, "%s%s", path, E[i]); if (is_file(out)) return 1; }
  return 0;
}
static int on_path(const char *name, char *out) {          /* a whole path, or a bare name on PATH, never in the folder one stands in */
  char p[P];
  if (strchr(name, '/')) { snprintf(p, sizeof p, "%s", name); straight(p); return name[0] && name[1] == ':' && with_ending(p, out); }
  const DWORD n = GetEnvironmentVariableW(L"PATH", NULL, 0);
  wchar_t *path = zeros((n + 1) * sizeof *path), w[P];
  int ok = 0;
  GetEnvironmentVariableW(L"PATH", path, n + 1);
  for (wchar_t *a = path, *e; *a && !ok; a = *e ? e + 1 : e) {
    e = a + wcscspn(a, L";");
    size_t k = 0;
    for (wchar_t *c = a; c < e && k + 1 < P; c++) if (*c != '"') w[k++] = *c;
    w[k] = 0;
    narrow(w, p);
    if (!p[0] || p[1] != ':') continue;
    snprintf(p + strlen(p), sizeof p - strlen(p), "/%s", name);
    straight(p);
    ok = with_ending(p, out);
  }
  free(path);
  return ok;
}
static int replace(const char *s, const char *what, const char *by, char *out) {   /* the first one; out may be s */
  const char *at = strstr(s, what);
  char t[P];
  if (!at) return 0;
  snprintf(t, sizeof t, "%.*s%s%s", (int)(at - s), s, by, at + strlen(what));
  memcpy(out, t, sizeof t);
  return 1;
}
static void expand(const char *s, const char *dir, char *out) {   /* %NAME% and {dir}, the definition's folder */
  char t[P];
  wchar_t w[P], x[P];
  snprintf(t, sizeof t, "%s", s);
  replace(t, "{dir}", dir, t);
  if (strchr(t, '%') && MultiByteToWideChar(CP_UTF8, 0, t, -1, w, P) && ExpandEnvironmentStringsW(w, x, P)) narrow(x, t);
  memcpy(out, t, sizeof t);
}
/* a .cmd that only starts something else (those npm, pnpm and others write): what it starts, and the first arguments. 0: not clear */
static int shim(const char *cmd, char *exe, List *first) {
  size_t n = 0;
  char dir[P], *t = slurp(cmd, &n);
  snprintf(dir, sizeof dir, "%s", cmd);
  strrchr(dir, '/')[1] = 0;
  int ok = 0;
  for (char *l = t, *next; l && l < t + n && !ok; l = next) {
    next = l + strcspn(l, "\r\n");
    if (*next) *next++ = 0;
    char *all = strstr(l, "%*"), w[P], v[P];
    if (!all) continue;
    *all = 0;
    int in = 0;
    for (char *c = l; *c; c++) { if (*c == '"') in ^= 1; else if (*c == '&' && !in) l = c + 1; }
    List got = {0};
    ok = 1;
    for (char *c = l; ok && *c; ) {
      c += strspn(c, " \t@");
      if (!*c) break;
      size_t k = 0;
      for (in = 0; *c && (in || !strchr(" \t", *c)); c++) if (*c == '"') in ^= 1; else if (k + 1 < sizeof w) w[k++] = *c;
      w[k] = 0;
      *v = 0;
      if (!strcmp(w, "%_prog%")) {                         /* SET "_prog=...", said before this line: the first that is there */
        for (char *q = t; q + 6 < l && !*v; q++) {
          char r[P];
          if (memcmp(q, "_prog=", 6)) continue;
          snprintf(r, sizeof r, "%.*s", (int)strcspn(q + 6, "\"\r\n"), q + 6);
          replace(r, "%dp0%\\", dir, r);
          turn(r, '\\', '/');
          if (strchr(r, '%') || !on_path(r, v)) *v = 0;
        }
        memcpy(w, v, sizeof w);
      } else if (replace(w, "%dp0%\\", dir, w) || replace(w, "%~dp0\\", dir, w) || replace(w, "%~dp0", dir, w)) {
        turn(w, '\\', '/');
        straight(w);
        if (got.n && marks(w) == INVALID_FILE_ATTRIBUTES) ok = 0;
      }
      if (!*w || strchr(w, '%')) ok = 0; else add(&got, w);
    }
    if (ok) ok = got.n && on_path(got.a[0], w) && !is_batch(w);
    if (ok) { snprintf(exe, P, "%s", w); for (int i = 1; i < got.n; i++) add(first, got.a[i]); }
    drop_list(&got);
  }
  free(t);
  return ok;
}
/* the program of a definition: 0 not installed, 1 found, 2 a .cmd that must go through cmd.exe. found: the file itself, exe: what it starts */
static int program(const Def *d, char *found, char *exe, List *first) {
  for (const JVal *c = j_get(d->v, "programs")->child; c; c = c->next) {
    char p[P];
    int how = 1;
    if (c->type != J_STR) continue;
    expand(c->str, d->dir, p);
    turn(p, '\\', '/');
    if (!on_path(p, found)) continue;
    snprintf(exe, P, "%s", found);
    if (is_batch(found)) how = shim(found, exe, first) ? 1 : 2;
    const JVal *f = j_get(d->v, "first");
    for (f = f && f->type == J_ARR ? f->child : NULL; f; f = f->next) if (f->type == J_STR) { expand(f->str, d->dir, p); add(first, p); }
    return how;
  }
  return 0;
}
static int def_each(const char *dir, const char *name, const WIN32_FIND_DATAW *w, void *arg) {
  Defs *q = arg;
  const size_t k = strlen(name);
  if ((w->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || k < 6 || k > 250 || _stricmp(name + k - 5, ".json")) return 0;
  Def one, *d = q->d ? q->d : &one;
  memset(d, 0, sizeof *d);
  d->dir = dir;
  d->mine = dir == mine_dir;
  snprintf(d->file, sizeof d->file, "%s", name);
  const int ok = def_read(d);
  if (q->id) {                                             /* one is looked for */
    if (ok && !strcmp(j_str(d->v, "id", ""), q->id)) return 1;
    j_free(&d->doc);
    return 0;
  }
  const char *id = ok ? j_str(d->v, "id", "") : name, *mine = d->mine ? "true" : "false";
  for (int i = 0; i < q->seen.n; i++) if (!strcmp(q->seen.a[i], id)) { j_free(&d->doc); return 0; }
  add(&q->seen, id);
  if (q->n++) put(q->o, ",", 1);
  put(q->o, "{", 1);
  if (!ok) { quoted(q->o, "id", name); put(q->o, ",", 1); quoted(q->o, "error", d->err); say(q->o, ",\"path\":\"\",\"mine\":%s}", mine); return 0; }
  for (const JVal *c = d->v->child; c; c = c->next) if (strcmp(c->key, "path") && strcmp(c->key, "url") && strcmp(c->key, "mine")) {
    quote(q->o, c->key, strlen(c->key)); put(q->o, ":", 1); value(q->o, c); put(q->o, ",", 1);
  }
  char at[P] = "", exe[P], url[700];
  List first = {0};
  if (!program(d, at, exe, &first)) *at = 0;
  drop_list(&first);
  const char *m = j_str(d->v, "module", "");
  snprintf(url, sizeof url, "%s%.600s", d->mine ? "/agents/mine/" : "/agents/", m);
  quoted(q->o, "path", at);
  put(q->o, ",", 1);
  quoted(q->o, "url", name_ok(m) ? url : "");
  say(q->o, ",\"mine\":%s}", mine);
  j_free(&d->doc);
  return 0;
}

/* ---- a program at work ------------------------------------------------------------------------------------------------------------------------ */
enum { READY, RUNNING, DONE, FAILED, STOPPED, LATE };
static const char *const STATE[] = {"ready", "running", "done", "failed", "stopped", "late"};
typedef struct {
  wchar_t exe[P], dir[P], *line, *env;
  char *in;
  size_t inn;
  List until;                                              /* the input stays open till the output has said all of these */
  int heard;
  int limit;                                               /* seconds, 0: none */
  HANDLE stop, seen;                                       /* stop: from outside */
  HANDLE log;                                              /* a job: both outputs, in whole lines; otherwise: */
  Buf out, err;
  CRITICAL_SECTION cs;
  int state;
  DWORD code;
  char why[400];
} Run;
typedef struct { Run *r; HANDLE h; int err; } Pipe;
static void log_put(Run *r, const char *b, size_t n) {
  DWORD k;
  EnterCriticalSection(&r->cs);
  for (size_t at = 0; at < n; at += k) if (!WriteFile(r->log, b + at, (DWORD)(n - at > 1 << 24 ? 1 << 24 : n - at), &k, NULL) || !k) break;
  LeaveCriticalSection(&r->cs);
}
static DWORD WINAPI pipe_read(void *arg) {
  Pipe *p = arg;
  Run *r = p->r;
  Buf own = {0}, *o = r->log ? &own : p->err ? &r->err : &r->out;
  char t[1 << 14];
  DWORD k;
  while (ReadFile(p->h, t, sizeof t, &k, NULL) && k) {
    if (r->log || o->n < KEEP) put(o, t, k);
    while (!p->err && o->b && r->heard < r->until.n && strstr(o->b, r->until.a[r->heard])) if (++r->heard == r->until.n) SetEvent(r->seen);
    if (!r->log) continue;
    size_t n = o->n;
    while (n && o->b[n - 1] != '\n') n--;
    if (!n && o->n > KEEP) n = o->n;                       /* a line without an end */
    if (!n) continue;
    log_put(r, o->b, n);
    memmove(o->b, o->b + n, o->n - n + 1);
    o->n -= n;
  }
  if (r->log && o->n) { put(o, "\n", 1); log_put(r, o->b, o->n); }
  free(own.b);
  return 0;
}
static DWORD WINAPI pipe_write(void *arg) {
  Pipe *p = arg;
  Run *r = p->r;
  DWORD k;
  for (size_t at = 0; at < r->inn; at += k) if (!WriteFile(p->h, r->in + at, (DWORD)(r->inn - at > 1 << 16 ? 1 << 16 : r->inn - at), &k, NULL)) break;
  if (r->until.n) WaitForSingleObject(r->seen, INFINITE);
  CloseHandle(p->h);
  return 0;
}
static int pair(HANDLE *theirs, HANDLE *mine, int in) {    /* only theirs may pass to the program */
  HANDLE a, b;
  if (!CreatePipe(&a, &b, NULL, 1 << 16)) return 0;
  *theirs = in ? a : b;
  *mine = in ? b : a;
  return SetHandleInformation(*theirs, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) != 0;
}
static void run(Run *r) {                                  /* returns when the program and all it started have ended */
  HANDLE their[3] = {0}, mine[3] = {0}, th[3] = {0};
  PROCESS_INFORMATION pi = {0};
  STARTUPINFOEXW si = {.StartupInfo = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES}};
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION kill = {.BasicLimitInformation = {.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE}};
  HANDLE job = CreateJobObjectW(NULL, NULL);
  SIZE_T z = 0;
  InitializeProcThreadAttributeList(NULL, 1, 0, &z);
  si.lpAttributeList = zeros(z);
  InitializeCriticalSection(&r->cs);
  r->seen = CreateEventW(NULL, TRUE, FALSE, NULL);
  r->state = FAILED;
  r->code = (DWORD)-1;
  int ok = job && r->seen && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &kill, sizeof kill);
  const int listed = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &z);
  for (int i = 0; i < 3 && ok; i++) ok = pair(&their[i], &mine[i], i == 0);
  ok = ok && listed && UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, their, sizeof their, NULL, NULL);
  si.StartupInfo.hStdInput = their[0];
  si.StartupInfo.hStdOutput = their[1];
  si.StartupInfo.hStdError = their[2];
  if (ok) ok = CreateProcessW(r->exe, r->line, NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, r->env, r->dir, &si.StartupInfo, &pi);
  if (!ok) snprintf(r->why, sizeof r->why, "the program could not be started (Windows error %lu)", GetLastError());
  else if (!AssignProcessToJobObject(job, pi.hProcess)) { snprintf(r->why, sizeof r->why, "the program cannot be kept together (Windows error %lu)", GetLastError()); TerminateProcess(pi.hProcess, 1); ok = 0; }
  for (int i = 0; i < 3; i++) if (their[i]) CloseHandle(their[i]);
  if (ok) {
    Pipe p[3] = {{r, mine[0], 0}, {r, mine[1], 0}, {r, mine[2], 1}};
    const ULONGLONG t0 = GetTickCount64();
    th[0] = CreateThread(NULL, 0, pipe_write, &p[0], 0, NULL);
    th[1] = CreateThread(NULL, 0, pipe_read, &p[1], 0, NULL);
    th[2] = CreateThread(NULL, 0, pipe_read, &p[2], 0, NULL);
    ResumeThread(pi.hThread);
    r->state = RUNNING;
    ULONGLONG answered = 0;
    HANDLE on[2] = {pi.hProcess, r->stop};
    while (r->state == RUNNING) {
      const DWORD w = WaitForMultipleObjects(r->stop ? 2 : 1, on, FALSE, 100);
      const ULONGLONG now = GetTickCount64();
      if (r->until.n && !answered && !WaitForSingleObject(r->seen, 0)) answered = now;
      if (w == WAIT_OBJECT_0) { GetExitCodeProcess(pi.hProcess, &r->code); if (answered) r->code = 0; r->state = r->code ? FAILED : DONE; }
      else if (w == WAIT_OBJECT_0 + 1) r->state = STOPPED;
      else if (answered && now - answered > 4000) { r->state = DONE; r->code = 0; }          /* it said all that was asked */
      else if (r->limit && now - t0 >= 1000ull * (unsigned)r->limit) r->state = LATE;
    }
    if (r->state == DONE || r->state == FAILED) WaitForMultipleObjects(2, th + 1, TRUE, 400);  /* the last words; what is still there then goes */
    TerminateJobObject(job, 1);
    SetEvent(r->seen);
    WaitForMultipleObjects(3, th, TRUE, INFINITE);
    for (int i = 0; i < 3; i++) CloseHandle(th[i]);
    mine[0] = NULL;                                        /* closed by its thread */
  }
  for (int i = 0; i < 3; i++) if (mine[i]) CloseHandle(mine[i]);
  if (pi.hProcess) { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
  if (listed) DeleteProcThreadAttributeList(si.lpAttributeList);
  free(si.lpAttributeList);
  CloseHandle(job);
  CloseHandle(r->seen);
  DeleteCriticalSection(&r->cs);
}
static void run_free(Run *r) {
  free(r->line); free(r->env); free(r->in); drop_list(&r->until); free(r->out.b); free(r->err.b);
  if (r->stop) CloseHandle(r->stop);
  memset(r, 0, sizeof *r);
}
static void put_arg(Buf *o, const char *a) {               /* as every program's start-up code takes a line apart */
  if (o->n) put(o, " ", 1);
  if (*a && !strpbrk(a, " \t\n\v\"")) { put(o, a, strlen(a)); return; }
  put(o, "\"", 1);
  for (;; a++) {
    const size_t k = strspn(a, "\\");
    a += k;
    for (size_t i = 0; i < (!*a || *a == '"' ? 2 * k + (*a != 0) : k); i++) put(o, "\\", 1);
    if (!*a) break;
    put(o, a, 1);
  }
  put(o, "\"", 1);
}
static int like(const char *s, const char *p) {            /* * stands for anything, case does not matter */
  for (; *p && *p != '*'; s++, p++) if (tolower((unsigned char)*s) != tolower((unsigned char)*p)) return 0;
  if (!*p) return !*s;
  for (;; s++) { if (like(s, p + 1)) return 1; if (!*s) return 0; }
}
static int by_name(const void *a, const void *b) { return _wcsicmp(*(wchar_t *const *)a, *(wchar_t *const *)b); }
static wchar_t *environment(const Def *d) {                /* NULL: the studio's own; else with what the definition sets or takes away (null) */
  const JVal *e = j_get(d->v, "env");
  if (!e || e->type != J_OBJ) return NULL;
  wchar_t *all = GetEnvironmentStringsW();
  size_t n = 0, k = 0, len = 1;
  for (wchar_t *w = all; *w; w += wcslen(w) + 1) n++;
  wchar_t **v = zeros((n + (size_t)e->count + 1) * sizeof *v), *made = zeros(((size_t)e->count + 1) * P * sizeof *made), *m = made;
  for (wchar_t *w = all; *w; w += wcslen(w) + 1) {
    int ours = 0;
    for (const JVal *c = e->child; c; c = c->next) {
      wchar_t name[P] = {0};
      MultiByteToWideChar(CP_UTF8, 0, c->key, -1, name, P);
      ours |= !_wcsnicmp(w, name, wcslen(name)) && w[wcslen(name)] == '=';
    }
    if (!ours) v[k++] = w;
  }
  for (const JVal *c = e->child; c; c = c->next) if (c->type == J_STR && *c->key && !strpbrk(c->key, "= ")) {
    char x[P], t[2 * P];
    if (strchr(c->str, '%') || strstr(c->str, "{dir}")) expand(c->str, d->dir, x); else snprintf(x, sizeof x, "%s", c->str);
    snprintf(t, sizeof t, "%s=%s", c->key, x);
    if (MultiByteToWideChar(CP_UTF8, 0, t, -1, m, P)) { v[k++] = m; m += P; }
  }
  qsort(v, k, sizeof *v, by_name);
  for (size_t i = 0; i < k; i++) len += wcslen(v[i]) + 1;
  wchar_t *one = zeros((len + 1) * sizeof *one), *o = one;
  for (size_t i = 0; i < k; i++) { wcscpy(o, v[i]); o += wcslen(o) + 1; }
  FreeEnvironmentStringsW(all);
  free(v);
  free(made);
  return one;
}
/* what is to be started, from a definition and arguments; 0: r->why says what is wrong */
static int prepare(Run *r, const Def *d, const List *args, const char *dir, char *exe) {
  List all = {0};
  Buf line = {0};
  char begin[P];
  *exe = 0;
  const int how = program(d, begin, exe, &all);
  int ok = how != 0;
  if (!ok) snprintf(r->why, sizeof r->why, "%.200s is not installed on this computer", j_str(d->v, "name", j_str(d->v, "id", "it")));
  const JVal *no = j_get(d->v, "never");
  for (int i = 0; ok && i < args->n; i++) {
    for (const JVal *c = no && no->type == J_ARR ? no->child : NULL; c && ok; c = c->next) if (c->type == J_STR && like(args->a[i], c->str)) {
      snprintf(r->why, sizeof r->why, "the definition of this agent never allows: %.200s", args->a[i]);
      ok = 0;
    }
    add(&all, args->a[i]);
  }
  snprintf(begin, sizeof begin, "%s", exe);
  turn(begin, '/', '\\');
  if (how == 1) { put_arg(&line, begin); for (int i = 0; i < all.n; i++) put_arg(&line, all.a[i]); }
  else if (how == 2) {                                     /* a .cmd of an unknown kind: only words a shell leaves alone */
    wchar_t w[P];
    GetSystemDirectoryW(w, P);
    narrow(w, exe);
    snprintf(exe + strlen(exe), P - strlen(exe), "/cmd.exe");
    say(&line, "cmd.exe /d /s /c \"\"%s\"", begin);
    for (int i = 0; ok && i < all.n; i++) {
      for (const char *c = all.a[i]; *c; c++) if ((unsigned char)*c < 32 || strchr("\"%^&|<>!()", *c)) ok = 0;
      if (!ok) snprintf(r->why, sizeof r->why, "%.200s is a shell file, and an argument has signs a shell takes for its own: name the program itself in the definition", begin);
      put(&line, " \"", 2);
      put(&line, all.a[i], strlen(all.a[i]));
      put(&line, "\"", 1);
    }
    put(&line, "\"", 1);
  }
  if (ok) {
    r->line = zeros((line.n + 1) * sizeof *r->line);
    MultiByteToWideChar(CP_UTF8, 0, line.b, -1, r->line, (int)line.n + 1);
    if (wcslen(r->line) > 32000) { snprintf(r->why, sizeof r->why, "too many letters in the arguments: long texts go through the standard input"); ok = 0; }
    MultiByteToWideChar(CP_UTF8, 0, exe, -1, r->exe, P);
    MultiByteToWideChar(CP_UTF8, 0, dir, -1, r->dir, P);
    for (wchar_t *c = r->exe; *c; c++) if (*c == '/') *c = '\\';
    for (wchar_t *c = r->dir; *c; c++) if (*c == '/') *c = '\\';
    r->env = environment(d);
  }
  drop_list(&all);
  free(line.b);
  return ok;
}

/* ---- questions ---------------------------------------------------------------------------------------------------------------------------------- */
typedef struct { Run r; unsigned ticket; } Ask;
static DWORD WINAPI ask_thread(void *arg) {
  Ask *a = arg;
  Run *r = &a->r;
  run(r);
  if (r->state == LATE) snprintf(r->why, sizeof r->why, "no answer within %d seconds", r->limit);
  Buf o = {0};
  say(&o, "{\"code\":%ld,\"out\":", *r->why ? -1 : (long)(int)r->code);
  quote(&o, r->out.b ? r->out.b : "", r->out.n);
  say(&o, ",\"err\":");
  if (*r->why) quote(&o, r->why, strlen(r->why)); else quote(&o, r->err.b ? r->err.b : "", r->err.n);
  put(&o, "}", 1);
  AgReply re;
  fill(&re, 200, JSON, &o);
  done(a->ticket, &re);
  run_free(r);
  free(a);
  return 0;
}
static void ask(const JVal *q, AgReply *r) {
  Def d;
  if (!def_find(j_str(q, "agent", ""), &d)) { tell(r, 404, "no such agent"); return; }
  const JVal *v = j_get(j_get(d.v, "asks"), j_str(q, "ask", "")), *in = j_get(v, "stdin");   /* stdin: a text, or values, one on a line */
  Ask *a = zeros(sizeof *a);
  List args = {0};
  Buf t = {0};
  char exe[P];
  add_all(&args, v && v->type == J_OBJ ? j_get(v, "args") : v);
  a->r.limit = j_int(v, "limit", ASK_LIMIT);
  if (in && in->type == J_STR) put(&t, in->str, strlen(in->str));
  else for (const JVal *c = in && in->type == J_ARR ? in->child : NULL; c; c = c->next) { value(&t, c); put(&t, "\n", 1); }
  for (char *c; t.b && (c = strstr(t.b, "{here}")) != NULL; ) {     /* the folder it is asked in */
    Buf u = {0};
    put(&u, t.b, (size_t)(c - t.b)); put(&u, ask_dir, strlen(ask_dir)); put(&u, c + 6, strlen(c + 6));
    free(t.b);
    t = u;
  }
  a->r.in = t.b;
  a->r.inn = t.n;
  if (*j_str(v, "until", "")) add(&a->r.until, j_str(v, "until", "")); else add_all(&a->r.until, j_get(v, "until"));
  if (!v) tell(r, 404, "this agent has no such question");
  else if (!prepare(&a->r, &d, &args, ask_dir, exe)) tell(r, 409, "%s", a->r.why);
  else { folders(ask_dir, 0); CreateDirectoryW(WIDE(ask_dir), NULL); later(r, ask_thread, a, &a->ticket); a = NULL; }
  if (a) { run_free(&a->r); free(a); }
  drop_list(&args);
  j_free(&d.doc);
}

/* ---- jobs: JOBS/ID/{job.json, log.txt, work/} ------------------------------------------------------------------------------------------------------- */
typedef struct Job {
  struct Job *next;
  char id[48], folder[P];                                  /* folder: where the agent works and its files are */
  JDoc doc;                                                /* as it was asked for */
  const JVal *v;
  char *text;
  List args;
  Run r;
  char exe[P];
  int state, limit, remove;
  DWORD code;
  long long at;
  double seconds;
  ULONGLONG t0;
  HANDLE lock, thread;
  char why[400];
} Job;
static Job *jobs;
static void job_path(const char *id, const char *what, char *out) { snprintf(out, P, "%.2200s/%.50s%s%s", jobs_dir, id, *what ? "/" : "", what); }
static double job_seconds(const Job *j) { return j->state == RUNNING ? (double)(GetTickCount64() - j->t0) / 1000 : j->seconds; }
static void job_say(Buf *o, const Job *j) {                /* what one knows of it, without the last bracket */
  put(o, "{", 1);
  quoted(o, "id", j->id); put(o, ",", 1);
  quoted(o, "agent", j_str(j->v, "agent", "")); put(o, ",", 1);
  quoted(o, "title", j_str(j->v, "title", ""));
  say(o, ",\"task\":");
  value(o, j_get(j->v, "task"));
  say(o, ",\"state\":\"%s\",\"code\":%ld,\"seconds\":%.1f,\"limit\":%d,\"time\":%lld,", STATE[j->state], (long)(int)j->code, job_seconds(j), j->limit, j->at);
  quoted(o, "why", j->why); put(o, ",", 1);
  quoted(o, "folder", j->folder);
}
static void job_tell(const Job *j, AgReply *r) { Buf o = {0}; job_say(&o, j); put(&o, "}", 1); fill(r, 200, JSON, &o); }
static void job_keep(const Job *j) {                       /* the record that stays */
  char p[P];
  Buf o = {0};
  job_say(&o, j);
  put(&o, ",", 1);
  quoted(&o, "program", j->exe);
  say(&o, ",\"args\":[");
  for (int i = 0; i < j->args.n; i++) { if (i) put(&o, ",", 1); quote(&o, j->args.a[i], strlen(j->args.a[i])); }
  put(&o, "]}\n", 3);
  job_path(j->id, "job.json", p);
  spill(p, o.b, o.n);
  free(o.b);
}
static void job_free(Job *j) {
  j_free(&j->doc);
  free(j->text);
  drop_list(&j->args);
  run_free(&j->r);
  if (j->lock) CloseHandle(j->lock);
  if (j->thread) CloseHandle(j->thread);
  free(j);
}
static void job_unlink(Job *j) { for (Job **at = &jobs; *at; at = &(*at)->next) if (*at == j) { *at = j->next; return; } }
static Job *job_known(const char *id) { for (Job *j = jobs; j; j = j->next) if (!strcmp(j->id, id)) return j; return NULL; }
/* one of an earlier day, or of another studio that is open now (*elsewhere), from its record */
static Job *job_read(const char *id, int *elsewhere) {
  char p[P], err[100];
  size_t n = 0;
  if (!*id || strlen(id) >= sizeof ((Job *)0)->id || strspn(id, "0123456789-") != strlen(id)) return NULL;
  job_path(id, "job.json", p);
  Job *j = zeros(sizeof *j);
  j->text = slurp(p, &n);
  if (!j->text || j_parse(&j->doc, j->text, n, err, sizeof err) || j->doc.root->type != J_OBJ) { job_free(j); return NULL; }
  j->v = j->doc.root;
  snprintf(j->id, sizeof j->id, "%s", id);
  job_path(id, "work", j->folder);
  const char *s = j_str(j->v, "state", "");
  while (j->state < LATE && strcmp(STATE[j->state], s)) j->state++;
  j->code = (DWORD)j_int(j->v, "code", 0);
  j->seconds = j_num(j->v, "seconds", 0);
  j->limit = j_int(j->v, "limit", 0);
  j->at = (long long)j_num(j->v, "time", 0);
  add_all(&j->args, j_get(j->v, "args"));
  snprintf(j->why, sizeof j->why, "%s", j_str(j->v, "why", ""));
  snprintf(j->exe, sizeof j->exe, "%s", j_str(j->v, "program", ""));
  if (j->state != RUNNING) return j;
  job_path(id, "lock", p);
  HANDLE h = CreateFileW(WIDE(p), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
  if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION) {
    const long long s0 = (long long)time(NULL) - j->at;
    *elsewhere = 1;
    j->t0 = GetTickCount64() - 1000ull * (unsigned long long)(s0 > 0 ? s0 : 0);
  } else { j->state = STOPPED; snprintf(j->why, sizeof j->why, "the studio was closed while it worked"); }
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
  return j;
}
static DWORD WINAPI job_thread(void *arg) {
  Job *j = arg;
  char p[P];
  run(&j->r);
  CloseHandle(j->r.log);
  EnterCriticalSection(&cs);
  j->seconds = (double)(GetTickCount64() - j->t0) / 1000;
  j->state = j->r.state;
  j->code = j->r.code;
  if (*j->r.why) snprintf(j->why, sizeof j->why, "%s", j->r.why);
  job_keep(j);
  if (j->lock) { CloseHandle(j->lock); j->lock = NULL; }   /* the file goes with it */
  job_path(j->id, "", p);
  const int gone = j->remove;
  if (gone) { job_unlink(j); job_free(j); }
  LeaveCriticalSection(&cs);
  if (gone) remove_tree(p, 40);
  return 0;
}
static int job_file(const Job *j, const char *name, const char *b, size_t n) {
  char p[P], up[P];
  if (!name_ok(name)) return 0;
  snprintf(p, sizeof p, "%.1700s/%s", j->folder, name);
  folders(p, strlen(j->folder) + 1);
  snprintf(up, sizeof up, "%s", p);
  *strrchr(up, '/') = 0;
  return inside(up, j->folder) && spill(p, b, n);
}
static void job_start(Job *j, const JVal *q, AgReply *r) {
  Def d;
  char p[P];
  if (j->state != READY) { tell(r, 409, "this job was started already"); return; }
  if (!def_find(j_str(j->v, "agent", ""), &d)) { tell(r, 404, "no such agent"); return; }
  if (j_get(q, "args")) { drop_list(&j->args); add_all(&j->args, j_get(q, "args")); }
  const char *in = j_str(q, "stdin", j_str(j->v, "stdin", ""));
  j->limit = j_int(q, "limit", j->limit);
  if (j->limit < 0) j->limit = 0;
  j->at = time(NULL);
  j->t0 = GetTickCount64();
  int ok = prepare(&j->r, &d, &j->args, j->folder, j->exe);
  if (ok) {
    j->r.in = _strdup(in);
    j->r.inn = strlen(in);
    j->r.limit = j->limit;
    j->r.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    job_path(j->id, "log.txt", p);
    j->r.log = CreateFileW(WIDE(p), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, 0, NULL);
    job_path(j->id, "lock", p);
    j->lock = CreateFileW(WIDE(p), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (j->lock == INVALID_HANDLE_VALUE) j->lock = NULL;
    j->state = RUNNING;
    job_keep(j);
    ok = j->r.log != INVALID_HANDLE_VALUE && (j->thread = CreateThread(NULL, 0, job_thread, j, 0, NULL)) != NULL;
    if (!ok) { snprintf(j->r.why, sizeof j->r.why, "its log cannot be written"); CloseHandle(j->r.log); if (j->lock) CloseHandle(j->lock); j->lock = NULL; }
  }
  if (ok) job_tell(j, r);
  else {
    snprintf(j->why, sizeof j->why, "%s", j->r.why);
    j->state = FAILED;
    j->code = (DWORD)-1;
    job_keep(j);
    run_free(&j->r);
    tell(r, 409, "%s", j->why);
  }
  j_free(&d.doc);
}
static void job_new(const char *body, size_t n, AgReply *r) {
  char p[P], err[200] = "an object is missing";
  Def d;
  Job *j = zeros(sizeof *j);
  j->text = zeros(n + 1);
  memcpy(j->text, body, n);
  if (j_parse(&j->doc, j->text, n, err, sizeof err) || j->doc.root->type != J_OBJ) { tell(r, 400, "no job: %s", err); job_free(j); return; }
  j->v = j->doc.root;
  if (!def_find(j_str(j->v, "agent", ""), &d)) { tell(r, 404, "no such agent"); job_free(j); return; }
  j_free(&d.doc);
  j->limit = j_int(j->v, "limit", LIMIT);
  if (j->limit < 0) j->limit = 0;
  add_all(&j->args, j_get(j->v, "args"));
  folders(jobs_dir, 0);
  CreateDirectoryW(WIDE(jobs_dir), NULL);
  const time_t now = time(NULL);
  char day[40];
  int ok = 0;
  strftime(day, sizeof day, "%Y%m%d-%H%M%S", localtime(&now));
  for (int i = 1; i < 1000 && !ok; i++) {
    snprintf(j->id, sizeof j->id, "%.20s-%d", day, i);
    job_path(j->id, "", p);
    ok = CreateDirectoryW(WIDE(p), NULL) != 0;
    if (!ok && GetLastError() != ERROR_ALREADY_EXISTS) break;
  }
  job_path(j->id, "work", j->folder);
  if (!ok || !CreateDirectoryW(WIDE(j->folder), NULL)) { tell(r, 500, "no folder for the job in %.2000s", jobs_dir); job_free(j); return; }
  j->at = now;
  const JVal *f = j_get(j->v, "files");
  for (f = f && f->type == J_OBJ ? f->child : NULL; f && ok; f = f->next) {
    Buf t = {0};
    if (f->type == J_STR) put(&t, f->str, strlen(f->str)); else value(&t, f);
    ok = job_file(j, f->key, t.b, t.n);
    if (!ok) tell(r, 400, "the file cannot be written: %.200s", f->key);
    free(t.b);
  }
  if (!ok) { remove_tree(p, 1); job_free(j); return; }
  j->next = jobs;
  jobs = j;
  job_keep(j);
  if (j_num(j->v, "start", 1) != 0) job_start(j, NULL, r); else job_tell(j, r);
}
typedef struct { Buf *o; const char *base; int n; } Walk;
static int walk(const char *dir, const char *name, const WIN32_FIND_DATAW *d, void *arg) {
  Walk *w = arg;
  char p[P];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  if (d->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return 0;
  if (d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return each(p, walk, arg);
  if (w->n >= FILES_SHOWN) return 1;
  const unsigned long long t = (unsigned long long)d->ftLastWriteTime.dwHighDateTime << 32 | d->ftLastWriteTime.dwLowDateTime;
  say(w->o, w->n++ ? ",[" : "[");
  quote(w->o, p + strlen(w->base) + 1, strlen(p) - strlen(w->base) - 1);
  say(w->o, ",%llu,%.3f]", (unsigned long long)d->nFileSizeHigh << 32 | d->nFileSizeLow, (double)(long long)(t - 116444736000000000ull) / 1e7);
  return 0;
}
static char *log_piece(const char *path, unsigned long long *from, DWORD *n) {   /* whole lines, also when one is longer than a piece */
  HANDLE f = CreateFileW(WIDE(path), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
  LARGE_INTEGER at, size;
  char *b = NULL;
  *n = 0;
  if (f == INVALID_HANDLE_VALUE) { *from = 0; return NULL; }
  GetFileSizeEx(f, &size);
  if (*from > (unsigned long long)size.QuadPart) *from = (unsigned long long)size.QuadPart;
  at.QuadPart = (long long)*from;
  const long long left = size.QuadPart - at.QuadPart;
  for (DWORD want = left > PIECE ? PIECE : (DWORD)left; want; want = 2ll * want > left ? (DWORD)left : 2 * want) {
    char *c = realloc(b, want + 1ull);
    if (!c) break;
    b = c;
    SetFilePointerEx(f, at, NULL, FILE_BEGIN);
    if (!ReadFile(f, b, want, n, NULL)) *n = 0;
    while (*n && b[*n - 1] != '\n') --*n;
    if (*n || want >= left || want > 1u << 30) break;
  }
  CloseHandle(f);
  return b;
}
static void job_show(const Job *j, const char *q, AgReply *r) {
  char p[P], a[40];
  Buf o = {0};
  DWORD k;
  unsigned long long from = query(q, "from", a, sizeof a) ? strtoull(a, NULL, 10) : 0;
  job_path(j->id, "log.txt", p);
  char *b = log_piece(p, &from, &k);
  job_say(&o, j);
  say(&o, ",\"log\":");
  quote(&o, b ? b : "", k);
  say(&o, ",\"at\":%llu,\"files\":[", from + k);
  free(b);
  Walk w = {&o, j->folder, 0};
  each(j->folder, walk, &w);
  say(&o, "],\"more\":%s}", w.n >= FILES_SHOWN ? "true" : "false");
  fill(r, 200, JSON, &o);
}
static int job_list(const char *dir, const char *name, const WIN32_FIND_DATAW *d, void *arg) {
  Walk *w = arg;
  int other = 0;
  (void)dir;
  if (!(d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
  Job *own = job_known(name), *j = own ? own : job_read(name, &other);
  if (j && !j->remove) { if (w->n++) put(w->o, ",", 1); job_say(w->o, j); say(w->o, ",\"at\":%lld}", j->at); }
  if (j && !own) job_free(j);
  return 0;
}
static const char *type_of(const char *p) {                /* nothing an agent wrote is ever shown as a page */
  static const char *const T[][2] = {{".png", "image/png"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".webp", "image/webp"}, {".gif", "image/gif"},
    {".wav", "audio/wav"}, {".json", "application/json; charset=utf-8"}, {".md", "text/plain; charset=utf-8"}, {".txt", "text/plain; charset=utf-8"}};
  const char *e = strrchr(p, '.');
  for (size_t i = 0; e && i < sizeof T / sizeof *T; i++) if (!_stricmp(e, T[i][0])) return T[i][1];
  return "application/octet-stream";
}
static void job_request(const char *how, char *id, const char *q, const char *body, size_t n, AgReply *r) {
  char *rest = strchr(id, '/'), p[P], err[200];
  if (rest) *rest++ = 0;
  const char *name = rest && !strncmp(rest, "files/", 6) ? rest + 6 : NULL;
  const int get = !strcmp(how, "GET"), post = !strcmp(how, "POST");
  int other = 0;
  Job *known = job_known(id), *j = known ? known : job_read(id, &other);
  if (!j || j->remove) { tell(r, 404, "no such job"); if (!known && j) job_free(j); return; }
  if (get && !rest) job_show(j, q, r);
  else if (get && name) {
    size_t k = 0;
    snprintf(p, sizeof p, "%.1700s/%s", j->folder, name_ok(name) ? name : "");
    char *b = name_ok(name) && inside(p, j->folder) ? slurp(p, &k) : NULL;
    if (b) *r = (AgReply){200, type_of(p), b, k, 0}; else tell(r, 404, "no such file");
  } else if (get) tell(r, 400, "no such request");
  else if (other) tell(r, 409, "another studio that is open now works on this job");
  else {
    if (!known) { j->next = jobs; jobs = known = j; }      /* it is this studio's from now on */
    if (!strcmp(how, "PUT") && name) {
      if (job_file(j, name, body, n)) tell(r, 200, "ok"); else tell(r, 400, "the file cannot be written");
    } else if (post && rest && !strcmp(rest, "start")) {
      JDoc d = {0};
      if (n && j_parse(&d, body, n, err, sizeof err)) tell(r, 400, "%s", err);
      else { job_start(j, d.root, r); j_free(&d); }
    } else if (post && rest && !strcmp(rest, "stop")) {
      if (j->state == RUNNING) SetEvent(j->r.stop);
      tell(r, 200, "ok");
    } else if (!strcmp(how, "DELETE") && !rest) {
      job_path(j->id, "", p);
      if (j->state == RUNNING) { j->remove = 1; SetEvent(j->r.stop); tell(r, 200, "ok"); }     /* its thread removes it */
      else if (remove_tree(p, 2)) { job_unlink(j); job_free(j); tell(r, 200, "ok"); }
      else tell(r, 500, "a file of it is in use");
    } else tell(r, 400, "no such request");
  }
  if (!known) job_free(j);
}

/* ---- copies of packs: BACKUPS/ID/{backup.json, pack/} ------------------------------------------------------------------------------------------------- */
typedef struct { const char *to; long files; unsigned long long size; int bad; } Copy;      /* to NULL: only counted */
static int copy_one(const char *dir, const char *name, const WIN32_FIND_DATAW *d, void *arg) {
  Copy *c = arg;
  char a[P], b[P];
  snprintf(a, sizeof a, "%s/%s", dir, name);
  if (d->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return 0;
  if (c->to) snprintf(b, sizeof b, "%s/%s", c->to, name);
  if (d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
    Copy in = {c->to ? b : NULL, 0, 0, c->to && !CreateDirectoryW(WIDE(b), NULL)};
    if (!in.bad) each(a, copy_one, &in);
    c->files += in.files;
    c->size += in.size;
    c->bad |= in.bad;
  } else if (!c->to || CopyFileW(WIDE(a), WIDE(b), TRUE)) { c->files++; c->size += (unsigned long long)d->nFileSizeHigh << 32 | d->nFileSizeLow; }
  else c->bad = 1;
  return c->bad;
}
static Copy copy_tree(const char *from, const char *to) {
  Copy c = {to, 0, 0, 0};
  if (to) { folders(to, 0); c.bad = !CreateDirectoryW(WIDE(to), NULL); }
  if (!c.bad) each(from, copy_one, &c);
  return c;
}
typedef struct { unsigned ticket; int what; char pack[700], id[800], label[P]; } Safe;
enum { COPY, RESTORE, FORGET };
static int backup_new(const char *pack, char *id, char *dir) {   /* a free name for one; its folder stands then */
  char t[40];
  const time_t now = time(NULL);
  strftime(t, sizeof t, "%Y%m%d-%H%M%S", localtime(&now));
  folders(backups_dir, 0);
  CreateDirectoryW(WIDE(backups_dir), NULL);
  for (int i = 1; i < 1000; i++) {
    snprintf(id, 800, "%.700s-%s", pack, t);
    if (i > 1) snprintf(id + strlen(id), 800 - strlen(id), "-%d", i);
    snprintf(dir, P, "%.1500s/%s", backups_dir, id);
    if (CreateDirectoryW(WIDE(dir), NULL)) return 1;
    if (GetLastError() != ERROR_ALREADY_EXISTS) return 0;
  }
  return 0;
}
static int backup_note(const char *id, const char *dir, const char *pack, const char *label, int kept, const Copy *c, Buf *o) {
  char p[P];
  put(o, "{", 1);
  quoted(o, "id", id); put(o, ",", 1);
  quoted(o, "pack", pack); put(o, ",", 1);
  quoted(o, "label", label);
  say(o, ",\"auto\":%s,\"at\":%lld,\"files\":%ld,\"size\":%llu}", kept ? "true" : "false", (long long)time(NULL), c->files, c->size);
  snprintf(p, sizeof p, "%.2300s/backup.json", dir);
  return spill(p, o->b, o->n);
}
static void safe_copy(const Safe *s, AgReply *r) {
  char id[800], dir[P], a[P], b[P];
  Buf o = {0};
  snprintf(a, sizeof a, "%.1600s/%s", packs_dir, s->pack);
  if (!backup_new(s->pack, id, dir)) { tell(r, 500, "no folder for copies"); return; }
  snprintf(b, sizeof b, "%.2300s/pack", dir);
  const Copy c = copy_tree(a, b);
  if (!c.bad && backup_note(id, dir, s->pack, s->label, 0, &c, &o)) { fill(r, 200, JSON, &o); return; }
  free(o.b);
  remove_tree(dir, 3);
  tell(r, 500, "the copy could not be written (is the disk full?)");
}
static void safe_restore(const Safe *s, AgReply *r) {      /* what stands there now becomes a copy itself */
  char id[800] = "", dir[P], now[P], was[P] = "", made[P], from[P];
  Buf o = {0};
  snprintf(from, sizeof from, "%.1500s/%s/pack", backups_dir, s->id);
  snprintf(now, sizeof now, "%.1600s/%s", packs_dir, s->pack);
  snprintf(made, sizeof made, "%.2300s/.restore-%lu", packs_dir, GetCurrentProcessId());
  remove_tree(made, 1);
  const Copy c = copy_tree(from, made);
  if (c.bad || !c.files) { remove_tree(made, 3); tell(r, 500, "the copy could not be read back (is the disk full?)"); return; }
  if (is_dir(now)) {
    const Copy k = copy_tree(now, NULL);
    if (backup_new(s->pack, id, dir)) snprintf(was, sizeof was, "%.2300s/pack", dir);
    if (!*was || !MoveFileExW(WIDE(now), WIDE(was), 0)) {
      if (*was) remove_tree(dir, 1);
      remove_tree(made, 3);
      tell(r, 500, "a file of the pack is in use: nothing was changed");
      return;
    }
    backup_note(id, dir, s->pack, "", 1, &k, &o);
    free(o.b);
    o = (Buf){0};
  }
  if (!MoveFileExW(WIDE(made), WIDE(now), 0)) {
    if (*was && MoveFileExW(WIDE(was), WIDE(now), 0)) remove_tree(dir, 1);
    remove_tree(made, 3);
    tell(r, 500, "the pack could not be put back: nothing was changed");
    return;
  }
  say(&o, "{\"ok\":true,");
  quoted(&o, "pack", s->pack); put(&o, ",", 1);
  quoted(&o, "kept", id); put(&o, "}", 1);
  fill(r, 200, JSON, &o);
}
static SRWLOCK safe_lock = SRWLOCK_INIT;                   /* one after the other */
static DWORD WINAPI safe_thread(void *arg) {
  Safe *s = arg;
  AgReply r;
  char p[P];
  AcquireSRWLockExclusive(&safe_lock);
  if (s->what == COPY) safe_copy(s, &r);
  else if (s->what == RESTORE) safe_restore(s, &r);
  else {
    snprintf(p, sizeof p, "%.1500s/%s", backups_dir, s->id);
    if (remove_tree(p, 3)) tell(&r, 200, "ok"); else tell(&r, 500, "a file of it is in use");
  }
  ReleaseSRWLockExclusive(&safe_lock);
  done(s->ticket, &r);
  free(s);
  return 0;
}
static int backup_read(const char *id, JDoc *d) {
  char p[P], err[100];
  size_t n = 0;
  if (!name_ok(id) || strchr(id, '/')) return 0;
  snprintf(p, sizeof p, "%.1500s/%s/backup.json", backups_dir, id);
  char *t = slurp(p, &n);
  const int ok = t && !j_parse(d, t, n, err, sizeof err);
  free(t);
  return ok;
}
static int backup_list(const char *dir, const char *name, const WIN32_FIND_DATAW *d, void *arg) {
  Walk *w = arg;
  JDoc doc;
  (void)dir;
  if (!(d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !backup_read(name, &doc)) return 0;
  if (w->n++) put(w->o, ",", 1);
  value(w->o, doc.root);
  j_free(&doc);
  return 0;
}
static void safe_request(const char *how, const char *path, const char *q, AgReply *r) {
  Safe *s = zeros(sizeof *s);
  char p[P];
  JDoc d = {0};
  int ok = 0;
  if (!strcmp(path, "/backup") && !strcmp(how, "POST")) {
    s->what = COPY;
    query(q, "pack", s->pack, sizeof s->pack);
    query(q, "label", s->label, sizeof s->label);
    snprintf(p, sizeof p, "%.1600s/%s/pack.json", packs_dir, s->pack);
    ok = name_ok(s->pack) && !strchr(s->pack, '/') && is_file(p);
    if (!ok) tell(r, 404, "no such pack");
  } else {
    s->what = !strcmp(path, "/restore") && !strcmp(how, "POST") ? RESTORE : FORGET;
    if (s->what == RESTORE) query(q, "id", s->id, sizeof s->id);
    else if (!strcmp(how, "DELETE") && !strncmp(path, "/backups/", 9)) snprintf(s->id, sizeof s->id, "%.799s", path + 9);
    if (backup_read(s->id, &d)) {
      snprintf(s->pack, sizeof s->pack, "%s", j_str(d.root, "pack", ""));
      j_free(&d);
      ok = name_ok(s->pack) && !strchr(s->pack, '/');
    }
    if (!ok) tell(r, 404, "no such copy");
  }
  if (ok) later(r, safe_thread, s, &s->ticket); else free(s);
}

/* ---- requests -------------------------------------------------------------------------------------------------------------------------------------------- */
int agents_request(const char *how, const char *path, const char *q, int studio, const char *body, size_t n, AgReply *r) {
  const int get = !strcmp(how, "GET"), post = !strcmp(how, "POST");
  char p[P];
  memset(r, 0, sizeof *r);
  if (get && !strncmp(path, "/agents/mine/", 13)) {        /* a module of the user's own: a script like the studio's */
    const char *e = strrchr(path, '.');
    size_t k = 0;
    char *b = NULL;
    if (name_ok(path + 13) && e && !strcmp(e, ".js")) { snprintf(p, sizeof p, "%.1700s/%s", mine_dir, path + 13); b = slurp(p, &k); }
    if (b) *r = (AgReply){200, "text/javascript; charset=utf-8", b, k, 0}; else tell(r, 404, "no such file");
    return 1;
  }
  const int list = !strcmp(path, "/agents/list"), question = !strcmp(path, "/agents/ask"), all = !strcmp(path, "/jobs"), one = !strncmp(path, "/jobs/", 6),
            copies = !strcmp(path, "/backups"), safe = !strcmp(path, "/backup") || !strcmp(path, "/restore") || !strncmp(path, "/backups/", 9);
  if (!list && !question && !all && !one && !copies && !safe) return 0;
  if (!studio) { tell(r, 403, "only for the studio's pages"); return 1; }
  Buf o = {0};
  if ((list || copies || all) && get) {
    Defs d = {.o = &o};
    Walk w = {&o, "", 0};
    put(&o, "[", 1);
    if (list) { each(mine_dir, def_each, &d); each(studio_dir, def_each, &d); }
    else if (copies) each(backups_dir, backup_list, &w);
    else { EnterCriticalSection(&cs); each(jobs_dir, job_list, &w); LeaveCriticalSection(&cs); }
    put(&o, "]", 1);
    drop_list(&d.seen);
    fill(r, 200, JSON, &o);
  } else if (question && post) {
    JDoc d = {0};
    if (j_parse(&d, body, n, p, 200)) tell(r, 400, "%.200s", p); else { ask(d.root, r); j_free(&d); }
  } else if (safe && !get) safe_request(how, path, q, r);
  else if ((all && post) || one) {
    EnterCriticalSection(&cs);
    if (all) job_new(body, n, r); else { snprintf(p, sizeof p, "%.2300s", path + 6); job_request(how, p, q, body, n, r); }
    LeaveCriticalSection(&cs);
  } else tell(r, 400, "no such request");
  return 1;
}
static void beside(const char *path, const char *name, char *out) {   /* the folder `name` next to `path` */
  char p[P];
  snprintf(p, sizeof p, "%s", path);
  while (strlen(p) > 3 && p[strlen(p) - 1] == '/') p[strlen(p) - 1] = 0;
  char *e = strrchr(p, '/');
  if (e) *e = 0;
  snprintf(out, P, "%.2000s/%s", p, name);
}
void agents_open(const char *pages, const char *packs) {
  wchar_t w[P];
  char home[P] = "";
  InitializeCriticalSection(&cs);
  snprintf(studio_dir, P, "%.2000s/agents", pages);
  snprintf(packs_dir, P, "%.2000s", packs);
  beside(packs, "agents", mine_dir);
  beside(packs, "backups", backups_dir);
  /* outside every project: an agent reads the notes (AGENTS.md and the like) of the folders above the one it works in */
  if (GetEnvironmentVariableW(L"YYH_WORK_DIR", w, P)) narrow(w, home);
  else if (GetEnvironmentVariableW(L"LOCALAPPDATA", w, P)) { narrow(w, home); snprintf(home + strlen(home), P - strlen(home), "/YuYuStudio"); }
  else { GetTempPathW(P, w); narrow(w, home); snprintf(home + strlen(home), P - strlen(home), "YuYuStudio"); }
  straight(home);
  snprintf(jobs_dir, P, "%.2000s/jobs", home);
  snprintf(ask_dir, P, "%.2000s/ask", home);
}
void agents_close(void) {
  HANDLE t[MAXIMUM_WAIT_OBJECTS];
  DWORD n = 0;
  EnterCriticalSection(&cs);
  for (Job *j = jobs; j; j = j->next) if (j->state == RUNNING) {
    SetEvent(j->r.stop);
    if (n < MAXIMUM_WAIT_OBJECTS && DuplicateHandle(GetCurrentProcess(), j->thread, GetCurrentProcess(), &t[n], SYNCHRONIZE, FALSE, 0)) n++;
  }
  LeaveCriticalSection(&cs);
  if (n) WaitForMultipleObjects(n, t, TRUE, 5000);
  for (DWORD i = 0; i < n; i++) CloseHandle(t[i]);
}
