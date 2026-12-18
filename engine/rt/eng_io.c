/* eng_io.c - engine-owned I/O state shared by the systems and the host: the frame image, the audio source, and the live
 * input state. Holds no game data. */
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eng_rt.h"

static uint8_t first[ENG_FRAME_W * ENG_FRAME_H * 4];
static EngFrame frame = {ENG_FRAME_W, ENG_FRAME_H, 0, first};
static size_t frame_room;
EngFrame *eng_frame(void) { return &frame; }
void eng_frame_done(void) { frame.seq++; }
int eng_frame_room(size_t bytes) {
  if (bytes <= frame_room) return 0;
  uint8_t *p = calloc(bytes, 1);
  if (!p) return -1;
  if (frame.rgba != first) free(frame.rgba);
  frame.rgba = p;
  frame_room = bytes;
  return 0;
}

static int detail, room;
void eng_detail(int k) { detail = k > 0 ? k : 0; }
int eng_detail_get(void) { return detail; }
void eng_detail_room(int k) { room = k > 0 ? k : 0; }
int eng_detail_for(double finest) {
  enum { SCREEN = 8 };                          /* 2048 x 1792: nobody said where it is shown */
  if (finest <= 1.001) return 1;
  if (detail) return detail;
  int k = finest > 1000 ? 1000 : (int)finest;
  if (k < finest - 0.001) k++;
  if (!room) return k < SCREEN ? k : SCREEN;
  if (k >= room) return room;
  while (room % k) k++;                         /* every pixel of it as large as the next one on the screen */
  return k;
}

uint32_t eng_frame_fnv(const EngFrame *f) {
  uint32_t h = 2166136261u;
  size_t n = (size_t)f->w * (size_t)f->h * 4;
  for (size_t k = 0; k < n; k++) { h ^= f->rgba[k]; h *= 16777619u; }
  return h;
}

static EngAudioSource a_fn;
static void *a_ctx;
static int a_rate;
void eng_audio_set_source(EngAudioSource fn, void *ctx, int rate_hz) { a_ctx = ctx; a_rate = fn ? rate_hz : 0; a_fn = fn; }
int eng_audio_rate(void) { return a_rate; }
void eng_audio_pull(float *lr, int frames) {
  if (a_fn) a_fn(lr, frames, a_ctx);
  else memset(lr, 0, sizeof(float) * 2 * (size_t)frames);
}

/* ---- audio ring ------------------------------------------------------------------------------------------------- */
static float *ring;
static int ring_cap, ring_rate;
static _Atomic uint64_t ring_r, ring_w;         /* frames since the start: in 32 bits they went round after 25 hours, and a place in the ring had two numbers */
static atomic_uint ring_under, ring_short;
static atomic_int ring_low;                     /* the least that was left after a pull since the engine looked; below 0: what was missing */
uint64_t eng_audio_tick_left;
static struct { double step, at; uint64_t nlow; int low[64], begun; uint32_t lost; } out;

static void ring_pull(float *lr, int frames, void *ctx) {
  (void)ctx;
  const uint64_t r = atomic_load_explicit(&ring_r, memory_order_relaxed);
  const uint64_t w = atomic_load_explicit(&ring_w, memory_order_acquire);
  int have = (int)(w - r), n = have < frames ? have : frames;
  for (int k = 0; k < n; k++) {
    const uint64_t i = (r + (unsigned)k) % (unsigned)ring_cap;
    lr[2 * k] = ring[2 * i];
    lr[2 * k + 1] = ring[2 * i + 1];
  }
  if (n < frames) memset(lr + 2 * n, 0, sizeof(float) * 2 * (size_t)(frames - n));
  if (n < frames && w) {                        /* before the first frame there is nothing to miss */
    atomic_fetch_add_explicit(&ring_under, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&ring_short, (unsigned)(frames - n), memory_order_relaxed);
  }
  atomic_store_explicit(&ring_r, r + (unsigned)n, memory_order_release);
  if (!w) return;
  int low = atomic_load_explicit(&ring_low, memory_order_relaxed);
  while (have - frames < low && !atomic_compare_exchange_weak_explicit(&ring_low, &low, have - frames, memory_order_relaxed, memory_order_relaxed)) {}
}

enum { TAPS = 32, PHASES = 512, PIECE = 1024 };
static float past[2 * (TAPS + PIECE)];          /* the last TAPS frames that went out, then the new ones */
float eng_audio_gain = 1;                       /* the limiter's, 1: it does nothing */
static int limiter, volume = 100;

int eng_audio_ring_init(int rate_hz, int capacity_frames) {
  if (rate_hz <= 0 || capacity_frames <= 0) return -1;
  eng_audio_set_source(NULL, NULL, 0);
  free(ring);
  ring = calloc((size_t)capacity_frames * 2, sizeof(float));
  if (!ring) return -1;
  ring_cap = capacity_frames;
  ring_rate = rate_hz;
  atomic_store(&ring_r, 0);
  atomic_store(&ring_w, 0);
  atomic_store(&ring_under, 0);
  atomic_store(&ring_short, 0);
  atomic_store(&ring_low, INT_MAX);
  eng_audio_tick_left = 0;
  memset(&out, 0, sizeof out);
  memset(past, 0, sizeof past);
  eng_audio_gain = 1;
  eng_audio_set_source(ring_pull, NULL, rate_hz);
  return 0;
}

int eng_audio_ring_push(const float *lr, int frames) {
  if (!ring) return 0;
  const uint64_t w = atomic_load_explicit(&ring_w, memory_order_relaxed);
  const uint64_t r = atomic_load_explicit(&ring_r, memory_order_acquire);
  int room = ring_cap - (int)(w - r), n = frames < room ? frames : room;
  for (int k = 0; k < n; k++) {
    const uint64_t i = (w + (unsigned)k) % (unsigned)ring_cap;
    ring[2 * i] = lr[2 * k];
    ring[2 * i + 1] = lr[2 * k + 1];
  }
  atomic_store_explicit(&ring_w, w + (unsigned)n, memory_order_release);
  return n;
}

int eng_audio_ring_fill(void) { return (int)(atomic_load(&ring_w) - atomic_load(&ring_r)); }
uint32_t eng_audio_ring_underruns(void) { return atomic_load(&ring_under); }

/* rate / 60.0988 per tick, exact over time: 60.0988 Hz = 600988 / 10000 */
int eng_audio_frames_for_tick(void) {
  eng_audio_tick_left = eng_audio_tick_left % 600988u + (uint64_t)ring_rate * 10000u;
  return (int)(eng_audio_tick_left / 600988u);
}

/* ---- the way out -------------------------------------------------------------------------------------------------- */
void eng_audio_out_set(int limiter_on, int percent) { limiter = limiter_on; volume = percent; }

void eng_audio_limit(float *lr, int frames, int foreign) {
  enum { HOLD = 48 };                           /* a millisecond: the gain stands still around a peak, so its top keeps its shape */
  static float g[PIECE], most[PIECE];
  const float back = 1.0f - expf(-1.0f / (0.08f * (float)(ring_rate ? ring_rate : 48000))), ahead = 1.0f / 64.0f;
  if (!(eng_audio_gain > 0.0f && eng_audio_gain <= 1.0f)) eng_audio_gain = 1;   /* from a file */
  if (!limiter) { eng_audio_gain = 1; return; }
  for (; frames > 0; frames -= PIECE, lr += 2 * PIECE) {
    if (!foreign && eng_audio_gain == 1.0f) return;
    const int n = frames < PIECE ? frames : PIECE;
    for (int i = 0; i < n; i++) { const float a = fabsf(lr[2 * i]), b = fabsf(lr[2 * i + 1]), top = a > b ? a : b; most[i] = top > 1.0f ? 1.0f / top : 1.0f; }
    for (int i = 0; i < n; i++) {               /* down as a peak comes near, back to 1 in a tenth of a second */
      float least = most[i];
      for (int j = i + 1; j < n && j < i + HOLD; j++) if (most[j] < least) least = most[j];
      eng_audio_gain += (1.0f - eng_audio_gain) * back;
      if (eng_audio_gain > 0.9999f) eng_audio_gain = 1.0f;
      if (eng_audio_gain > least) eng_audio_gain = least;
      g[i] = eng_audio_gain;
    }
    for (int i = n - 1; i > 0; i--) if (g[i - 1] > g[i] + ahead) g[i - 1] = g[i] + ahead;   /* and evenly */
    for (int i = 0; i < n; i++) if (g[i] != 1.0f)
      for (int c = 0; c < 2; c++) { const float x = lr[2 * i + c] * g[i]; lr[2 * i + c] = x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x; }
  }
}

static const float *kernel(void) {              /* a windowed sinc for each of PHASES places between two frames; place 0 is the frame itself */
  static float k[(PHASES + 1) * TAPS];
  if (k[TAPS / 2 - 1]) return k;
  double i0b = 0;
  for (int pass = 0; pass < 2; pass++)
    for (int p = pass ? 0 : PHASES; p <= PHASES; p++)
      for (int t = 0; t < TAPS; t++) {
        const double x = t - (TAPS / 2 - 1) - (double)p / PHASES, w = pass ? x / (TAPS / 2) : 0, beta = 8.0;
        double sum = 1, term = 1, y = 1 - w * w;
        for (int i = 1; i < 40; i++) { term *= beta * beta * (y > 0 ? y : 0) / (4.0 * i * i); sum += term; }
        if (!pass) { i0b = sum; continue; }
        const int whole = p % PHASES == 0;
        k[p * TAPS + t] = whole ? (t == TAPS / 2 - 1 + p / PHASES ? 1.0f : 0.0f) : (float)(sin(3.14159265358979323846 * x) / (3.14159265358979323846 * x) * sum / i0b);
      }
  return k;
}
static void steer(void) {                       /* out.step: how much more than one frame is taken for each one that goes out */
  enum { LEAST = 288, EVEN = 96 };              /* 6 ms are to be left when the device has taken its share */
  const int low = atomic_exchange_explicit(&ring_low, INT_MAX, memory_order_relaxed);
  if (low != INT_MAX) { out.begun = 1; out.low[out.nlow++ % 64] = low; }
  if (out.nlow < 16) return;
  int least = INT_MAX;
  for (int i = 0; i < 64 && (uint64_t)i < out.nlow; i++) if (out.low[i] < least) least = out.low[i];
  const int off = least - LEAST;
  double want = abs(off) < EVEN && fabs(out.step) < 1e-5 ? 0 : off / 96000.0;
  if (want > 0.003) want = 0.003;
  if (want < -0.003) want = -0.003;
  if (abs(off) < EVEN / 4) want = 0;
  const double d = want - out.step;
  out.step = fabs(d) < 1e-4 ? want : out.step + (d > 0 ? 1e-4 : -1e-4);
}
void eng_audio_out(float *lr, int frames, int foreign) {
  static float made[2 * (PIECE + 16)];
  const float *k = kernel();
  if (!ring) return;
  eng_audio_limit(lr, frames, foreign);
  if (volume != 100) for (int i = 0; i < 2 * frames; i++) lr[i] *= (float)volume / 100.0f;
  steer();
  for (; frames > 0; frames -= PIECE, lr += 2 * PIECE) {
    const int n = frames < PIECE ? frames : PIECE;
    int m = 0;
    memcpy(past + 2 * TAPS, lr, sizeof(float) * 2 * (size_t)n);
    for (; out.at < n; out.at += 1.0 + out.step) {
      const int i = (int)out.at, p = (int)((out.at - i) * PHASES);
      const float f = (float)((out.at - i) * PHASES - p), *a = k + p * TAPS, *x = past + 2 * (i + 1);
      float l = 0, r = 0;
      if (!p && f == 0) { l = x[2 * (TAPS / 2 - 1)]; r = x[2 * (TAPS / 2 - 1) + 1]; }
      else for (int t = 0; t < TAPS; t++) { const float h = a[t] + (a[t + TAPS] - a[t]) * f; l += x[2 * t] * h; r += x[2 * t + 1] * h; }
      made[2 * m] = l;
      made[2 * m++ + 1] = r;
    }
    out.at -= n;
    memmove(past, past + 2 * n, sizeof(float) * 2 * TAPS);
    const int lost = m - eng_audio_ring_push(made, m);
    if (out.begun) out.lost += (uint32_t)lost;
  }
}
EngAudioOut eng_audio_out_count(void) {
  return (EngAudioOut){atomic_load(&ring_under), atomic_load(&ring_short), out.lost, eng_audio_ring_fill(), out.step};
}

EngInput eng_input;
