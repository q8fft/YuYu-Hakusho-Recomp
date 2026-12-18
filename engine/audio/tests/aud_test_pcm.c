/* aud_test_pcm.c - a PCM clip far beyond 64 KiB plays to its end through eng_audio_play_pcm.
 *
 *     aud_test_pcm [--control]
 *
 * The clip is synthetic (a 440 Hz sine, 6.25 s at 32 kHz, stereo float: 1.6 MB; no game data). The engine renders
 * at 48 kHz with no song running. Checks: the output's RMS in every 250-ms window from 0.25 s to 6.0 s is the clip's
 * (within 2 %), its zero crossings give 440 Hz (within 1 %), the clip reports playing until its end, and the output is
 * silent after it. --control plays the clip cut to its first 64 KiB (16-bit mono equivalent, 32768 frames): must FAIL.
 * Exit 0 PASS, 1 FAIL. */
#include "eng_audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int control = argc > 1 && !strcmp(argv[1], "--control");
    const double rate = 32000.0, f0 = 440.0, amp = 0.5;
    const size_t frames = 200000;
    float *pcm = (float *)malloc(sizeof(float) * 2 * frames);
    for (size_t i = 0; i < frames; i++) pcm[2 * i] = pcm[2 * i + 1] = (float)(amp * sin(2 * 3.14159265358979323846 * f0 * (double)i / rate));
    eng_audio_config cfg = { 48000, 32000.0, 8 };
    if (eng_audio_init(&cfg)) { printf("init failed\n"); return 1; }
    eng_audio_clip clip = { .samples = pcm, .frames = control ? 32768 : frames, .channels = 2, .rate = rate, .gain = 1.0f };
    int id = eng_audio_play_pcm(&clip);
    if (id < 0) { printf("play_pcm refused the clip\nFAIL\n"); return 1; }
    const size_t hz = 48000, total = hz * 7;
    float *out = (float *)malloc(sizeof(float) * 2 * total);
    int playing_until = -1;
    for (size_t i = 0; i < total; i += hz / 100) {
        eng_audio_render(out + 2 * i, hz / 100);
        if (eng_audio_clip_playing(id)) playing_until = (int)((i + hz / 100) * 1000 / hz);
    }
    int bad = 0, windows = 0;
    double want = amp / sqrt(2.0);
    for (size_t w = hz / 4; w + hz / 4 <= hz * 6; w += hz / 4) {
        double e = 0;
        long zc = 0;
        for (size_t i = w; i < w + hz / 4; i++) {
            e += out[2 * i] * out[2 * i];
            if ((out[2 * i] >= 0) != (out[2 * i - 2] >= 0)) zc++;
        }
        double rms = sqrt(e / (hz / 4)), freq = zc / 2.0 / 0.25;
        windows++;
        if (fabs(rms - want) > 0.02 * want || fabs(freq - f0) > 0.01 * f0) {
            if (bad < 3) printf("window at %.2f s: rms %.4f (want %.4f), %.1f Hz\n", (double)w / hz, rms, want, freq);
            bad++;
        }
    }
    double tail = 0;
    for (size_t i = (size_t)(6.4 * hz); i < total; i++) tail += fabs(out[2 * i]) + fabs(out[2 * i + 1]);
    int clip_ms = (int)(frames * 1000 / rate);
    printf("clip %zu frames (%zu bytes as float stereo, %d ms); windows %d, off %d; reported playing until %d ms; "
           "tail sum %.6f\n", (size_t)clip.frames, (size_t)clip.frames * 8, clip_ms, windows, bad, playing_until, tail);
    int ok = bad == 0 && tail == 0.0 && playing_until >= clip_ms - 20 && playing_until <= clip_ms + 40;
    printf("%s\n", ok ? "PASS" : "FAIL");
    eng_audio_shutdown();
    free(out);
    free(pcm);
    return ok ? 0 : 1;
}
