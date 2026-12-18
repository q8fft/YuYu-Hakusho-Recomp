/* eng_host.h - the project's own SDL3 host: a window that presents the engine's RGBA frame, an audio stream that
 * pulls float stereo from the engine's audio source, keyboard and gamepads into the engine input state, and frame
 * pacing at the console's 60.0988 Hz. Headless mode uses SDL's dummy video and audio drivers. No SNES knowledge here;
 * the host calls one engine frame per paced frame. Holds no game data. */
#ifndef ENG_HOST_H
#define ENG_HOST_H
#include <stdint.h>

#define ENG_HOST_HZ 60.0988
typedef struct {
  const char *title;
  int scale;              /* window size = frame x scale (default 3) */
  int headless;           /* dummy video and audio drivers, no gamepads */
  int hidden;             /* the real video driver, a hidden window, dummy audio (automated checks of the real
                             present path, silent) */
  uint64_t max_frames;    /* 0: until the window closes */
  double hz;              /* 0: ENG_HOST_HZ */
  int no_audio;
  int digest;             /* compute the FNV-1a of each presented frame (stats.last_frame_fnv) */
} EngHostCfg;

typedef struct {
  uint64_t frames, audio_frames;   /* frames presented, audio sample frames pulled */
  double seconds, rate_hz;         /* wall time of the paced loop and the measured frame rate */
  double start_seconds, stop_seconds;   /* SDL start-up (window, renderer, audio) and shutdown */
  uint32_t last_frame_fnv;
  int window_ok, audio_ok;
  char video_driver[32], audio_driver[32], renderer[32];
  double work_p50_ms, work_p99_ms, work_max_ms;   /* the frame function's own time per frame */
  uint64_t late_frames;            /* frames presented a whole frame or more past their deadline */
  int quit_reason;                 /* 0 max_frames, 1 window closed / Escape, 2 the frame function stopped */
} EngHostStats;

/* one engine frame: input is already in eng_input; returns 0 to go on, non-zero to stop (that value is returned) */
typedef int (*EngHostFrameFn)(void *ctx);
/* 0 ok; the frame function's non-zero value; or -1 when SDL could not start (message on stderr) */
int eng_host_run(const EngHostCfg *cfg, EngHostFrameFn fn, void *ctx, EngHostStats *stats);
#endif
