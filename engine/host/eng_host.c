/* eng_host.c - the SDL3 host (eng_host.h). Holds no game data. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eng_host.h"
#include "eng_rt.h"
#include "input.h"
#include "options.h"

static SDL_AtomicInt audio_frames;

static double wall(void) {             /* the raw performance counter: SDL's tick counter restarts with SDL_Init/Quit */
  return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency();
}
static double trace0;
static void trace(const char *what) {            /* YYH_HOST_TRACE=1: start-up and shutdown phases on stderr */
  static int on = -1;
  if (on < 0) on = getenv("YYH_HOST_TRACE") != NULL;
  if (on) fprintf(stderr, "yyh host: %8.3f s %s\n", wall() - trace0, what);
}

static void SDLCALL audio_cb(void *ud, SDL_AudioStream *s, int additional, int total) {
  (void)ud; (void)total;
  float buf[2 * 1024];
  int frames = additional / (int)(2 * sizeof(float));
  while (frames > 0) {
    int n = frames < 1024 ? frames : 1024;
    eng_audio_pull(buf, n);
    SDL_PutAudioStreamData(s, buf, n * (int)(2 * sizeof(float)));
    SDL_AddAtomicInt(&audio_frames, n);
    frames -= n;
  }
}

/* frames come in several sizes, also in turn (a finer drawing comes and goes): a texture for each, the last ones kept */
enum { TEXTURES = 4 };
static struct { SDL_Texture *t; int w, h; uint64_t used; } texs[TEXTURES];
static SDL_Texture *texture_for(SDL_Renderer *ren, int w, int h) {
  static uint64_t clock;
  int at = 0;
  for (int i = 0; i < TEXTURES; i++) {
    if (texs[i].t && texs[i].w == w && texs[i].h == h) { texs[i].used = ++clock; return texs[i].t; }
    if (texs[i].used < texs[at].used) at = i;
  }
  if (texs[at].t) SDL_DestroyTexture(texs[at].t);
  texs[at].t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
  texs[at].w = w; texs[at].h = h; texs[at].used = ++clock;
  if (texs[at].t) SDL_SetTextureScaleMode(texs[at].t, SDL_SCALEMODE_NEAREST);
  return texs[at].t;
}
static void textures_drop(void) {
  for (int i = 0; i < TEXTURES; i++) if (texs[i].t) SDL_DestroyTexture(texs[i].t);
  memset(texs, 0, sizeof texs);
}
/* where the game's picture stands in the window, whatever the frame's own size: in the middle, whole times 256 x 224 or as large as there is room;
 * that many of the window's pixels are there for one of the game's */
static float pixel_wide(void) { return strcmp(opt_s(OPT_pixel), "tv") ? 1.0f : 8.0f / 7.0f; }
static int place_in(SDL_Renderer *ren, SDL_FRect *at) {
  int w = 0, h = 0;
  SDL_GetCurrentRenderOutputSize(ren, &w, &h);
  const float one = ENG_FRAME_W * pixel_wide();            /* how wide it is at 224 lines */
  const float most = (float)w / one < (float)h / ENG_FRAME_H ? (float)w / one : (float)h / ENG_FRAME_H;
  int n = (int)most;
  float s = (float)n;
  if (n < 1 || !strcmp(opt_s(OPT_fit), "fill")) {          /* a window smaller than the picture: all of it, reduced */
    if (n < 1) n = 1;
    s = most;
  }
  *at = (SDL_FRect){0, 0, one * s, ENG_FRAME_H * s};
  if (!strcmp(opt_s(OPT_fit), "fill") || one != ENG_FRAME_W) { at->w = SDL_roundf(at->w); at->h = SDL_roundf(at->h); }
  at->x = SDL_floorf(((float)w - at->w) / 2);
  at->y = SDL_floorf(((float)h - at->h) / 2);
  return n;
}
static void show(SDL_Renderer *ren, SDL_Texture *tex, const EngFrame *fr) {
  SDL_FRect at;
  SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
  SDL_RenderClear(ren);
  eng_detail_room(place_in(ren, &at));                     /* the next frame may use every pixel there is now */
  /* pixels that do not fall on the screen's: each keeps its sharp edge, only the screen's pixel on the border is mixed */
  const int even = SDL_fmodf(at.w, (float)fr->w) == 0 && SDL_fmodf(at.h, (float)fr->h) == 0;
  SDL_SetTextureScaleMode(tex, even || (!strcmp(opt_s(OPT_fit), "whole") && pixel_wide() == 1) ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_PIXELART);
  SDL_RenderTexture(ren, tex, NULL, &at);
  SDL_RenderPresent(ren);
}

/* ---- the window: where it opens, and where it was ------------------------------------------------------------------ */
static SDL_Rect was;                                       /* the window as a window: not in full screen, not maximized */
static void window_file(char *o, size_t n) {
  const char *b = SDL_GetBasePath();
  SDL_PathInfo i;
  SDL_snprintf(o, n, "%sgame", b ? b : "");
  const int game = SDL_GetPathInfo(o, &i) && i.type == SDL_PATHTYPE_DIRECTORY;   /* the delivered program keeps its own files there */
  SDL_snprintf(o, n, "%s%swindow.txt", b ? b : "", game ? "game/" : "");
}
static void window_open_at(SDL_Window *win) {
  static char p[100000];
  int n = 0, seen = 0;
  SDL_Rect r = {0}, part, d;
  SDL_DisplayID *ids = SDL_GetDisplays(&n);
  const int want = opt_i(OPT_display);
  if (want > n) fprintf(stderr, "yyh: display = %d: there are %d\n", want, n);
  SDL_DisplayID on = want > 0 && want <= n ? ids[want - 1] : 0;
  if (opt_i(OPT_window_memory)) {
    window_file(p, sizeof p);
    char *t = SDL_LoadFile(p, NULL);
    if (t && SDL_sscanf(t, "%d %d %d %d", &r.x, &r.y, &r.w, &r.h) == 4 && r.w > 0 && r.h > 0 && r.w < 100000 && r.h < 100000) {
      SDL_SetWindowSize(win, r.w, r.h);
      for (int i = 0; i < n; i++)                          /* a screen that is gone: the size only */
        if ((!on || ids[i] == on) && SDL_GetDisplayBounds(ids[i], &d) && SDL_GetRectIntersection(&r, &d, &part) && part.w >= 64 && part.h >= 32) seen = 1;
    }
    SDL_free(t);
  }
  if (seen) SDL_SetWindowPosition(win, r.x, r.y);
  else if (on) SDL_SetWindowPosition(win, (int)SDL_WINDOWPOS_CENTERED_DISPLAY(on), (int)SDL_WINDOWPOS_CENTERED_DISPLAY(on));
  SDL_free(ids);
}
static void window_note(SDL_Window *win) {
  if (SDL_GetWindowFlags(win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)) return;
  SDL_GetWindowPosition(win, &was.x, &was.y);
  SDL_GetWindowSize(win, &was.w, &was.h);
}
static void window_keep(void) {
  static char p[100000];
  char t[80];
  if (!opt_i(OPT_window_memory) || !was.w) return;
  window_file(p, sizeof p);
  SDL_snprintf(t, sizeof t, "%d %d %d %d\n", was.x, was.y, was.w, was.h);
  if (!SDL_SaveFile(p, t, strlen(t))) fprintf(stderr, "yyh: the window's place was not kept: %s\n", SDL_GetError());
}

/* ---- sound -------------------------------------------------------------------------------------------------------------- */
static SDL_AudioStream *as;
static SDL_AudioDeviceID on_device;                        /* the one that was asked for by name; 0: the system's choice, which SDL follows by itself */
static SDL_AudioDeviceID named(void) {
  const char *want = opt_s(OPT_audio_device);
  SDL_AudioDeviceID id = 0;
  int n = 0;
  if (!*want) return 0;
  SDL_AudioDeviceID *ids = SDL_GetAudioPlaybackDevices(&n);
  for (int i = 0; i < n && !id; i++) { const char *s = SDL_GetAudioDeviceName(ids[i]); if (s && !SDL_strcasecmp(s, want)) id = ids[i]; }
  for (int i = 0; i < n && !id; i++) { const char *s = SDL_GetAudioDeviceName(ids[i]); if (s && SDL_strcasestr(s, want)) id = ids[i]; }
  SDL_free(ids);
  return id;
}
static int still;                                         /* 1: the game stands still, and nothing takes the sound */
static int sound_open(void) {
  const SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, eng_audio_rate()};
  if (as) SDL_DestroyAudioStream(as);
  on_device = named();
  as = SDL_OpenAudioDeviceStream(on_device ? on_device : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_cb, NULL);
  if (!as && on_device) { on_device = 0; as = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_cb, NULL); }
  return as && (still || SDL_ResumeAudioStreamDevice(as));
}
/* a device came or went: the one asked for is taken as soon as it is there, and where there was none any is */
static void sound_event(const SDL_Event *e) {
  if (e->adevice.recording || eng_audio_rate() <= 0) return;
  if (e->type == SDL_EVENT_AUDIO_DEVICE_REMOVED ? on_device && e->adevice.which == on_device : !as || named() != on_device) {
    const int ok = sound_open();
    fprintf(stderr, "yyh host: sound device %s\n", !ok ? "lost" : on_device ? "as asked for" : "of the system's choice");
  }
}

#define WORK_BINS 10000
static uint32_t work_hist[WORK_BINS];
static uint64_t work_max;
static double work_pct(double q) {
  uint64_t n = 0, c = 0;
  for (int i = 0; i < WORK_BINS; i++) n += work_hist[i];
  if (!n) return 0;
  for (int i = 0; i < WORK_BINS; i++) { c += work_hist[i]; if ((double)c >= q * (double)n) return (i + 1) / 100.0; }
  return WORK_BINS / 100.0;
}
int eng_host_run(const EngHostCfg *cfg, EngHostFrameFn fn, void *ctx, EngHostStats *st) {
  memset(work_hist, 0, sizeof work_hist);
  work_max = 0;
  EngHostStats local;
  if (!st) st = &local;
  memset(st, 0, sizeof *st);
  double c0 = wall();
  trace0 = c0;
  if (cfg->headless) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  if (cfg->headless || cfg->hidden) SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");   /* automated runs are silent */
  SDL_InitFlags flags = SDL_INIT_VIDEO | (cfg->headless ? 0 : SDL_INIT_GAMEPAD);
  if (!SDL_Init(flags)) {
    fprintf(stderr, "yyh host: SDL_Init failed: %s\n", SDL_GetError());
    return -1;
  }
  trace("SDL_Init");
  snprintf(st->video_driver, sizeof st->video_driver, "%s", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "");
  int scale = cfg->scale > 0 ? cfg->scale : 3;
  EngFrame *fr = eng_frame();
  SDL_WindowFlags wflags = cfg->headless ? 0 : SDL_WINDOW_RESIZABLE;
  if (cfg->hidden) wflags |= SDL_WINDOW_HIDDEN;
  SDL_Window *win = SDL_CreateWindow(cfg->title ? cfg->title : "yyh", (int)SDL_ceilf(ENG_FRAME_W * pixel_wide() * (float)scale), ENG_FRAME_H * scale, wflags);
  if (win && !cfg->headless) window_open_at(win);
  /* headless: the software renderer by name (with NULL, SDL probes the GPU renderers first: ~13 s on the dummy driver) */
  SDL_Renderer *ren = win ? SDL_CreateRenderer(win, cfg->headless ? "software" : NULL) : NULL;
  SDL_Texture *tex = ren ? texture_for(ren, fr->w, fr->h) : NULL;
  if (!tex) {
    fprintf(stderr, "yyh host: window/renderer/texture failed: %s\n", SDL_GetError());
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
    return -1;
  }
  st->window_ok = 1;
  snprintf(st->renderer, sizeof st->renderer, "%s", SDL_GetRendererName(ren) ? SDL_GetRendererName(ren) : "");
  trace("window, renderer, texture");
  SDL_FRect at;
  eng_detail_room(place_in(ren, &at));
  SDL_SetRenderVSync(ren, 0);                            /* the host paces; vsync would fight 60.0988 Hz */

  as = NULL;
  on_device = 0;
  SDL_SetAtomicInt(&audio_frames, 0);
  const int sound = !cfg->no_audio && eng_audio_rate() > 0;
  if (sound) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) && sound_open()) st->audio_ok = 1;
    else fprintf(stderr, "yyh host: no audio (%s)\n", SDL_GetError());
    if (*opt_s(OPT_audio_device) && !on_device) fprintf(stderr, "yyh: there is no sound device \"%s\" now\n", opt_s(OPT_audio_device));
    snprintf(st->audio_driver, sizeof st->audio_driver, "%s",
             SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "");
  }

  trace("audio stream");
  input_open();
  st->start_seconds = wall() - c0;
  double hz = cfg->hz > 0 ? cfg->hz : ENG_HOST_HZ;
  uint64_t t0 = SDL_GetTicksNS(), k = 0;
  int rc = 0, run = 1, away = 0, padless = 0;
  still = 0;
  while (run) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
          (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE)) {
        st->quit_reason = 1;
        run = 0;
      } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.scancode == SDL_SCANCODE_F11 ||
                 (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
        SDL_SetWindowFullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN));
      } else if (e.type == SDL_EVENT_KEY_DOWN) padless = 0;
      else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) away = opt_i(OPT_pause_focus);
      else if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED) away = 0;
      else if (e.type == SDL_EVENT_WINDOW_MOVED || e.type == SDL_EVENT_WINDOW_RESIZED) window_note(win);
      else if (e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN && opt_i(OPT_hide_pointer)) SDL_HideCursor();
      else if (e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) SDL_ShowCursor();
      else if (sound && (e.type == SDL_EVENT_AUDIO_DEVICE_ADDED || e.type == SDL_EVENT_AUDIO_DEVICE_REMOVED)) sound_event(&e);
      else {
        const int pad = input_event(&e);
        if (pad) padless = pad == 1 && opt_i(OPT_pause_pad);
      }
    }
    if (!run) break;
    if (still != (away || padless)) {                      /* standing still: no step of the game, no sound, the picture stays */
      still = !still;
      char t[200];
      SDL_snprintf(t, sizeof t, "%s%s", cfg->title ? cfg->title : "yyh", still ? " (paused)" : "");
      SDL_SetWindowTitle(win, t);
      if (as) { if (still) SDL_PauseAudioStreamDevice(as); else SDL_ResumeAudioStreamDevice(as); }
    }
    if (still) {
      show(ren, tex, fr);
      SDL_Delay(15);
      t0 = SDL_GetTicksNS(); k = 0;
      continue;
    }
    input_read(eng_input.pad);

    uint64_t w0 = SDL_GetTicksNS();
    int r = fn(ctx);
    {                                                      /* work-time histogram, 10 us bins up to 100 ms */
      uint64_t us = (SDL_GetTicksNS() - w0) / 1000;
      work_hist[us / 10 < WORK_BINS ? us / 10 : WORK_BINS - 1]++;
      if (us > work_max) work_max = us;
    }
    if (r != 0) { rc = r; st->quit_reason = 2; run = 0; }

    if (!(tex = texture_for(ren, fr->w, fr->h))) { fprintf(stderr, "yyh host: texture failed: %s\n", SDL_GetError()); rc = -1; break; }
    SDL_UpdateTexture(tex, NULL, fr->rgba, fr->w * 4);
    show(ren, tex, fr);
    if (cfg->digest) st->last_frame_fnv = eng_frame_fnv(fr);
    st->frames++;
    if (cfg->max_frames && st->frames >= cfg->max_frames) run = 0;

    /* pacing: absolute deadlines from t0, so a late frame is caught up; more than 4 frames behind resyncs */
    k++;
    uint64_t due = t0 + (uint64_t)((double)k * 1e9 / hz), now = SDL_GetTicksNS();
    if (now > due + (uint64_t)(1e9 / hz)) st->late_frames++;   /* a whole frame past its deadline */
    if (due > now) SDL_DelayPrecise(due - now);
    else if (now - due > (uint64_t)(4e9 / hz)) { t0 = now; k = 0; }
  }
  double c1 = wall();
  st->work_p50_ms = work_pct(0.50);
  st->work_p99_ms = work_pct(0.99);
  st->work_max_ms = work_max / 1000.0;
  st->seconds = (double)(SDL_GetTicksNS() - t0) / 1e9;   /* since the last resync (rate_hz uses the same span) */
  if (k > 0 && st->seconds > 0) st->rate_hz = (double)k / st->seconds;
  if (as) {
    SDL_DestroyAudioStream(as);
    as = NULL;
    st->audio_frames = (uint64_t)SDL_GetAtomicInt(&audio_frames);
  }
  trace("audio closed");
  input_close();
  if (!cfg->headless) window_keep();
  textures_drop();
  eng_detail_room(0);
  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  trace("window closed");
  SDL_Quit();
  trace("SDL_Quit");
  st->stop_seconds = wall() - c1;
  return rc;
}
