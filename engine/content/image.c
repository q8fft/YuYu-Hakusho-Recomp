/* image.c - image.h. Holds no game data. */
#include "image.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "files.h"
#include "png.h"
#include "sprites.h"
#include "vid.h"

#ifdef YYH_GUARD
static int shown(const void *p) { return p && (pictures_hold(p) || vid_holds(p)); }
static int age = 3, most = -1;                                /* most: the most clears a picture given up was still held, measured */
static void most_say(void) { fprintf(stderr, "given up pictures were held at most %d clears after, made for drawing %d\n", most, er_sources_most()); }
static void late_setup(void) {                                /* YYH_LATE_TEST=N frees after N clears, 0 at once: the controls */
  static int once;
  if (once++) return;
  const char *e = getenv("YYH_LATE_TEST");
  if (e) age = atoi(e);
  er_sources_check(shown, age);
  atexit(most_say);
}
#else
enum { age = 3 };
#endif
void image_free_now(Image *im) {
#ifdef YYH_GUARD
  if (shown(im->index) || shown(im->rgba) || shown(im->tiles) || shown(im->src)) {
    fputs("a picture is freed while a list still holds it\n", stderr); fflush(stderr); __builtin_trap();
  }
#endif
  if (im->src) er_source_drop(im->src);
  if (im->second) image_free_now(im->second);
  free(im->src); free(im->second); free(im->index); free(im->rgba); free(im->tiles);
  im->index = im->rgba = im->tiles = NULL;
  im->src = NULL; im->second = NULL;
}
typedef struct { Image im; unsigned at; } Late;
static Late *late;
static int nlate, caplate;
static unsigned clears;
void image_free(Image *im) {
  if (!im->src && !im->second && !im->index && !im->rgba && !im->tiles) return;
#ifdef YYH_GUARD
  late_setup();
  if (!age) { image_free_now(im); return; }
#endif
  if (nlate == caplate) {
    Late *q = realloc(late, (size_t)(caplate ? 2 * caplate : 64) * sizeof *q);
    if (!q) return;                                       /* no memory to remember it: it is kept, never drawn from freed memory */
    late = q;
    caplate = caplate ? 2 * caplate : 64;
  }
  late[nlate++] = (Late){*im, clears};
  im->index = im->rgba = im->tiles = NULL;
  im->src = NULL; im->second = NULL;
}
void images_cleared(void) {                               /* a list filled before is shown at the next clear and drawn until the one after */
  int k = 0;
  clears++;
#ifdef YYH_GUARD
  late_setup();
  for (int i = 0; i < nlate; i++) {
    const Image *q = &late[i].im;
    if ((shown(q->index) || shown(q->rgba) || shown(q->tiles) || shown(q->src)) && (int)(clears - late[i].at) > most) most = (int)(clears - late[i].at);
  }
#endif
  for (int i = 0; i < nlate; i++) if (clears - late[i].at >= (unsigned)age) image_free_now(&late[i].im); else late[k++] = late[i];
  nlate = k;
  er_sources_cleared();
}
void images_free_all(void) {                              /* nothing holds any: the packs have just gone, with the screen's pictures */
  for (int i = 0; i < nlate; i++) image_free_now(&late[i].im);
  nlate = 0;
  er_sources_free_all();
}
typedef struct { ErSource s; uint32_t pal[256]; } Source;         /* an Image may move in memory, what is drawn may not */
static ErSource *source_new(Image *im, double gw, double gh, double gx, double gy) {
  Source *q = calloc(1, sizeof *q);
  if (!q) return NULL;
  memcpy(q->pal, im->pal, sizeof q->pal);
  q->s = (ErSource){.w = im->w, .h = im->h, .index = im->index, .rgba = im->rgba, .pal = q->pal, .pal_bits = im->pal_bits, .body = im->index ? im->body : -1,
                    .gw = gw, .gh = gh, .gx = gx, .gy = gy};
  q->s.smooth = im->smooth >= 0 ? im->smooth : im->rgba && er_source_scale(&q->s) > 1.001;
  return &q->s;
}
ErSource *image_source(Image *im, const u16 *rest) {
  if (!im->src) im->src = im->gw > 0 && im->gh > 0 ? source_new(im, im->gw, im->gh, im->gx, im->gy) : source_new(im, im->w, im->h, im->ox, im->oy);
  if (!im->src) return NULL;
  uint32_t c[16] = {0};
  for (int i = 1; rest && i < 16; i++) c[i] = color5(rest[i]);
  er_source_rest(im->src, rest && !im->own ? c : NULL);
  return im->src;
}
ErSource *image_fill(Image *im, int w, int h) {
  if (im->src) return im->src;
  const double x = (double)w / im->w, y = (double)h / im->h, s = x > y ? x : y;
  im->src = source_new(im, im->w * s, im->h * s, (im->w * s - w) / 2, (im->h * s - h) / 2);
  if (im->src) im->src->body = -1;                          /* it stands where no fighter's colours change */
  return im->src;
}
const u8 *image_tiles(Image *im) {
  if (im->tiles || !im->index) return im->tiles;
  const int c = (im->w + 7) / 8, r = (im->h + 7) / 8;
  im->tiles = calloc((size_t)c * (size_t)r, 64);
  for (int y = 0; im->tiles && y < im->h; y++)
    for (int x = 0; x < im->w; x++) im->tiles[((size_t)(y >> 3) * (size_t)c + (size_t)(x >> 3)) * 64 + (size_t)((y & 7) * 8 + (x & 7))] = im->index[(size_t)y * (size_t)im->w + (size_t)x];
  return im->tiles;
}

/* soft: numbered colours of which some are half clear are read as true colours */
static int load(Image *im, const char *path, int soft, char *err, size_t errn) {
  Png p;
  memset(im, 0, sizeof *im);
  im->body = im->smooth = -1; im->pal_bits = 8;
  if (png_load(&p, path, err, errn)) return -1;
  im->w = p.w; im->h = p.h;
  for (int i = 0; soft && p.index && i < p.ncolors; i++) if (p.color[i][3] && p.color[i][3] < 255) { free(p.index); p.index = NULL; }
  if (p.index) {                                      /* colour 0 is the clear one; so is any the file says is clear */
    for (size_t i = 0, n = (size_t)p.w * (size_t)p.h; i < n; i++) if (!p.color[p.index[i]][3]) p.index[i] = 0;
    for (int i = 0; i < 256; i++) im->pal[i] = (uint32_t)p.color[i][0] | (uint32_t)p.color[i][1] << 8 | (uint32_t)p.color[i][2] << 16;
    im->index = p.index;
    free(p.rgba);
  } else im->rgba = p.rgba;
  return 0;
}
int image_file(Image *im, const char *path, char *err, size_t errn) { return load(im, path, 0, err, errn); }

static int cut(Image *im, const JVal *r, const Pack *p) {
  const int x = int_of(num_of(j_at(r, 0), 0)), y = int_of(num_of(j_at(r, 1), 0)), w = int_of(num_of(j_at(r, 2), 0)), h = int_of(num_of(j_at(r, 3), 0));
  if (x < 0 || y < 0 || w < 1 || h < 1 || x > im->w - w || y > im->h - h) { ct_error(p, r->line, "\"rect\" goes outside the %d x %d picture", im->w, im->h); return -1; }
  const size_t n = im->index ? 1 : 4;
  u8 *o = malloc((size_t)w * (size_t)h * n), *from = im->index ? im->index : im->rgba;
  if (!o) return -1;
  for (int i = 0; i < h; i++) memcpy(o + (size_t)i * (size_t)w * n, from + ((size_t)(y + i) * (size_t)im->w + (size_t)x) * n, (size_t)w * n);
  free(from);
  if (im->index) im->index = o; else im->rgba = o;
  im->w = w; im->h = h;
  return 0;
}

/* "WHO/stance/F", "WHO/MOVE/O/F" or "WHO/#BBAAAA" */
static int by_ref(Image *im, const char *ref, const Pack *p, int line, int self, int target) {
  char who[40], move[40];
  int a = 0, b = 0, f = self, o = target;
  if (sscanf(ref, "stage/%d", &a) == 1) {
    if (orig_stage(im, a, NULL)) { ct_error(p, line, "\"%s\": the original stages are 0-2", ref); return -1; }
    return 0;
  }
  const int n = sscanf(ref, "%39[^/]/%39[^/]/%d/%d", who, move, &a, &b);
  if (n == 2 && *move == '#' && (!strcmp(who, "self") || !strcmp(who, "target") || *who == '@')) {
    const int k = *who == '@' ? orig_number(who) : *who == 't' ? target : self;
    const u32 at = k < 0 ? 0 : sprite_named(move, k);
    if (!at || sprite_orig(im, at, k)) { ct_error(p, line, "\"%s\": the fighter has no such sprite", ref); return -1; }
    return 0;
  }
  if (n < 3) { ct_error(p, line, "\"%s\" is no picture: WHO/stance/F, WHO/MOVE/O/F or a file", ref); return -1; }
  if (!strcmp(who, "target")) { f = target; o = self; }
  else if (*who == '@' && (f = orig_number(who)) >= 0) {}
  else if (strcmp(who, "self")) { ct_error(p, line, "\"%s\": WHO is self, target or @N with N 0-27", ref); return -1; }
  if (!strcmp(move, "stance")) {
    if (orig_stance(im, f, a)) { ct_error(p, line, "\"%s\": a stance has the pictures 0-9", ref); return -1; }
    return 0;
  }
  const int c = move_code(move);
  if (c < 0 || n < 4) { ct_error(p, line, "\"%s\": no such move or picture", ref); return -1; }
  /* the scene stays open for the next picture of it; whoever makes pictures ends with orig_close() */
  int rc = orig_show(f, o, c);
  if (!rc) rc = orig_frame(im, a, b);
  if (rc) ct_error(p, line, "\"%s\": the scene has no such object or picture", ref);
  return rc;
}

int image_make(Image *im, const JVal *v, const Pack *p, int self, int target) {
  char err[300];
  memset(im, 0, sizeof *im);
  if (!v) return -1;
  if (v->type == J_STR && !strstr(v->str, ".png") && strchr(v->str, '/')) {
    if (by_ref(im, v->str, p, v->line, self, target)) return -1;
    im->smooth = -1;
    im->gw = im->w; im->gh = im->h; im->gx = im->ox; im->gy = im->oy;
    return 0;
  }
  const char *file = v->type == J_STR ? v->str : j_str(v, "file", NULL), *ref = j_str(v, "ref", NULL);
  if (ref) {
    if (by_ref(im, ref, p, v->line, self, target)) return -1;
    im->smooth = -1;
    const char *paint = j_str(v, "paint", NULL);
    Image q;
    if (paint) {                                      /* same size and place; its clear pixels leave the original's */
      char *path = pack_file(p, paint);
      const int bad = !path || image_file(&q, path, err, sizeof err);
      if (bad) { ct_error(p, v->line, "%s: %s", paint, path ? err : "a file is named by its place inside the pack"); free(path); image_free_now(im); return -1; }
      free(path);
      const int dx = j_int(v, "paint_x", 0), dy = j_int(v, "paint_y", 0);
      if (q.index && im->index) {
        for (int y = 0; y < q.h; y++)
          for (int x = 0; x < q.w; x++) {
            const u8 c = q.index[y * q.w + x];
            const int X = x + dx, Y = y + dy;
            if (!c || X < 0 || Y < 0 || X >= im->w || Y >= im->h) continue;
            im->index[Y * im->w + X] = c == 16 ? 0 : (u8)((im->body < 0 ? 0 : im->body) + c);   /* 16: clear it */
          }
      } else ct_error(p, v->line, "%s: a picture painted over an original one must have numbered colours", paint);
      image_free_now(&q);
    }
  } else {
    char *path = pack_file(p, file);
    if (!path) { ct_error(p, v->line, "a picture needs \"file\" or \"ref\""); return -1; }
    const int bad = load(im, path, j_get(v, "size") && strcmp(j_str(v, "colors", ""), "fighter"), err, sizeof err);
    free(path);
    if (bad) { ct_error(p, v->line, "%s: %s", file, err); return -1; }
    if (j_get(v, "rect") && cut(im, j_get(v, "rect"), p)) { image_free_now(im); return -1; }
    if (!strcmp(j_str(v, "colors", ""), "fighter")) {
      int over = !im->index;
      for (size_t i = 0, n = (size_t)im->w * (size_t)im->h; im->index && i < n; i++) if (im->index[i] > 15) { over = 1; im->index[i] &= 15; }
      if (over) ct_error(p, v->line, "%s: a picture in the fighter's colours has the colour numbers 0-15 only", file);
      if (im->index) im->body = 0;
    }
    im->ox = im->w / 2; im->oy = im->h / 2;
  }
  const JVal *o = j_get(v, "origin"), *z = j_get(v, "size"), *q = j_get(v, "smooth"), *two = j_get(v, "second");
  if (q && (q->type == J_BOOL || q->type == J_NUM)) im->smooth = q->num != 0;
  im->own = !strcmp(j_str(v, "colors", ""), "own");
  im->gw = im->w; im->gh = im->h;
  if (z) {
    const double w = num_of(j_at(z, 0), 0), h = num_of(j_at(z, 1), 0);
    const double need = w * h * sizeof(ErTexel);             /* it is drawn whole, at the game's size at least */
    if (w > 0 && h > 0 && need > (double)memory_there()) { ct_error(p, v->line, "a picture of \"size\" %g x %g needs %.0f MB of memory; %.0f MB are free", w, h, need / 1048576, (double)memory_there() / 1048576); image_free_now(im); return -1; }
    if (w > 0 && h > 0) { im->gw = w; im->gh = h; im->sized = 1; }
    else ct_error(p, v->line, "\"size\" is [width, height] in the game's pixels, both above 0");
  }
  if (im->sized) {                                      /* the game's pixels, parts of one too */
    im->gx = num_of(j_at(o, 0), ref ? im->ox * im->gw / im->w : floor(im->gw / 2));
    im->gy = num_of(j_at(o, 1), ref ? im->oy * im->gh / im->h : floor(im->gh / 2));
    im->ox = int_of(round(im->gx * im->w / im->gw));
    im->oy = int_of(round(im->gy * im->h / im->gh));
  } else {
    if (o) { im->ox = int_of(num_of(j_at(o, 0), im->ox)); im->oy = int_of(num_of(j_at(o, 1), im->oy)); }
    im->gx = im->ox; im->gy = im->oy;
  }
  if (two) {
    im->second = calloc(1, sizeof *im->second);
    if (im->second && image_make(im->second, two, p, self, target)) { free(im->second); im->second = NULL; }
    Image *s = im->second;
    if (s && !s->sized && s->smooth < 0) s->smooth = im->smooth;
    if (s && !s->sized && (two->type != J_STR || !strchr(two->str, '/') || strstr(two->str, ".png")) && !j_get(two, "ref")) {      /* what it does not say is as in the first one */
      const int own = j_get(two, "origin") != NULL;
      if (im->sized) {
        s->sized = 1; s->gw = im->gw; s->gh = im->gh;
        s->gx = own ? s->ox * s->gw / s->w : im->gx;
        s->gy = own ? s->oy * s->gh / s->h : im->gy;
        s->ox = int_of(round(s->gx * s->w / s->gw));
        s->oy = int_of(round(s->gy * s->h / s->gh));
      } else if (!own) { s->gx = s->ox = im->ox; s->gy = s->oy = im->oy; }
    }
  }
  return 0;
}
