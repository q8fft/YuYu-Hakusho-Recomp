/* yyh_serve.c - the engine at the studio's service (yyh --serve): one JSON command per line on the standard input, one JSON
 * answer per line on the standard output. Pictures and sounds are written to the files the command names, on the
 * player's own computer. Commands (docs/CONTENT_FORMAT.md, "The engine for tools"):
 *   {"cmd": "load", "packs": DIR, "with": JSON}            the packs afresh, and one more pack.json as text; answers with
 *                                                          their messages
 *   {"cmd": "stance", "who": N, "out": PREFIX}             the ten stance pictures: PREFIX_F.png
 *   {"cmd": "scene", "who": N, "target": N, "move": "down.b", "part": "arrive", "out": PREFIX}
 *                                                          a scene of an original move, played after those before it: the pictures
 *                                                          its objects show, and where each object is at every tick. Parts: strike
 *                                                          (without "part"), air, arrive, arrive_air, hit, miss, answered; with a
 *                                                          number the one it goes over into: arrive2
 *   {"cmd": "sprites", "who": N, "out": PREFIX}            every sprite of his body and moves: PREFIX_BBAAAA.png, and where each is seen
 *   {"cmd": "sprite", "who": N, "id": "#BBAAAA", "group": G, "out": FILE}    what stands there now, a pack's or the game's
 *   {"cmd": "where", "who": N, "id": ID, "group": G}       how to bring it up; without "id": what stands on the screen now
 *   {"cmd": "show", "scene": "#BBAAAA", "pose": [F, F]}    the next command plays this scene; the two stand in these poses
 *   {"cmd": "image", "pack": ID, "value": {...}, "self": N, "target": N, "out": FILE}     a picture as the engine makes it
 *   {"cmd": "list"}                                        what is loaded, with the values in use
 *   {"cmd": "start", "what": "pack:id"}                    a pack's battle or chapter, from any screen
 *   {"cmd": "reset"} {"cmd": "save", "file": F} {"cmd": "restore", "file": F}
 *   {"cmd": "run", "ticks": N, "pads": [[tick, pad1, pad2], ...], "every": K, "out": PREFIX, "stop": {...}}
 *                                                          plays; every K ticks a picture PREFIX_NNNNN.png
 *                                                          "sound": FILE.wav  what was heard meanwhile
 *                                                          "blind": 1  no picture and no sound are made: the game is the
 *                                                          same, several times faster (not with "every" or "sound")
 *                                                          "stop": {"sprite": ID, "rec": 0, "view": 1}  "seen": 1
 *                                                          "stop": {"part": N}, {"id": "#BBAAAA"}: an own scene, one of the game's
 *   {"cmd": "song", "number": N}                           a song of the game as a pack would write it
 *   {"cmd": "play", "song": "pack:id" or "@N", "pack": ID} it plays now; {"cmd": "play"} stops
 *   {"cmd": "story", "scene": N}                           a scene of the original story (0-58) as a pack would write it
 *   {"cmd": "letters"}                                     the letters of the game's story, as rows of bits
 *   {"cmd": "text", "text": T, "pack": ID}                 the lines it makes in the window, and a letter no font has
 *   {"cmd": "values", "who": N}                            a fighter's stats, colours, computer play and moves
 *   {"cmd": "read", "at": A, "n": N} {"cmd": "write", "at": A, "bytes": [...]}    the game's memory, by address
 *   {"cmd": "freeze", "list": [[address, value, bytes], ...]}    these stay as they are while the game goes on; [] ends it
 *   {"cmd": "try", "scene": "pack:id", "text": JSON}       this scene of a move as the text says, until the next "load"
 *   {"cmd": "sound", "value": "@N" or "file.wav", "pack": ID}    it is heard now
 *   {"cmd": "words"}                                       every word a pack.json may hold (content/words.def)
 *   {"cmd": "state"}                                       where the game is: screen, records, scene
 * Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "content.h"
#include "ct.h"
#include "eng_audio.h"
#include "eng_rt.h"
#include "game.h"
#include "game_state.h"
#include "png.h"
#include "report.h"
#include "song.h"
#include "sprites.h"
#include "text.h"
#include "vid.h"
#include "words.h"
#include "yyh_app.h"

enum { FROZEN = 64 };
typedef struct { u32 at; int v, n; } Frozen;
static Frozen frozen[FROZEN];                              /* values the inspector holds */
static int nfrozen;
int serve_tick(void) {
  sprites_tick();
  report_step_begin(game_ticks() + 1);
  const int rc = game_tick();
  report_step_end();
  for (int i = 0; i < nfrozen; i++)
    for (int k = 0; k < frozen[i].n; k++) if (mem_ram(frozen[i].at + (u32)k)) *mem_ram(frozen[i].at + (u32)k) = (u8)(frozen[i].v >> 8 * k);
  return rc;
}

const char *serve_packs = "";                            /* the folder "load" means without "packs" */
int serve_inside;                                         /* 1: who asks is a page in a browser: what a command names is a file in the current folder */
/* a place below a folder and nothing else: no way up, no drive, no stream, no device, no name the system would read as another one */
int place_ok(const char *s) {
  static const char *const DEVICE[] = {"con", "prn", "aux", "nul", "conin$", "conout$", "com", "lpt"};
  if (!*s) return 0;
  for (;;) {
    const size_t n = strcspn(s, "/"), stem = strcspn(s, "./");
    if (!n || s[n - 1] == '.' || s[n - 1] == ' ') return 0;
    for (size_t k = 0; k < n; k++) if ((unsigned char)s[k] < 32 || strchr("\\:*?\"<>|", s[k])) return 0;
    for (size_t k = 0; k < sizeof DEVICE / sizeof *DEVICE; k++) {
      const size_t m = strlen(DEVICE[k]);                  /* com and lpt with 1 to 9, or with 1 to 3 written high */
      const unsigned char *d = (const unsigned char *)s + m;
      if (stem >= m && !_strnicmp(s, DEVICE[k], m) && (k < 6 ? stem == m : (stem == 4 && *d >= '1' && *d <= '9') || (stem == 5 && *d == 0xC2 && (d[1] == 0xB9 || d[1] == 0xB2 || d[1] == 0xB3)))) return 0;
    }
    if (!s[n]) return 1;
    s += n + 1;
  }
}
static int outside(const JVal *c, const char *cmd) {
  static const char *const FILES[] = {"out", "file", "sound"};
  for (int k = 0; k < 3; k++) { const JVal *v = j_get(c, FILES[k]); if (v && v->type == J_STR && *v->str && !place_ok(v->str)) return 1; }
  return !strcmp(cmd, "load") && j_get(c, "packs") && strcmp(j_str(c, "packs", ""), serve_packs);
}
static FILE *ans;                                         /* where answers go */

static int utf8_len(const unsigned char *s) {           /* the bytes of one whole character, 0: none begins here */
  const int n = s[0] < 0x80 ? 1 : s[0] >= 0xC2 && s[0] < 0xE0 ? 2 : s[0] >= 0xE0 && s[0] < 0xF0 ? 3 : s[0] >= 0xF0 && s[0] < 0xF5 ? 4 : 0;
  for (int k = 1; k < n; k++) if ((s[k] & 0xC0) != 0x80) return 0;
  if (n == 3 && ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] >= 0xA0))) return 0;
  if (n == 4 && ((s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] >= 0x90))) return 0;
  return n;
}
static void esc(const char *s) {                          /* what a file or a damaged state brings may be any bytes: the answer stays UTF-8 */
  fputc('"', ans);
  for (const unsigned char *p = (const unsigned char *)s; p && *p;) {
    const int n = utf8_len(p);
    if (*p == '"' || *p == '\\') fputc('\\', ans);
    if (!n) { fputs("\\ufffd", ans); p++; continue; }
    if (*p < 32) fprintf(ans, "\\u%04x", *p); else fwrite(p, 1, (size_t)n, ans);
    p += n;
  }
  fputc('"', ans);
}
static int image_png(const char *path, const Image *im) {
  uint8_t *o = malloc((size_t)im->w * (size_t)im->h * 4);
  if (!o) return -1;
  for (int i = 0; i < im->w * im->h; i++) {
    if (!im->index) { memcpy(o + 4 * i, im->rgba + 4 * i, 4); continue; }
    const int c = im->index[i];
    for (int k = 0; k < 3; k++) { const uint32_t v = im->pal[c] >> 8 * k & 0xFF; o[4 * i + k] = (uint8_t)(im->pal_bits == 5 ? v << 3 | v >> 2 : v); }
    o[4 * i + 3] = c ? 255 : 0;
  }
  const int rc = png_save(path, o, im->w, im->h);
  free(o);
  return rc;
}
static void cmd_stance(const JVal *c) {
  char path[4000];
  const char *out = j_str(c, "out", "stance");
  const int who = j_int(c, "who", 0);
  fprintf(ans, "{\"ok\":true,\"frames\":[");
  for (int f = 0; f < 10; f++) {
    Image im;
    if (orig_stance(&im, who, f)) { fprintf(ans, "%snull", f ? "," : ""); continue; }
    snprintf(path, sizeof path, "%s_%d.png", out, f);
    image_png(path, &im);
    fprintf(ans, "%s{\"file\":", f ? "," : ""); esc(path);
    fprintf(ans, ",\"w\":%d,\"h\":%d,\"ox\":%d,\"oy\":%d}", im.w, im.h, im.ox, im.oy);
    image_free_now(&im);
  }
  fprintf(ans, "]}\n");
}
/* what an original scene does, tick by tick: its objects and the effects it asks for. Its clock is the one a pack's scene in its place
 * has: from the tick it stands on the screen, and it goes on after its length, while the next one is made ready */
enum { SEEN = 1500, ASKED = 256 };
static struct { u8 n, i[8], flip[8]; s8 whose[8]; s16 f[8], x[8], y[8]; u16 attr[8]; } seen[SEEN];
static struct { int t, channel, v; } asked[ASKED];
static struct { u32 header, next; int from; } want;
static int nasked, seen_to;
static int want_clock(void) {                             /* 0: another scene is on */
  if (((u32)(W(0x412) & 0xFF) << 16 | W(0x410)) != want.header) return 0;
  const int t = REC16(0, R_TICKS);
  if (want.from < 0) want.from = t;
  return t - want.from + 1;
}
static void on_seen(void) {
  const int t = want_clock();
  OrigObject o[8];
  if (t < 1 || t >= SEEN) return;
  seen_to = t;
  orig_objects(o);
  seen[t].n = 0;
  for (int i = 0; i < 8; i++)
    if (o[i].on) { const int k = seen[t].n++; seen[t].i[k] = (u8)i; seen[t].flip[k] = (u8)o[i].flip; seen[t].f[k] = (s16)o[i].frame; seen[t].x[k] = (s16)o[i].x; seen[t].y[k] = (s16)o[i].y; seen[t].attr[k] = (u16)o[i].attr; seen[t].whose[k] = (s8)orig_whose(orig_list_at(i, o[i].frame), (u16)o[i].attr); }
}
static void on_asked(int channel, u8 v) {
  static int last[4];
  const int t = want_clock();
  channel &= 3;
  if (t && v && v != last[channel] && nasked < ASKED) { asked[nasked].t = t; asked[nasked].channel = channel; asked[nasked++].v = v; }
  last[channel] = v;
}
/* plays the move up to the scene `part` of it and until that one's pictures are there: what stands at its beginning is what the
 * scenes before it left there. 0 ok */
static int scene_reach(int who, int target, int code, const char *part, int stage) {
  const int air = !strncmp(part, "air", 3) || !strncmp(part, "arrive_air", 10), first = !strncmp(part, "strike", 6) || !strncmp(part, "air", 3);
  const char *way[3] = {air ? "air" : "strike"};
  int n = 1;
  const u32 last = orig_part(who, code, part);            /* it may play scenes itself to find it */
  if (!last) return -1;
  if (!first && strncmp(part, "answered", 8)) way[n++] = air ? "arrive_air" : "arrive";
  if (!strncmp(part, "hit", 3)) way[n++] = "hit";
  if (!strncmp(part, "miss", 4)) way[n++] = "miss";
  if (!strncmp(part, "answered", 8)) way[n++] = "answered";
  u32 h[3];
  for (int i = 0; i < n; i++) h[i] = orig_part(who, code, way[i]);
  orig_whole = 1;
  want.header = last; want.from = -1;
  orig_seen = on_seen;
  game_quiet_sound = on_asked;
  for (int i = 0; i < n; i++) {
    if (!h[i]) continue;
    if (!i) { if (orig_open(who, target, h[0], code, stage)) return -1; } else orig_follow(h[i]);
    for (int k = 0; k < 3000; k++) {
      if (want_clock() && REC16(0, 0) == 0x18) return 0;
      if (!orig_step()) break;
    }
  }
  return -1;
}
/* ... and that scene to its end: until the one it goes over into stands there, or as long as the game takes to load what comes next */
static void scene_rest(void) {
  while (orig_step() && want_clock() && seen_to < SEEN - 1) {}
  const u32 now = orig_now();
  want.next = now != want.header && now & 0x8000 ? now : 0;
  for (int i = 0; i < 60 && want_clock() && !want.next && orig_on(); i++) {}
}
static void cmd_scene(const JVal *c) {
  const int who = j_int(c, "who", 0), target = j_int(c, "target", 4), code = move_code(j_str(c, "move", ""));
  const char *out = j_str(c, "out", "scene"), *part = j_str(c, "part", "strike");
  char path[4000];
  int his[8][64];                                          /* whose body each shows; its row of colours may change meanwhile */
  memset(his, 0xFF, sizeof his);
  uint64_t used[8] = {0};                                  /* the pictures each object shows: it is played once to know them */
  int no = code < 0;
  for (int pass = 0; pass < 2 && !no; pass++) {
    memset(seen, 0, sizeof seen);
    memset(&want, 0, sizeof want);
    nasked = seen_to = 0;
    no = scene_reach(who, target, code, part, j_int(c, "stage", 0));
    if (pass || no) break;
    scene_rest();
    for (int t = 0; t <= seen_to; t++) for (int k = 0; k < seen[t].n; k++) if (seen[t].f[k] >= 0 && seen[t].f[k] < 64) {
      used[seen[t].i[k]] |= 1ull << seen[t].f[k];
      if (his[seen[t].i[k]][seen[t].f[k]] < 0) his[seen[t].i[k]][seen[t].f[k]] = seen[t].whose[k];
    }
    orig_close();
  }
  if (no) {
    orig_seen = NULL; game_quiet_sound = NULL; orig_whole = 0;
    orig_close();
    fprintf(ans, "{\"ok\":false,\"error\":\"no such scene\"}\n");
    return;
  }
  const u32 h = want.header;
  const int lead = want_clock();                           /* it has run so long when the game starts to count its length */
  fprintf(ans, "{\"ok\":true,\"length\":%d,\"lead\":%d,\"began\":%d,\"id\":\"#%06X\",\"objects\":[", mem16(h), lead, want.from, (unsigned)h);
  OrigObject o[8];
  int base[8] = {0};                                      /* the row its pieces name themselves; the object's is added */
  orig_objects(o);
  for (int i = 0, n = 0; i < 8; i++) {
    if (!o[i].table || o[i].frames < 1 || o[i].frames > 64 || !used[i]) continue;   /* one that never shows is none */
    fprintf(ans, "%s{\"object\":%d,\"level\":%d,\"frames\":[", n++ ? "," : "", i, o[i].attr >> 12 & 3);
    const int own = (used[i] >> (o[i].frames - 1) >> 1) != 0;             /* past its count: each fighter has his own picture there */
    for (int f = 0, k = 0; f < 64; f++) {
      if (own ? !(used[i] >> f & 1) : f >= o[i].frames) continue;
      Image im;
      const u32 at = orig_list_at(i, f);
      if (orig_frame(&im, i, f)) continue;
      if (!k) base[i] = mem16(at + 3) >> 9 & 7;
      snprintf(path, sizeof path, "%s_%d_%d.png", out, i, f);
      image_png(path, &im);
      fprintf(ans, "%s{\"frame\":%d,\"file\":", k++ ? "," : "", f); esc(path);
      fprintf(ans, ",\"w\":%d,\"h\":%d,\"ox\":%d,\"oy\":%d,\"body\":%d,\"id\":\"#%06X\",\"whose\":%d,\"row\":%d}", im.w, im.h, im.ox, im.oy, im.body, (unsigned)at,
              his[i][f], ((mem16(at + 3) & 0xCFFF) + o[i].attr) >> 9 & 7);
      image_free_now(&im);
    }
    fprintf(ans, "]}");
  }
  scene_rest();
  orig_whole = 0;
  fprintf(ans, "],\"next\":%s,\"ticks\":[", want.next ? "true" : "false");   /* of tick 0, 1, 2 ...: [object, picture, x, y, turned, level, row, whose body], the user on the left */
  for (int t = 0; t <= seen_to; t++) {
    fprintf(ans, "%s[", t ? "," : "");
    for (int k = 0; k < seen[t].n; k++) fprintf(ans, "%s[%d,%d,%d,%d,%d,%d,%d,%d]", k ? "," : "", seen[t].i[k], seen[t].f[k], seen[t].x[k], seen[t].y[k], seen[t].flip[k], seen[t].attr[k] >> 12 & 3,
                                                 ((seen[t].attr[k] >> 9) + base[seen[t].i[k]]) & 7, seen[t].whose[k]);
    fprintf(ans, "]");
  }
  fprintf(ans, "],\"sounds\":[");                          /* [tick, number, channel] */
  for (int i = 0; i < nasked; i++) fprintf(ans, "%s[%d,%d,%d]", i ? "," : "", asked[i].t, asked[i].v, asked[i].channel);
  fprintf(ans, "],\"messages\":[");                        /* [ticks, number of the game's line] */
  for (u32 m = mem16(h + 16) ? (h & 0xFF0000) | mem16(h + 16) : 0, i = 0; m && mem8(m) && i < 16; m += 3, i++) fprintf(ans, "%s[%d,%d]", i ? "," : "", mem8(m), mem16(m + 1) / 2);
  fprintf(ans, "]}\n");
  orig_seen = NULL;
  game_quiet_sound = NULL;
  orig_close();
}
static u32 sprite_number(const char *s) { unsigned h = 0; return sscanf(s, "#%6x", &h) == 1 ? h : 0; }
static void cmd_run(const JVal *c) {
  const int ticks = j_int(c, "ticks", 1), every = j_int(c, "every", 0);
  const char *out = j_str(c, "out", "run");
  const JVal *pads = j_get(c, "pads"), *p = pads ? pads->child : NULL, *stop = j_get(c, "stop");
  static float snd[2 * 4800];
  char path[4000];
  int t = 0, shots = 0, rc = 0;
  FILE *wav = *j_str(c, "sound", "") ? fopen(j_str(c, "sound", ""), "wb") : NULL;
  uint32_t heard = 0;
  uint8_t head[44] = {0};
  if (wav) fwrite(head, 44, 1, wav);
  eng_detail(j_int(c, "detail", 0));
  const JVal *sprite = j_get(stop, "sprite");               /* "sprite": "#BBAAAA" stands there, "rec": whose, 0 or 1 */
  const u32 until = sprite_number(j_str(stop, "id", ""));
  const u32 stand = sprite && sprite->type == J_STR ? sprite_named(sprite->str, RW(j_int(stop, "rec", 0) & 1, R_NUMBER)) : 0;
  if (sprite) orig_close();
  sprites_watch = j_int(c, "seen", 0) ? 2 : 1;
  const int blind = j_int(c, "blind", 0) && !every && !wav;
  vid_drawing(!blind);
  for (; t < ticks && !rc; t++) {
    while (p && j_at(p, 0) && j_at(p, 0)->num <= t) {
      eng_input.pad[0] = (uint16_t)num_of(j_at(p, 1), 0);
      eng_input.pad[1] = (uint16_t)num_of(j_at(p, 2), 0);
      p = p->next;
    }
    rc = serve_tick();
    const int n = blind ? 0 : eng_audio_frames_for_tick();
    if (!blind) {
      eng_audio_render(snd, (size_t)(n < 4800 ? n : 4800));
      eng_audio_limit(snd, n < 4800 ? n : 4800, eng_audio_foreign());
    }
    if (wav) {
      int16_t pcm[2 * 4800];
      const int m = 2 * (n < 4800 ? n : 4800);
      for (int i = 0; i < m; i++) pcm[i] = (int16_t)(snd[i] > 0.99996f ? 32767 : snd[i] < -1.0f ? -32768 : (int)(snd[i] * 32768.0f));
      fwrite(pcm, 2, (size_t)m, wav);
      heard += 2u * (uint32_t)m;
    }
    if (every && t % every == 0) {
      const EngFrame *f = eng_frame();
      snprintf(path, sizeof path, "%s_%05d.png", out, t);
      png_save(path, f->rgba, f->w, f->h);
      shots++;
    }
    if (stop && ((j_get(stop, "main") && W(0) == j_int(stop, "main", 0) && (!j_get(stop, "sub") || W(2) == j_int(stop, "sub", 0))) ||
                 (j_get(stop, "scene") && ((W(0x412) > SPACE_SHARED && W(0x412) <= SPACE_LAST) || (W(0) == 8 && W(2) == 6 && RW(0, R_TICKS)))) || (j_get(stop, "part") && ct.scene.kind == j_int(stop, "part", 0)) ||
                 (until && until == ((u32)(W(0x412) & 0xFF) << 16 | W(0x410))) ||
                 (stand && sprites_stands(stand, j_int(stop, "rec", -1), j_int(stop, "view", 0))))) { t++; break; }
  }
  vid_drawing(1);
  if (wav) {
    const uint32_t v[11] = {0x46464952, heard + 36, 0x45564157, 0x20746D66, 16, 2u << 16 | 1, 48000, 48000 * 4, 16u << 16 | 4, 0x61746164, heard};
    rewind(wav);
    fwrite(v, 4, 11, wav);
    fclose(wav);
  }
  if (every) { const EngFrame *f = eng_frame(); snprintf(path, sizeof path, "%s_last.png", out); png_save(path, f->rgba, f->w, f->h); }
  fprintf(ans, "{\"ok\":%s,\"ticks\":%d,\"pictures\":%d,\"fault\":", rc ? "false" : "true", t, shots); esc(game_fault_text());
  if (j_int(c, "seen", 0)) { fputc(',', ans); sprites_seen(ans); }
  fprintf(ans, "}\n");
}
static void cmd_show(const JVal *c) {
  const JVal *pose = j_get(c, "pose");
  unsigned h = 0;
  for (int r = 0; r < RECS; r++) { const double p = num_of(j_at(pose, r), -1); pose_next[r] = p >= 0 && p < 10 ? (int)p : -1; }
  h = sprite_number(j_str(c, "scene", ""));
  scene_next = h >= 0x808000 ? h : 0;
  fprintf(ans, "{\"ok\":true}\n");
}
static void cmd_state(void) {
  fprintf(ans, "{\"ok\":true,\"tick\":%u,\"main\":%d,\"sub\":%d,\"step\":%d,\"records\":[", (unsigned)game_ticks(), W(0), W(2), W(4));
  for (int r = 0; r < RECS; r++)
    fprintf(ans, "%s{\"number\":%d,\"kind\":%d,\"state\":%d,\"sub\":%d,\"hp\":%d,\"power\":%d,\"spirit\":%d,\"code\":%d,\"move\":%d,\"computer\":%d,\"scene_tick\":%d,\"dir\":%d}",
           r ? "," : "", RW(r, R_NUMBER), RW(r, R_KIND), RW(r, R_STATE), RW(r, R_STEP), RW(r, R_HP), RW(r, R_UP), RW(r, R_DOWN), RW(r, R_CODE), ct.rec[r].move,
           RW(r, R_COM), RW(r, R_TICKS), RW(r, R_DIR));
  fprintf(ans, "],\"part\":%d,\"clock\":%d,\"scene\":%u,\"battle\":%d,\"song\":%d,\"music\":%d}\n", ct.scene.kind, ct.scene.t, (unsigned)((u32)W(0x412) << 16 | W(0x410)), ct.battle, ct.song, eng_audio_song_playing());
}
static void cmd_memory(const JVal *c, int write) {
  const u32 at = (u32)j_num(c, "at", 0);
  if (write) {
    const JVal *b = j_get(c, "bytes");
    u32 a = at;
    for (const JVal *v = b ? b->child : NULL; v; v = v->next, a++) if (mem_ram(a)) *mem_ram(a) = (u8)v->num;
  }
  fprintf(ans, "{\"ok\":true,\"bytes\":[");
  for (int i = 0; i < j_int(c, "n", 0) && i < 0x10000; i++) fprintf(ans, "%s%d", i ? "," : "", mem8(at + (u32)i));
  fprintf(ans, "]}\n");
}
static void cmd_list(void) {
  fprintf(ans, "{\"ok\":true,\"fighters\":[");
  for (int i = 0; i < fighter_count(); i++) {
    const Fighter *f = fighter_at(i);
    fprintf(ans, "%s{\"id\":", i ? "," : ""); esc(f->e->id);
    fprintf(ans, ",\"number\":%d,\"origin\":%d,\"cell\":%d}", f->number, f->origin / 2, f->cell);
  }
  fprintf(ans, "],\"moves\":[");
  for (int i = 0, n = 0; i < move_count(); i++) {
    const Move *m = move_at(i);
    if (!m->e) continue;
    fprintf(ans, "%s{\"id\":", n++ ? "," : ""); esc(m->e->id);
    fprintf(ans, ",\"class\":%d,\"effect\":%d,\"cost\":%d,\"power\":%d,\"damage\":%d,\"stun\":%d,\"length\":%d}", m->cls, m->effect, m->cost, m->power, m->damage, m->stun, m->scene[0].length);
  }
  fprintf(ans, "]}\n");
}

/* what a fighter has now: an original's own values, or a pack fighter's with everything it changes */
static void cmd_values(const JVal *c) {
  static const char *const STAT[7] = {"damage_taken", "charge_time", "fixed_power", "alt_power", "stagger", "knockdown", "getup"};
  const int who = j_int(c, "who", 0);
  if (who < 0 || (who & 1) || (who >= 56 && !fighter_by(who))) { fprintf(ans, "{\"ok\":false,\"error\":\"no such fighter\"}\n"); return; }
  const Fighter *f = fighter_by(who);
  fprintf(ans, "{\"ok\":true,\"kind\":%d,\"stats\":{", f ? f->kind : who < 0x28 ? who : mem16(0x8BBABAu + (u32)who - 0x28));
  for (int i = 0; i < 7; i++) fprintf(ans, "%s\"%s\":%d", i ? "," : "", STAT[i], f ? f->stats[0][i] : mem8(0x810000u + mem16(game_table[TAB_STATS] + (u32)who) + (u32)i));
  fprintf(ans, "},\"com\":");
  fighter_com_print(ans, who);
  fprintf(ans, ",\"palette\":[");
  for (int s = 0; s < 2; s++) {
    u16 tmp[16];
    const u16 *col = fighter_colors(who, s, tmp);
    for (int i = 0; i < 16; i++) { const u32 v = color5(col[i]) << 3; fprintf(ans, "%s\"#%02X%02X%02X\"", s + i ? "," : "", v & 255, v >> 8 & 255, v >> 16 & 255); }
  }
  fprintf(ans, "],\"moves\":{");
  Block b;
  if (f) b = f->block; else block_orig(&b, who);
  for (int k = 0; k < CODES; k++) {
    const int h = k == 8 || k == 9 ? k - 8 : k >= 0xB ? k - 9 : -1;
    const u32 head = orig_header(who, k);
    fprintf(ans, "%s\"%s\":{\"class\":%d,\"effect\":%d,\"cost\":%d,\"power\":%d,\"damage\":%d,\"stun\":%d,\"length\":%d}", k ? "," : "", MOVE_NAME[k],
            h < 0 ? -1 : b.b[h], h < 0 ? 0 : b.b[0xB + h], b.b[0x16 + k], b.b[0x2A + k], b.b[0x3E + k], b.b[0x52 + k], head & 0xFFFF ? mem16(head) : 0);
  }
  fprintf(ans, "}}\n");
}
/* how a text breaks into the window's lines, and the letters no font has */
static void cmd_text(const JVal *c) {
  const char *s = j_str(c, "text", "");
  const Pack *p = NULL;
  for (int i = 0; i < packs_count(); i++) if (!strcmp(packs_at(i)->id, j_str(c, "pack", ""))) p = packs_at(i);
  const int w = j_int(c, "width", 224);
  fprintf(ans, "{\"ok\":true,\"lines\":[");
  uint32_t missing = 0;
  for (int n = 0; *s; n++) {
    int wide = 0;
    uint32_t m = 0;
    const int k = text_measure(p, s, w, &wide, &m);
    if (m && !missing) missing = m;
    char *t = calloc(1, (size_t)k + 1);
    if (!t || k < 1) break;
    memcpy(t, s, (size_t)k);
    while (*t && (t[strlen(t) - 1] == '\n')) t[strlen(t) - 1] = 0;
    fprintf(ans, "%s{\"width\":%d,\"text\":", n ? "," : "", wide); esc(t); fprintf(ans, "}");
    free(t);
    s += k;
  }
  fprintf(ans, "],\"missing\":%u}\n", (unsigned)missing);
}

/* one command, its answer to f; 1: the tools are done */
int serve_command(const char *ln, size_t n, FILE *f) {
  if (!sprites_watch) sprites_watch = 1;                   /* "where" and "stop" tell what stands there */
  char err[300];
  JDoc d;
  ans = f;
  if (j_parse(&d, ln, n, err, sizeof err)) { fprintf(ans, "{\"ok\":false,\"error\":"); esc(err); fprintf(ans, "}\n"); return 0; }
  const JVal *c = d.root;
  const char *cmd = j_str(c, "cmd", ""), *file = j_str(c, "file", "");
  if (!strcmp(cmd, "quit")) { j_free(&d); return 1; }
  if (serve_inside && outside(c, cmd)) { fprintf(ans, "{\"ok\":false,\"error\":\"only files of the studio's own folder\"}\n"); j_free(&d); return 0; }
  if (!strcmp(cmd, "stance")) cmd_stance(c);
  else if (!strcmp(cmd, "scene")) cmd_scene(c);
  else if (!strcmp(cmd, "sprites")) sprites_print(ans, j_int(c, "who", 0), j_str(c, "out", "sprites"), j_int(c, "all", 0));
  else if (!strcmp(cmd, "sprite")) sprite_print(ans, j_int(c, "who", 0), j_str(c, "id", ""), j_str(c, "group", ""), j_str(c, "out", ""));
  else if (!strcmp(cmd, "where")) { if (j_get(c, "id")) sprite_where(ans, j_int(c, "who", 0), j_str(c, "id", ""), j_str(c, "group", "")); else sprites_now(ans, j_int(c, "rec", -1)); }
  else if (!strcmp(cmd, "show")) cmd_show(c);
  else if (!strcmp(cmd, "run")) cmd_run(c);
  else if (!strcmp(cmd, "state")) cmd_state();
  else if (!strcmp(cmd, "list")) cmd_list();
  else if (!strcmp(cmd, "read") || !strcmp(cmd, "write")) cmd_memory(c, *cmd == 'w');
  else if (!strcmp(cmd, "force")) fprintf(ans, "{\"ok\":%s}\n", yc_force(j_str(c, "value", "")) ? "false" : "true");
  else if (!strcmp(cmd, "load")) { const int e = yc_load(j_str(c, "packs", serve_packs), j_str(c, "with", NULL)); fprintf(ans, "{\"ok\":true,\"errors\":%d,\"messages\":", e); esc(yc_messages()); fprintf(ans, "}\n"); }
  else if (!strcmp(cmd, "try")) fprintf(ans, "{\"ok\":%s}\n", scene_try(j_str(c, "scene", ""), j_str(c, "text", NULL)) ? "false" : "true");
  else if (!strcmp(cmd, "freeze")) {
    const JVal *l = j_get(c, "list");
    nfrozen = 0;
    for (const JVal *v = l ? l->child : NULL; v && nfrozen < FROZEN; v = v->next) frozen[nfrozen++] = (Frozen){(u32)num_of(j_at(v, 0), 0), (int)num_of(j_at(v, 1), 0), (int)num_of(j_at(v, 2), 2)};
    fprintf(ans, "{\"ok\":true,\"frozen\":%d}\n", nfrozen);
  } else if (!strcmp(cmd, "sound")) {
    const Pack *p = NULL;
    for (int i = 0; i < packs_count(); i++) if (!strcmp(packs_at(i)->id, j_str(c, "pack", ""))) p = packs_at(i);
    if (j_get(c, "value")) ct_sound(j_get(c, "value"), p, 0);
    fprintf(ans, "{\"ok\":true}\n");
  } else if (!strcmp(cmd, "layers")) {
    const ErScene *z = vid_scene();
    for (int y = 8; y < 224; y += 24) for (int i = 0; i < z->nlayers; i++) { const ErLayerLine *l = &z->layer_lines[y * z->nlayers + i]; if (l->kind) fprintf(stderr, "y %d layer %d kind %d main %d sub %d map %d (%dx%d) sx %d sy %d lo %d hi %d tb %x wm %d\n", y, i, l->kind, l->on_main, l->on_sub, l->map, z->maps[l->map].w, z->maps[l->map].h, l->scroll_x, l->scroll_y, l->depth_lo, l->depth_hi, l->tile_base, l->win_main); }
    fprintf(ans, "{\"ok\":true}\n");
  }
  else if (!strcmp(cmd, "song")) { fprintf(ans, "{\"ok\":true,\"song\":"); if (song_print(ans, j_int(c, "number", 0))) fprintf(ans, "null"); fprintf(ans, "}\n"); }
  else if (!strcmp(cmd, "story")) { fprintf(ans, "{\"ok\":true,\"story\":"); if (story_print(ans, j_int(c, "scene", 0))) fprintf(ans, "null"); fprintf(ans, "}\n"); }
  else if (!strcmp(cmd, "letters")) { fprintf(ans, "{\"ok\":true,\"letters\":"); letters_print(ans); fprintf(ans, "}\n"); }
  else if (!strcmp(cmd, "values")) cmd_values(c);
  else if (!strcmp(cmd, "words")) { fprintf(ans, "{\"ok\":true,\"words\":"); words_print(ans); fprintf(ans, "}\n"); }
  else if (!strcmp(cmd, "text")) cmd_text(c);
  else if (!strcmp(cmd, "play")) {
    const Pack *p = NULL;
    for (int i = 0; i < packs_count(); i++) if (!strcmp(packs_at(i)->id, j_str(c, "pack", ""))) p = packs_at(i);
    const int s = j_get(c, "song") ? song_ref(j_get(c, "song"), p) : 0;
    if (s) song_play(s); else snd_command(0, 0);
    fprintf(ans, "{\"ok\":%s}\n", s || !j_get(c, "song") ? "true" : "false");
  }
  else if (!strcmp(cmd, "start")) fprintf(ans, "{\"ok\":%s}\n", run_named(j_str(c, "what", "")) ? "false" : "true");
  else if (!strcmp(cmd, "reset")) { const int rc = game_start(); content_state_reset(); fprintf(ans, "{\"ok\":%s}\n", rc ? "false" : "true"); }
  else if (!strcmp(cmd, "save") || !strcmp(cmd, "restore")) {
    int ran = 0, stuck = 0;                                 /* pace = original: to the end of a tick that goes on over several frames */
    for (; *cmd == 's' && !game_at_rest() && !stuck; ran++) stuck = ran == 600 || serve_tick();
    FILE *f = stuck ? NULL : fopen(file, *cmd == 's' ? "wb" : "rb");
    const int rc = !f ? -1 : *cmd == 's' ? game_state_save(f) : game_state_load(f);
    if (f) fclose(f);
    fprintf(ans, "{\"ok\":%s,\"ran\":%d", rc ? "false" : "true", ran);
    if (rc) { fprintf(ans, ",\"error\":"); esc(stuck ? "the tick does not end" : !f ? "no such file" : *cmd == 's' ? "the file cannot be written" : game_state_why()); }
    fprintf(ans, "}\n");
  } else if (!strcmp(cmd, "verify")) {                      /* every picture of a pack's scenes is made once, "self": {scene: fighter}; all messages so far */
    const Pack *p = NULL;
    int n = 0;
    for (int i = 0; i < packs_count(); i++) if (!strcmp(packs_at(i)->id, j_str(c, "pack", ""))) p = packs_at(i);
    const JVal *z = p ? j_get(p->doc.root, "scenes") : NULL;
    for (const JVal *s = z ? z->child : NULL; s; s = s->next) {
      const JVal *l = j_get(s, "images");
      const int self = s->key ? j_int(j_get(c, "self"), s->key, 0) : 0;
      for (const JVal *v = l ? l->child : NULL; v; v = v->next, n++) { Image im; if (!image_make(&im, v, p, self, self == 4 ? 0 : 4)) image_free_now(&im); }
    }
    if (p) {                                              /* and the drawings in place of sprites, of every fighter */
      for (int i = 0; i < fighter_count(); i++) { art_ready(fighter_at(i)); n += fighter_at(i)->nart; }
      sprites_verify(p);
    }
    orig_close();
    fprintf(ans, "{\"ok\":true,\"pictures\":%d,\"messages\":", n);
    esc(yc_messages());
    fprintf(ans, "}\n");
  } else if (!strcmp(cmd, "rights")) {                      /* "files" of a pack: what of the game is in them */
    const Pack *p = NULL;
    const JVal *l = j_get(c, "files");
    int first = 1;
    for (int i = 0; i < packs_count(); i++) if (!strcmp(packs_at(i)->id, j_str(c, "pack", ""))) p = packs_at(i);
    fprintf(ans, "{\"ok\":%s,\"files\":[", p ? "true" : "false");
    for (const JVal *v = p && l ? l->child : NULL; v; v = v->next) {
      double percent;
      int tiles;
      size_t bytes;
      char *path = v->type == J_STR ? pack_file(p, v->str) : NULL;
      const int no = !path || rights_check(path, &percent, &tiles, &bytes);
      free(path);
      if (no) continue;
      fprintf(ans, "%s{\"file\":", first ? "" : ",");
      esc(v->str);
      fprintf(ans, ",\"percent\":%.1f,\"tiles\":%d,\"bytes\":%zu}", percent, tiles, bytes);
      first = 0;
    }
    fprintf(ans, "]}\n");
  } else if (!strcmp(cmd, "image")) {
    const Pack *p = NULL;
    for (int i = 0; i < packs_count(); i++) if (!strcmp(packs_at(i)->id, j_str(c, "pack", ""))) p = packs_at(i);
    Image im;
    const int rc = image_make(&im, j_get(c, "value"), p, j_int(c, "self", 0), j_int(c, "target", 4));
    orig_close();
    if (!rc) {
      if (*j_str(c, "out", "")) image_png(j_str(c, "out", ""), &im);
      fprintf(ans, "{\"ok\":true,\"w\":%d,\"h\":%d,\"ox\":%d,\"oy\":%d,\"body\":%d", im.w, im.h, im.ox, im.oy, im.body);
      if (im.index && j_get(c, "pixels")) {                /* its colour numbers, two hex digits each, and the colours */
        fprintf(ans, ",\"pixels\":\"");
        for (int i = 0; i < im.w * im.h; i++) fprintf(ans, "%02x", im.index[i]);
        fprintf(ans, "\",\"colors\":[");
        for (int i = 0; i < 256; i++) { const u32 v = im.pal_bits == 5 ? im.pal[i] << 3 | (im.pal[i] >> 2 & 0x070707) : im.pal[i]; fprintf(ans, "%s\"#%02X%02X%02X\"", i ? "," : "", v & 255, v >> 8 & 255, v >> 16 & 255); }
        fputc(']', ans);
      }
      fprintf(ans, "}\n");
      image_free_now(&im);
    }
    else fprintf(ans, "{\"ok\":false,\"error\":\"the picture cannot be made\"}\n");
  } else fprintf(ans, "{\"ok\":false,\"error\":\"no such command\"}\n");
  j_free(&d);
  return 0;
}
int yyh_serve(void) {
  size_t cap = 1 << 16, n;
  char *ln = malloc(cap);
  for (;;) {
    n = 0;
    int ch;
    while ((ch = getchar()) != EOF && ch != '\n') {
      if (n + 2 > cap) { char *q = realloc(ln, cap *= 2); if (!q) return 1; ln = q; }
      ln[n++] = (char)ch;
    }
    if (ch == EOF && !n) break;
    ln[n] = 0;
    const int over = serve_command(ln, n, stdout);
    fflush(stdout);
    if (over) break;
  }
  free(ln);
  return 0;
}
