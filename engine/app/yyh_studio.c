/* yyh_studio.c - yyh --studio: the studio's pages and the running engine on this computer's own address (127.0.0.1), for
 * the player's browser. One program, nothing to install, nothing sent anywhere. Requests (docs/CONTENT_FORMAT.md):
 *   GET  /...              the studio's pages (folder "studio" beside the program)
 *   POST /api              one command of yyh --serve (yyh_serve.c); "load" without "packs" means the studio's packs
 *   POST /live?n=&a=&b=&k=&room=    plays n ticks with the pads a and b (hex); answers with the picture and the sound, binary.
 *                          k: pixels for one of the game's while something finer is in view, 0 or none: as the drawings ask for,
 *                          up to room (what the place it is shown in has)
 *   GET  /files            every file of the packs with its size
 *   GET, PUT, DELETE /packs/NAME     a file of a pack; a deleted one goes to the folder ".deleted" beside the packs
 *   GET  /out/NAME         a picture or a sound a command has written
 *   GET  /format           docs/CONTENT_FORMAT.md
 *   POST /helper?port=&path=    asks a program of the user's own on this computer (a model he runs), nothing else is ever reached;
 *   GET  /helper           ... 202 while it thinks, then its answer. The studio asks only after it was turned on.
 *   /agents/... /jobs... /backup... /restore    programs that work for the studio, and copies to go back to (agents.c)
 * Only pages from this address may ask. What comes out of packs and out/ is data for them, never a page itself, and nothing is written
 * outside packs and out/. Holds no game data. */
#include <direct.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include "agents.h"
#include "content.h"
#include "eng_audio.h"
#include "eng_rt.h"
#include "game.h"
#include "game_mem.h"
#include "yyh_app.h"

enum { PORT = 8993, CONNS = 32, MOST = 256 << 20, LIVE_TICKS = 600, LEN = 12000 };
typedef struct { SOCKET s; char *b; size_t n, cap; unsigned wait; } Conn;        /* wait: its last request is still being worked on */
static Conn conn[CONNS];
static char pages[LEN / 3], packs[LEN / 3], outs[LEN / 3];
static int port, over, a_page;                             /* a_page: the answer is one of the studio's own pages */

/* ---- paths: UTF-8 here, wide for the system ------------------------------------------------------------------------------------- */
static wchar_t *plain(const char *s) { static wchar_t w[LEN]; if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, w, LEN)) *w = 0; return w; }
static wchar_t *wide(const char *s) {                      /* a whole path of any length */
  static wchar_t w[2][LEN];
  static int k;
  const int at = s[0] && s[1] == ':' ? 4 : 0;
  k ^= 1;
  if (at) memcpy(w[k], L"\\\\?\\", 4 * sizeof **w);
  if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, w[k] + at, LEN - at)) w[k][0] = 0;
  for (wchar_t *c = w[k]; at && *c; c++) if (*c == '/') *c = '\\';
  return w[k];
}
static void whole(const char *rel, char *out, size_t n) {
  static wchar_t w[LEN];
  static char u[3 * LEN];
  if (!GetFullPathNameW(plain(rel), LEN, w, NULL)) w[0] = 0;
  WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u, NULL, NULL);
  for (char *p = u; *p; p++) if (*p == '\\') *p = '/';
  snprintf(out, n, "%s", u);
}
static void folders(const char *path) {                    /* the folders a file stands in */
  char p[LEN];
  snprintf(p, sizeof p, "%s", path);
  for (char *s = strchr(p + 3, '/'); s; s = strchr(s + 1, '/')) { *s = 0; CreateDirectoryW(wide(p), NULL); *s = '/'; }
}

/* ---- answers ------------------------------------------------------------------------------------------------------------------------ */
static void push(SOCKET s, const void *p, size_t n) {
  const char *b = p;
  while (n) {
    const int k = send(s, b, n > 1 << 20 ? 1 << 20 : (int)n, 0);
    if (k > 0) { b += k; n -= (size_t)k; continue; }
    if (WSAGetLastError() != WSAEWOULDBLOCK) return;
    fd_set w;
    FD_ZERO(&w);
    FD_SET(s, &w);
    struct timeval t = {10, 0};
    if (select(0, NULL, &w, NULL, &t) <= 0) return;
  }
}
static void answer(SOCKET s, int code, const char *type, const void *p, size_t n) {
  char h[500];
  const int k = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %llu\r\nCache-Control: no-store\r\n"
                         "X-Content-Type-Options: nosniff\r\n%sConnection: keep-alive\r\n\r\n", code, code == 200 ? "OK" : "Error", type, (unsigned long long)n,
                         a_page ? "" : "Content-Security-Policy: sandbox; default-src 'none'\r\n");   /* opened by itself it can do nothing */
  push(s, h, (size_t)k);
  if (n) push(s, p, n);
}
static void text(SOCKET s, int code, const char *t) { answer(s, code, "text/plain; charset=utf-8", t, strlen(t)); }
static const char *type_of(const char *p) {
  static const char *const T[][2] = {{".html", "text/html; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"}, {".css", "text/css; charset=utf-8"},
    {".json", "application/json; charset=utf-8"}, {".png", "image/png"}, {".wav", "audio/wav"}, {".svg", "image/svg+xml"}, {".md", "text/plain; charset=utf-8"}};
  static const char *const DATA[][2] = {{".json", "application/json; charset=utf-8"}, {".png", "image/png"}, {".wav", "audio/wav"}, {".md", "text/plain; charset=utf-8"},
    {".txt", "text/plain; charset=utf-8"}, {".html", "text/plain; charset=utf-8"}, {".htm", "text/plain; charset=utf-8"}, {".svg", "text/plain; charset=utf-8"}, {".js", "text/plain; charset=utf-8"}, {".css", "text/plain; charset=utf-8"}};
  const char *e = strrchr(p, '.');
  for (size_t i = 0; a_page && e && i < sizeof T / sizeof *T; i++) if (!strcmp(e, T[i][0])) return T[i][1];
  for (size_t i = 0; !a_page && e && i < sizeof DATA / sizeof *DATA; i++) if (!_stricmp(e, DATA[i][0])) return DATA[i][1];
  return "application/octet-stream";
}
static void file_get(SOCKET s, const char *dir, const char *name) {
  char p[LEN];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  FILE *f = place_ok(name) ? _wfopen(wide(p), L"rb") : NULL;
  if (!f) { text(s, 404, "no such file"); return; }
  _fseeki64(f, 0, SEEK_END);
  const size_t n = (size_t)_ftelli64(f);
  rewind(f);
  char *b = malloc(n + 1);
  if (b && fread(b, 1, n, f) == n) answer(s, 200, type_of(name), b, n); else text(s, 500, "the file cannot be read");
  free(b);
  fclose(f);
}
static const char NO_PLACE[] = "no such place: a name Windows keeps for itself, or a way out of the packs' folder";
static void file_put(SOCKET s, const char *name, const char *b, size_t n) {       /* whole or not at all */
  char p[LEN], t[LEN + 8];
  snprintf(p, sizeof p, "%s/%s", packs, name);
  snprintf(t, sizeof t, "%s.new", p);
  if (!place_ok(name)) { text(s, 400, NO_PLACE); return; }
  folders(p);
  DeleteFileW(wide(t));                                    /* left over, or a link */
  FILE *f = _wfopen(wide(t), L"wb");
  int ok = f && fwrite(b, 1, n, f) == n;
  if (f && fclose(f)) ok = 0;
  if (ok && !MoveFileExW(wide(t), wide(p), MOVEFILE_REPLACE_EXISTING)) ok = 0;
  if (ok) text(s, 200, "ok"); else { if (f) DeleteFileW(wide(t)); text(s, 500, "the file cannot be written"); }
}
static void file_delete(SOCKET s, const char *name) {
  char p[LEN], q[LEN];
  snprintf(p, sizeof p, "%s/%s", packs, name);
  snprintf(q, sizeof q, "%s/.deleted/%llu/%s", packs, (unsigned long long)time(NULL), name);
  if (!place_ok(name)) { text(s, 400, NO_PLACE); return; }
  folders(q);
  if (MoveFileExW(wide(p), wide(q), MOVEFILE_REPLACE_EXISTING)) text(s, 200, "ok"); else text(s, 404, "no such file");
}
typedef struct { char *b; size_t n, cap; } Buf;
static void buf_put(Buf *o, const char *s) {
  const size_t n = strlen(s);
  if (o->n + n + 1 > o->cap) { char *q = realloc(o->b, o->cap = 2 * o->cap + n + 4096); if (!q) return; o->b = q; }
  memcpy(o->b + o->n, s, n + 1);
  o->n += n;
}
static void list_dir(Buf *o, const char *rel, int *n, int deep) {
  char p[LEN], item[LEN + 60], u[MAX_PATH * 3];
  snprintf(p, sizeof p, "%s/%s*", packs, rel);
  WIN32_FIND_DATAW d;
  HANDLE h = FindFirstFileW(wide(p), &d);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, u, sizeof u, NULL, NULL);
    if (*u == '.' || strchr(u, '"')) continue;
    snprintf(p, sizeof p, "%s%s", rel, u);
    if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (deep < 5) { strcat(p, "/"); list_dir(o, p, n, deep + 1); } continue; }
    snprintf(item, sizeof item, "%s[\"%s\",%llu]", (*n)++ ? "," : "", p, (unsigned long long)d.nFileSizeHigh << 32 | d.nFileSizeLow);
    buf_put(o, item);
  } while (FindNextFileW(h, &d));
  FindClose(h);
}
static void list(SOCKET s) {
  Buf o = {0};
  int n = 0;
  buf_put(&o, "[");
  list_dir(&o, "", &n, 0);
  buf_put(&o, "]");
  answer(s, 200, "application/json; charset=utf-8", o.b, o.n);
  free(o.b);
}

/* ---- the engine ------------------------------------------------------------------------------------------------------------------------ */
static void api(SOCKET s, const char *b, size_t n) {
  static FILE *f;
  if (!f) { f = fopen("answer.tmp", "wb+"); if (!f) { text(s, 500, "no place for answers"); return; } }
  rewind(f);
  over |= serve_command(b, n, f);
  const long k = ftell(f);
  char *o = malloc((size_t)k + 1);
  rewind(f);
  if (o && fread(o, 1, (size_t)k, f) == (size_t)k) answer(s, 200, "application/json; charset=utf-8", o, (size_t)k);
  else text(s, 500, "no answer");
  free(o);
}
static unsigned long arg(const char *q, const char *name, int base, unsigned long def) {
  const size_t n = strlen(name);
  for (; q; q = strchr(q, '&')) { q += strcspn(q, "?&") == 0; if (!strncmp(q, name, n) && q[n] == '=') return strtoul(q + n + 1, NULL, base); }
  return def;
}
/* "YYHL", then 32-bit words: width, height, ticks played, sound frames, main, sub, 1 after a fault, tick; the picture
 * (r g b a) of the last tick; the sound of all of them, 16-bit stereo at 48 kHz */
static void live(SOCKET s, const char *q) {
  unsigned long n = arg(q, "n", 10, 1);
  eng_detail((int)arg(q, "k", 10, 0));
  eng_detail_room((int)arg(q, "room", 10, 0));
  if (n > LIVE_TICKS) n = LIVE_TICKS;
  eng_input.pad[0] = (uint16_t)arg(q, "a", 16, 0);
  eng_input.pad[1] = (uint16_t)arg(q, "b", 16, 0);
  static float snd[2 * 4800];
  static int16_t pcm[2 * 4800 * 8];
  uint32_t t = 0, k = 0;
  int rc = 0;
  for (; t < n && !rc; t++) {
    rc = serve_tick();
    int m = eng_audio_frames_for_tick();
    if (m > 4800) m = 4800;
    eng_audio_render(snd, (size_t)m);
    eng_audio_limit(snd, m, eng_audio_foreign());
    if (n > 8) continue;                                   /* a jump: nobody hears it */
    for (int i = 0; i < 2 * m && k < sizeof pcm / 2; i++) pcm[k++] = (int16_t)(snd[i] > 0.99996f ? 32767 : snd[i] < -1.0f ? -32768 : (int)(snd[i] * 32768.0f));
  }
  const EngFrame *f = eng_frame();
  const uint32_t head[9] = {0x4C485959, (uint32_t)f->w, (uint32_t)f->h, t, k / 2, W(0), W(2), (uint32_t)(rc != 0), game_ticks()};
  const size_t pic = (size_t)f->w * (size_t)f->h * 4;
  char *o = malloc(sizeof head + pic + 2 * k);
  if (!o) { text(s, 500, "no memory"); return; }
  memcpy(o, head, sizeof head);
  memcpy(o + sizeof head, f->rgba, pic);
  memcpy(o + sizeof head + pic, pcm, 2 * k);
  answer(s, 200, "application/octet-stream", o, sizeof head + pic + 2 * k);
  free(o);
}

static void unescape(char *s) {
  char *o = s;
  for (; *s; s++) {
    unsigned c;
    if (*s == '%' && sscanf(s + 1, "%2x", &c) == 1) { *o++ = (char)c; s += 2; } else *o++ = *s;
  }
  *o = 0;
}
/* ---- a helper of the user's own ------------------------------------------------------------------------------------------------------------- */
typedef struct { int port; char path[200]; char *body, *got; size_t n, k; } Ask;
static Ask ask;
static volatile LONG asking;                               /* 0 nobody, 1 it thinks, 2 answered, 3 no answer */
static DWORD WINAPI ask_thread(void *p) {
  (void)p;
  SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((u_short)ask.port)};
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);              /* this computer, always */
  const DWORD patience = 15 * 60 * 1000;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&patience, sizeof patience);
  char h[500];
  const int hn = snprintf(h, sizeof h, "POST %s HTTP/1.0\r\nHost: 127.0.0.1:%d\r\nContent-Type: application/json\r\nContent-Length: %llu\r\nConnection: close\r\n\r\n", ask.path, ask.port, (unsigned long long)ask.n);
  size_t cap = 0;
  int ok = !connect(s, (struct sockaddr *)&a, sizeof a);
  if (ok) { push(s, h, (size_t)hn); push(s, ask.body, ask.n); }
  while (ok) {
    if (ask.k + (1 << 16) > cap) { char *q = realloc(ask.got, cap = 2 * cap + (1 << 18)); if (!q) { ok = 0; break; } ask.got = q; }
    const int k = recv(s, ask.got + ask.k, 1 << 15, 0);
    if (k < 0) ok = 0;
    if (k <= 0) break;
    ask.k += (size_t)k;
    if (ask.k > (size_t)MOST) ok = 0;
  }
  closesocket(s);
  if (ok && ask.k) ask.got[ask.k] = 0;
  InterlockedExchange(&asking, ok && ask.k ? 2 : 3);
  return 0;
}
static void helper(SOCKET s, const char *q, const char *body, size_t n) {
  if (!body) {
    const LONG now = asking;
    if (now == 1) { text(s, 202, "thinking"); return; }
    const char *e = now == 2 ? strstr(ask.got, "\r\n\r\n") : NULL;
    int code = 0;
    if (e) sscanf(ask.got, "HTTP/%*s %d", &code);
    if (e) answer(s, code == 200 ? 200 : 502, "application/json; charset=utf-8", e + 4, ask.k - (size_t)(e + 4 - ask.got));
    else text(s, 502, "no answer");
    if (now) { free(ask.body); free(ask.got); memset(&ask, 0, sizeof ask); asking = 0; }
    return;
  }
  if (asking) { text(s, 409, "it is still busy"); return; }
  const char *p = strstr(q, "path=");
  ask.port = (int)arg(q, "port", 10, 0);
  snprintf(ask.path, sizeof ask.path, "%.*s", p ? (int)strcspn(p + 5, "& ") : 0, p ? p + 5 : "");
  unescape(ask.path);
  if (ask.port < 1 || ask.port > 65535 || ask.port == port || *ask.path != '/' || strpbrk(ask.path, "\r\n ")) { text(s, 400, "no such helper"); return; }
  ask.body = malloc(n + 1);
  if (!ask.body) { text(s, 500, "no memory"); return; }
  memcpy(ask.body, body, n);
  ask.n = n;
  asking = 1;
  HANDLE t = CreateThread(NULL, 0, ask_thread, NULL, 0, NULL);
  if (t) CloseHandle(t); else asking = 3;
  text(s, 202, "thinking");
}

/* ---- requests ----------------------------------------------------------------------------------------------------------------------------- */
static const char *header(const char *h, const char *name) {          /* its value, up to the end of the line */
  const size_t n = strlen(name);
  for (const char *p = strstr(h, "\r\n"); p && strncmp(p, "\r\n\r\n", 4); p = strstr(p + 2, "\r\n"))
    if (!_strnicmp(p + 2, name, n) && p[2 + n] == ':') { p += 3 + n; while (*p == ' ') p++; return p; }
  return NULL;
}
static int ours(const char *v, const char *before) {                   /* this address, by one of its names */
  char a[2][80];
  snprintf(a[0], 80, "%s127.0.0.1:%d\r", before, port);
  snprintf(a[1], 80, "%slocalhost:%d\r", before, port);
  return v && (!strncmp(v, a[0], strlen(a[0])) || !strncmp(v, a[1], strlen(a[1])));
}
static void answer_of(SOCKET s, AgReply *r) { answer(s, r->code, r->type, r->b, r->n); free(r->b); }
static void request(Conn *c, char *head, const char *body, size_t n) {
  const SOCKET s = c->s;
  static char path[LEN - 100 - LEN / 3];
  char how[8] = "";
  *path = 0;
  const char *origin = header(head, "Origin");
  sscanf(head, "%7s %7899s", how, path);
  if (!ours(header(head, "Host"), "") || (origin && !ours(origin, "http://"))) { text(s, 403, "only for this computer"); return; }
  if (strcmp(how, "GET") && !header(head, "X-Studio")) { text(s, 403, "only for the studio's pages"); return; }
  char *q = strchr(path, '?'), none[1] = "";
  if (q) *q++ = 0; else q = none;
  unescape(path);
  const int get = !strcmp(how, "GET");
  AgReply r;
  if (agents_request(how, path, q, header(head, "X-Studio") != NULL, body, n, &r)) { if (r.wait) c->wait = r.wait; else answer_of(s, &r); }
  else if (!strncmp(path, "/packs/", 7)) {
    if (get) file_get(s, packs, path + 7);
    else if (!strcmp(how, "PUT")) file_put(s, path + 7, body, n);
    else if (!strcmp(how, "DELETE")) file_delete(s, path + 7);
    else text(s, 400, "no such request");
  } else if (!get && !strcmp(path, "/api")) api(s, body, n);
  else if (!get && !strcmp(path, "/live")) live(s, q);
  else if (get && !strcmp(path, "/files")) list(s);
  else if (!strcmp(path, "/helper")) { if (get && !header(head, "X-Studio")) text(s, 403, "only for the studio's pages"); else helper(s, q, get ? NULL : body, n); }
  else if (get && !strcmp(path, "/format")) {
    char d[LEN / 3 + 10], e[LEN / 3];
    snprintf(d, sizeof d, "%s/../docs", pages);
    whole(d, e, sizeof e);
    file_get(s, e, "CONTENT_FORMAT.md");
  }
  else if (get && !strncmp(path, "/out/", 5)) file_get(s, outs, path + 5);
  else if (get) { a_page = 1; file_get(s, pages, path[1] ? path + 1 : "index.html"); a_page = 0; }
  else text(s, 400, "no such request");
}
static void drop(Conn *c) { if (c->wait) agents_forget(c->wait); closesocket(c->s); free(c->b); memset(c, 0, sizeof *c); c->s = INVALID_SOCKET; }
static void work(Conn *c) {                                /* every whole request that is there, up to one that takes time */
  while (c->n && !c->wait) {
    c->b[c->n] = 0;
    char *e = strstr(c->b, "\r\n\r\n");
    if (!e) { if (c->n > 1 << 16) drop(c); return; }
    const char *l = header(c->b, "Content-Length");
    const size_t len = l ? (size_t)strtoull(l, NULL, 10) : 0, head = (size_t)(e + 4 - c->b);
    if (len > MOST) { drop(c); return; }
    if (c->n < head + len) return;
    char *one = malloc(head + 1), *body = malloc(len + 1);
    if (!one || !body) { free(one); free(body); drop(c); return; }
    memcpy(one, c->b, head); one[head] = 0;
    memcpy(body, c->b + head, len); body[len] = 0;
    memmove(c->b, c->b + head + len, c->n - head - len);
    c->n -= head + len;
    request(c, one, body, len);
    free(one);
    free(body);
  }
}
static void input(Conn *c) {
  if (c->n + (1 << 16) > c->cap) { char *q = realloc(c->b, c->cap = 2 * c->cap + (1 << 17)); if (!q) { drop(c); return; } c->b = q; }
  const int k = recv(c->s, c->b + c->n, (int)(c->cap - c->n - 1), 0);
  if (k <= 0) { if (!k || WSAGetLastError() != WSAEWOULDBLOCK) drop(c); return; }
  c->n += (size_t)k;
  work(c);
}

void (*studio_opened)(const char *url);
int yyh_studio(const char *exe, const char *packs_dir, const char *pages_dir, int at, int show) {
  char p[LEN / 3];
  WSADATA w;
  if (WSAStartup(MAKEWORD(2, 2), &w)) return 5;
  if (pages_dir) whole(pages_dir, pages, sizeof pages);
  else {
    snprintf(p, sizeof p, "%s", exe ? exe : "");
    char *a = strrchr(p, '/'), *b = strrchr(p, '\\'), *e = a > b ? a : b;
    if (e) snprintf(e + 1, sizeof p - (size_t)(e + 1 - p), "studio"); else snprintf(p, sizeof p, "studio");
    whole(p, pages, sizeof pages);
  }
  whole(packs_dir, packs, sizeof packs);
  CreateDirectoryW(wide(packs), NULL);
  serve_packs = packs;
  serve_inside = 1;
  agents_open(pages, packs);
  SOCKET in = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {.sin_family = AF_INET};
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const BOOL alone = TRUE;
  setsockopt(in, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&alone, sizeof alone);
  for (port = at ? at : PORT;; port++) {
    a.sin_port = htons((u_short)port);
    if (!bind(in, (struct sockaddr *)&a, sizeof a)) break;
    if (at || port > PORT + 20) { fprintf(stderr, "yyh: the studio's address is taken\n"); return 5; }
  }
  wchar_t tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmp);
  WideCharToMultiByte(CP_UTF8, 0, tmp, -1, p, sizeof p, NULL, NULL);
  snprintf(p + strlen(p), sizeof p - strlen(p), "yyh-studio-%d", port);   /* two studios at once keep apart */
  whole(p, outs, sizeof outs);
  CreateDirectoryW(wide(outs), NULL);
  if (!SetCurrentDirectoryW(plain(outs))) { fprintf(stderr, "yyh: no folder for the studio's pictures\n"); return 5; }
  listen(in, 16);
  u_long now = 1;
  ioctlsocket(in, FIONBIO, &now);
  for (int i = 0; i < CONNS; i++) conn[i].s = INVALID_SOCKET;
  char url[60];
  snprintf(url, sizeof url, "http://127.0.0.1:%d/", port);
  printf("yyh studio: %s  (this window stays open while you work)\n", url);
  fflush(stdout);
  if (studio_opened) studio_opened(url);
  if (show) ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
  while (!over) {
    fd_set r;
    FD_ZERO(&r);
    FD_SET(in, &r);
    int waiting = 0;
    for (int i = 0; i < CONNS; i++) if (conn[i].s != INVALID_SOCKET) { if (conn[i].wait) waiting = 1; else FD_SET(conn[i].s, &r); }
    struct timeval soon = {0, 30000};
    if (select(0, &r, NULL, NULL, waiting ? &soon : NULL) < 0) break;
    for (int i = 0; i < CONNS && waiting; i++) {
      AgReply a;
      if (conn[i].s != INVALID_SOCKET && conn[i].wait && agents_ready(conn[i].wait, &a)) { conn[i].wait = 0; answer_of(conn[i].s, &a); work(&conn[i]); }
    }
    for (int i = 0; i < CONNS; i++) if (conn[i].s != INVALID_SOCKET && FD_ISSET(conn[i].s, &r)) input(&conn[i]);
    if (FD_ISSET(in, &r)) {
      SOCKET s = accept(in, NULL, NULL);
      int i = 0;
      while (i < CONNS && conn[i].s != INVALID_SOCKET) i++;
      if (s != INVALID_SOCKET) {
        const BOOL quick = TRUE;
        ioctlsocket(s, FIONBIO, &now);
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&quick, sizeof quick);
        if (i == CONNS) { i = 0; drop(&conn[0]); }
        conn[i] = (Conn){.s = s};
      }
    }
  }
  agents_close();
  closesocket(in);
  WSACleanup();
  return 0;
}
