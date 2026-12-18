/* song.c - music of packs. A song is either a recording of any length ("file"), or notes in the game's own format
 * ("patterns"), with as many tracks as it wants, the game's instruments or sounds of its own; the game's own songs can
 * be opened in the same form. It plays where a battle, a chapter or a change to one of the game's songs ("@N") says so,
 * through the game's own music commands. Holds no game data (addresses only). */
#include <stdlib.h>
#include <string.h>
#include "ct.h"
#include "eng_audio.h"
#include "song.h"
#include "wav.h"

/* the game's songs by the place of their data */
static const u32 SOURCE[SONGS] = {
  0xBFB842, 0xB6EBD0, 0xBEFE6E, 0xBFC3EF, 0xBFA4C6, 0xBFC15F, 0xBDF614, 0xBEF645, 0xBFA035, 0xBED890, 0xBFB105, 0xBEEDF1,
  0xB88000, 0xB6D868, 0xB98000, 0xBFD25B, 0xBFDBE8, 0xBFDAB1, 0xBFD8F8, 0xBFBECD, 0xB6F2F2, 0xBF8000, 0xB9F157, 0xBEE3AC,
  0xBFCB5F, 0xB6F18F, 0xB6E522, 0xB6E9A6, 0xB6F52B, 0xB6F364};
enum { BOOT = 0xB78000, SEQ = 0xF000, RECORDS = 0x1E00, RECORDS_OWN = 0xE000, OWN = 64, COUNTS = 0x15CD, TEXT_MAX = 0xFE00 };
enum { C_INSTR = 0xE0, C_CALL = 0xEF, C_END = 0xFF, KEY_REST = -1, KEY_TIE = -2, KEY_DRUM = 100 };
static const char *const COMMAND[] = {"instr", "pan", "panfade", "vib", "viboff", "mvol", "mvolfade", "tempo", "tempofade", "gtrans",
  "trans", "trem", "tremoff", "vol", "volfade", "call", "vibfade", "penvto", "penvfrom", "penvoff", "tune", "echo", "echooff",
  "echoset", "echofade", "slide", "percbase", "chanmask", "keyoff", "flag1", "flag0"};

typedef struct { u8 *b; int n, cap, bad; } Bytes;
static void put(Bytes *o, int v) {
  if (o->n == o->cap) { u8 *q = realloc(o->b, (size_t)(o->cap = o->cap ? 2 * o->cap : 256)); if (!q) { o->bad = 1; return; } o->b = q; }
  o->b[o->n++] = (u8)v;
}
static void put_word(Bytes *o, int v) { put(o, v & 255); put(o, v >> 8 & 255); }

/* ---- the game's songs --------------------------------------------------------------------------------------------------------- */
static void load_blocks(u32 a, u8 *bank) {
  for (;;) {
    u8 h[4];
    for (int i = 0; i < 4; i++) { h[i] = mem8(a); a = (a & 0xFFFF) == 0xFFFF ? a + 0x8001 : a + 1; }
    const int n = h[0] | h[1] << 8, to = h[2] | h[3] << 8;
    if (!n) return;
    for (int i = 0; i < n; i++) { bank[(to + i) & 0xFFFF] = mem8(a); a = (a & 0xFFFF) == 0xFFFF ? a + 0x8001 : a + 1; }
  }
}
static void song_bank(int n, u8 *bank) {                   /* the sound memory as it is when song n plays */
  memset(bank, 0, 0x10000);
  load_blocks(BOOT, bank);
  if (n >= 0) load_blocks(SOURCE[n], bank);
}
static int word(const u8 *b, int a) { return b[a & 0xFFFF] | b[(a + 1) & 0xFFFF] << 8; }
/* one track from `at` written out (calls in place); ticks < 0: up to its end, else until that many have passed */
static int unroll(const u8 *b, int at, int ticks, Bytes *o) {
  int p = at, calls = 0, back = 0, from = 0, dur = 0, sum = 0;
  for (int guard = 0; guard < 100000 && (ticks < 0 || sum < ticks); guard++) {
    int v = b[p & 0xFFFF];
    if (!v) {
      if (!calls) break;
      p = --calls ? from : back;
      continue;
    }
    p++;
    if (v < 0x80) {
      dur = v;
      put(o, v);
      if (b[p & 0xFFFF] < 0x80) put(o, b[p++ & 0xFFFF]);
      continue;
    }
    if (v == C_CALL) { from = word(b, p); calls = b[(p + 2) & 0xFFFF]; back = p + 3; p = from; continue; }
    put(o, v);
    if (v >= C_INSTR) { for (int k = v == C_END ? 0 : b[COUNTS + v - 0x80]; k > 0; k--) put(o, b[p++ & 0xFFFF]); continue; }
    sum += dur;
  }
  return sum;
}
enum { ORDER_MAX = 64, PATTERNS_MAX = 64 };
typedef struct { int n, type[ORDER_MAX], a[ORDER_MAX], times[ORDER_MAX], npat, pat[PATTERNS_MAX]; } Order;
enum { O_PATTERN, O_LOOP, O_FAST, O_END };
static void order_of(const u8 *b, Order *o) {
  int at[ORDER_MAX], p = word(b, 0xD7F2 + 2);
  memset(o, 0, sizeof *o);
  while (o->n < ORDER_MAX) {
    const int w = word(b, p), i = o->n++;
    at[i] = p;
    p += 2;
    if (!w) { o->type[i] = O_END; break; }
    if (w >= 0x100) {
      int k = 0;
      while (k < o->npat && o->pat[k] != w) k++;
      if (k == o->npat) { if (k == PATTERNS_MAX) break; o->pat[o->npat++] = w; }
      o->a[i] = k;
    } else if (w == 0x80 || w == 0x81) { o->type[i] = O_FAST; o->a[i] = w == 0x80; }
    else { o->type[i] = O_LOOP; o->a[i] = word(b, p); o->times[i] = w >= 0x80 ? 0 : w; p += 2; }
  }
  for (int i = 0; i < o->n; i++)
    if (o->type[i] == O_LOOP) { int k = 0; while (k < o->n - 1 && at[k] != o->a[i]) k++; o->a[i] = k; }
}
static void events_print(FILE *f, const u8 *bank, const Bytes *t) {
  int dur = 0, qv = -1, n = 0;                             /* without a loudness of its own a track goes on with the last one */
  fputc('[', f);
  for (int i = 0; i < t->n;) {
    const int v = t->b[i++];
    if (v < 0x80) { dur = v; if (i < t->n && t->b[i] < 0x80) qv = t->b[i++]; continue; }
    if (n++) fputc(',', f);
    if (v >= C_INSTR) {
      fprintf(f, "[\"%s\"", v == C_END ? "end" : COMMAND[v - C_INSTR]);
      for (int k = v == C_END ? 0 : bank[COUNTS + v - 0x80]; k > 0; k--) fprintf(f, ",%d", t->b[i++]);
      fputc(']', f);
    } else {
      fprintf(f, "[%d,%d", dur, v == 0xC9 ? KEY_REST : v == 0xC8 ? KEY_TIE : v >= 0xCA ? KEY_DRUM + v - 0xCA : v - 0x80);
      if (qv >= 0) fprintf(f, ",%d,%d", qv & 15, qv >> 4 & 7);
      fputc(']', f);
    }
  }
  fputc(']', f);
}
int song_print(FILE *f, int n) {
  if (n < 0 || n >= SONGS) return -1;
  u8 *b = malloc(0x10000);
  if (!b) return -1;
  song_bank(n, b);
  Order o;
  order_of(b, &o);
  fprintf(f, "{\"from\":\"@%d\",\"order\":[", n);
  for (int i = 0; i < o.n; i++) {
    if (i) fputc(',', f);
    if (o.type[i] == O_PATTERN) fprintf(f, "\"p%d\"", o.a[i]);
    else if (o.type[i] == O_LOOP) fprintf(f, "[\"loop\",%d,%d]", o.a[i], o.times[i]);
    else if (o.type[i] == O_FAST) fprintf(f, "[\"fast\",%d]", o.a[i]);
    else fprintf(f, "[\"end\"]");
  }
  fprintf(f, "],\"patterns\":{");
  for (int i = 0; i < o.npat; i++) {
    int ticks = -1;
    fprintf(f, "%s\"p%d\":[", i ? "," : "", i);
    for (int c = 0; c < 8; c++) {
      Bytes t = {0};
      const int at = word(b, o.pat[i] + 2 * c);
      if (at >= 0x100) { const int s = unroll(b, at, ticks, &t); if (ticks < 0) ticks = s; }
      if (c) fputc(',', f);
      events_print(f, b, &t);
      free(t.b);
    }
    fputc(']', f);
  }
  fprintf(f, "},\"instruments\":[");
  for (int i = 0; i < OWN; i++) {
    const u8 *r = b + RECORDS + 6 * i;
    fprintf(f, "%s[%d,%d,%d,%d,%d]", i ? "," : "", r[0], r[1], r[2], r[3], r[4] << 8 | r[5]);
  }
  fprintf(f, "]}");
  free(b);
  return 0;
}

/* ---- songs of packs ----------------------------------------------------------------------------------------------------------- */
typedef struct Song {
  int made, ok;
  u8 *data, *bank;
  eng_audio_score score;
  eng_audio_sample *own;
  int nown;
  eng_audio_clip clip;
} Song;
static Song *songs;
static int nsongs;
void songs_clear(void) {
  eng_audio_score_set(NULL);
  for (int i = 0; i < nsongs; i++) {
    for (int k = 0; k < songs[i].nown; k++) free((void *)(uintptr_t)songs[i].own[k].pcm);
    free(songs[i].own); free(songs[i].data); free(songs[i].bank);
  }
  free(songs);
  songs = NULL;
  nsongs = 0;
}
static int orig_ref(const char *s, int *pattern, int *track) {   /* "@N", "@N/P", "@N/P/T" */
  int n = -1, p = -1, t = -1;
  if (!s || *s != '@' || sscanf(s + 1, "%d/%d/%d", &n, &p, &t) < 1 || n < 0 || n >= SONGS) return -1;
  if (pattern) *pattern = p;
  if (track) *track = t;
  return n;
}
typedef struct { const Pack *p; const JVal *instr; u8 *bank; const Ent *e; int line; } Make;
static int limit(double v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : (int)v; }
static int instrument(Make *m, const JVal *v) {
  if (v->type == J_NUM) return limit(v->num, 0, 255);      /* from 202 on: the drum with that number, as "percbase" counts them */
  int i = 0;
  for (const JVal *q = m->instr ? m->instr->child : NULL; q; q = q->next, i++) if (v->str && q->key && !strcmp(q->key, v->str)) return OWN + i;
  ct_error(m->p, v->line, "the song has no instrument \"%s\"", v->str ? v->str : "");
  return 0;
}
/* the events of a track as the player reads them; returns its ticks */
static int track_bytes(Make *m, const JVal *t, Bytes *o) {
  int sum = 0, dur = -1, qv = -1, vel = -1, gate = -1;
  if (t->type == J_STR) {                                  /* a track of one of the game's songs as it is */
    int pattern, track;
    const int n = orig_ref(t->str, &pattern, &track);
    if (n < 0 || pattern < 0 || track < 0 || track > 7) { ct_error(m->p, t->line, "\"%s\" names no track (\"@SONG/PATTERN/TRACK\")", t->str); return 0; }
    u8 *b = malloc(0x10000);
    if (!b) return 0;
    song_bank(n, b);
    Order r;
    order_of(b, &r);
    if (pattern < r.npat) {
      Bytes first = {0};
      const int len = unroll(b, word(b, r.pat[pattern]), -1, &first), at = word(b, r.pat[pattern] + 2 * track);
      free(first.b);
      if (at >= 0x100) sum = unroll(b, at, len, o);
    }
    free(b);
    return sum;
  }
  for (const JVal *e = t->child; e; e = e->next) {
    const JVal *a = e->child;
    if (e->type != J_ARR || !a) { ct_error(m->p, e->line, "an event is [ticks, key, loudness, gate] or [\"command\", ...]"); return sum; }
    if (a->type == J_STR) {
      int c = 0;
      while (c < (int)(sizeof COMMAND / sizeof *COMMAND) && strcmp(COMMAND[c], a->str)) c++;
      c += C_INSTR;
      if (c == C_CALL || c >= C_END) { ct_error(m->p, e->line, "there is no music command \"%s\"", a->str); continue; }
      const int need = m->bank[COUNTS + c - 0x80];
      if (e->count - 1 != need) { ct_error(m->p, e->line, "\"%s\" takes %d values", a->str, need); continue; }
      put(o, c);
      for (a = a->next; a; a = a->next) put(o, c == C_INSTR ? instrument(m, a) : limit(a->num, -128, 255) & 255);
      continue;
    }
    int left = limit(a->num, 0, 1 << 20);
    const JVal *k = a->next, *vv = k ? k->next : NULL, *g = vv ? vv->next : NULL;
    const int key = k ? int_of(k->num) : KEY_REST;
    if (vv) vel = limit(vv->num, 0, 15);
    if (g) gate = limit(g->num, 0, 7);
    if ((vel < 0) != (gate < 0)) { if (vel < 0) vel = 15; else gate = 7; }
    const int now = vel < 0 ? -1 : gate << 4 | vel;
    if (key >= 72 && (key < KEY_DRUM || key >= KEY_DRUM + 22)) ct_error(m->p, e->line, "key %d: keys are 0-71, drums %d-%d", key, KEY_DRUM, KEY_DRUM + 21);
    int code = key == KEY_REST ? 0xC9 : key == KEY_TIE ? 0xC8 : key >= KEY_DRUM ? 0xCA + (key - KEY_DRUM) % 22 : 0x80 + limit(key, 0, 71);
    for (sum += left; left > 0;) {
      const int n = left > 127 ? 127 : left;
      if (n != dur || qv != now) { put(o, dur = n); if (qv != now) put(o, qv = now); }
      put(o, code);
      if (code != 0xC9) code = 0xC8;
      left -= n;
    }
  }
  return sum;
}
static void own_sounds(Make *m, Song *s) {
  u8 *rec = s->bank + RECORDS_OWN;
  memcpy(rec, s->bank + RECORDS, 6 * OWN);
  s->score.instruments = RECORDS_OWN;
  int i = OWN;
  if (!m->instr || !m->instr->count) return;
  s->own = calloc((size_t)m->instr->count, sizeof *s->own);
  for (const JVal *q = m->instr->child; q && s->own; q = q->next, i++) {
    if (i >= 128) { ct_error(m->p, q->line, "a song holds 64 instruments of its own"); return; }
    u8 *r = rec + 6 * i;
    const JVal *d = j_get(q, "sound"), *a = j_get(q, "adsr");
    const u8 *b = rec + 6 * limit(j_num(q, "base", 0), 0, OWN - 1);
    int tune = b[4] << 8 | b[5];
    memcpy(r, b, 6);
    if (d) {
      const Wav *w = ct_wav(d, m->p, NULL);
      if (!w || s->nown >= OWN) continue;
      int16_t *pcm = malloc(w->frames * sizeof *pcm);
      if (!pcm) continue;
      for (size_t k = 0; k < w->frames; k++) {
        float x = 0;
        for (int c = 0; c < w->channels; c++) x += w->pcm[(size_t)w->channels * k + (size_t)c];
        x = x / (float)w->channels * 32767.0f;
        pcm[k] = (int16_t)(x > 32767.0f ? 32767.0f : x < -32768.0f ? -32768.0f : x);
      }
      const JVal *lp = j_get(q, "loop");
      const double at = lp && lp->type == J_NUM ? lp->num * w->rate : 0;
      s->own[s->nown] = (eng_audio_sample){pcm, (uint32_t)w->frames, at < 0 || at >= (double)w->frames ? 0 : (uint32_t)at, lp && (lp->type == J_NUM || lp->num != 0)};
      r[0] = (u8)(OWN + s->nown++);
      r[1] = 0xFF; r[2] = 0xE0; r[3] = 0;
      const unsigned step = eng_audio_note_step(limit(j_num(q, "key", 36), 0, 71));
      tune = limit(step ? 4096.0 * 256.0 * w->rate / 32000.0 / step + 0.5 : 0, 1, 65535);
    }
    if (a && a->count == 4) {
      const int v[4] = {limit(j_at(a, 0)->num, 0, 15), limit(j_at(a, 1)->num, 0, 7), limit(j_at(a, 2)->num, 0, 7), limit(j_at(a, 3)->num, 0, 31)};
      r[1] = (u8)(0x80 | v[1] << 4 | v[0]);
      r[2] = (u8)(v[2] << 5 | v[3]);
    }
    tune = limit(tune * j_num(q, "tune", 1.0), 1, 65535);
    r[4] = (u8)(tune >> 8);
    r[5] = (u8)tune;
  }
}
static int pattern_index(const JVal *pats, const JVal *name) {
  int i = 0;
  if (name->type == J_STR) for (const JVal *q = pats->child; q; q = q->next, i++) if (!strcmp(q->key, name->str)) return i;
  return -1;
}
static void song_make(Song *s, const Ent *e) {
  const Pack *p = NULL, *ip = NULL;
  const JVal *file, *pats, *order, *q;
  s->made = 1;
  s->data = calloc(1, 0x10000);
  s->bank = malloc(0x10000);
  if (!s->data || !s->bank) return;
  const int from = orig_ref(ent_str(e, "from", "@0", NULL), NULL, NULL);
  song_bank(from, s->bank);
  s->score.data = s->data;
  s->score.start = SEQ;
  s->score.tracks = 8;
  if ((q = ent_get(e, "echo", &p))) for (const JVal *c = q->child; c; c = c->next) if (c->num >= 8 && c->num < 32) s->score.echo_more |= 1u << ((int)c->num - 8);
  eng_audio_score_bank(0, s->bank, 0x10000);
  if ((file = ent_get(e, "file", &p))) {
    const Wav *w = ct_wav(file, p, NULL);
    if (!w) return;
    static const u8 SILENCE[] = {0x00, 0x02, 0xFF, 0x00, 0x00, 0x01};   /* a pattern, again and again */
    memcpy(s->data + 0x100, SILENCE, sizeof SILENCE);
    s->data[0x200] = 0x00; s->data[0x201] = 0x03;
    s->data[0x300] = 127; s->data[0x301] = 0xC9;
    s->score.start = 0x100;
    s->score.tracks = 1;
    s->clip = (eng_audio_clip){.samples = w->pcm, .frames = w->frames, .channels = w->channels, .rate = w->rate, .gain = real_of(ent_num(e, "volume", 1.0))};
    s->score.stream = &s->clip;
    const JVal *l = ent_get(e, "loop", NULL);
    s->score.loop_end = (double)w->frames;
    if (l && l->type == J_BOOL && !l->num) s->score.loop_end = 0;
    if (l && l->type == J_ARR && l->count == 2) {
      s->score.loop_at = j_at(l, 0)->num * w->rate;
      s->score.loop_end = j_at(l, 1)->num * w->rate;
      if (s->score.loop_at < 0 || s->score.loop_end > (double)w->frames || s->score.loop_end - s->score.loop_at < 64) {
        ct_error(p, l->line, "\"loop\" is not inside the recording (%.2f seconds)", (double)w->frames / w->rate);
        s->score.loop_at = 0; s->score.loop_end = (double)w->frames;
      }
    }
    s->ok = 1;
    return;
  }
  pats = ent_get(e, "patterns", &p);
  if (!pats) {                                             /* the song it comes from, as it is or with other instruments */
    if (!ent_get(e, "from", NULL)) { ct_error(p, 0, "song %s: needs \"file\", \"patterns\" or \"from\"", e->id); return; }
    memcpy(s->data, s->bank, 0x10000);
    s->ok = 1;
    return;
  }
  Make m = {p, ent_get(e, "instruments", &ip), s->bank, e, 0};
  own_sounds(&m, s);
  order = ent_get(e, "order", NULL);
  int tracks = 1;
  for (q = pats->child; q; q = q->next) if (q->count > tracks) tracks = q->count;
  if (tracks > 32) { ct_error(p, pats->line, "song %s: %d tracks; a song has 32 at most", e->id, tracks); tracks = 32; }
  s->score.tracks = tracks;
  const int npat = pats->count, words = order ? 2 * order->count + 4 : 2 * npat + 4;
  int at = 0x100 + 2 * words;
  const int table = at;
  at += npat * 2 * tracks;
  if (at >= TEXT_MAX) { ct_error(p, pats->line, "song %s is too long", e->id); return; }
  Bytes none = {0}, *t = calloc((size_t)tracks, sizeof *t);
  int i = 0;
  for (q = pats->child; q && t; q = q->next, i++) {
    int len = 0, sum[32] = {0};
    for (int c = 0; c < tracks; c++) {
      const JVal *v = j_at(q, c);
      t[c] = none;
      if (v) sum[c] = track_bytes(&m, v, &t[c]);
      if (sum[c] > len) len = sum[c];
    }
    if (!len) ct_error(p, q->line, "song %s: the pattern \"%s\" has no notes", e->id, q->key);
    for (int c = 0; c < tracks; c++) {
      if (!c || t[c].n) {
        while (sum[c] < len) { const int n = len - sum[c] > 127 ? 127 : len - sum[c]; put(&t[c], n); put(&t[c], 0xC9); sum[c] += n; }
        if (!len) { put(&t[c], 96); put(&t[c], 0xC9); }
        put(&t[c], 0);
        if (at + t[c].n > TEXT_MAX || t[c].bad) { ct_error(p, q->line, "song %s is too long: a song holds 64,000 bytes of notes, or use a recording", e->id); s->score.tracks = 0; }
        else {
          memcpy(s->data + at, t[c].b, (size_t)t[c].n);
          s->data[table + 2 * (i * tracks + c)] = (u8)at;
          s->data[table + 2 * (i * tracks + c) + 1] = (u8)(at >> 8);
          at += t[c].n;
        }
      }
      free(t[c].b);
    }
  }
  free(t);
  if (!s->score.tracks) return;
  int *place = calloc((size_t)(order ? order->count : 0) + 1, sizeof *place);
  Bytes o = {0};
  i = 0;
  int closed = 0;
  if (!order) for (int k = 0; k < npat; k++) put_word(&o, table + 2 * k * tracks);
  else for (q = order->child; q && place; q = q->next, i++) {
    place[i] = 0x100 + o.n;
    if (q->type == J_STR) {
      const int k = pattern_index(pats, q);
      if (k < 0) ct_error(p, q->line, "song %s has no pattern \"%s\"", e->id, q->str); else put_word(&o, table + 2 * k * tracks);
      continue;
    }
    const JVal *a = q->child;
    const char *c = a && a->str ? a->str : "";
    if (!strcmp(c, "end")) { put_word(&o, 0); closed = 1; }
    else if (!strcmp(c, "fast")) put_word(&o, a->next && a->next->num ? 0x80 : 0x81);
    else if (!strcmp(c, "loop")) {
      const int to = a->next ? int_of(a->next->num) : 0, times = a->next && a->next->next ? int_of(a->next->next->num) : 0;
      if (to < 0 || to >= i) { ct_error(p, q->line, "song %s: \"loop\" goes back to an earlier entry (0-%d)", e->id, i - 1); continue; }
      put_word(&o, times <= 0 ? 0xFF : limit(times, 1, 127));
      put_word(&o, place[to]);
      closed = times <= 0;
    } else ct_error(p, q->line, "song %s: \"order\" holds pattern names, [\"loop\", entry, times], [\"end\"]", e->id);
  }
  if (!closed) {
    const JVal *l = ent_get(e, "loop", NULL);
    if (l && l->type == J_BOOL && !l->num) put_word(&o, 0); else { put_word(&o, 0xFF); put_word(&o, 0x100); }
  }
  memcpy(s->data + 0x100, o.b, (size_t)o.n);
  s->score.start = 0x100;
  s->score.own = s->own;
  s->score.nown = s->nown;
  free(o.b);
  free(place);
  s->ok = 1;
}
static Song *song_at(int i) {
  if (i < 0 || i >= ent_count(K_SONG)) return NULL;
  if (!songs) { nsongs = ent_count(K_SONG); songs = calloc((size_t)nsongs, sizeof *songs); if (!songs) return NULL; }
  if (!songs[i].made) song_make(&songs[i], ent_at(K_SONG, i));
  return songs[i].ok ? &songs[i] : NULL;
}
void songs_load(void) { for (int i = 0; i < ent_count(K_SONG); i++) song_at(i); }

/* ---- playing ------------------------------------------------------------------------------------------------------------------- */
/* a song by name: 1..SONGS the game's, then the packs'; 0: none */
int song_ref(const JVal *v, const Pack *p) {
  const char *s = v && v->type == J_STR ? v->str : NULL;
  if (!s) return 0;
  const Ent *e = ent_find(K_SONG, s, p);
  if (e) return SONGS + 1 + e->index;
  const int n = orig_ref(s, NULL, NULL);
  if (n < 0) ct_error(p, v->line, "there is no song \"%s\"", s);
  return n + 1;
}
static int set_on(void) {                                  /* the pack song ct.song starts from its beginning when the game says so */
  Song *s = ct.song ? song_at(ct.song - 1) : NULL;
  if (!s) { ct.song = 0; eng_audio_score_set(NULL); return 0; }
  if (s->score.instruments) memcpy(s->bank + RECORDS, s->bank + RECORDS_OWN, 6 * OWN);
  eng_audio_score_bank(0, s->bank, 0x10000);
  return eng_audio_score_set(&s->score);
}
void song_next(int ref) { ct.song_next = ref; }
/* the game loads sound data from (bank, at): one of its songs may give way to another one */
void content_song(u8 *bank, u16 *at) {
  if (!ct_on) return;
  const u32 a = (u32)*bank << 16 | *at;
  int n = 0;
  while (n < SONGS && SOURCE[n] != a) n++;
  if (n < SONGS) {
    int ref = ct.song_next ? ct.song_next : n + 1;
    ct.song_next = 0;
    if (ref <= SONGS) {
      char id[16];
      snprintf(id, sizeof id, "@%d", ref - 1);
      const Ent *e = ent_find(K_SONG, id, NULL);           /* a pack's change of this one */
      if (e) ref = SONGS + 1 + e->index;
      else { *bank = (u8)(SOURCE[ref - 1] >> 16); *at = (u16)SOURCE[ref - 1]; }
    }
    ct.song = ref > SONGS ? ref - SONGS : 0;
  }
  if (ct.song || n < SONGS) set_on();                      /* other sound data: the song that is on starts again after it, as the game's do */
}
void song_play(int ref) {                                  /* now, as the game changes its own */
  if (!ref) return;
  ct.song_next = ref;
  snd_command(0, 0xFF);
  snd_load((u8)(SOURCE[0] >> 16), (u16)SOURCE[0]);
  if (B(0xC4) & 0x80) snd_command(0, B(0xC4));
  snd_command(0, 1);
}
void song_restore(void) { if (ct_on) set_on(); }
