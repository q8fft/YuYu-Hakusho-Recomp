/* aud_front.c - engine audio front: lifecycle, the sound bank's loads, engine commands, PCM clips, and the output
 * clock and resampler. */
#include "aud_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct clip {
    eng_audio_clip c;
    double pos, step;
    float level, fall;         /* a fade as the game's: the level goes down evenly, what is heard is its square */
    int active;
    char *name;
} clip;
static int (*clip_find)(const char *name, eng_audio_clip *c);
eng_audio_counts aud_counts;
const eng_audio_counts *eng_audio_count(void) { return &aud_counts; }

static clip *clips;
static int nclips;
static eng_audio_config cfg;
static double ratio, frac;
static float prev_l, prev_r, cur_l, cur_r;
static struct { double step, at; float al, ar, bl, br; } mid;   /* audio_internal_rate other than 32,000: the samples taken at that rate */
uint64_t aud_clock_samp;      /* internal samples rendered */
uint8_t aud_tick_phase;       /* internal samples since the last timer tick (a tick every 64: 2048 cycles) */
static int inited;
static eng_audio_score score;
static int score_on;
static double stream_pos;
enum { SCORE_VOICES = 32 };
static int timed_on;          /* the game's sound runs at the original's times (aud_time.c); a pack's song never does */
static uint64_t spoken;       /* the time of the last access; what content does in between it does then */
static int anew;              /* a state of the other pace was loaded: the next access says what time it is */
static int score_new;         /* the pack's song was made ready for the sound data that is coming */
static void player(int i) { aud_cur = &aud_p[i]; aud_timed = timed_on && !i; }

int eng_audio_init(const eng_audio_config *c)
{
    eng_audio_shutdown();
    cfg = *c;
    timed_on = 0;
    if (cfg.voices <= 0) cfg.voices = 8;
    if (cfg.voices > 32) return -1;
    if (cfg.host_rate <= 0) cfg.host_rate = 48000;
    if (!(cfg.internal_rate >= 1)) cfg.internal_rate = 32000.0;
    if (cfg.internal_rate > 1e6) cfg.internal_rate = 1e6;   /* what is above it cannot differ any more */
    memset(&aud_counts, 0, sizeof aud_counts);
    memset(&mid, 0, sizeof mid);
    mid.step = 32000.0 / cfg.internal_rate;
    memset(aud_bank, 0, sizeof aud_bank);
    memset(aud_bank2, 0, sizeof aud_bank2);
    player(1); aud_seq_init(SCORE_VOICES); aud_mix_init(SCORE_VOICES);
    player(0); aud_seq_init(cfg.voices); aud_mix_init(cfg.voices);
    score_on = 0;
    ratio = cfg.internal_rate / cfg.host_rate;
    frac = 0; prev_l = prev_r = cur_l = cur_r = 0;
    aud_clock_samp = 0;
    aud_tick_phase = 0;
    inited = 1;
    return 0;
}

void eng_audio_shutdown(void)
{
    if (!inited) return;
    player(1); aud_seq_free(); aud_mix_free();
    player(0); aud_seq_free(); aud_mix_free();
    for (int i = 0; i < nclips; i++) free(clips[i].name);
    free(clips); clips = NULL; nclips = 0;
    inited = 0;
}

/* ------------------------------------------------------------------ the sound bank */
void eng_audio_bank_put(uint16_t at, const uint8_t *bytes, size_t len)
{
    for (size_t i = 0; i < len; i++) aud_bank[(uint16_t)(at + i)] = bytes[i];
    aud_code_gen++;
}

void eng_audio_start(void)
{
    if (timed_on) { aud_time_start(spoken); return; }
    aud_seq_restart();
    aud_tick_phase = 0;                        /* the first tick comes one period later */
}

void eng_audio_stop(void)                      /* for a load: what was asked and not yet played is dropped */
{
    for (int i = AUD_PLAYERS - 1; i >= 0; i--) {
        player(i);
        for (int k = 0; k < 4; k++) aud_s.port[k].qn = 0;
        aud_mix_keyoff(0xFFFFFFFFu);
        aud_s.running = 0;
    }
    if (timed_on) aud_seq_stop();
    for (int k = 1; k < 4; k++) eng_audio_channel_fade(k, 0);
}

/* ------------------------------------------------------------------ engine commands */
static int to_score(uint8_t value)             /* a command of the game's on channel 0; 1: it is the pack's song that starts, not its own */
{
    if (!score_on || (value >= 0x83 && value <= 0x85)) return 0;   /* not the game's division of its channels */
    player(1);
    if (aud_s.running) aud_seq_push(0, value);
    player(0);
    return value && value < 0x30;
}
void eng_audio_command(int channel, uint8_t value)
{
    if (!(channel & 3) && to_score(value)) return;
    if (!aud_s.running) return;
    aud_seq_push(channel & 3, value);
    if (timed_on) aud_seq_own(channel);
}
static int port0(uint8_t v)                    /* timed: the same for what the sound program takes from port 0 */
{
    if (v < 0xFE) { if (v) score_new = 0; return to_score(v); }
    if (score_on && !score_new) {              /* it goes into its loader: the old song ends */
        player(1);
        aud_s.port[0].qn = 0; aud_mix_keyoff(0xFFFFFFFFu); aud_s.running = 0;
        player(0);
    }
    for (int k = 1; k < 4; k++) eng_audio_channel_fade(k, 0);
    return 0;
}

/* ------------------------------------------------------------------ a pack's song */
void eng_audio_score_bank(uint16_t at, const uint8_t *bytes, size_t len)
{
    for (size_t i = 0; i < len; i++) aud_bank2[(uint16_t)(at + i)] = bytes[i];
}
int eng_audio_score_set(const eng_audio_score *sc)
{
    if (sc && (sc->tracks < 1 || sc->tracks > SCORE_VOICES || !sc->data)) return -1;
    player(1);
    aud_mix_reset();
    aud_s.running = 0;
    aud_s.song = 0;
    score_on = sc != NULL;
    score_new = 1;
    stream_pos = 0;
    if (sc) {
        score = *sc;
        aud_s.n = sc->tracks;
        aud_s.data = sc->data; aud_s.start = sc->start;
        aud_s.own = sc->own; aud_s.nown = sc->nown;
        aud_s.eon_more = sc->echo_more << 8;
        aud_seq_layout_default(&aud_s.lay);
        if (sc->instruments) aud_s.lay.instr = sc->instruments;
        aud_seq_restart();
        aud_s.mode = 1;
        aud_s.mono = aud_p[0].mono;
    }
    player(0);
    return 0;
}
/* by the pitch table in the memory of pack songs: the game's own is empty until the game has loaded its sound, and packs are read before that */
unsigned eng_audio_note_step(int key) { player(1); const unsigned n = aud_note_step((uint8_t)key); player(0); return n; }
int eng_audio_song_playing(void) { return score_on ? aud_p[1].song : aud_p[0].song; }
static double looped(double pos, double at, double end)
{
    if (pos >= end) pos -= end - at;
    return pos >= end ? at + fmod(pos - at, end - at) : pos;
}
static void stream_mix(float *l, float *r)     /* the recording: as loud as the song, silent while it is held */
{
    const eng_audio_clip *c = score.stream;
    const aud_seq *q = &aud_p[1];
    if (!score_on || !c || !q->running) return;
    if (!q->song) { stream_pos = 0; return; }
    if (q->last0 >= 0x30 && q->last0 != 0xF1) return;
    if (score.loop_end > 0) stream_pos = looped(stream_pos, score.loop_at, score.loop_end);
    const size_t a = (size_t)stream_pos, b = a + 1 < c->frames ? a + 1 : a;
    if (a >= c->frames) return;
    const float f = (float)(stream_pos - (double)a), m = (float)q->mvol / 49152.0f, g = c->gain * m * m;
    const float *x = c->samples;
    const size_t n = (size_t)c->channels, o = n - 1;
    *l += (x[n * a] + (x[n * b] - x[n * a]) * f) * g;
    *r += (x[n * a + o] + (x[n * b + o] - x[n * a + o]) * f) * g;
    stream_pos += c->rate / cfg.host_rate;
}
void eng_audio_song(int n) { aud_seq_push(0, (uint8_t)(n & 0x7F)); }
void eng_audio_pause(void) { aud_seq_push(0, 0x30); }
void eng_audio_resume(void) { aud_seq_push(0, 0xF1); }
void eng_audio_mode(int mode) { aud_seq_push(0, (uint8_t)(mode == 1 ? 0x83 : mode == 2 ? 0x85 : 0x84)); }
void eng_audio_mono(int on) { aud_seq_push(0, on ? 0x81 : 0x82); }
void eng_audio_fade_out_stop(int speed) { aud_seq_push(0, (uint8_t)(0xC0 | (speed & 0x0F))); }
void eng_audio_fade_volume(int speed) { aud_seq_push(0, (uint8_t)(0xA0 | (speed & 0x0F))); }
void eng_audio_stop_if_mode(int mode) { aud_seq_push(0, (uint8_t)(mode == 2 ? 0x91 : mode == 1 ? 0x92 : 0x90)); }
void eng_audio_effect(int channel, int n)
{
    aud_seq_push(channel & 3, 0);
    if (n) aud_seq_push(channel & 3, (uint8_t)(n & 0x3F));
}
void eng_audio_effect_fade(int channel, int len) { aud_seq_push(channel & 3, (uint8_t)(0x70 | (len & 0x0F))); }
void eng_audio_effect_bend(int channel, int amount) { aud_seq_push(channel & 3, (uint8_t)(0x80 | (amount & 0x7F))); }

/* ------------------------------------------------------------------ the original's times */
enum { HELD = 8192 };                          /* samples made and not yet taken: a quarter of a second */
static struct { uint32_t head, n, dry, cut; float lr[2 * HELD]; } held;
static void gen(float *l, float *r);
static void samples_to(uint64_t t)             /* every sample whose registers are all read before t */
{
    while ((aud_clock_samp + 1u) * 32u + 3u <= t) {
        if (held.n == HELD) { held.head = (held.head + 1) % HELD; held.n--; held.cut++; }
        const uint32_t i = (held.head + held.n++) % HELD;
        gen(&held.lr[2 * i], &held.lr[2 * i + 1]);
    }
}
void eng_audio_timed(int on)
{
    timed_on = on;
    player(0);
    aud_clock_samp = 0;
    memset(&held, 0, sizeof held);
    aud_mix_posted(on);
    spoken = 0; anew = 0;
    aud_port0 = port0;
    if (on) aud_time_reset();
}
static void now_is(uint64_t t)
{
    if (!anew) return;
    anew = 0;
    aud_clock_samp = t < 3 ? 0 : (t - 3) / 32u;
    aud_mix_at((uint32_t)aud_clock_samp);
    aud_time_anew(t);
}
void eng_audio_run_to(uint64_t t) { now_is(t); samples_to(t); aud_time_to(t + 1); spoken = t; }
void eng_audio_port_write_at(int port, uint8_t v, uint64_t t)
{
    now_is(t);
    samples_to(t);
    aud_time_to(t);                            /* what reads before t did not see this write */
    aud_time_write(port, v, t);
    spoken = t;
}
uint8_t eng_audio_port_read_at(int port, uint64_t t) { eng_audio_run_to(t); return aud_time_read(port, t); }
size_t eng_audio_held(void) { return held.n; }

/* ------------------------------------------------------------------ PCM clips */
int eng_audio_play_pcm(const eng_audio_clip *c)
{
    if (!c || !c->samples || !c->frames || (c->channels != 1 && c->channels != 2) || c->rate <= 0) return -1;
    if (c->loop_end > 0 && (!(c->loop_at >= 0) || c->loop_end > (double)c->frames || c->loop_end - c->loop_at < 1)) return -1;
    int id = -1;
    for (int i = 0; i < nclips; i++) if (!clips[i].active) { id = i; break; }
    if (id < 0) {
        clip *n = (clip *)realloc(clips, sizeof(clip) * (size_t)(nclips + 1));
        if (!n) return -1;
        clips = n;
        id = nclips++;
        clips[id].name = NULL;
    }
    free(clips[id].name);
    clips[id].name = c->name ? strdup(c->name) : NULL;
    clips[id].c = *c;
    clips[id].c.name = NULL;
    clips[id].level = 1; clips[id].fall = 0;
    clips[id].pos = 0;
    clips[id].step = c->rate / cfg.host_rate;
    clips[id].active = 1;
    return id;
}

int eng_audio_clip_playing(int id) { return id >= 0 && id < nclips && clips[id].active; }
void eng_audio_stop_pcm(int id) { for (int i = 0; i < nclips; i++) if (id < 0 || i == id) clips[i].active = 0; }
void eng_audio_channel_fade(int channel, double seconds)
{
    if (seconds < 0.005) seconds = 0.005;
    const float fall = (float)(1.0 / (seconds * cfg.host_rate));
    for (int i = 0; i < nclips; i++)            /* one fade at a time, as the game's sound program has it; a stop is faster */
        if (clips[i].active && clips[i].c.channel == channel && (!clips[i].fall || seconds <= 0.005) && clips[i].fall < fall) clips[i].fall = fall;
}
void eng_audio_clip_finder(int (*find)(const char *name, eng_audio_clip *c)) { clip_find = find; }
int eng_audio_foreign(void)
{
    if (score_on) return 1;
    for (int i = 0; i < nclips; i++) if (clips[i].active) return 1;
    return 0;
}

static void clip_mix(float *l, float *r)
{
    for (int i = 0; i < nclips; i++) {
        clip *k = &clips[i];
        if (!k->active) continue;
        if (k->c.loop_end > 0) k->pos = looped(k->pos, k->c.loop_at, k->c.loop_end);
        size_t a = (size_t)k->pos;
        if (a >= k->c.frames) { k->active = 0; continue; }
        double f = k->pos - (double)a;
        size_t b = a + 1 < k->c.frames ? a + 1 : a;
        if (k->c.loop_end > 0 && (double)(a + 1) >= k->c.loop_end) b = (size_t)k->c.loop_at;
        float g = k->c.gain * k->level * k->level;
        if (k->fall > 0 && (k->level -= k->fall) <= 0) k->active = 0;
        if (k->c.channels == 1) {
            float s = (float)(k->c.samples[a] + (k->c.samples[b] - k->c.samples[a]) * f) * g;
            *l += s; *r += s;
        } else {
            *l += (float)(k->c.samples[2 * a] + (k->c.samples[2 * b] - k->c.samples[2 * a]) * f) * g;
            *r += (float)(k->c.samples[2 * a + 1] + (k->c.samples[2 * b + 1] - k->c.samples[2 * a + 1]) * f) * g;
        }
        k->pos += k->step;
    }
}

/* ------------------------------------------------------------------ output */
static void gen(float *l, float *r)
{
    const int tick = ++aud_tick_phase >= 64;
    if (tick) {
        aud_tick_phase = 0;
        if (score_on) { player(1); aud_seq_timer_tick(); player(0); }
    }
    aud_clock_samp++;
    if (timed_on) aud_time_to(aud_clock_samp * 32u + 3u);
    else if (tick) aud_seq_timer_tick();
    int32_t a, b;
    aud_mix_sample(&a, &b);
    *l = (float)a / 32768.0f;
    *r = (float)b / 32768.0f;
    if (score_on) {
        player(1); aud_mix_sample(&a, &b); player(0);
        *l += (float)a / 32768.0f;
        *r += (float)b / 32768.0f;
    }
}

void eng_audio_render_internal(float *out, size_t frames)
{
    for (size_t i = 0; i < frames; i++) gen(&out[2 * i], &out[2 * i + 1]);
}

static void next(float *l, float *r)           /* the next sample at audio_internal_rate */
{
    if (timed_on) {                            /* made by the accesses to the ports; when none waits, the last one stands */
        if (!held.n) { held.dry++; return; }
        *l = held.lr[2 * held.head]; *r = held.lr[2 * held.head + 1];
        held.head = (held.head + 1) % HELD; held.n--;
        return;
    }
    if (mid.step == 1.0) { gen(l, r); return; }
    for (mid.at += mid.step; mid.at >= 1.0; mid.at -= 1.0) { mid.al = mid.bl; mid.ar = mid.br; gen(&mid.bl, &mid.br); }
    *l = mid.al + (mid.bl - mid.al) * (float)mid.at;
    *r = mid.ar + (mid.br - mid.ar) * (float)mid.at;
}

void eng_audio_render(float *out, size_t frames)
{
    double step = ratio;
    if (timed_on) {                            /* a frame of the original holds 534 samples and a little more at times: none may pile up */
        enum { REST = 64 };
        step = 534.0 * 600988.0 / 10000.0 / cfg.host_rate;
        double off = ((double)held.n - REST - step * (double)frames) / (64.0 * (double)(frames ? frames : 1));
        step += off > 0.003 ? 0.003 : off < -0.003 ? -0.003 : off;
    }
    for (size_t i = 0; i < frames; i++) {
        frac += step;
        while (frac >= 1.0) {
            prev_l = cur_l; prev_r = cur_r;
            next(&cur_l, &cur_r);
            frac -= 1.0;
        }
        float l = prev_l + (cur_l - prev_l) * (float)frac;
        float r = prev_r + (cur_r - prev_r) * (float)frac;
        clip_mix(&l, &r);
        stream_mix(&l, &r);
        out[2 * i] = l;
        out[2 * i + 1] = r;
    }
}

/* ------------------------------------------------------------------ saved states
 * "SND2", the sizes of the fixed part and of the times (0: made without pace = original), both, the number of clips, the clips with
 * their names. One made in the other pace goes on: the times are dropped, or begin at the next access to the ports. Before it (1.2): a part of it,
 * without a word in front. A state from a file is put in place of the one that is, looked at there, and the old one put back: so every
 * check sees the values as they will be used, and nothing is changed by a state that is refused. */
enum { WORD = 0x32444E53, ALSO = 4 };
typedef struct { double pos, step, loop_at, loop_end; float gain, level, fall; int32_t channel; uint32_t name; } ClipRec;
static struct { void *p; size_t n; } also[ALSO];
static int nalso;
void eng_audio_state_also(void *part, size_t n)
{
    for (int i = 0; i < nalso; i++) if (also[i].p == part) return;
    if (nalso < ALSO) { also[nalso].p = part; also[nalso++].n = n; }
}

static uint8_t *st_at;
static size_t st_n;
static void st_count(void *p, size_t n) { (void)p; st_n += n; }
static void st_put(void *p, size_t n) { memcpy(st_at, p, n); st_at += n; }
static void st_get(void *p, size_t n) { memcpy(p, st_at, n); st_at += n; }
static void st_player(int i, aud_io io, int old)
{
    player(i);
    const aud_seq was = aud_s;                 /* what points into memory stays, and is not written; the contents move */
    aud_s.ch = NULL; aud_s.vo = NULL; aud_s.bank = NULL; aud_s.data = NULL; aud_s.own = NULL; aud_s.nown = 0;
    io(&aud_s, sizeof aud_s);
    aud_s.ch = was.ch; aud_s.vo = was.vo; aud_s.bank = was.bank; aud_s.data = was.data; aud_s.own = was.own; aud_s.nown = was.nown;
    io(aud_s.ch, sizeof(aud_chan) * (size_t)(i ? SCORE_VOICES : cfg.voices));
    io(aud_s.vo, sizeof(aud_vout) * (size_t)(i ? SCORE_VOICES : cfg.voices));
    io(i ? aud_bank2 : aud_bank, sizeof aud_bank);
    if (old) aud_mix_state_12(io); else aud_mix_state(io);
}
static void st_walk(aud_io io, int old)
{
    st_player(1, io, old);
    st_player(0, io, old);
    io(&stream_pos, sizeof stream_pos);
    io(&frac, sizeof frac); io(&prev_l, sizeof prev_l); io(&prev_r, sizeof prev_r);
    io(&cur_l, sizeof cur_l); io(&cur_r, sizeof cur_r);
    uint32_t low = (uint32_t)aud_clock_samp;   /* 1.2 kept 32 bits of it, and used it for nothing */
    if (old) { io(&low, sizeof low); if (io == st_get) aud_clock_samp = low; }
    else io(&aud_clock_samp, sizeof aud_clock_samp);
    io(&aud_tick_phase, sizeof aud_tick_phase);
    if (old) return;
    io(&mid, sizeof mid);
    for (int i = 0; i < nalso; i++) io(also[i].p, also[i].n);
}
static void st_times(aud_io io)                /* behind it, when the sound runs at the original's times */
{
    io(&held, sizeof held); io(&spoken, sizeof spoken); io(&score_new, sizeof score_new); io(&anew, sizeof anew);
    aud_seq_time_state(io); aud_time_state(io);
}
static size_t fixed_size(int old) { st_n = 0; st_walk(st_count, old); return st_n; }
static size_t times_size(void) { st_n = 0; st_times(st_count); return st_n; }
static int saved(const clip *k) { return k->active && k->name; }
size_t eng_audio_state_size(void)
{
    if (!inited) return 0;
    size_t n = 16 + fixed_size(0) + (timed_on ? times_size() : 0);
    for (int i = 0; i < nclips; i++) if (saved(&clips[i])) n += sizeof(ClipRec) + strlen(clips[i].name);
    return n;
}
static void times_get(const uint8_t *from) { st_at = (uint8_t *)(uintptr_t)from; st_times(st_get); aud_time_settle(); }
static void fixed_get(const uint8_t *from, int old)
{
    st_at = (uint8_t *)(uintptr_t)from;
    st_walk(st_get, old);
    if (old) for (int i = 1; i >= 0; i--) { player(i); aud_mix_from_12(); }
    aud_code_gen++;                            /* the uploaded program may be another one */
    mid.step = 32000.0 / cfg.internal_rate;    /* as it is set now, not as it was then */
}
void eng_audio_state_save(void *to)
{
    if (!inited) return;
    const uint32_t word = WORD, n = (uint32_t)fixed_size(0), tn = timed_on ? (uint32_t)times_size() : 0;
    uint32_t count = 0;
    uint8_t *p = (uint8_t *)to;
    memcpy(p, &word, 4); memcpy(p + 4, &n, 4); memcpy(p + 8, &tn, 4);
    st_at = p + 12;
    st_walk(st_put, 0);
    if (tn) st_times(st_put);
    p += 12 + n + tn;
    for (int i = 0; i < nclips; i++) count += (uint32_t)saved(&clips[i]);
    memcpy(p, &count, 4); p += 4;
    for (int i = 0; i < nclips; i++) {
        const clip *k = &clips[i];
        if (!saved(k)) continue;
        ClipRec r;
        memset(&r, 0, sizeof r);
        r.pos = k->pos; r.step = k->step; r.loop_at = k->c.loop_at; r.loop_end = k->c.loop_end;
        r.gain = k->c.gain; r.level = k->level; r.fall = k->fall; r.channel = k->c.channel; r.name = (uint32_t)strlen(k->name);
        memcpy(p, &r, sizeof r); memcpy(p + sizeof r, k->name, r.name);
        p += sizeof r + r.name;
    }
}

static const char *st_why = "";
const char *eng_audio_state_why(void) { return st_why; }
static uint64_t st_time;
uint64_t eng_audio_state_time(void) { return st_time; }
static int no(const char *why) { st_why = why; return -1; }
static int near_one(float x) { return x >= -4.0f && x <= 4.0f; }
static const char *odd(int old, int times)                /* what stands in memory now: NULL, or what cannot be */
{
    const char *w = NULL;
    for (int i = 1; i >= 0 && !w; i--) { player(i); w = aud_seq_odd(i ? SCORE_VOICES : cfg.voices); if (!w) w = aud_mix_odd(); }
    player(0);
    if (w) return w;
    if (!(stream_pos >= 0 && stream_pos < 1e15)) return "the recording's place is none";
    if (!(frac >= 0 && frac < 1) || !near_one(prev_l) || !near_one(prev_r) || !near_one(cur_l) || !near_one(cur_r)) return "the last samples are none";
    if (aud_tick_phase > 63) return "the sound's clock is out of range";
    if (old) return NULL;
    if (!(mid.at >= 0 && mid.at < 1) || !near_one(mid.al) || !near_one(mid.ar) || !near_one(mid.bl) || !near_one(mid.br)) return "the last samples are none";
    if (aud_mix_is_posted() != times) return "the mark of its pace is wrong";
    if (times) {
        if (held.head >= HELD || held.n > HELD) return "the samples that wait are out of range";
        for (uint32_t i = 0; i < 2 * HELD; i++) if (!near_one(held.lr[i])) return "the samples that wait are none";
        if (aud_clock_samp >> 56) return "the sound's clock is out of range";
        const uint64_t now = aud_clock_samp * 32u;
        if (anew) return NULL;
        if (spoken > now + 2000000u || spoken + 2000000u < now) return "the last access has another time";
        return aud_time_odd(now);
    }
    return NULL;
}
static int clips_in(const uint8_t *p, size_t n, int make)   /* the clips behind the fixed part: looked at, or made */
{
    uint32_t count;
    if (n < 4) return -1;
    memcpy(&count, p, 4);
    p += 4; n -= 4;
    for (uint32_t i = 0; i < count; i++) {
        ClipRec r;
        if (n < sizeof r) return -1;
        memcpy(&r, p, sizeof r);
        p += sizeof r; n -= sizeof r;
        if (!r.name || r.name > n || memchr(p, 0, r.name)) return -1;
        if (!(r.pos >= 0 && r.pos < 1e15) || !(r.step > 0 && r.step < 1e9) || !(r.gain >= -1e6f && r.gain <= 1e6f) || !(r.level >= 0 && r.level <= 1) ||
            !(r.fall >= 0 && r.fall <= 1) || r.channel < 0 || r.channel > 3 || !(r.loop_at >= 0 && r.loop_at < 1e15) || !(r.loop_end >= 0 && r.loop_end < 1e15)) return -1;
        if (make) {
            char *name = (char *)malloc((size_t)r.name + 1);
            eng_audio_clip c;
            memset(&c, 0, sizeof c);
            if (name) { memcpy(name, p, r.name); name[r.name] = 0; }
            int id = -1;
            if (name && clip_find && clip_find(name, &c) == 0) {
                c.gain = r.gain; c.channel = r.channel; c.loop_at = r.loop_at; c.loop_end = r.loop_end; c.name = name;
                id = eng_audio_play_pcm(&c);
            }
            free(name);
            if (id < 0) aud_counts.clips_missing++;   /* its pack is not loaded now, or the file is another one */
            else { clips[id].pos = r.pos; clips[id].step = r.step; clips[id].level = r.level; clips[id].fall = r.fall; }
        }
        p += r.name; n -= r.name;
    }
    return n ? -1 : 0;
}
static int is_new(const uint8_t *p, size_t n) { uint32_t w; if (n < 8) return 0; memcpy(&w, p, 4); return w == WORD; }
int eng_audio_state_check(const void *from, size_t n)
{
    const uint8_t *p = (const uint8_t *)from;
    st_time = 0;
    if (!inited) return 0;
    const size_t have = fixed_size(0), old = fixed_size(1), times = times_size();
    const int is_old = !is_new(p, n);
    uint32_t fixed, tn = 0;
    if (!is_old) {
        if (n < 12) return no("it is cut off");
        memcpy(&fixed, p + 4, 4); memcpy(&tn, p + 8, 4);
        if (fixed != have || (tn && tn != times)) return no("it has another size");
        if (n < 12 + have + tn + 4) return no("it is cut off");
        if (clips_in(p + 12 + have + tn, n - 12 - have - tn, 0)) return no("a pack's sound in it makes no sense");
    } else if (n != old) return no("it has another size");
    uint8_t *was = (uint8_t *)malloc(have + times);
    if (!was) return no("there is no memory to look at it");
    st_at = was;
    st_walk(st_put, 0); st_times(st_put);
    fixed_get(is_old ? p : p + 12, is_old);
    if (tn) times_get(p + 12 + have);
    const char *w = odd(is_old, tn != 0);
    if (tn && !anew) st_time = spoken;
    fixed_get(was, 0); times_get(was + have);
    free(was);
    player(0);
    return w ? no(w) : 0;
}
void eng_audio_state_load(const void *from, size_t n)
{
    const uint8_t *p = (const uint8_t *)from;
    if (!inited || !n) return;
    const int is_old = !is_new(p, n);
    const size_t have = fixed_size(0);
    uint32_t tn = 0;
    for (int i = 0; i < nclips; i++) clips[i].active = 0;
    fixed_get(is_old ? p : p + 12, is_old);
    if (!is_old) memcpy(&tn, p + 8, 4);
    if (tn) times_get(p + 12 + have);
    player(0);
    if (tn && !timed_on) { aud_mix_to_plain(); aud_time_to_plain(); }
    if (!tn && timed_on) {
        memset(&held, 0, sizeof held);
        spoken = 0; score_new = 0; anew = 1;
        aud_mix_to_posted(); aud_time_from_plain();
    }
    if (!is_old) clips_in(p + 12 + have + tn, n - 12 - have - tn, 1);
}
