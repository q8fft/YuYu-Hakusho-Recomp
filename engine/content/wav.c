/* wav.c - wav.h. Holds no game data. */
#include "wav.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad(char *err, size_t errn, const char *path, int line, const char *msg) {
  (void)line;
  snprintf(err, errn, "%s: %s", path, msg);
  return -1;
}
static uint32_t le(const uint8_t *p, int n) {
  uint32_t v = 0;
  while (n--) v = v << 8 | p[n];
  return v;
}
void wav_free(Wav *c) { free(c->pcm); memset(c, 0, sizeof *c); }
/* a part's length is the file's word: what it says beyond the file's end is not there. Of the samples, what there is is played (a sound
 * that was still being written has no true length; `said` keeps what it claimed); any other part that does not end makes the file a damaged one */
static int wav_read(const char *path, Wav *c, int samples, char *err, size_t errn) {
  memset(c, 0, sizeof *c);
  FILE *f = file_open(path, "rb");
  if (!f) return bad(err, errn, path, 0, "cannot open the sound");
  uint8_t h[16];
  int rc = 0, fmt = 0;
  _fseeki64(f, 0, SEEK_END);
  const int64_t size = _ftelli64(f);
  int64_t at = 12;
  _fseeki64(f, 0, SEEK_SET);
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) rc = bad(err, errn, path, 0, "not a WAVE file");
  while (!rc && !c->frames && !_fseeki64(f, at, SEEK_SET) && fread(h, 1, 8, f) == 8) {
    const int64_t n = le(h + 4, 4), left = size - at - 8;
    const int data = !memcmp(h, "data", 4);
    if (n > left && !data) { rc = bad(err, errn, path, 0, "the sound file is damaged: a part of it is longer than the file"); break; }
    at += 8 + n + (n & 1);
    if (!memcmp(h, "fmt ", 4) && n >= 16) {
      if (fread(h, 1, 16, f) != 16) break;
      if (!le(h + 4, 4)) { rc = bad(err, errn, path, 0, "the sound says it has 0 samples a second"); break; }
      if (le(h, 2) != 1 || le(h + 14, 2) != 16 || le(h + 2, 2) < 1 || le(h + 2, 2) > 2) {
        rc = bad(err, errn, path, 0, "the sound must be 16-bit PCM, 1 or 2 channels");
        break;
      }
      c->channels = (int)le(h + 2, 2);
      c->rate = (double)le(h + 4, 4);
      fmt = 1;
    } else if (data && fmt) {
      size_t ns = (size_t)(n < left ? n : left) / 2;
      if (samples) {
        uint8_t *raw = malloc(ns * 2 + 1);
        c->pcm = malloc((ns + 1) * sizeof *c->pcm);
        if (!raw || !c->pcm) { free(raw); rc = bad(err, errn, path, 0, "out of memory"); break; }
        ns = fread(raw, 2, ns, f);
        for (size_t i = 0; i < ns; i++) c->pcm[i] = (float)(int16_t)le(raw + 2 * i, 2) / 32768.0f;
        free(raw);
      }
      c->frames = ns / (size_t)c->channels;
      if (n > left) c->said = (uint64_t)n / 2 / (uint64_t)c->channels;
      break;
    }
  }
  fclose(f);
  if (!rc && !c->frames) rc = bad(err, errn, path, 0, "the sound file holds no samples");
  if (rc) wav_free(c);
  return rc;
}
int wav_load(const char *path, Wav *c, char *err, size_t errn) { return wav_read(path, c, 1, err, errn); }
int wav_check(const char *path, Wav *c, char *err, size_t errn) { return wav_read(path, c, 0, err, errn); }
