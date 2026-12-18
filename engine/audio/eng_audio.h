/* eng_audio.h - engine audio: song/effect sequencer, data front-end, mixer, PCM clips.
 *
 * The game's sound data (song streams, instrument records, samples, the format's tables) is copied into a sound bank;
 * a sequencer plays it into engine voices that an engine mixer renders as float stereo at the host rate. Commands
 * (eng_audio_song, eng_audio_effect, ...) take effect at the sequencer's next music tick, in order, one per channel
 * per tick (the content's rule).
 *
 * The voice count is a configuration value (eng_audio_config.voices); the 8 of the original content is a default,
 * not an API limit. PCM clips (eng_audio_play_pcm) are separate voices of any length.
 */
#ifndef ENG_AUDIO_H
#define ENG_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct eng_audio_config {
    int host_rate;          /* output sample rate (e.g. 48000) */
    double internal_rate;   /* the sequencer/mixer clock in samples per second (content: 32000) */
    int voices;             /* sequencer/mixer voices (content default 8) */
} eng_audio_config;

/* Lifecycle. eng_audio_init resets everything (bank, sequencer, mixer, clips); returns 0 or -1. */
int  eng_audio_init(const eng_audio_config *cfg);
void eng_audio_shutdown(void);

/* ---- the sound bank ---- */
void eng_audio_stop(void);                              /* before a load: everything falls silent, commands wait for */
void eng_audio_bank_put(uint16_t at, const uint8_t *bytes, size_t len);
void eng_audio_start(void);                             /* the start after it, which reads the tables again */

/* ---- engine commands (applied at the next music tick) ---- */
void eng_audio_song(int n);              /* start song n (0 = stop); the same n again continues */
void eng_audio_pause(void);              /* music voices keyed off each tick, the sequence holds */
void eng_audio_resume(void);             /* continue the current song */
void eng_audio_mode(int mode);           /* channel layout: 0 = 5 music + 3 effect, 1 = 8 music, 2 = 7 + 1 */
void eng_audio_mono(int on);
void eng_audio_fade_out_stop(int speed); /* fade the music out and stop (content values 0..15) */
void eng_audio_fade_volume(int speed);   /* master-volume fade to 0, speed index 0..15 */
void eng_audio_stop_if_mode(int mode);
void eng_audio_effect(int channel, int n);         /* channel 1..3 (the effect ports); n = effect number, 0 = off */
void eng_audio_effect_fade(int channel, int len);  /* fade the effect out over 16*len ticks, then stop */
void eng_audio_effect_bend(int channel, int amount);/* pitch bend of the effect voice by 32*amount */
/* Raw command value on a command channel (0 = music, 1..3 = effects): the content's command numbering. */
void eng_audio_command(int channel, uint8_t value);

/* ---- the game's sound at the original's own times (pace = original). The sound side then starts as at power-on and is
 * spoken to as the original is, through its four ports, each access with its time: cycles of the sound clock (1,024,000 a
 * second since power-on), never decreasing. A write at t is not seen by what reads before t; a read at t sees everything
 * the sound side did up to and including t. The calls above are not used then. ---- */
void    eng_audio_timed(int on);                             /* after eng_audio_init */
void    eng_audio_port_write_at(int port, uint8_t v, uint64_t t);
uint8_t eng_audio_port_read_at(int port, uint64_t t);
void    eng_audio_run_to(uint64_t t);                        /* the samples up to t are made and held for eng_audio_render */
size_t  eng_audio_held(void);                                /* how many of them wait */

/* ---- PCM clips: any length, any rate, mixed after the voices. One with a channel stands in for an effect of the game there:
 * it obeys what the game says to the channel (stop, fade), and only such a one may go round for ever ---- */
typedef struct eng_audio_clip {
    const float *samples;   /* interleaved stereo if channels == 2 */
    size_t frames;          /* sample frames (no size limit) */
    int channels;           /* 1 or 2 */
    double rate;            /* the clip's own rate */
    float gain;
    int channel;            /* 1..3: the effect channel it stands in for; 0: none, it ends by itself */
    double loop_at, loop_end;   /* loop_end > 0: it goes back to loop_at there (samples) */
    const char *name;       /* what a saved state calls it by (eng_audio_clip_finder); NULL: it is not saved */
} eng_audio_clip;
int  eng_audio_play_pcm(const eng_audio_clip *clip);  /* returns a clip id >= 0, or -1 */
int  eng_audio_clip_playing(int id);
void eng_audio_stop_pcm(int id);                      /* id < 0: every clip */
void eng_audio_channel_fade(int channel, double seconds);   /* the clips of that channel die away; 0: at once, without a click */
void eng_audio_clip_finder(int (*find)(const char *name, eng_audio_clip *c));   /* a saved state's clip: its samples again; 0 found */
int eng_audio_foreign(void);                          /* something else than the game's own sound is on: a pack's song or clip */

/* what went wrong and was got over, since eng_audio_init */
typedef struct { unsigned commands_lost, tracks_stopped, clips_missing; } eng_audio_counts;
const eng_audio_counts *eng_audio_count(void);

/* ---- a song of a pack in place of the game's: tracks in the same format, read from their own data, on voices of their
 * own (as many as it has tracks), with the game's instruments and sounds or its own; or a recording of any length.
 * While one is set, the song commands of channel 0 (start, stop, pause, fades) go to it. ---- */
typedef struct eng_audio_sample {
    const int16_t *pcm;         /* mono */
    uint32_t frames, loop_at;
    int loops;
} eng_audio_sample;
typedef struct eng_audio_score {
    const uint8_t *data;        /* 64 KiB: the sequence at `start`, patterns and tracks by their place in it */
    uint16_t start;
    int tracks;                 /* 1..32 */
    uint32_t echo_more;         /* echo for the tracks from 8 on */
    uint16_t instruments;       /* where in the bank its instrument records are; 0: the format's own place */
    const eng_audio_sample *own;/* sounds 64.. */
    int nown;
    const eng_audio_clip *stream;   /* a recording that plays with it (NULL: none) */
    double loop_at, loop_end;   /* its frames; loop_end 0: plays once */
} eng_audio_score;
void eng_audio_score_bank(uint16_t at, const uint8_t *bytes, size_t len);   /* before eng_audio_score_set */
int  eng_audio_score_set(const eng_audio_score *score);  /* NULL: the game's songs again. The data stays the caller's */
unsigned eng_audio_note_step(int key);      /* how fast key (0..71) runs: a sound's tuning is 4096 * 256 * rate / 32000 / this */
int  eng_audio_song_playing(void);          /* the number the running song was started with, 0: none */

/* ---- output ---- */
/* Render frames of interleaved float stereo at the host rate (the clock advances with the output). */
void eng_audio_render(float *out, size_t frames);
/* Render at the internal rate (no host resampling): for tools and tests. */
void eng_audio_render_internal(float *out, size_t frames);

/* ---- saved states: everything that sounds. States of 1.2 are read too (they hold no clips) ---- */
void eng_audio_state_also(void *part, size_t n);         /* a value of the caller's that goes with it; any content is sane */
size_t eng_audio_state_size(void);
void eng_audio_state_save(void *to);
int eng_audio_state_check(const void *from, size_t n);   /* 0 sane, -1 eng_audio_state_why() */
const char *eng_audio_state_why(void);
uint64_t eng_audio_state_time(void);                     /* of the state checked last: when its ports were last spoken to; 0: it does not say (the other pace) */
void eng_audio_state_load(const void *from, size_t n);

#ifdef __cplusplus
}
#endif
#endif
