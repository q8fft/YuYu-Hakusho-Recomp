/* aud_test_voices.c - beyond the hardware: more than 8 voices sound at once (the console mixes 8).
 *
 *     aud_test_voices [--control]
 *
 * Twelve synthetic PCM sines (300, 400, ... 1400 Hz, 2 s at 32 kHz; no game data) start together. Over 0.5-1.5 s of
 * the 48 kHz output, each frequency's Goertzel amplitude must be the clip's (within 10 %). --control starts only the
 * first 8, as an 8-voice mixer would: the check must FAIL. Exit 0 PASS, 1 FAIL. */
#include "eng_audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NV 12

static double goertzel(const float *x, size_t n, size_t stride, double f, double rate)
{
    double w = 2 * 3.14159265358979323846 * f / rate, c = 2 * cos(w), s1 = 0, s2 = 0;
    for (size_t i = 0; i < n; i++) { double s = x[i * stride] + c * s1 - s2; s2 = s1; s1 = s; }
    return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) * 2 / (double)n;   /* the sine's amplitude */
}

int main(int argc, char **argv)
{
    int control = argc > 1 && !strcmp(argv[1], "--control");
    const double rate = 32000.0, amp = 0.05;
    const size_t frames = 64000;
    eng_audio_config cfg = { 48000, 32000.0, 8 };
    if (eng_audio_init(&cfg)) { printf("init failed\nFAIL\n"); return 1; }
    float *pcm[NV];
    int started = 0;
    for (int v = 0; v < NV; v++) {
        double f = 300.0 + 100.0 * v;
        pcm[v] = (float *)malloc(sizeof(float) * 2 * frames);
        for (size_t i = 0; i < frames; i++)
            pcm[v][2 * i] = pcm[v][2 * i + 1] = (float)(amp * sin(2 * 3.14159265358979323846 * f * (double)i / rate));
        if (control && v >= 8) continue;
        eng_audio_clip clip = { .samples = pcm[v], .frames = frames, .channels = 2, .rate = rate, .gain = 1.0f };
        if (eng_audio_play_pcm(&clip) >= 0) started++;
    }
    const size_t hz = 48000, total = hz * 2;
    float *out = (float *)malloc(sizeof(float) * 2 * total);
    for (size_t i = 0; i < total; i += hz / 100) eng_audio_render(out + 2 * i, hz / 100);
    int heard = 0;
    for (int v = 0; v < NV; v++) {
        double a = goertzel(out + 2 * (hz / 2), hz, 2, 300.0 + 100.0 * v, (double)hz);
        int ok = fabs(a - amp) <= 0.1 * amp;
        heard += ok;
        if (!ok) printf("%4.0f Hz: amplitude %.4f (want %.4f)\n", 300.0 + 100.0 * v, a, amp);
    }
    printf("voices started %d, heard at full level %d of %d\n", started, heard, NV);
    int pass = heard == NV;
    printf("%s\n", pass ? "PASS" : "FAIL");
    eng_audio_shutdown();
    for (int v = 0; v < NV; v++) free(pcm[v]);
    free(out);
    return pass ? 0 : 1;
}
