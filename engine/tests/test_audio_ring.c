/* test_audio_ring.c - the engine-to-host audio ring: frames per tick sum exactly to rate / 60.0988 over time, frames
 * come out in order, a pull past the end is zero-filled and counted, a push past the capacity is cut.
 * Then the way out (eng_audio_out) with a device that takes 480 frames every 10 ms by a clock of its own, the game pausing now and then:
 * the delay comes back, nothing is missing or thrown away, a steered tone stays clean, and without steering every bit is kept. Last the
 * limiter: alone the game's sound is untouched, a sum above full scale has no flat tops. What a person hears is not proven here.
 * --control: the pull asks for one frame more than was pushed, so the no-underrun check must fail, and the sound goes to the ring
 * unsteered, as in 1.2, which must be found too.
 * Holds no game data. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../rt/eng_io.c"                        /* whole: the test sets its counters */
#include "eng_rt.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
  printf("\n"); } } while (0)

static float heard[2 * 480], tone_in[2 * 1600], kept[2 * 48000 * 4];
enum { SECOND = 48000 };
/* secs of play; the device's clock is ppm off the game's; from 5 s on the game stands still for `stall` seconds every `every` (0: once) */
static void play(const char *name, double secs, double ppm, double stall, double every, int control) {
  eng_audio_ring_init(SECOND, SECOND / 4);
  eng_audio_out_set(0, 100);
  double now = 0, dev = 0.0005, t0 = 0, stop_at = stall > 0 ? 5 : 1e18, top = 0, fill = 0;
  unsigned long long k = 0, n_in = 0, n_out = 0, looked = 0;
  uint32_t empty = 0, lost = 0;
  const double hz = 60.0988, f = 1000;
  while (now < secs) {
    if (now >= stop_at) { now += stall; stop_at = every > 0 ? stop_at + every : 1e18; }
    while (dev <= now) {
      eng_audio_pull(heard, 480);
      for (int i = 0; i < 480; i++, n_out++) kept[n_out % (SECOND * 4)] = heard[2 * i];
      dev += 0.01 * (1 - ppm * 1e-6);
      if (now > secs - 10) { fill += eng_audio_ring_fill(); looked++; }
    }
    const int n = eng_audio_frames_for_tick();
    for (int i = 0; i < n; i++, n_in++) tone_in[2 * i] = tone_in[2 * i + 1] = (float)(0.5 * sin(2 * 3.14159265358979 * f * (double)(n_in % SECOND) / SECOND));
    if (control) lost += (uint32_t)(n - eng_audio_ring_push(tone_in, n)); else eng_audio_out(tone_in, n, 0);
    if (fabs(eng_audio_out_count().stretch) > top) top = fabs(eng_audio_out_count().stretch);
    if (now < 8 && !every) empty = eng_audio_out_count().empty;       /* the start, and the one pause itself */
    k++;
    double due = t0 + (double)k / hz;
    if (due < now && now - due > 4 / hz) { t0 = now; k = 0; }
    now = due > now ? due : now + 0.002;
  }
  const EngAudioOut c = eng_audio_out_count();
  fill /= (double)looked * 48;
  if (!control) lost = c.lost_frames;
  /* the last 3 seconds, in pieces of 20 ms: what is no tone (of any pitch near its own): a tone is x[n-1] + x[n+1] = c x[n]. The pitch itself moves by
   * no more than `top`, slowly; a jump of the place, a step or a rough interpolation all show here */
  double best = 0;
  for (int w = 0; w < 150; w++) {
    double xy = 0, xx = 0, r = 0;
    const unsigned long long from = n_out - 150 * 960 - 2 + (unsigned)w * 960u;
#define K(i) ((double)kept[(from + (unsigned)(i)) % (SECOND * 4)])
    for (int i = 1; i <= 960; i++) { xy += (K(i - 1) + K(i + 1)) * K(i); xx += K(i) * K(i); }
    for (int i = 1; i <= 960; i++) { const double e = K(i - 1) + K(i + 1) - xy / xx * K(i); r += e * e; }
#undef K
    if (r / 6 / xx > best) best = r / 6 / xx;
  }
  const double noise = 10 * log10(best > 1e-12 ? best : 1e-12);
  printf("  %-38s waits %5.1f ms at the end, %u empty after the start, %.1f ms thrown away, at most %.2f %% longer or shorter, noise %.0f dB\n", name, fill, (unsigned)(c.empty - empty), lost / 48.0, 100 * top, noise);
  CHECK(fill < (every > 0 ? 50 : 25), "%s: the delay stays at %.1f ms", name, fill);   /* 0.3 percent takes 50 ms back in 17 s: pauses that come faster than that must not add up */
  CHECK(every > 0 || c.empty - empty == 0, "%s: %u times too little", name, (unsigned)(c.empty - empty));
  CHECK(lost == 0, "%s: %u frames thrown away", name, (unsigned)lost);
  CHECK(top < 0.00301 && noise < -50, "%s: audible (%.4f, %.0f dB)", name, top, noise);
}

/* just before the positions leave 32 bits (25 hours at 48,000 a second): what comes out is what went in, with a full ring: places came double
 * only with more than 11,296 of 12,000 waiting; and the count of looks at the fill, where an int ends (a year) */
static void turns(void) {
  enum { WAIT = 11001 };                      /* the ring is full after each push */
  static float in[2 * 1000], o[2 * 1000];
  eng_audio_ring_init(SECOND, SECOND / 4);
  ring_w = ring_r = 0xFFFFFFFFu - 15000u;
  int n_in = 0, n_out = 0, wrong = 0;
  while (n_out < 40000) {
    while (eng_audio_ring_fill() < WAIT) {
      for (int i = 0; i < 1000; i++) in[2 * i] = in[2 * i + 1] = (float)(n_in + i);
      if (eng_audio_ring_push(in, 1000) != 1000) { wrong++; break; }
      n_in += 1000;
    }
    eng_audio_pull(o, 1000);
    for (int i = 0; i < 1000; i++) wrong += o[2 * i] != (float)(n_out + i);
    n_out += 1000;
  }
  printf("  across 2^32 frames: %d of %d wrong, %u times empty\n", wrong, n_out, (unsigned)eng_audio_ring_underruns());
  CHECK(!wrong && !eng_audio_ring_underruns(), "across 2^32 frames: %d frames are wrong", wrong);
  out.nlow = 0x7FFFFFFFu - 3u;
  for (int i = 0; i < 8; i++) { atomic_store(&ring_low, 288); steer(); }
  CHECK(out.nlow == 0x80000004u, "the count of looks went round");
}

int main(int argc, char **argv) {
  int control = argc > 1 && !strcmp(argv[argc - 1], "--control");
  CHECK(eng_audio_ring_init(48000, 4096) == 0 && eng_audio_rate() == 48000, "init");
  uint64_t sum = 0;
  int lo = 1 << 30, hi = 0;
  for (int t = 0; t < 600988; t++) {                         /* 10,000 s of ticks */
    int n = eng_audio_frames_for_tick();
    sum += (uint64_t)n;
    if (n < lo) lo = n;
    if (n > hi) hi = n;
  }
  CHECK(sum == 480000000ull && lo == 798 && hi == 799, "per tick: sum %llu, %d..%d", (unsigned long long)sum, lo, hi);

  float in[2 * 800], out[2 * 801];
  for (int k = 0; k < 800; k++) { in[2 * k] = (float)k; in[2 * k + 1] = (float)-k; }
  CHECK(eng_audio_ring_push(in, 800) == 800 && eng_audio_ring_fill() == 800, "push");
  int want = control ? 801 : 800;
  eng_audio_pull(out, want);
  int bad = 0;
  for (int k = 0; k < 800; k++) bad += out[2 * k] != (float)k || out[2 * k + 1] != (float)-k;
  CHECK(bad == 0 && eng_audio_ring_fill() == 0, "order: %d wrong", bad);
  CHECK(eng_audio_ring_underruns() == 0, "underruns %u", (unsigned)eng_audio_ring_underruns());
  eng_audio_pull(out, 10);
  CHECK(eng_audio_ring_underruns() == (control ? 2u : 1u) && out[0] == 0.0f && out[19] == 0.0f, "zero fill");
  int taken = 0;
  for (int k = 0; k < 6; k++) taken += eng_audio_ring_push(in, 800);
  CHECK(taken == 4096 && eng_audio_ring_fill() == 4096, "capacity cut: %d", taken);
  turns();
  const double at = 600;
  play("the same clock", 60, 0, 0, 0, control);
  play("one pause of 50 ms", 60, 0, 0.05, 0, control);
  play("a pause of 200 ms", 120, 0, 0.2, 0, control);
  play("50 ms every 10 s", 120, 0, 0.05, 10, control);
  play("the device 200 ppm slower", at, -200, 0, 0, control);
  play("the device 200 ppm faster", at, 200, 0, 0, control);

  static float a[2 * 800], b[2 * 4000];
  srand(1);
  eng_audio_ring_init(SECOND, SECOND / 4);
  eng_audio_out_set(1, 100);
  int other = 0;
  for (int t = 0; t < 4; t++) {                              /* no pull: no steering; the game alone, up to full scale */
    for (int i = 0; i < 1600; i++) a[i] = (float)(rand() % 65536 - 32768) / 32768.0f;
    float out2[2 * 800];
    static float last[2 * 16];
    memcpy(out2, a, sizeof out2);
    eng_audio_out(out2, 800, 0);
    eng_audio_pull(b, 800);
    for (int i = 0; i < 32; i++) other += b[i] != last[i];
    for (int i = 32; i < 1600; i++) other += b[i] != a[i - 32];
    memcpy(last, a + 2 * (800 - 16), sizeof last);
  }
  CHECK(other == 0, "the game's own sound: %d samples are others", other);
  int flat = 0, over = 0;
  eng_audio_out_set(!control, 100);
  for (int t = 0; t < 60; t++) {
    for (int i = 0; i < 800; i++) a[2 * i] = a[2 * i + 1] = (float)(0.9 * sin(0.0432 * (t * 800 + i)) + 0.9 * sin(0.0615 * (t * 800 + i)));
    eng_audio_limit(a, 800, 1);
    for (int i = 0; i < 800; i++) { const float v = fabsf(a[2 * i]); over += v > 1.0f; flat += i && v >= 1.0f && fabsf(a[2 * i - 2]) >= 1.0f; }
  }
  printf("  the limiter: %d samples over full scale, %d on flat tops of 48000\n", over, flat);
  CHECK(!over && flat < 48, "the limiter: %d over, %d flat", over, flat);
  printf("%s: %d failure(s)%s\n", fails ? "FAIL" : "PASS", fails, control ? " (control: one frame short, unsteered)" : "");
  return fails ? 1 : 0;
}
