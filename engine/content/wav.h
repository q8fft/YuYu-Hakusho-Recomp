/* wav.h - sound files of content: RIFF WAVE, 16-bit samples, 1 or 2 channels, any rate and length. Holds no game data. */
#ifndef YYH_WAV_H
#define YYH_WAV_H
#include <stddef.h>
#include <stdint.h>
typedef struct Wav { float *pcm; size_t frames; int channels; double rate; uint64_t said; } Wav;   /* said: the frames its header claims, when more than it holds */
int wav_load(const char *path, Wav *c, char *err, size_t errn);    /* 0 ok, -1 with a sentence in err */
int wav_check(const char *path, Wav *c, char *err, size_t errn);      /* the same answer from its header, without reading the sound: frames, channels, rate, said */
void wav_free(Wav *c);
#endif
