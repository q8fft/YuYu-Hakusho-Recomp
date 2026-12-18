/* aud_seq.c - the engine's song and effect sequencer.
 *
 * A C rendering of the game's sound driver as it was worked out from the original (music and effects), with the parts
 * of the driver that an earlier model left out: the command channels (song start,
 * pause, continue, modes, mono, fades, effect start with its 2-tick delay, effect fades and bends), the song init,
 * song end, echo set-up and fades, fast-forward, the 500 Hz timer with its effect and music clocks, and the
 * between-tick interpolation of vibrato, tremolo, pan fades and slides.
 *
 * State is named (aud_internal.h); comments give the original driver's routine. The song/effect streams and the
 * format's tables are read from the sound bank, where the game's own uploads put them. */
#include "aud_internal.h"

#include <stdlib.h>
#include <string.h>

uint8_t aud_bank[0x10000], aud_bank2[0x10000];
aud_seq aud_p[AUD_PLAYERS], *aud_cur = aud_p;

/* ------------------------------------------------------------------ the times of the original's sound program (aud_time.c)
 * AUD_RUN, AUD_TAKEN and OUT do nothing unless the sound side runs at the original's own times (aud_timed). */
/* the cost of an address pair, kept per code generation */
static uint32_t cost_at(unsigned from, unsigned to)
{
    static struct { uint16_t f, t; uint32_t g, c; } memo[256];
    unsigned h = (from * 7u + to * 13u) & 255u;
    if (memo[h].g != aud_code_gen || memo[h].f != (uint16_t)from || memo[h].t != (uint16_t)to) {
        memo[h].f = (uint16_t)from; memo[h].t = (uint16_t)to; memo[h].g = aud_code_gen;
        memo[h].c = aud_cost((uint16_t)from, (uint16_t)to);
    }
    return memo[h].c;
}
static void run_at(unsigned from, unsigned to) { if (aud_timed) aud_t += cost_at(from, to); }   /* AUD_RUN for a range that depends on the channel or the port */
/* the program writes v to the chip's register: the time stands at `from`, the write is the last cycle of the instruction at `at` */
static void OUT(unsigned from, unsigned at, unsigned reg, uint8_t v)
{
    if (aud_timed) aud_mix_post((uint8_t)reg, v, aud_t + cost_at(from, at) + aud_op_cycles(aud_bank[at]) - 1u);
}
#define CALL_0B78(reg, v) do { OUT(0x0B78, 0x0B7B, reg, v); AUD_RUN(0x0B78, 0x0B7F); } while (0)
#define CALL_0B70(reg, v) do { OUT(0x0B70, 0x0B7B, reg, v); AUD_RUN(0x0B70, 0x0B7F); } while (0)

#define S aud_s
static inline uint8_t B(unsigned a) { return S.bank[a & 0xFFFF]; }
static inline uint8_t D(unsigned a) { return S.data[a & 0xFFFF]; }
static inline uint16_t DW(unsigned a) { return (uint16_t)(D(a) | D(a + 1) << 8); }
static inline uint16_t BW(unsigned a) { return (uint16_t)(B(a) | B(a + 1) << 8); }
static inline uint8_t u8(int v) { return (uint8_t)v; }
static inline uint8_t hi(uint16_t w) { return (uint8_t)(w >> 8); }

void aud_seq_layout_default(aud_layout *l)
{
    /* The content's layout, as worked out from the original. Addresses only. */
    l->pcounts = 0x15CD; l->pitch = 0x191B; l->pan = 0x18CA; l->fir = 0x18DF; l->fade = 0x0CD8;
    l->instr = 0x1E00; l->header = 0x1F80; l->songs = 0xD7F2;
    l->fx_start[0] = 0xD404; l->fx_start[1] = 0xD504; l->fx_start[2] = 0xD604;
    l->fx_chain[0] = 0xD484; l->fx_chain[1] = 0xD584; l->fx_chain[2] = 0xD684;
    l->dir_page = 0x1C;
}

void aud_seq_init(int voices)
{
    aud_seq_free();
    memset(&S, 0, sizeof S);
    S.n = voices;
    S.bank = S.data = aud_cur == aud_p ? aud_bank : aud_bank2;
    S.ch = (aud_chan *)calloc((size_t)voices, sizeof(aud_chan));
    S.vo = (aud_vout *)calloc((size_t)voices, sizeof(aud_vout));
    aud_seq_layout_default(&S.lay);
}

void aud_seq_free(void)
{
    free(S.ch);
    free(S.vo);
    S.ch = NULL;
    S.vo = NULL;
}

/* ------------------------------------------------------------------ helpers */
int aud_seq_channels(void)
{
    int n = S.mode == 0 ? 5 : S.mode == 2 ? 7 : S.n;
    return n < S.n ? n : S.n;
}

int aud_seq_is_effect(int c)
{
    return (S.mode == 0 && c >= 5 && c <= 7) || (S.mode == 2 && c == 7);
}

static uint32_t music_mask(void) { return S.mode == 1 ? (S.n >= 32 ? 0xFFFFFFFFu : (1u << S.n) - 1u) : S.mode == 2 ? 0x7F : 0x1F; }

/* The costs below follow the driver's code for the path the C code takes: each routine charges its own body up to
 * and including its return; the caller charges the call (or the jump / branch that reaches it). Where the C code merges or
 * reorders the driver's steps, the driver's steps are charged in the driver's order. The driver writes the voice
 * registers through $0B70 (a mute check on $1A, never set by the content) or $0B78 directly. */
static uint8_t rd_tail(int c)                  /* $133F-$1346: advance the channel's read pointer; the byte read goes to Y */
{
    aud_chan *h = &S.ch[c];
    uint8_t b = D(h->ptr);
    h->ptr = (uint16_t)(h->ptr + 1);
    AUD_RUN(0x133F, 0x1343);
    if (h->ptr & 0xFF) AUD_TAKEN();
    else AUD_RUN(0x1343, 0x1345);
    AUD_RUN(0x1345, 0x1347);
    return b;
}

static uint8_t rd(int c)                       /* $133D */
{
    AUD_RUN(0x133D, 0x133F);
    return rd_tail(c);
}

static void set_vol(int c, int side, uint8_t v)
{
    if (side == 0) { S.vo[c].vol_l = (int8_t)v; S.vo[c].written |= 1; }
    else { S.vo[c].vol_r = (int8_t)v; S.vo[c].written |= 2; }
}

static void set_pitch(int c, uint32_t p)
{
    S.vo[c].pitch = (uint16_t)p;
    S.vo[c].pitch_more = (uint8_t)(p >> 16);
    S.vo[c].written |= 4 | 8;
}

static void sign_tail(int neg)                 /* $15E5-$15EE: YA = 0 - YA */
{
    AUD_RUN(0x15E5, 0x15E8);
    if (neg) AUD_RUN(0x15E8, 0x15EF);
    else { AUD_TAKEN(); AUD_RUN(0x15EE, 0x15EF); }
}

static uint16_t sdiv(uint8_t diff, int borrow, uint8_t n)   /* $15D3: signed 8.8 step = diff / n */
{
    AUD_RUN(0x15D3, 0x15D8);
    if (borrow) AUD_RUN(0x15D8, 0x15DB);
    else AUD_TAKEN();
    AUD_RUN(0x15DB, 0x15E5);
    sign_tail(borrow);
    unsigned a = diff;
    if (borrow) a = (uint8_t)(0u - a);
    if (n == 0) return (uint16_t)(borrow ? 0x0001 : 0xFFFF);  /* division by zero: not in the content */
    unsigned q1 = a / n, r1 = a % n, q2 = (r1 * 256u) / n;
    uint16_t v = (uint16_t)(q1 << 8 | (q2 & 0xFF));
    if (borrow) v = (uint16_t)(0u - v);
    return v;
}

static uint16_t sub_step(int target, int cur, uint8_t n)
{
    int d = target - cur;
    return sdiv(u8(d), d < 0, n);
}

/* ------------------------------------------------------------------ instrument, pitch, volume */
static void instr(int c, uint8_t a)            /* $1347 */
{
    aud_chan *h = &S.ch[c];
    uint32_t bit = 1u << c;
    h->instr = a;
    AUD_RUN(0x1347, 0x134D);
    if (a & 0x80) { AUD_RUN(0x134D, 0x1353); a = u8(a - 0xCA + S.percbase); }
    else AUD_TAKEN();
    AUD_RUN(0x1353, 0x1365);                    /* the record's address */
    AUD_RUN(0x1365, 0x1372);                    /* the register */
    unsigned rec = (S.lay.instr + 6u * a) & 0xFFFF;
    uint8_t b0 = B(rec);
    if (b0 & 0x80) {
        AUD_RUN(0x1372, 0x1380);                /* noise: FLG, $49 */
        OUT(0x1387, 0x138A, 16u * (unsigned)c + 4u, 0);
        AUD_RUN(0x1387, 0x1393); AUD_TAKEN();   /* register 4 = 0 */
        for (int i = 1; i < 4; i++) { OUT(0x1385, 0x138A, 16u * (unsigned)c + 4u + (unsigned)i, B(rec + (unsigned)i)); AUD_RUN(0x1385, 0x1393); if (i < 3) AUD_TAKEN(); }
        S.flg = (uint8_t)((S.flg & 0x20) | (b0 & 0x1F));
        S.non |= bit;
        S.vo[c].srcn = 0;
    } else {
        AUD_TAKEN(); AUD_RUN(0x1380, 0x1385);
        for (int i = 0; i < 4; i++) { OUT(0x1385, 0x138A, 16u * (unsigned)c + 4u + (unsigned)i, B(rec + (unsigned)i)); AUD_RUN(0x1385, 0x1393); if (i < 3) AUD_TAKEN(); }   /* registers 4-7 */
        S.non &= ~bit;
        S.vo[c].srcn = b0;
    }
    AUD_RUN(0x1393, 0x13A0);                    /* the tuning */
    S.vo[c].adsr1 = B(rec + 1);
    S.vo[c].adsr2 = B(rec + 2);
    S.vo[c].gain = B(rec + 3);
    S.vo[c].written |= 16 | 32 | 64 | 128;
    h->tune = (uint16_t)(B(rec + 4) << 8 | B(rec + 5));
}

static unsigned note_step(uint16_t word)      /* $0AED-$0B7E before the tuning */
{
    unsigned v = word, note = v >> 8;
    AUD_RUN(0x0AED, 0x0AF6);
    if (note >= 0x34) { AUD_TAKEN(); AUD_RUN(0x0AFF, 0x0B03); v = (v + (note - 0x34)) & 0xFFFF; }
    else {
        AUD_RUN(0x0AF6, 0x0AFD);
        if (note < 0x13) {
            AUD_RUN(0x0AFD, 0x0B03);
            v = (v + (0xFF00u | u8(2 * ((int)note - 0x13)))) & 0xFFFF;
        } else AUD_TAKEN();
    }
    note = v >> 8;
    unsigned frac = v & 0xFF;
    unsigned t2 = u8(note << 1), octave = t2 / 24, rem = t2 % 24;
    unsigned base = BW(S.lay.pitch + rem), nxt = BW(S.lay.pitch + rem + 2);
    unsigned diff = (nxt - base) & 0xFFFF;
    unsigned val = (base + (((diff & 0xFF) * frac) >> 8)) & 0xFFFF;
    val = (val << 1) & 0xFFFF;
    AUD_RUN(0x0B03, 0x0B32);                    /* the octave and the interpolated base */
    while (octave != 6) {
        AUD_RUN(0x0B36, 0x0B3A); AUD_TAKEN();
        AUD_RUN(0x0B32, 0x0B36);
        val >>= 1; octave = u8((int)octave + 1);
    }
    AUD_RUN(0x0B36, 0x0B3A);
    return val;
}
unsigned aud_note_step(uint8_t note) { return note_step((uint16_t)(note << 8)); }

static void pitch(int c, uint16_t word)        /* $0AED-$0B7E (up to its return) */
{
    unsigned p = (note_step(word) * (unsigned)S.ch[c].tune) >> 8;
    AUD_RUN(0x0B3A, 0x0B6D); CALL_0B70(16u * (unsigned)c + 2u, (uint8_t)p);   /* times the tuning; $0B70 writes the pitch's low byte */
    AUD_RUN(0x0B6D, 0x0B70); CALL_0B70(16u * (unsigned)c + 3u, (uint8_t)(p >> 8));   /* $0B70 writes the pitch's high byte, then returns */
    set_pitch(c, p);
}

static void volume(int c, uint8_t a)           /* $18B8-$18C9 (up to its return) */
{
    aud_chan *h = &S.ch[c];
    AUD_RUN(0x18B8, 0x18CA);
    unsigned y = (a * (unsigned)hi(S.mvol)) >> 8;
    y = (y * h->vel) >> 8;
    y = (y * hi(h->vol)) >> 8;
    h->vout = (uint8_t)((y * y) >> 8);
}

static void write_vol_pan(int c, uint16_t pan) /* $16F4-$1731 (up to its return) */
{
    aud_chan *h = &S.ch[c];
    AUD_RUN(0x16F4, 0x16F9);
    for (int side = 0; side < 2; side++) {
        unsigned pi = pan >> 8, pf = pan & 0xFF;
        unsigned lo = B(S.lay.pan + pi), hv = B(S.lay.pan + pi + 1);
        unsigned lvl = u8((int)((u8((int)hv - (int)lo) * pf) >> 8) + (int)lo);
        unsigned v = (lvl * h->vout) >> 8;
        int neg = (h->pan_flags >> (7 - side)) & 1;
        AUD_RUN(0x16F9, 0x1718);                /* the level from the pan curve; times $0321; the flags */
        if (side == 0) AUD_TAKEN(); else AUD_RUN(0x1718, 0x1719);
        AUD_RUN(0x1719, 0x171C);
        if (neg) AUD_RUN(0x171C, 0x171F); else AUD_TAKEN();
        if (neg) v = (uint8_t)(0u - v);
        AUD_RUN(0x171F, 0x1724); CALL_0B70(16u * (unsigned)c + (unsigned)side, (uint8_t)v);
        AUD_RUN(0x1724, 0x1731);                /* the other side: $14.00 - pan */
        if (side == 0) AUD_TAKEN();
        set_vol(c, side, (uint8_t)v);
        pan = (uint16_t)(0x1400 - pan);
    }
    AUD_RUN(0x1731, 0x1732);
}

static void slide_to(int c, uint8_t a)         /* $15B0-$15C7 (up to its return) */
{
    aud_chan *h = &S.ch[c];
    a &= 0x7F;
    AUD_RUN(0x15B0, 0x15C0);                    /* X = $A0+X */
    h->slide_target = a;
    h->slide_step = sub_step(a, hi(h->note), h->slide_n);
    AUD_RUN(0x15C0, 0x15C8);                    /* the step to $0370/$0371 */
}

static void play(int c, uint8_t b)             /* $0A83 (up to its return) */
{
    aud_chan *h = &S.ch[c];
    uint32_t bit = 1u << c;
    AUD_RUN(0x0A83, 0x0A87);
    if (b >= 0xCA) { AUD_RUN(0x0A87, 0x0A8A); instr(c, b); AUD_RUN(0x0A8A, 0x0A8C); b = 0xA4; }
    else AUD_TAKEN();
    AUD_RUN(0x0A8C, 0x0A90);
    if (b >= 0xC8) { AUD_TAKEN(); AUD_RUN(0x0A82, 0x0A83); return; }
    AUD_RUN(0x0A90, 0x0ACC);                    /* no mute; the note, the phases, $5E, $45; $A0 = $0280 */
    uint8_t n = u8((b & 0x7F) + S.transpose);
    n = u8(n + h->transp);
    h->note = (uint16_t)(n << 8 | h->fine);
    h->vib_phase = (h->vib_fade_len & 1) ? 0x80 : 0;
    h->vib_cnt = 0; h->vib_fade_cnt = 0; h->trem_phase = 0; h->trem_cnt = 0;
    S.dirty |= bit;
    S.kon |= bit;
    h->slide_n = h->penv_len;
    if (h->penv_len) {
        AUD_RUN(0x0ACC, 0x0AD6);                /* $A1 = $0281 */
        h->slide_delay = h->penv_delay;
        if (h->penv_dir == 0) {
            AUD_RUN(0x0AD6, 0x0AE0);            /* the note starts below */
            h->note = (uint16_t)(u8(hi(h->note) - h->penv_semi) << 8 | (h->note & 0xFF));
        } else AUD_TAKEN();
        AUD_RUN(0x0AE0, 0x0AEA);
        slide_to(c, u8(h->penv_semi + hi(h->note)));
    } else AUD_TAKEN();
    AUD_RUN(0x0AEA, 0x0AED); AUD_RUN(0x15C8, 0x15D3);   /* $15C8: the note to $10/$11 */
    pitch(c, h->note);
}

/* ------------------------------------------------------------------ echo */
static void echo_setup(uint8_t a)              /* $1526: target delay, ramp, ESA */
{
    AUD_RUN(0x1526, 0x1534);                    /* EDL read */
    S.edl = a;
    if (S.dsp_edl != a) {
        AUD_RUN(0x1534, 0x153B);
        uint8_t t = (uint8_t)((S.dsp_edl & 0x0F) ^ 0xFF);
        if (S.ramp & 0x80) { AUD_RUN(0x153B, 0x153E); t = u8(t + S.ramp); }
        else AUD_TAKEN();
        AUD_RUN(0x153E, 0x1542);
        for (unsigned i = 4; i > 0; i--) { OUT(0x1542, 0x154A, B(0x1906u + i), 0); AUD_RUN(0x1542, 0x154F); if (i > 1) AUD_TAKEN(); }   /* 4 registers: 0 */
        AUD_RUN(0x154F, 0x1558); CALL_0B78(0x6C, (uint8_t)(S.flg | 0x20));
        AUD_RUN(0x1558, 0x155F); CALL_0B78(0x7D, a);
        S.ramp = t;
        S.dsp_evol_l = 0; S.dsp_evol_r = 0; S.dsp_efb = 0; S.dsp_eon = 0;
        S.dsp_flg = (uint8_t)(S.flg | 0x20);
        S.dsp_edl = a;
    } else AUD_TAKEN();
    AUD_RUN(0x155F, 0x156C); CALL_0B78(0x6D, u8(0xD4 - 8 * a));       /* ESA; $0B78 writes it and returns */
    S.dsp_esa = u8(0xD4 - 8 * a);
}

static void echo_off(void)                     /* $14B9: outside the effect channels, YA = 0 (up to its return) */
{
    AUD_RUN(0x14B9, 0x14C6);   /* none of the channel numbers $0E, $0C, $0A */
    AUD_RUN(0x14C6, 0x14CE);
    S.evol_l = 0;
    S.evol_r = 0;
    S.flg |= 0x20;
}

/* ------------------------------------------------------------------ channel set-up and stop */
static void reset_channel(int c)               /* $1A3D (up to its return) */
{
    aud_chan *h = &S.ch[c];
    AUD_RUN(0x1A3D, 0x1A83);
    h->ptr = 0; h->koff = 0; h->calls = 0; h->volfade_n = 0; h->panfade_n = 0; h->slide_n = 0; h->slide_delay = 0;
    h->vib_cnt = 0; h->vib_depth = 0; h->trem_cnt = 0; h->trem_depth = 0; h->vel = 0; h->instr = 0; h->penv_len = 0;
    h->pan = 0x0A00; h->fine = 0; h->bend_hi = 0; h->bend_lo = 0;
    h->cnt = 1;
    h->pan_flags = 0x0A;
    S.mask29 |= 1u << c;
}

static void clear_fields(int c)                /* $1ABC (up to its return) */
{
    aud_chan *h = &S.ch[c];
    AUD_RUN(0x1ABC, 0x1AE2);
    h->koff = 0; h->calls = 0; h->volfade_n = 0; h->panfade_n = 0; h->slide_n = 0; h->slide_delay = 0;
    h->vib_cnt = 0; h->vib_depth = 0; h->trem_cnt = 0; h->trem_depth = 0; h->vel = 0; h->instr = 0; h->penv_len = 0;
    h->pan &= 0xFF00; h->fine = 0;
}

/* $1086 (song init) and $1AE2 (after a key-off) are the same code at two places: AT gives the second's address */
#define AT(a) (base + (unsigned)(a) - 0x1086u)

static int init_top(unsigned base)             /* the channels $1086 / $1AE2 set up (X, $47) */
{
    int top;
    run_at(AT(0x1086), AT(0x108A));
    if (S.first_init) { top = S.n; S.first_init = 0; run_at(AT(0x108A), AT(0x1095)); }   /* X = $0E; $28 = 0 */
    else {
        AUD_TAKEN(); run_at(AT(0x109C), AT(0x10A2));
        if (S.mode == 1) { AUD_TAKEN(); run_at(AT(0x108A), AT(0x1095)); top = S.n; }
        else {
            run_at(AT(0x10A2), AT(0x10A6));
            if (S.mode == 2) { AUD_TAKEN(); run_at(AT(0x1095), AT(0x109C)); top = 7; }   /* X = $0C */
            else { run_at(AT(0x10A6), AT(0x10AB)); top = 5; }                           /* X = 8 */
        }
    }
    return top < S.n ? top : S.n;
}

static void chan_defaults(int top, unsigned base)
{
    for (int c = top - 1; c >= 0; c--) {
        aud_chan *h = &S.ch[c];
        run_at(AT(0x10AB), AT(0x10BC)); AUD_RUN(0x13A0, 0x13AE);   /* volume $FF; $29 */
        run_at(AT(0x10BC), AT(0x10DB));         /* the fields */
        if (c) AUD_TAKEN();
        h->vol = (uint16_t)(0xFF00 | (h->vol & 0xFF));
        S.mask29 |= 1u << c;
        h->pan_flags = 0x0A; h->pan = 0x0A00;          /* $13A0 with $0A */
        h->instr = 0; h->fine = 0; h->transp = 0; h->penv_len = 0; h->nokon = 0; h->vib_depth = 0;
        h->trem_depth = 0; h->bend_hi = 0; h->bend_lo = 0;
    }
    run_at(AT(0x10DB), AT(0x10E7));             /* $5A $68 $54 $50 $42 $5F = 0 */
    S.mvol_n = 0; S.efade_n = 0; S.tempo_n = 0; S.transpose = 0; S.loop = 0; S.percbase = 0;
}

static void song_init(void)                    /* $1086 (up to its return) */
{
    const unsigned base = 0x1086;
    chan_defaults(init_top(base), base);
    AUD_RUN(0x10E7, 0x10EE);
    S.mvol = (uint16_t)(0xC000 | (S.mvol & 0xFF));
    S.tempo = (uint16_t)(0x2000 | (S.tempo & 0xFF));
}

static void stop_channels(void)                /* $1A8A (up to its return) */
{
    AUD_RUN(0x1A8A, 0x1A8D);
    echo_setup(0);
    AUD_RUN(0x1A8D, 0x1A93);
    int top;
    if (S.mode == 1) { AUD_TAKEN(); AUD_RUN(0x1A9F, 0x1AA1); top = S.n; }
    else {
        AUD_RUN(0x1A93, 0x1A97);
        if (S.mode == 2) { AUD_TAKEN(); AUD_RUN(0x1A9B, 0x1A9F); top = 7; }
        else { AUD_RUN(0x1A97, 0x1A9B); top = 5; }
    }
    AUD_RUN(0x1AA1, 0x1AA9);                    /* $60/$61 = 0 */
    if (top > S.n) top = S.n;
    S.flg |= 0x20;
    S.evol_l = 0;
    for (int c = top - 1; c >= 0; c--) {
        S.ch[c].ptr = 0;
        if (c) { AUD_RUN(0x1AA9, 0x1AB0); clear_fields(c); AUD_RUN(0x1AB0, 0x1AB4); if (c > 1) AUD_TAKEN(); }
        else { AUD_RUN(0x1AB4, 0x1ABB); clear_fields(0); AUD_RUN(0x1ABB, 0x1ABC); }   /* channel 0 */
    }
}

static void keyoff_music(void)                 /* $105A (up to its return) */
{
    AUD_RUN(0x105A, 0x1060);
    if (S.mode == 1) { AUD_TAKEN(); AUD_RUN(0x1070, 0x1074); }
    else {
        AUD_RUN(0x1060, 0x1064);
        if (S.mode == 2) { AUD_TAKEN(); AUD_RUN(0x106A, 0x1070); }
        else AUD_RUN(0x1064, 0x106A);
    }
    AUD_RUN(0x1074, 0x107B);
    S.kof |= music_mask();
    if (S.lat[0] == 0) {
        AUD_RUN(0x107B, 0x107F);
        if (S.fx_flag == 0) {
            const unsigned base = 0x1AE2;
            AUD_RUN(0x107F, 0x1082);
            stop_channels();
            AUD_RUN(0x1082, 0x1085);
            chan_defaults(init_top(base), base);
            AUD_RUN(0x1B43, 0x1B44);
        } else AUD_TAKEN();
    } else AUD_TAKEN();
    AUD_RUN(0x1085, 0x1086);
}

static void song_start(uint8_t n)              /* $104A, then $105A */
{
    AUD_RUN(0x104A, 0x105A);                    /* the sequence pointer */
    S.song = n;
    S.seq = S.data == S.bank ? BW(S.lay.songs + 2u * n) : n ? S.start : 0;
    S.init_cnt = 2;
    keyoff_music();
}

/* ------------------------------------------------------------------ the effect channels' starts */
static const uint16_t fxo[4] = {0, 0, 0xA0, 0x13D};     /* $0E5D's code for channels 2 and 3: $0EFD, $0F9A */
static const uint16_t fxo2[4] = {0, 0, 0xA0, 0x13B};    /* from $0EE4 on: $0F84, $101F */

static void fx_voice_silence(int c)
{
    set_vol(c, 0, 0);
    set_vol(c, 1, 0);
}

static void fx_silence(int k)                  /* $0EA4 / $0F44 / $0FE1 (up to its return): the voice's volume 0 */
{
    const unsigned at = 0x0EA4u + fxo[k], reg = 16u * (4u + (unsigned)k);
    OUT(at, at + 7u, reg, 0);
    OUT(at, at + 17u, reg + 1u, 0);
    run_at(at, at + 21u);
    fx_voice_silence(4 + k);
}

static void fx_rearm(int k)                    /* $0E6F / $0F0F / $0FAC (up to its return): re-arm the channel's start */
{
    int c = 4 + k;
    run_at(0x0E6Fu + fxo[k], 0x0E77u + fxo[k]);
    run_at(0x0EE5u + fxo2[k], 0x0EF5u + fxo2[k]);   /* $05 = 0; the key-off */
    S.fx_delay[k - 1] = 2;
    S.fx_cur[k - 1] = 0;
    S.kof |= 1u << c;
    reset_channel(c);
    run_at(0x0EF5u + fxo2[k], 0x0EF6u + fxo2[k]);
}

/* ------------------------------------------------------------------ commands ($132B) */
static void command(int c, uint8_t cmd)        /* $132B: the handler from the table at $15EF, its parameters */
{
    aud_chan *h = &S.ch[c];
    uint8_t np = B(S.lay.pcounts + (cmd - 0x80u)), a, t;
    AUD_RUN(0x132B, 0x133D);                    /* the handler's address pushed; the parameter count */
    if (np) a = rd(c);                          /* $133D: the first parameter; the return goes to the handler */
    else { a = 0; AUD_TAKEN(); AUD_RUN(0x1345, 0x1347); }
    switch (cmd) {
    case 0xE0: instr(c, a); break;              /* $1347 */
    case 0xE1:
        if (S.mono) { AUD_RUN(0x1428, 0x1429); break; }   /* mono: the table points at a return */
        AUD_RUN(0x13A0, 0x13AE);
        h->pan_flags = a; h->pan = (uint16_t)((a & 0x1F) << 8);
        break;
    case 0xE2:
        if (S.mono) { AUD_RUN(0x1425, 0x1428); rd(c); AUD_RUN(0x1428, 0x1429); break; }   /* $1425 */
        AUD_RUN(0x13AE, 0x13B4);
        h->panfade_n = a; t = rd(c); h->pan_target = t;
        AUD_RUN(0x13B4, 0x13BF);
        h->pan_step = sub_step(t, hi(h->pan), a);
        AUD_RUN(0x13BF, 0x13C7);
        break;
    case 0xE3:
        AUD_RUN(0x13C7, 0x13CD); h->vib_delay = a; h->vib_rate = rd(c);
        AUD_RUN(0x13CD, 0x13D3); t = rd(c);
        AUD_RUN(0x13D3, 0x13DE);
        h->vib_depth = t; h->vib_depth0 = t; h->vib_fade_len = 0;
        break;
    case 0xE4: AUD_RUN(0x13D3, 0x13DE); h->vib_depth = 0; h->vib_depth0 = 0; h->vib_fade_len = 0; break;
    case 0xF0:
        AUD_RUN(0x13DE, 0x13EE);
        h->vib_fade_len = a; h->vib_fade_step = a ? (uint8_t)(h->vib_depth / a) : 0xFF;
        break;
    case 0xE5:
        AUD_RUN(0x13EE, 0x13F2);
        if (S.cpu_fade) { AUD_TAKEN(); AUD_RUN(0x13FB, 0x13FC); break; }
        AUD_RUN(0x13F2, 0x13F7);
        if (S.cpu_fade2) { AUD_TAKEN(); AUD_RUN(0x13FB, 0x13FC); break; }
        AUD_RUN(0x13F7, 0x13FC);
        S.mvol = (uint16_t)(a << 8);
        break;
    case 0xE6:
        AUD_RUN(0x13FC, 0x1401); S.mvol_n = a; t = rd(c); S.mvol_tgt = t;
        AUD_RUN(0x1401, 0x140B); S.mvol_step = sub_step(t, hi(S.mvol), a);
        AUD_RUN(0x140B, 0x140E);
        break;
    case 0xE7: AUD_RUN(0x140E, 0x1413); S.tempo = (uint16_t)(a << 8); break;
    case 0xE8:
        AUD_RUN(0x1413, 0x1418); S.tempo_n = a; t = rd(c); S.tempo_tgt = t;
        AUD_RUN(0x1418, 0x1422); S.tempo_step = sub_step(t, hi(S.tempo), a);
        AUD_RUN(0x1422, 0x1425);
        break;
    case 0xE9: AUD_RUN(0x1429, 0x142C); S.transpose = a; break;
    case 0xEA: AUD_RUN(0x142C, 0x1430); h->transp = a; break;
    case 0xEB:
        AUD_RUN(0x1430, 0x1436); h->trem_delay = a; h->trem_rate = rd(c);
        AUD_RUN(0x1436, 0x143C); h->trem_depth = rd(c);
        AUD_RUN(0x143C, 0x143F);
        break;
    case 0xEC: AUD_RUN(0x143C, 0x143F); h->trem_depth = 0; break;
    case 0xED: AUD_RUN(0x145D, 0x1466); h->vol = (uint16_t)(a << 8); break;
    case 0xEE:
        AUD_RUN(0x1466, 0x146C); h->volfade_n = a; t = rd(c); h->vol_target = t;
        AUD_RUN(0x146C, 0x1477); h->vol_step = sub_step(t, hi(h->vol), a);
        AUD_RUN(0x1477, 0x147F);
        break;
    case 0xEF: {
        AUD_RUN(0x1483, 0x1489); uint8_t hb = rd(c);
        AUD_RUN(0x1489, 0x148F); uint8_t cnt = rd(c);
        AUD_RUN(0x148F, 0x14A6);                /* the count, the return address, the call ($149B) */
        h->callstart = (uint16_t)(a | hb << 8);
        h->calls = cnt;
        h->callret = h->ptr;
        h->ptr = h->callstart;
        break;
    }
    case 0xF1: case 0xF2:
        if (cmd == 0xF1) AUD_RUN(0x143F, 0x1443); else AUD_RUN(0x1443, 0x1445);
        AUD_RUN(0x1445, 0x144F);
        h->penv_dir = cmd == 0xF1; h->penv_delay = a; h->penv_len = rd(c);
        AUD_RUN(0x144F, 0x1455); h->penv_semi = rd(c);
        AUD_RUN(0x1455, 0x1459);
        break;
    case 0xF3: AUD_RUN(0x1459, 0x145D); h->penv_len = 0; break;
    case 0xF4: AUD_RUN(0x147F, 0x1483); h->fine = a; break;
    case 0xF5:
        AUD_RUN(0x14A6, 0x14AB); S.eon = a | S.eon_more; S.evol_l = (uint16_t)(rd(c) << 8);
        AUD_RUN(0x14AB, 0x14B2); S.evol_r = (uint16_t)(rd(c) << 8);
        AUD_RUN(0x14B2, 0x14B9);
        S.flg &= (uint8_t)~0x20;
        break;
    case 0xF6:
        if (c >= 5 && c <= 7) {                 /* $14B9: on an effect channel: calls $0E6F / $0F0F / $0FAC */
            static const uint16_t chk[3] = {0x14C6, 0x14C2, 0x14BE}, at[3] = {0x14DC, 0x14D5, 0x14CE};
            run_at(0x14B9, chk[c - 5]); AUD_TAKEN();
            run_at(at[c - 5], at[c - 5] + 5u);
            fx_rearm(c - 4);
            run_at(at[c - 5] + 5u, at[c - 5] + 7u);
        } else echo_off();
        break;
    case 0xF7: {
        AUD_RUN(0x1504, 0x1507);
        echo_setup(a);
        AUD_RUN(0x1507, 0x150A); S.efb = rd(c);
        AUD_RUN(0x150A, 0x150F); uint8_t k = rd(c);
        AUD_RUN(0x150F, 0x1515);                /* the set's offset */
        for (int i = 0; i < 8; i++) {           /* the 8 coefficients through $0B78 */
            S.fir[i] = B(S.lay.fir + 8u * k + i);
            AUD_RUN(0x1515, 0x151B); CALL_0B78(16u * (unsigned)i + 15u, S.fir[i]);
            AUD_RUN(0x151B, 0x1523); if (i < 7) AUD_TAKEN();
        }
        AUD_RUN(0x1523, 0x1526);
        S.fir_written = 1;
        break;
    }
    case 0xF8:
        AUD_RUN(0x14E3, 0x14E8); S.efade_n = a; S.efade_tl = rd(c);
        AUD_RUN(0x14E8, 0x14F2); S.evol_step_l = sub_step(S.efade_tl, hi(S.evol_l), a);
        AUD_RUN(0x14F2, 0x14F7); S.efade_tr = rd(c);
        AUD_RUN(0x14F7, 0x1501); S.evol_step_r = sub_step(S.efade_tr, hi(S.evol_r), a);
        AUD_RUN(0x1501, 0x1504);
        break;
    case 0xF9: {
        AUD_RUN(0x15A0, 0x15A5); h->slide_delay = a; h->slide_n = rd(c);
        AUD_RUN(0x15A5, 0x15AA); t = rd(c);
        AUD_RUN(0x15AA, 0x15B0);
        int t1 = t + S.transpose;
        int t2 = (t1 & 0xFF) + h->transp + (t1 >> 8);
        slide_to(c, u8(t2));
        break;
    }
    case 0xFA: AUD_RUN(0x156C, 0x156F); S.percbase = a; break;
    case 0xFB:
        AUD_RUN(0x156F, 0x1572); rd_tail(c);   /* $133F: past the second parameter */
        AUD_RUN(0x1572, 0x1575);
        if (a) { AUD_TAKEN(); AUD_RUN(0x157C, 0x1585); } else AUD_RUN(0x1575, 0x157C);   /* $29 */
        break;
    case 0xFC: AUD_RUN(0x1585, 0x158A); h->nokon = 1; break;
    case 0xFD: AUD_RUN(0x158A, 0x1590); S.ff = 1; keyoff_music(); break;
    case 0xFE: AUD_RUN(0x158B, 0x1590); S.ff = 0; keyoff_music(); break;
    default: break;                            /* $FF is not a command */
    }
}

static void slide_peek(int c)                  /* $1590: a slide written right after the note starts at once */
{
    aud_chan *h = &S.ch[c];
    AUD_RUN(0x1590, 0x1594);
    if (h->slide_n) { AUD_TAKEN(); AUD_RUN(0x15C7, 0x15C8); return; }
    AUD_RUN(0x1594, 0x159A);
    if (D(h->ptr) != 0xF9) { AUD_TAKEN(); AUD_RUN(0x15C7, 0x15C8); return; }
    AUD_RUN(0x159A, 0x159D); rd_tail(c);   /* $133F: past the $F9 */
    AUD_RUN(0x159D, 0x15A0); uint8_t a = rd(c);
    AUD_RUN(0x15A0, 0x15A5); h->slide_delay = a; h->slide_n = rd(c);
    AUD_RUN(0x15A5, 0x15AA); uint8_t t = rd(c);
    AUD_RUN(0x15AA, 0x15B0);
    int t1 = t + S.transpose;
    int t2 = (t1 & 0xFF) + h->transp + (t1 >> 8);
    slide_to(c, u8(t2));
}

/* ------------------------------------------------------------------ the key-off lookahead ($1732-$179B) */
static void effect_end(int c, unsigned *p, unsigned *calls)  /* $198C-$1A38 */
{
    int k = c - 5;                              /* 0..2 = command channels 1..3 */
    unsigned b = 0x19A7u + 0x2Cu * (unsigned)k; /* $19A7 / $19D3 / $19FF */
    uint8_t v = S.lat[1 + k];
    S.prev[1 + k] = v;
    unsigned e = (S.lay.fx_chain[k] + 2u * v) & 0xFFFF;
    run_at(b, b + 0x0D);                        /* $0111+k = the latch; the chain table */
    if (B(e + 1)) {
        run_at(b + 0x0D, b + 0x1B);             /* the channel's pointer = the chain */
        AUD_RUN(0x1A38, 0x1A3D);
        S.ch[c].ptr = BW(e);
        return;
    }
    AUD_TAKEN(); run_at(b + 0x1B, b + 0x2C);    /* the latches 0 */
    AUD_RUN(0x1A2B, 0x1A2E);
    S.lat[1 + k] = 0; S.fx_copy[k] = 0; S.prev[1 + k] = 0; S.b7_last[1 + k] = 0; S.b7[1 + k] = 0;
    reset_channel(c);
    AUD_RUN(0x1A2E, 0x1A3D);                    /* $14-$17 = 0 */
    *p = 0;
    *calls = 0;
}

static void end_dispatch(int c, unsigned *p, unsigned *calls)   /* $198C: a zero byte in the lookahead */
{
    unsigned x = 2u * (unsigned)c;
    AUD_RUN(0x198C, 0x1992);
    if (S.mode == 1) AUD_TAKEN();
    else {
        AUD_RUN(0x1992, 0x1996);
        if (S.mode == 2) AUD_TAKEN();
        else {
            AUD_RUN(0x1996, 0x199A);
            if (x == 0x0A) { AUD_TAKEN(); effect_end(c, p, calls); return; }
            AUD_RUN(0x199A, 0x199E);
            if (x == 0x0C) { AUD_TAKEN(); effect_end(c, p, calls); return; }
        }
        AUD_RUN(0x199E, 0x19A2);
        if (x == 0x0E) { AUD_TAKEN(); effect_end(c, p, calls); return; }
    }
    AUD_RUN(0x19A2, 0x19A7);
}

static int keyoff_due(int c)                   /* $173F-$179D: the lookahead; the key-off write when it is due */
{
    aud_chan *h = &S.ch[c];
    unsigned calls = h->calls, p = h->ptr, y = 0;
    int due = 1;
    AUD_RUN(0x173F, 0x174B);                    /* $17 = the call count; $14 = the pointer */
    for (int guard = 0; guard < AUD_GUARD; guard++) {   /* bad data: the original would spin; give up instead */
        uint8_t b = D(p + y);
        AUD_RUN(0x174B, 0x174F);
        if (b == 0) {
            AUD_TAKEN(); AUD_RUN(0x176D, 0x1770);
            end_dispatch(c, &p, &calls);
            AUD_RUN(0x1770, 0x1774);
            if (calls == 0) { AUD_TAKEN(); goto done; }
            AUD_RUN(0x1774, 0x1778);
            calls--;
            if (calls) { AUD_TAKEN(); AUD_RUN(0x1782, 0x178C); }   /* the call's start */
            else AUD_RUN(0x1778, 0x1782);       /* the return address */
            AUD_RUN(0x1747, 0x174B);
            p = calls ? h->callstart : h->callret;
            y = 0;
            continue;
        }
        AUD_RUN(0x174F, 0x1751);
        if (b < 0x80) {
            for (;;) {
                y++;
                AUD_RUN(0x1751, 0x1754);
                if (y >= 0x80) { AUD_TAKEN(); goto done; }
                b = D(p + y);
                AUD_RUN(0x1754, 0x1758);
                if (b >= 0x80) break;
                AUD_TAKEN();
            }
        } else AUD_TAKEN();
        AUD_RUN(0x1758, 0x175C);
        if (b == 0xC8) { AUD_TAKEN(); return 0; }
        AUD_RUN(0x175C, 0x1760);
        if (b == 0xEF) {
            AUD_TAKEN(); AUD_RUN(0x178C, 0x1797); AUD_RUN(0x1747, 0x174B);   /* the call's address */
            p = (unsigned)(D(p + y + 1) | D(p + y + 2) << 8);
            y = 0;
            continue;
        }
        AUD_RUN(0x1760, 0x1764);
        if (b < 0xE0) { AUD_TAKEN(); goto done; }
        AUD_RUN(0x1764, 0x176D);                /* past the parameters */
        y += B(S.lay.pcounts + (b - 0x80u)) + 1u;
    }
done:
    AUD_RUN(0x1797, 0x179E); CALL_0B70(0x5C, (uint8_t)(1u << c));
    return due;
}

static uint16_t vib_offset(uint8_t ph, uint8_t d)
{
    uint8_t y = u8(ph << 2);
    if ((ph << 1) & 0x80) y ^= 0xFF;
    uint16_t off = d >= 0xF1 ? (uint16_t)((d & 0x0F) * y) : (uint16_t)((d * y) >> 8);
    if (ph & 0x80) off = (uint16_t)(0u - off);
    return off;
}

static void vib_pitch(int c, uint16_t word, uint8_t ph, uint8_t d)   /* $1803-$1820: the offset */
{
    AUD_RUN(0x1803, 0x1809);
    if ((ph << 1) & 0x80) AUD_RUN(0x1809, 0x180B); else AUD_TAKEN();
    AUD_RUN(0x180B, 0x1812);
    if (d >= 0xF1) AUD_RUN(0x1812, 0x1817);
    else { AUD_TAKEN(); AUD_RUN(0x1817, 0x181B); }
    AUD_RUN(0x181B, 0x181E); AUD_RUN(0x1898, 0x189B);
    sign_tail(ph & 0x80);
    AUD_RUN(0x189B, 0x18A0);
    AUD_RUN(0x181E, 0x1821);
    pitch(c, (uint16_t)(word + vib_offset(ph, d)));
}

static void hold(int c)                        /* $1732 and the slide / vibrato part (up to its return) */
{
    aud_chan *h = &S.ch[c];
    uint32_t bit = 1u << c;
    AUD_RUN(0x1732, 0x1736);
    if (h->koff) {
        AUD_RUN(0x1736, 0x173A);
        h->koff--;
        int look;
        if (h->koff == 0) { AUD_TAKEN(); look = 1; }
        else {
            AUD_RUN(0x173A, 0x173F);
            look = h->cnt == 2;
            if (!look) AUD_TAKEN();
        }
        if (look)
            if (keyoff_due(c)) S.kof_now |= bit;
    } else AUD_TAKEN();
    int moved = 0;
    AUD_RUN(0x179E, 0x17A4);
    if (h->slide_n) {
        AUD_RUN(0x17A4, 0x17A8);
        if (h->slide_delay) { AUD_RUN(0x17A8, 0x17AC); h->slide_delay--; }
        else {
            AUD_TAKEN(); AUD_RUN(0x17AC, 0x17B2);
            moved = 1;
            h->slide_n--;
            if (h->slide_n == 0) { AUD_RUN(0x17B2, 0x17BD); h->note = (uint16_t)(h->slide_target << 8 | h->fine); }
            else { AUD_TAKEN(); AUD_RUN(0x17BD, 0x17CD); h->note = (uint16_t)(h->note + h->slide_step); }
            AUD_RUN(0x17CD, 0x17D0);
        }
    } else AUD_TAKEN();
    AUD_RUN(0x17D0, 0x17D3); AUD_RUN(0x15C8, 0x15D3);   /* $15C8: the note to $10/$11 */
    uint16_t word = h->note;
    AUD_RUN(0x17D3, 0x17D7);
    if (h->vib_depth) {
        AUD_RUN(0x17D7, 0x17DD);
        if (h->vib_delay != h->vib_cnt) { AUD_TAKEN(); AUD_RUN(0x1821, 0x1823); h->vib_cnt++; }
        else {
            uint8_t old = h->vib_fade_cnt, d;
            AUD_RUN(0x17DD, 0x17E5);
            if (old == h->vib_fade_len) { AUD_RUN(0x17E5, 0x17EA); d = h->vib_depth0; }
            else {
                AUD_TAKEN(); AUD_RUN(0x17EA, 0x17F1);
                if (old) AUD_RUN(0x17F1, 0x17F3); else AUD_TAKEN();
                AUD_RUN(0x17F3, 0x17F7);
                h->vib_fade_cnt = u8(old + 1);
                d = u8((old ? h->vib_depth : 0) + h->vib_fade_step);
            }
            AUD_RUN(0x17F7, 0x1803);            /* the phase += the rate */
            h->vib_depth = d;
            uint8_t ph = u8(h->vib_phase + h->vib_rate);
            h->vib_phase = ph;
            vib_pitch(c, word, ph, d);
            return;
        }
    } else AUD_TAKEN();
    AUD_RUN(0x1823, 0x1826);
    if (moved) { AUD_TAKEN(); AUD_RUN(0x181E, 0x1821); pitch(c, word); }
    else AUD_RUN(0x1826, 0x1827);
}

/* ------------------------------------------------------------------ once per tick per voice ($164C) */
static void voice_out(int c)                   /* $164C-$1731 (up to its return) */
{
    aud_chan *h = &S.ch[c];
    AUD_RUN(0x164C, 0x1650);
    if (h->volfade_n) {
        AUD_RUN(0x1650, 0x1657);
        h->volfade_n--;
        if (h->volfade_n == 0) { AUD_RUN(0x1657, 0x1661); h->vol = (uint16_t)(h->vol_target << 8); }
        else { AUD_TAKEN(); AUD_RUN(0x1661, 0x1671); h->vol = (uint16_t)(h->vol + h->vol_step); }
        AUD_RUN(0x1671, 0x1676);
    } else AUD_TAKEN();
    uint8_t y = h->trem_depth;
    AUD_RUN(0x1691, 0x1695);
    if (y) {
        AUD_RUN(0x1695, 0x169B);
        if (h->trem_delay == h->trem_cnt) {
            AUD_RUN(0x169B, 0x16A3);
            uint8_t a = h->trem_phase;
            if (a & 0x80) {
                AUD_RUN(0x16A3, 0x16A6);
                if (u8(y + 1) == 0) { AUD_RUN(0x16A6, 0x16AA); a = 0x80; }
                else { AUD_TAKEN(); AUD_RUN(0x16AA, 0x16AE); a = u8(a + h->trem_rate); }
            } else { AUD_TAKEN(); AUD_RUN(0x16AA, 0x16AE); a = u8(a + h->trem_rate); }
            h->trem_phase = a;
            AUD_RUN(0x16AE, 0x16B4); AUD_RUN(0x18AD, 0x18B0);
            uint8_t t = u8(a << 1);
            if (a & 0x80) { AUD_RUN(0x18B0, 0x18B2); t ^= 0xFF; } else AUD_TAKEN();
            AUD_RUN(0x18B2, 0x18B8);            /* times the depth */
            volume(c, (uint8_t)(((t * y) >> 8) ^ 0xFF));
            AUD_RUN(0x16B4, 0x16B6);
        } else {
            AUD_TAKEN(); AUD_RUN(0x16B6, 0x16BD);
            h->trem_cnt++;
            volume(c, 0xFF);
        }
    } else {
        AUD_TAKEN(); AUD_RUN(0x16B8, 0x16BD);
        volume(c, 0xFF);
    }
    AUD_RUN(0x16BD, 0x16C1);
    if (h->panfade_n) {
        AUD_RUN(0x16C1, 0x16C8);
        h->panfade_n--;
        if (h->panfade_n == 0) { AUD_RUN(0x16C8, 0x16D2); h->pan = (uint16_t)(h->pan_target << 8); }
        else { AUD_TAKEN(); AUD_RUN(0x16D2, 0x16E2); h->pan = (uint16_t)(h->pan + h->pan_step); }
        AUD_RUN(0x16E2, 0x16E5);
    } else AUD_TAKEN();
    AUD_RUN(0x16E5, 0x16F4);                    /* the pan (not when the channel is marked) */
    write_vol_pan(c, h->pan);
}

static void out_loop(int c0, int count)        /* $1316-$132A: the voice output of count channels from c0 */
{
    for (int i = 0; i < count; i++) {
        AUD_RUN(0x1316, 0x131A);
        if (hi(S.ch[c0 + i].ptr)) { AUD_RUN(0x131A, 0x131D); voice_out(c0 + i); }
        else AUD_TAKEN();
        AUD_RUN(0x131D, 0x132A);
        if (i < count - 1) AUD_TAKEN();
    }
    AUD_RUN(0x132A, 0x132B);
}

/* ------------------------------------------------------------------ tracks */
static int next_pattern(void)                  /* $112F-$11AE; 1 when the song ended */
{
    uint16_t wd = 0;
    for (int guard = 0;; guard++) {
        if (guard >= AUD_GUARD) { aud_counts.tracks_stopped++; song_start(0); return 1; }   /* a sequence that never reaches a pattern */
        AUD_RUN(0x112F, 0x1132); AUD_RUN(0x1034, 0x1042);   /* $1034: the next word */
        uint16_t p = S.seq;
        wd = DW(p);
        S.seq = (uint16_t)(p + 2);
        AUD_RUN(0x1132, 0x1134);
        if (wd >= 0x100) { AUD_TAKEN(); break; }
        AUD_RUN(0x1134, 0x1137);
        if (wd == 0) { AUD_TAKEN(); AUD_RUN(0x10F1, 0x10F4); song_start(0); return 1; }
        AUD_RUN(0x1137, 0x113B);
        if (wd == 0x80) { AUD_TAKEN(); AUD_RUN(0x1141, 0x1145); S.ff = 0x80; continue; }
        AUD_RUN(0x113B, 0x113F);
        if (wd == 0x81) { AUD_RUN(0x113F, 0x1145); S.ff = 0; continue; }
        AUD_TAKEN();
        AUD_RUN(0x1145, 0x1149);
        S.loop = u8(S.loop - 1);
        if (S.loop & 0x80) { AUD_RUN(0x1149, 0x114B); S.loop = (uint8_t)wd; }
        else AUD_TAKEN();
        AUD_RUN(0x114B, 0x114E); AUD_RUN(0x1034, 0x1042);   /* $1034: the target */
        p = S.seq;
        uint16_t tgt = DW(p);
        S.seq = (uint16_t)(p + 2);
        AUD_RUN(0x114E, 0x1152);
        if (S.loop) { AUD_RUN(0x1152, 0x1156); S.seq = tgt; }
        else AUD_TAKEN();
    }
    int n = aud_seq_channels(), last;
    AUD_RUN(0x1156, 0x1160);
    if (S.mode == 1) { AUD_TAKEN(); last = 15; }
    else {
        AUD_RUN(0x1160, 0x1164);
        if (S.mode == 2) { AUD_TAKEN(); AUD_RUN(0x1168, 0x116A); last = 13; }
        else { AUD_RUN(0x1164, 0x1168); last = 9; }
    }
    for (int y = last; y >= 0; y--) { AUD_RUN(0x116A, 0x1172); if (y) AUD_TAKEN(); }   /* the pointers */
    for (int c = 0; c < n; c++) S.ch[c].ptr = DW(wd + 2u * c);
    AUD_RUN(0x1172, 0x1177);
    for (int c = 0; c < (n > 8 ? n : 8); c++) {               /* every channel; the effect channels are passed over */
        unsigned x = 2u * (unsigned)c;
        int skip = 0;
        AUD_RUN(0x1177, 0x117D);
        if (S.mode == 1) AUD_TAKEN();
        else {
            AUD_RUN(0x117D, 0x1181);
            if (S.mode == 2) AUD_TAKEN();
            else {
                AUD_RUN(0x1181, 0x1185);
                if (x == 0x0A) { AUD_TAKEN(); skip = 1; }
                else { AUD_RUN(0x1185, 0x1189); if (x == 0x0C) { AUD_TAKEN(); skip = 1; } }
            }
            if (!skip) {
                AUD_RUN(0x1189, 0x118D);
                if (x == 0x0E) { AUD_TAKEN(); skip = 1; } else AUD_RUN(0x118D, 0x118F);
            }
        }
        if (skip) AUD_RUN(0x118F, 0x1191);
        else if (c < n) {
            aud_chan *h = &S.ch[c];
            AUD_RUN(0x1191, 0x1195);
            if (hi(h->ptr)) {
                AUD_RUN(0x1195, 0x119A);
                if (h->instr == 0) { AUD_RUN(0x119A, 0x119F); instr(c, 0); }
                else AUD_TAKEN();
            } else AUD_TAKEN();
            AUD_RUN(0x119F, 0x11AA);            /* $80 $90 $91 = 0; $70 = 1 */
            h->calls = 0; h->volfade_n = 0; h->panfade_n = 0; h->cnt = 1;
        }
        AUD_RUN(0x11AA, 0x11B0);
        if (c < 7) AUD_TAKEN();
    }
    return 0;
}

static int events(int c)                       /* $11F1-$1257; 1 when the pattern ended */
{
    aud_chan *h = &S.ch[c];
    for (int guard = 0;; guard++) {
        if (guard >= AUD_GUARD) { aud_counts.tracks_stopped++; h->ptr &= 0x00FF; return 0; }   /* commands without a note: the channel stops */
        AUD_RUN(0x11F1, 0x11F4);
        uint8_t b = rd(c);
        AUD_RUN(0x11F4, 0x11F6);
        if (b == 0) {
            AUD_RUN(0x11F6, 0x11FA);
            if (h->calls == 0) { AUD_RUN(0x11FA, 0x11FD); return 1; }
            AUD_TAKEN(); AUD_RUN(0x11FD, 0x1200); AUD_RUN(0x149B, 0x14A6);   /* $149B: back to the call's start */
            AUD_RUN(0x1200, 0x1204);
            h->ptr = h->callstart;
            h->calls--;
            if (h->calls == 0) { AUD_RUN(0x1204, 0x1210); h->ptr = h->callret; }   /* the return address */
            else AUD_TAKEN();
            continue;
        }
        AUD_TAKEN();
        AUD_RUN(0x1210, 0x1212);
        if (b < 0x80) {
            h->dur = b;
            AUD_RUN(0x1212, 0x1218);
            b = rd(c);
            AUD_RUN(0x1218, 0x121A);
            if (b < 0x80) {
                AUD_RUN(0x121A, 0x1232);        /* the rate and the velocity */
                h->qrate = B(S.lay.header + ((b >> 4) & 7));
                h->vel = B(S.lay.header + 8 + (b & 15));
                b = rd(c);
            } else AUD_TAKEN();
        } else AUD_TAKEN();
        AUD_RUN(0x1232, 0x1236);
        if (b >= 0xE0) { AUD_RUN(0x1236, 0x1239); command(c, b); AUD_RUN(0x1239, 0x123B); continue; }
        AUD_TAKEN();
        AUD_RUN(0x123B, 0x1242);
        if (!(h->nokon | S.ff)) { AUD_RUN(0x1242, 0x1246); play(c, b); }
        else AUD_TAKEN();
        h->cnt = h->dur;
        unsigned k = (h->dur * (unsigned)h->qrate) >> 8;
        AUD_RUN(0x1246, 0x1253);                /* $70 = the duration; times the rate */
        if (k) AUD_TAKEN(); else AUD_RUN(0x1253, 0x1254);
        AUD_RUN(0x1254, 0x1258); AUD_RUN(0x125F, 0x1262);
        h->koff = k ? (uint8_t)k : 1;
        slide_peek(c);
        return 0;
    }
}

static void chan_next(int c)                   /* $1262-$1286 with DP $23 = 0: the next channel, or on to $128A */
{
    unsigned x = 2u * (unsigned)c;
    AUD_RUN(0x1262, 0x126C);
    if (S.mode == 1) AUD_TAKEN();
    else {
        AUD_RUN(0x126C, 0x1270);
        if (S.mode == 2) {
            AUD_TAKEN(); AUD_RUN(0x1276, 0x127A);
            if (x == 0x0C) { AUD_TAKEN(); AUD_RUN(0x1280, 0x1282); return; }
        } else {
            AUD_RUN(0x1270, 0x1274);
            if (x == 0x08) { AUD_TAKEN(); AUD_RUN(0x1280, 0x1282); return; }
            AUD_RUN(0x1274, 0x1276);
        }
    }
    AUD_RUN(0x127A, 0x1280);
    if (x != 0x0E) { AUD_TAKEN(); AUD_RUN(0x1284, 0x1287); }
    else AUD_RUN(0x1280, 0x1282);
}

static void global_fades_skipped(void)         /* $128A-$12D3 with DP $23 = 1: the global fades are left alone */
{
    AUD_RUN(0x128A, 0x128E);
    if (S.tempo_n) AUD_RUN(0x128E, 0x1292);
    AUD_TAKEN();
    AUD_RUN(0x129D, 0x12A1);
    if (S.efade_n) AUD_RUN(0x12A1, 0x12A5);
    AUD_TAKEN();
    AUD_RUN(0x12BA, 0x12BE);
    if (S.mvol_n) AUD_RUN(0x12BE, 0x12C2);
    AUD_TAKEN();
    AUD_RUN(0x12D0, 0x12D4); AUD_TAKEN();
}

static void tracks(void)                       /* $11B0-$132A with DP $23 = 0 */
{
    int n = aud_seq_channels(), restarts = 0;
    S.dirty = 0;
restart:
    if (++restarts > AUD_GUARD) { aud_counts.tracks_stopped++; song_start(0); return; }     /* patterns that end at once, forever */
    AUD_RUN(0x11B0, 0x11B4); AUD_TAKEN();
    AUD_RUN(0x11E0, 0x11E7);
    for (int c = 0; c < n; c++) {
        aud_chan *h = &S.ch[c];
        AUD_RUN(0x11E7, 0x11ED);
        if (!hi(h->ptr)) { AUD_TAKEN(); chan_next(c); continue; }
        AUD_RUN(0x11ED, 0x11F1);
        if (--h->cnt) {
            AUD_TAKEN(); AUD_RUN(0x1258, 0x125C);
            if (!S.ff) { AUD_RUN(0x125C, 0x125F); hold(c); AUD_RUN(0x125F, 0x1262); slide_peek(c); }
            else AUD_TAKEN();
            chan_next(c);
            continue;
        }
        if (events(c)) {
            if (next_pattern()) return;
            goto restart;
        }
        chan_next(c);
    }
    AUD_RUN(0x128A, 0x128E);
    if (S.tempo_n) {
        AUD_RUN(0x128E, 0x1299);                /* the step added */
        uint16_t v = (uint16_t)(S.tempo_step + S.tempo);
        if (--S.tempo_n == 0) { AUD_RUN(0x1299, 0x129B); v = (uint16_t)(S.tempo_tgt << 8); }
        else AUD_TAKEN();
        AUD_RUN(0x129B, 0x129D);
        S.tempo = v;
    } else AUD_TAKEN();
    AUD_RUN(0x129D, 0x12A1);
    if (S.efade_n) {
        AUD_RUN(0x12A1, 0x12B2);                /* both steps added */
        uint16_t l = (uint16_t)(S.evol_step_l + S.evol_l), r = (uint16_t)(S.evol_step_r + S.evol_r);
        if (--S.efade_n == 0) {
            AUD_RUN(0x12B2, 0x12B8);            /* the targets */
            l = (uint16_t)(S.efade_tl << 8); r = (uint16_t)(S.efade_tr << 8);
        } else AUD_TAKEN();
        AUD_RUN(0x12B8, 0x12BA);
        S.evol_l = l; S.evol_r = r;
    } else AUD_TAKEN();
    AUD_RUN(0x12BA, 0x12BE);
    if (S.mvol_n) {
        AUD_RUN(0x12BE, 0x12C9);                /* the step added */
        uint16_t v = (uint16_t)(S.mvol_step + S.mvol);
        if (--S.mvol_n == 0) { AUD_RUN(0x12C9, 0x12CB); v = (uint16_t)(S.mvol_tgt << 8); }
        else AUD_TAKEN();
        AUD_RUN(0x12CB, 0x12D0);
        S.mvol = v;
    } else AUD_TAKEN();
    AUD_RUN(0x12D0, 0x12D8);
    if (S.mode == 0) { AUD_TAKEN(); AUD_RUN(0x12FA, 0x1309); }   /* 5 channels, $5E = $1F */
    else {
        AUD_RUN(0x12D8, 0x12DC);
        if (S.mode == 2) { AUD_TAKEN(); AUD_RUN(0x12EB, 0x12FA); }   /* 7 channels, $5E = $7F */
        else AUD_RUN(0x12DC, 0x12EB);           /* 8 channels, $5E = $FF */
        AUD_RUN(0x1307, 0x1309);
    }
    out_loop(0, n);
}

void aud_seq_music_core(void)                  /* $1125 onwards with a song playing */
{
    AUD_RUN(0x1125, 0x1129);
    if (S.init_cnt) {
        AUD_TAKEN(); AUD_RUN(0x112C, 0x112F);
        if (--S.init_cnt) { AUD_TAKEN(); AUD_RUN(0x10F4, 0x10F7); song_init(); return; }
        if (next_pattern()) return;             /* falls into $11B0 */
    } else AUD_RUN(0x1129, 0x112C);
    tracks();
}

void aud_seq_effect_tick(int c)                /* $11B0: with DP $23 = 1, $25 = c - 5 (up to its return) */
{
    aud_chan *h = &S.ch[c];
    uint8_t f = S.fx_flag;
    S.fx_flag = 1;
    AUD_RUN(0x11B0, 0x11BE);
    if (c == 5) { AUD_TAKEN(); AUD_RUN(0x11CC, 0x11D6); }   /* X = $0A; $5E = $47 = $20 */
    else {
        AUD_RUN(0x11BE, 0x11C2);
        if (c == 6) { AUD_TAKEN(); AUD_RUN(0x11D6, 0x11E0); }   /* X = $0C */
        else AUD_RUN(0x11C2, 0x11CC);           /* X = $0E */
    }
    AUD_RUN(0x11E7, 0x11ED);
    if (hi(h->ptr)) {
        AUD_RUN(0x11ED, 0x11F1);
        if (--h->cnt) {
            AUD_TAKEN(); AUD_RUN(0x1258, 0x125C);
            if (!S.ff) { AUD_RUN(0x125C, 0x125F); hold(c); AUD_RUN(0x125F, 0x1262); slide_peek(c); }
            else AUD_TAKEN();
        } else if (events(c)) {
            reset_channel(c);                   /* an effect track ran into its end without the lookahead */
        }
    } else AUD_TAKEN();
    AUD_RUN(0x1262, 0x1266); AUD_TAKEN(); AUD_RUN(0x1282, 0x1284);
    global_fades_skipped();
    AUD_RUN(0x1309, 0x1316);                    /* $1287 = 1; X, $47 from $1288/$1289 */
    out_loop(c, 1);
    S.fx_flag = f;
}

/* ------------------------------------------------------------------ between music ticks ($1827) */
static uint16_t interp(uint16_t step, uint16_t base)   /* $1882-$189F (up to its return) */
{
    int neg = (step & 0x8000) != 0;
    AUD_RUN(0x1882, 0x1889); sign_tail(neg);   /* $15E5: |step| */
    AUD_RUN(0x1889, 0x189B); sign_tail(neg);    /* times $51; $15E5: the sign back */
    AUD_RUN(0x189B, 0x18A0);
    uint16_t a = neg ? (uint16_t)(0u - step) : step;
    uint16_t m = (uint16_t)((a >> 8) * S.mus_acc + (((a & 0xFF) * (unsigned)S.mus_acc) >> 8));
    if (neg) m = (uint16_t)(0u - m);
    return (uint16_t)(base + m);
}

static void between(int c)                     /* $1827 (up to its return) */
{
    aud_chan *h = &S.ch[c];
    int flag = 0;
    AUD_RUN(0x1827, 0x182D);
    if (h->trem_depth) {
        AUD_RUN(0x182D, 0x1833);
        if (h->trem_delay == h->trem_cnt) {
            flag = 1;
            uint8_t a = u8(((S.mus_acc * (unsigned)h->trem_rate) >> 8) + h->trem_phase);
            AUD_RUN(0x1833, 0x1836); AUD_RUN(0x18A0, 0x18B0);   /* $18A0: the phase now */
            uint8_t t = u8(a << 1);
            if (a & 0x80) { AUD_RUN(0x18B0, 0x18B2); t ^= 0xFF; } else AUD_TAKEN();
            AUD_RUN(0x18B2, 0x18B8);
            volume(c, (uint8_t)(((t * (unsigned)h->trem_depth) >> 8) ^ 0xFF));
        } else AUD_TAKEN();
    } else AUD_TAKEN();
    uint16_t pan = h->pan;
    AUD_RUN(0x1836, 0x1843);                    /* the pan to $10 */
    if (h->panfade_n) { flag = 1; AUD_RUN(0x1843, 0x184D); pan = interp(h->pan_step, pan); }
    else AUD_TAKEN();
    AUD_RUN(0x184D, 0x1850);
    if (flag) { AUD_RUN(0x1850, 0x1853); write_vol_pan(c, pan); }
    else AUD_TAKEN();
    flag = 0;
    AUD_RUN(0x1853, 0x1858); AUD_RUN(0x15C8, 0x15D3);
    uint16_t w = h->note;
    AUD_RUN(0x1858, 0x185C);
    if (h->slide_n) {
        AUD_RUN(0x185C, 0x1860);
        if (!h->slide_delay) { flag = 1; AUD_RUN(0x1860, 0x186A); w = interp(h->slide_step, w); }
        else AUD_TAKEN();
    } else AUD_TAKEN();
    AUD_RUN(0x186A, 0x186E);
    if (h->vib_depth) {
        AUD_RUN(0x186E, 0x1874);
        if (h->vib_delay == h->vib_cnt) {
            uint8_t ph = u8(((S.mus_acc * (unsigned)h->vib_rate) >> 8) + h->vib_phase);
            AUD_RUN(0x1874, 0x1882);            /* the phase now */
            vib_pitch(c, w, ph, h->vib_depth);
            return;
        }
        AUD_TAKEN();
    } else AUD_TAKEN();
    AUD_RUN(0x1823, 0x1826);
    if (flag) { AUD_TAKEN(); AUD_RUN(0x181E, 0x1821); pitch(c, w); }
    else AUD_RUN(0x1826, 0x1827);
}

/* ------------------------------------------------------------------ command channels */
void aud_seq_push(int port, uint8_t v)
{
    aud_port *p = &S.port[port & 3];
    if (p->qn == AUD_FIFO) {                     /* full: the oldest pending value is superseded */
        aud_counts.commands_lost++;
        p->qh = (p->qh + 1) % AUD_FIFO;
        p->qn--;
    }
    p->q[(p->qh + p->qn) % AUD_FIFO] = v;
    p->qn++;
}

static void fx_fade_start(int k, uint8_t v)    /* $09BE: effect volume fade over 16 * (v & 15) ticks (up to its return) */
{
    int c = 4 + k;
    unsigned b;                                 /* $0A1E / $09F2 / $09C6: the same code per channel */
    AUD_RUN(0x09BE, 0x09C2);
    if (k == 1) { AUD_TAKEN(); b = 0x0A1E; }
    else {
        AUD_RUN(0x09C2, 0x09C6);
        if (k == 2) { AUD_TAKEN(); b = 0x09F2; } else b = 0x09C6;
    }
    run_at(b, b + 5u);
    if (c >= S.n || S.fx_fade[k - 1]) { AUD_TAKEN(); run_at(b + 0x2Bu, b + 0x2Cu); return; }
    run_at(b + 5u, b + 0x1Fu);                  /* the length; the flag; 0 - the volume */
    aud_chan *h = &S.ch[c];
    uint8_t n = u8((v & 0x0F) << 4);
    h->volfade_n = n;
    S.fx_fade[k - 1] = 1;
    h->vol_step = sub_step(0, hi(h->vol), n);
    h->vol_target = 0;
    run_at(b + 0x1Fu, b + 0x2Cu);               /* the step; the target 0 */
}

static void port_latch(int k, uint8_t v)       /* $098D-$0A74: what the driver does with the value it read */
{
    AUD_RUN(0x098D, 0x0991);
    if (v & 0x80) {
        AUD_RUN(0x0991, 0x0994); AUD_RUN(0x0A4A, 0x0A4E);
        int special = 0;
        if (k == 0) {
            AUD_RUN(0x0A4E, 0x0A51);
            static const uint8_t sv[4] = {0xFF, 0xFE, 0xF0, 0xF1};
            static const uint16_t at[5] = {0x0A51, 0x0A55, 0x0A59, 0x0A5D, 0x0A61};
            for (int i = 0; i < 4 && !special; i++) {
                if (v == sv[i]) { special = 1; AUD_RUN(at[i], at[i] + 2); AUD_TAKEN(); }
                else if (i < 3) AUD_RUN(at[i], at[i + 1]);
                else AUD_RUN(0x0A5D, 0x0A61);   /* the branch not taken, on at $0A64 */
            }
            if (special) AUD_RUN(0x0A61, 0x0A64);
            else AUD_RUN(0x0A64, 0x0A65);
        } else AUD_TAKEN();
        if (!special) {
            AUD_RUN(0x0A65, 0x0A6A);
            S.b7[k] = v & 0x7F;
            if ((k == 0 ? S.song : S.fx_cur[k - 1]) == 0) {
                AUD_RUN(0x0A6A, 0x0A6C); AUD_TAKEN(); AUD_RUN(0x0A6F, 0x0A75);
                S.lat[k] = S.prev[k];
            } else { AUD_RUN(0x0A6A, 0x0A6F); AUD_RUN(0x09B1, 0x09B2); }   /* the branch not taken; on at $09B1, which returns */
            return;
        }
    } else {
        AUD_TAKEN(); AUD_RUN(0x0994, 0x0999);
        if (k != 0) {
            AUD_RUN(0x0999, 0x099D);
            if (v >= 0x70) {
                AUD_TAKEN();
                fx_fade_start(k, v);
                return;
            }
        } else AUD_TAKEN();
    }
    AUD_RUN(0x099D, 0x09AA);                    /* the latch: $00+X, $6B+X, $1C+X */
    S.lat[k] = v; S.b7_last[k] = 0; S.b7[k] = 0;
    if (k == 0) { AUD_RUN(0x09AA, 0x09B2); S.cpu_fade = 0; S.cpu_fade_lvl = 0; S.cpu_fade2 = 0; }
    else { AUD_TAKEN(); AUD_RUN(0x09B2, 0x09BE); S.fx_fade[k - 1] = 0; }
}

static void port_read(int k)                   /* $0982: the channel's value as presented at this tick */
{
    aud_port *p = &S.port[k];
    if (p->qn) { p->latch = p->q[p->qh]; p->qh = (p->qh + 1) % AUD_FIFO; p->qn--; }
    uint8_t lat = S.lat[k], b7 = S.b7[k], fd = k ? S.fx_fade[k - 1] : 0;
    port_latch(k, p->latch);
    if (aud_read_hook)                           /* a read that changed the port state: a command */
        aud_read_hook(k, p->latch, lat != S.lat[k] || b7 != S.b7[k] || fd != (k ? S.fx_fade[k - 1] : 0));
}

static void fx_start_logic(int k)              /* $0E5D / $0EFD / $0F9A (up to its return) */
{
    int c = 4 + k;
    if (c >= S.n) return;
    uint8_t v;
    unsigned o = fxo[k], o2 = fxo2[k];
    run_at(0x0E5Du + o, 0x0E62u + o);
    if (S.fx_delay[k - 1]) {
        AUD_TAKEN(); run_at(0x0E77u + o, 0x0E80u + o);   /* the delay - 1 */
        if (--S.fx_delay[k - 1]) { run_at(0x0E80u + o, 0x0E81u + o); return; }
        AUD_TAKEN(); run_at(0x0E81u + o, 0x0E92u + o);   /* $09+k-1 = $05+k-1 = the latch; $2A.. */
        v = S.lat[k];
        S.fx_copy[k - 1] = v;
        S.fx_cur[k - 1] = v;
        if (!v) { AUD_TAKEN(); fx_silence(k); return; }
        run_at(0x0E92u + o, 0x0E98u + o);
        reset_channel(c);
        run_at(0x0E98u + o, 0x0EA4u + o);       /* the start pointer */
        S.ch[c].ptr = BW(S.lay.fx_start[k - 1] + 2u * v);
        return;
    }
    run_at(0x0E62u + o, 0x0E68u + o);
    v = S.lat[k];
    if (v == S.fx_cur[k - 1]) { AUD_TAKEN(); run_at(0x0EE4u + o2, 0x0EE5u + o2); return; }
    run_at(0x0E68u + o, 0x0E6Cu + o);
    if (!((v - 0x40) & 0x80)) {
        run_at(0x0E6Cu + o, 0x0E6Fu + o); AUD_RUN(0x0EF9, 0x0EFC);
        keyoff_music();
        return;
    }
    AUD_TAKEN();
    fx_rearm(k);
}

static void fx_fade_end(int k)                 /* $0BC7 (up to its return) */
{
    int c = 4 + k;
    AUD_RUN(0x0BC7, 0x0BCC);
    if (S.ch[c].volfade_n) { AUD_TAKEN(); AUD_RUN(0x0BC6, 0x0BC7); return; }
    AUD_RUN(0x0BCC, 0x0BF2);                    /* the port's latches and the channel's pointer 0 */
    S.fx_fade[k - 1] = 0; S.lat[k] = 0; S.fx_copy[k - 1] = 0; S.fx_cur[k - 1] = 0; S.prev[k] = 0;
    S.b7_last[k] = 0;
    S.ch[c].ptr = 0;
    if (k == 1) { AUD_TAKEN(); AUD_RUN(0x0C04, 0x0C07); fx_silence(1); AUD_RUN(0x0C07, 0x0C09); }
    else {
        AUD_RUN(0x0BF2, 0x0BF6);
        if (k == 2) { AUD_TAKEN(); AUD_RUN(0x0BFD, 0x0C00); fx_silence(2); AUD_RUN(0x0C00, 0x0C04); }
        else { AUD_RUN(0x0BF6, 0x0BF9); fx_silence(3); AUD_RUN(0x0BF9, 0x0BFD); }
    }
    AUD_RUN(0x0C09, 0x0C0E);
    reset_channel(c);
    AUD_RUN(0x0C0E, 0x0C0F);
}

static void set_mode(uint8_t m)                /* $0C9C / $0C90 / $0C96 (up to its return) */
{
    if (m == 1) AUD_RUN(0x0C9C, 0x0CA0);
    else if (m == 0) AUD_RUN(0x0C90, 0x0C96);
    else AUD_RUN(0x0C96, 0x0C9C);
    AUD_RUN(0x0CA0, 0x0CA8);                    /* the key-off of all */
    S.mode = m; S.kof |= 0xFF;
}

static void mono(int on)                       /* $0C2A / $0C77 (up to its return) */
{
    if (on) AUD_RUN(0x0C2A, 0x0C77); else AUD_RUN(0x0C77, 0x0C90);
    S.mono = (uint8_t)on;
    if (on)
        for (int c = 0; c < S.n && c < 8; c++) S.ch[c].pan = 0x0A00;
}

static void bend(int k, uint8_t a)             /* $0D77-$0E51 */
{
    int c = 4 + k;
    if (c >= S.n) return;
    aud_chan *h = &S.ch[c];
    unsigned b;                                 /* $0D86 / $0DCC / $0E11: the same code per channel */
    if (k == 2) { AUD_RUN(0x0D77, 0x0D7F); AUD_TAKEN(); b = 0x0DCC; }
    else if (k == 1) { AUD_RUN(0x0D77, 0x0D83); AUD_TAKEN(); b = 0x0D86; }
    else { AUD_RUN(0x0D77, 0x0D86); b = 0x0E11; }
    run_at(b, b + 0x0Du);                       /* the register */
    if (!h->bend_hi) {                          /* the voice's pitch read back from the DSP ($0E55) */
        run_at(b + 0x0Du, b + 0x10u); AUD_RUN(0x0E55, 0x0E5C);
        run_at(b + 0x10u, b + 0x18u); AUD_RUN(0x0E55, 0x0E5C);
        run_at(b + 0x18u, b + 0x1Cu);
        h->bend_hi = hi(S.vo[c].pitch); h->bend_lo = (uint8_t)S.vo[c].pitch;
    } else AUD_TAKEN();
    const uint16_t p = (uint16_t)((h->bend_hi << 8 | h->bend_lo) + 32u * a);
    run_at(b + 0x1Cu, b + 0x3Eu); CALL_0B78(16u * (unsigned)c + 3u, hi(p));   /* the cached pitch + 32 a */
    run_at(b + 0x3Eu, b + 0x43u); CALL_0B78(16u * (unsigned)c + 2u, (uint8_t)p);
    if (k == 1) AUD_RUN(0x0DC9, 0x0DCC);
    else if (k == 2) AUD_RUN(0x0E0F, 0x0E11);
    AUD_RUN(0x0E54, 0x0E55);
    set_pitch(c, p);
}

static void b7_logic(int k)                    /* $0D23 (up to its return) */
{
    uint8_t a = S.b7[k];
    AUD_RUN(0x0D23, 0x0D27);
    if (!a) { AUD_TAKEN(); AUD_RUN(0x0D20, 0x0D23); AUD_RUN(0x0E54, 0x0E55); return; }
    AUD_RUN(0x0D27, 0x0D2B);
    if (a == S.b7_last[k]) { AUD_TAKEN(); AUD_RUN(0x0D20, 0x0D23); AUD_RUN(0x0E54, 0x0E55); return; }
    AUD_RUN(0x0D2B, 0x0D31);
    S.b7_last[k] = a;
    if (k) { AUD_TAKEN(); bend(k, a); return; }
    AUD_RUN(0x0D31, 0x0D35);
    if (a == 0x01) { AUD_RUN(0x0D35, 0x0D38); mono(1); return; }
    AUD_TAKEN();
    static const uint8_t sv[7] = {0x02, 0x03, 0x04, 0x05, 0x10, 0x11, 0x12};
    static const uint16_t stub[7] = {0x0D0B, 0x0D0E, 0x0D11, 0x0D14, 0x0D1A, 0x0D1D, 0x0D17};   /* each goes on at its routine */
    for (int i = 0; i < 7; i++) {
        run_at(0x0D38u + 4u * (unsigned)i, 0x0D3Cu + 4u * (unsigned)i);
        if (a != sv[i]) continue;
        AUD_TAKEN(); run_at(stub[i], stub[i] + 3u);
        switch (a) {
        case 0x02: mono(0); return;
        case 0x03: set_mode(1); return;
        case 0x04: set_mode(0); return;
        case 0x05: set_mode(2); return;
        default: break;
        }
        uint8_t m = a == 0x10 ? 0 : a == 0x11 ? 2 : 1;   /* $0CB0 / $0CB6 / $0CBE: stop if in mode m */
        if (a == 0x10) AUD_RUN(0x0CB0, 0x0CB4);
        else if (a == 0x11) AUD_RUN(0x0CB6, 0x0CBC);
        else AUD_RUN(0x0CBE, 0x0CC4);
        if (S.mode != m) { AUD_TAKEN(); AUD_RUN(0x0CD7, 0x0CD8); return; }
        if (a == 0x10) AUD_RUN(0x0CB4, 0x0CB6);
        else if (a == 0x11) AUD_RUN(0x0CBC, 0x0CBE);
        AUD_RUN(0x0CC4, 0x0CCC);
        echo_off();
        AUD_RUN(0x0CCC, 0x0CD7);                /* $00 $08 $04 = 0 */
        S.lat[0] = 0; S.last0 = 0; S.song = 0;
        keyoff_music();
        AUD_RUN(0x0CD7, 0x0CD8);
        return;
    }
    AUD_RUN(0x0D54, 0x0D59);
    int fade = a >= 0x30;
    if (fade) AUD_TAKEN();
    else {
        AUD_RUN(0x0D59, 0x0D5D);
        if (a < 0x20) { AUD_TAKEN(); fade = 1; }
    }
    if (!fade) {                               /* $0CEA: master-volume fade to 0 */
        AUD_RUN(0x0D5D, 0x0D5F);
        AUD_RUN(0x0CEA, 0x0CEF);
        if (S.cpu_fade2) { AUD_TAKEN(); AUD_RUN(0x0D0A, 0x0D0B); return; }
        AUD_RUN(0x0CEF, 0x0D03);                /* the length; the target 0 */
        S.mvol_n = B(S.lay.fade + (a & 0x0F));
        S.mvol_tgt = 0;
        S.mvol_step = sub_step(0, hi(S.mvol), S.mvol_n);
        S.cpu_fade2 = 1;
        AUD_RUN(0x0D03, 0x0D0B);                /* $0CE8 = 1 */
        return;
    }
    AUD_RUN(0x0D5F, 0x0D77); AUD_RUN(0x0E54, 0x0E55);   /* $0D5F: fade out and stop */
    unsigned t = a & 0x0F;
    int cflag = t >= 7;
    uint8_t r = u8((int)t - 7);
    r = u8(r + 2 + cflag);
    S.fade_speed = r; S.fade_speed0 = r;
    S.cpu_fade = 1;
    S.cpu_fade_lvl = hi(S.mvol);
}

static void cpu_fade_step(void)                /* $0B83, every second music tick (up to its return) */
{
    AUD_RUN(0x0B83, 0x0B88);
    S.ticks &= 1;
    if (S.ticks) { AUD_TAKEN(); AUD_RUN(0x0BC6, 0x0BC7); return; }
    for (;;) {
        uint8_t a = u8(S.cpu_fade_lvl - 2);
        AUD_RUN(0x0B88, 0x0B90);
        if (a < 0x30) {
            AUD_RUN(0x0B90, 0x0B93);
            echo_off();
            AUD_RUN(0x0B93, 0x0B99);            /* $21 = 0 */
            if (aud_timed) aud_fe_clear_in(0x03, aud_t + 4);   /* the write to $00F1: ports 0 and 1 read 0 from it */
            S.cpu_fade = 0;
            S.port[0].latch = 0; S.port[1].latch = 0;
            AUD_RUN(0x0B99, 0x0BA1);
            for (int c = 5; c <= 7 && c < S.n; c++) {
                reset_channel(c);
                if (c == 5) AUD_RUN(0x0BA1, 0x0BA6); else if (c == 6) AUD_RUN(0x0BA6, 0x0BAB);
            }
            AUD_RUN(0x0BAB, 0x0BB3);            /* $22 = $59 = 0 */
            S.cpu_fade_lvl = 0;
            S.mvol &= 0x00FF;
            break;
        }
        AUD_TAKEN(); AUD_RUN(0x0BB3, 0x0BC0);
        S.cpu_fade_lvl = a;
        S.mvol = (uint16_t)(a << 8 | (S.mvol & 0xFF));
        if (--S.fade_speed == 0) break;
        AUD_TAKEN();
    }
    AUD_RUN(0x0BC0, 0x0BC7);                    /* $0B7F: = $0B81 */
    S.fade_speed = S.fade_speed0;
}
#undef AT

static void tick_entry(void)                   /* $10F7 */
{
    uint8_t y = S.last0, a = S.lat[0];
    S.last0 = a;
    AUD_RUN(0x10F7, 0x1101);
    if (a == 0xF0) { AUD_TAKEN(); AUD_RUN(0x10EE, 0x10F1); keyoff_music(); return; }
    AUD_RUN(0x1101, 0x1105);
    if (a != 0xF1) {
        if (a == 0xFE || a == 0xFF) return;    /* the loader: taken at the port by the front-end (untimed) */
        AUD_RUN(0x1105, 0x1109); AUD_TAKEN();
        AUD_RUN(0x110F, 0x1113); AUD_TAKEN();
        AUD_RUN(0x1116, 0x111A);
        if (a >= 0x30) { AUD_TAKEN(); AUD_RUN(0x10EE, 0x10F1); keyoff_music(); return; }
        AUD_RUN(0x111A, 0x111E);
        if (y != a) { AUD_RUN(0x111E, 0x1121); song_start(a); return; }
    }
    AUD_TAKEN();
    AUD_RUN(0x1121, 0x1125);
    if (!S.song) { AUD_TAKEN(); AUD_RUN(0x10ED, 0x10EE); return; }
    aud_seq_music_core();
}

static void music_pass(void)                   /* $08EC-$0966 */
{
    S.fx_flag = 0;
    tick_entry();
    if (S.mode != 1) {
        if (S.mode != 2) {
            S.fx_flag = 1;
            port_read(1); fx_start_logic(1); b7_logic(1); if (S.fx_fade[0]) fx_fade_end(1);
            port_read(2); fx_start_logic(2); b7_logic(2); if (S.fx_fade[1]) fx_fade_end(2);
        }
        S.fx_flag = 1;
        port_read(3); fx_start_logic(3); b7_logic(3); if (S.fx_fade[2]) fx_fade_end(3);
    }
    S.ticks++;
    if (S.cpu_fade) cpu_fade_step();
    port_read(0);
    b7_logic(0);
    S.music_ticks++;
}

/* ------------------------------------------------------------------ the timer and the flush to the mixer */
static void flush(void)                        /* $084D-$086F, after the pass */
{
    uint32_t off = S.kof | S.kof_now;
    if (aud_timed) off = S.kon = 0;             /* the writes themselves have their times */
    if (off) aud_mix_keyoff(off);
    if (S.kon) aud_mix_keyon(S.kon);
    S.dsp_non = S.non;
    if (!(S.ramp & 0x80)) {
        S.dsp_flg = S.flg;
        if (S.ramp == S.edl) {
            S.dsp_eon = S.eon; S.dsp_efb = S.efb;
            S.dsp_evol_r = (int8_t)hi(S.evol_r); S.dsp_evol_l = (int8_t)hi(S.evol_l);
        }
    }
    S.kon = 0; S.kof = 0; S.kof_now = 0;
}

void aud_seq_timer_tick(void)
{
    if (!S.running) return;
    if (S.ff) {                                /* fast-forward: passes back to back, no key-on */
        for (int i = 0; i < 64 && S.ff; i++) music_pass();
        flush();
        return;
    }
    unsigned a = S.fx_acc + 32u;
    S.fx_acc = (uint8_t)a;
    if (a > 0xFF) {
        if (S.mode != 1) {
            if (S.mode == 0) { if (S.n > 5) aud_seq_effect_tick(5); if (S.n > 6) aud_seq_effect_tick(6); }
            if (S.n > 7) aud_seq_effect_tick(7);
        }
        if (S.ramp != S.edl) S.ramp++;
    }
    unsigned m = S.mus_acc + (unsigned)hi(S.tempo);
    S.mus_acc = (uint8_t)m;
    if (m > 0xFF) music_pass();
    else if (S.song)
        for (int c = 0; c < S.n; c++)
            if (hi(S.ch[c].ptr)) between(c);
    flush();
}

/* ------------------------------------------------------------------ the driver on the time line
 * Timed mode: the driver's main loop ($0846-$0981) as it runs on the sound clock. aud_t is the driver's time; each
 * part of the loop charges the cycles of the driver's code for the path it takes (AUD_RUN). The loop takes timer ticks
 * from its counter Y at a time (the counter holds the ticks since its last read): the effect clock adds 32 Y and the
 * music clock tempo x Y (low bytes, as the multiplication leaves them), so a driver that is late takes several ticks in one
 * iteration, as the original does. The only steps that need the CPU side are its command-port reads ($0982, two
 * reads until they agree); the front-end gives the value each port showed at the read's cycle. */
enum { PH_OFF, PH_POLL, PH_READ, PH_LOADER };
void (*aud_read_hook)(int k, uint8_t v, int changed);
/* where the program stands; own: a command of content, not of the game, stands on the port; wrote: the game has written since; took, hidden:
 * the game's last command on port 0, and that it went to the pack's song */
static struct { int ph, rd_port, loader_cmd; uint64_t tick0, ticks_taken; uint8_t own[4], wrote[4], took, hidden; } drv;
int (*aud_port0)(uint8_t v);
void aud_seq_own(int k) { drv.wrote[k & 3] = 0; }
void aud_seq_wrote(int k) { drv.wrote[k & 3] = 1; }
static uint8_t meant(int k, uint8_t v)          /* what the port says to the program: the game's value, unless content has spoken since or plays the song itself */
{
    aud_port *p = &S.port[k];
    if (p->qn) { p->latch = p->q[p->qh]; p->qh = (p->qh + 1) % AUD_FIFO; p->qn--; drv.own[k] = 1; }
    else if (drv.wrote[k]) drv.own[k] = 0;
    if (drv.own[k]) return p->latch;
    if (k) return v;
    if (v != drv.took) { drv.took = v; drv.hidden = (uint8_t)(aud_port0 && aud_port0(v)); }
    return drv.hidden ? 0 : v;
}
#define ph drv.ph
#define rd_port drv.rd_port
#define loader_cmd drv.loader_cmd                /* the loader command ($FF/$FE) the program left its loop for */
#define tick0 drv.tick0
#define ticks_taken drv.ticks_taken
void aud_seq_time_state(aud_io io) { io(&drv, sizeof drv); }
void aud_seq_from_plain(void)                  /* what was said and not yet heard is taken as content's: first in, first out */
{
    memset(&drv, 0, sizeof drv);
    drv.took = S.port[0].latch;
}
void aud_seq_to_plain(const uint8_t shown[4])
{
    for (int k = 0; k < 4; k++) if (!drv.own[k]) S.port[k].latch = !k && drv.hidden ? 0 : shown[k];
    memset(&drv, 0, sizeof drv);
}
void aud_seq_anew(uint64_t t)
{
    aud_t = t;
    tick0 = t; ticks_taken = 0;
    ph = S.running ? PH_POLL : PH_OFF;
}
const char *aud_seq_time_odd(void) { return ph < PH_OFF || ph > PH_LOADER || rd_port < 0 || rd_port > 3 ? "the sound program stands nowhere" : NULL; }
const char *aud_seq_odd(int voices)
{
    if (S.n < 1 || S.n > voices) return "it has more channels than there are";
    for (int k = 0; k < 4; k++)
        if (S.port[k].qh < 0 || S.port[k].qh >= AUD_FIFO || S.port[k].qn < 0 || S.port[k].qn > AUD_FIFO) return "the commands that wait are out of range";
    return NULL;
}

uint64_t aud_seq_tick0(void) { return tick0; }

static uint64_t ticks_upto(uint64_t r)          /* timer-0 ticks that have happened by cycle r */
{
    return r < tick0 + 2048u ? 0 : (r - tick0) / 2048u;
}

static void loop_head(void);
static void pass_tail(void);
static void pass_after_tick(void);

static void pass_begin(void)                    /* $08EC up to the first command-port read */
{
    AUD_RUN(0x08EC, 0x08F3);
    S.fx_flag = 0;
    uint8_t a = S.lat[0];
    if (a == 0xFF || a == 0xFE) {               /* $10F7: the loader ($1940), with the CPU's next upload */
        S.last0 = a;
        if (a == 0xFE) AUD_RUN(0x10F7, 0x110C);
        else { AUD_RUN(0x10F7, 0x1109); AUD_TAKEN(); AUD_RUN(0x110F, 0x1116); AUD_RUN(0x1042, 0x1045); }
        loader_cmd = a;
        S.running = 0;
        ph = PH_LOADER;
        return;
    }
    tick_entry();
    pass_after_tick();
}

static void pass_after_tick(void)               /* $08F3: back from $10F7 */
{
    AUD_RUN(0x08F3, 0x08F9);
    if (S.mode == 1) { AUD_TAKEN(); pass_tail(); return; }
    AUD_RUN(0x08F9, 0x08FD);
    if (S.mode == 2) { AUD_TAKEN(); AUD_RUN(0x0935, 0x093E); S.fx_flag = 1; rd_port = 3; ph = PH_READ; return; }
    AUD_RUN(0x08FD, 0x0906);
    S.fx_flag = 1;
    rd_port = 1;
    ph = PH_READ;
}

static void pass_tail(void)                     /* $0953: the pass counter, the CPU fade, up to the port-0 read */
{
    AUD_RUN(0x0953, 0x0959);
    S.ticks++;
    if (S.cpu_fade) { AUD_RUN(0x0959, 0x095C); cpu_fade_step(); }
    else AUD_TAKEN();
    AUD_RUN(0x095C, 0x0961);
    rd_port = 0;
    ph = PH_READ;
}

static void pass_after_read(int k)              /* what follows the read of port k, up to the next read */
{
    if (k == 0) {
        AUD_RUN(0x0961, 0x0966);
        b7_logic(0);
        S.music_ticks++;
        AUD_RUN(0x0966, 0x0969);
        loop_head();
        return;
    }
    static const uint16_t at[4] = {0, 0x0906, 0x0920, 0x093E};   /* where $0E5D / $0EFD / $0F9A are called */
    uint16_t a = at[k];
    AUD_RUN(a, a + 3);
    fx_start_logic(k);
    AUD_RUN(a + 3, a + 8);
    b7_logic(k);
    AUD_RUN(a + 8, a + 16);
    if (S.fx_fade[k - 1]) { AUD_RUN(a + 16, a + 21); fx_fade_end(k); }
    else AUD_TAKEN();
    if (k == 1) { AUD_RUN(0x091B, 0x0920); rd_port = 2; ph = PH_READ; }
    else if (k == 2) { AUD_RUN(0x0935, 0x093E); S.fx_flag = 1; rd_port = 3; ph = PH_READ; }
    else pass_tail();
}

static void between_all(void)                   /* $0969-$0981: an iteration without a music pass */
{
    AUD_RUN(0x0969, 0x096D);
    if (!S.song) AUD_TAKEN();
    else {
        AUD_RUN(0x096D, 0x0972);
        for (int c = 0; c < 8; c++) {
            AUD_RUN(0x0972, 0x0976);
            if (c < S.n && hi(S.ch[c].ptr)) { AUD_RUN(0x0976, 0x0979); between(c); }
            else AUD_TAKEN();
            AUD_RUN(0x0979, 0x097F);
            if (c < 7) AUD_TAKEN();
        }
    }
    AUD_RUN(0x097F, 0x0982);
}

static uint8_t direct(uint8_t at)               /* the driver's variables that the flush writes to the chip ($1911-$191A) */
{
    switch (at) {
    case 0x45: return (uint8_t)S.kon;
    case 0x46: return (uint8_t)S.kof;
    case 0x48: return S.flg;
    case 0x49: return (uint8_t)S.non;
    case 0x4A: return (uint8_t)S.eon;
    case 0x4E: return S.efb;
    case 0x61: return hi(S.evol_l);
    case 0x63: return hi(S.evol_r);
    }
    return 0;                                   /* $0E, $4B: never set */
}
static void flush_timed(void)                   /* $084D-$087B: the voice-register flush, then up to the poll */
{
    AUD_RUN(0x084D, 0x084F);
    for (int y = 10; y >= 1; y--) {
        int write;
        AUD_RUN(0x084F, 0x0853);
        if (y == 5) { AUD_TAKEN(); write = -1; }
        else {
            AUD_RUN(0x0853, 0x0855);
            if (y > 5) { AUD_TAKEN(); write = 1; }
            else {
                AUD_RUN(0x0855, 0x085A);
                if (S.ramp != S.edl) { AUD_TAKEN(); write = 0; } else write = -1;
            }
        }
        if (write < 0) {                        /* $085A: when bit 7 of $4C is set */
            AUD_RUN(0x085A, 0x085D);
            if (S.ramp & 0x80) { AUD_TAKEN(); write = 0; } else write = 1;
        }
        if (write) { OUT(0x085D, 0x0868, B(0x1906u + (unsigned)y), direct(B(0x1910u + (unsigned)y))); AUD_RUN(0x085D, 0x086B); }
        AUD_RUN(0x086B, 0x086D);
        if (y > 1) AUD_TAKEN();
    }
    flush();
    AUD_RUN(0x086D, 0x087C);                    /* the noise shift register */
    ph = PH_POLL;
}

static void loop_head(void)                     /* $0846: fast-forward goes straight to the next pass */
{
    AUD_RUN(0x0846, 0x084A);
    if (S.ff) { AUD_RUN(0x084A, 0x084D); pass_begin(); return; }
    AUD_TAKEN();
    flush_timed();
}

static void iteration(uint8_t y)                /* $0881-$08EA with the Y ticks the poll took */
{
    AUD_RUN(0x0881, 0x088C);
    unsigned a = S.fx_acc + ((32u * y) & 0xFFu);
    S.fx_acc = (uint8_t)a;
    if (a > 0xFF) {
        AUD_RUN(0x088C, 0x0892);
        if (S.mode == 1) AUD_TAKEN();
        else {
            AUD_RUN(0x0892, 0x0896);
            if (S.mode == 2) AUD_TAKEN();
            else {
                AUD_RUN(0x0896, 0x08AE); if (S.n > 5) aud_seq_effect_tick(5);
                AUD_RUN(0x08AE, 0x08C2); if (S.n > 6) aud_seq_effect_tick(6);
            }
            AUD_RUN(0x08C2, 0x08DA); if (S.n > 7) aud_seq_effect_tick(7);
        }
        AUD_RUN(0x08DA, 0x08DF);
        if (S.ramp != S.edl) { AUD_RUN(0x08DF, 0x08E1); S.ramp++; }
        else AUD_TAKEN();
    } else AUD_TAKEN();
    AUD_RUN(0x08E1, 0x08EC);
    unsigned m = S.mus_acc + (((unsigned)hi(S.tempo) * y) & 0xFFu);
    S.mus_acc = (uint8_t)m;
    if (m > 0xFF) { pass_begin(); return; }
    AUD_TAKEN();
    between_all();
    loop_head();
}

void aud_seq_start_at(uint64_t t)               /* $0800-$0845 from the moment the entry is reached */
{
    aud_code_gen++;                             /* the code may have changed with the upload: costs anew */
    aud_t = t;
    AUD_RUN(0x0800, 0x0813);                    /* the stack; the four previous-value bytes */
    for (int x = 0; x < 0xE0; x++) {   /* the direct page cleared */
        AUD_RUN(0x0813, 0x0818);
        if (x < 0xDF) AUD_TAKEN();
    }
    AUD_RUN(0x0818, 0x081E);
    aud_seq_restart();                          /* the state (echo_setup charges $1526) */
    AUD_RUN(0x081E, 0x0827); CALL_0B78(0x0C, 0x60);
    AUD_RUN(0x0827, 0x082C); CALL_0B78(0x1C, 0x60);
    AUD_RUN(0x082C, 0x0833); CALL_0B78(0x5D, (uint8_t)S.lay.dir_page);
    AUD_RUN(0x0833, 0x0835);
    memset(drv.own, 0, sizeof drv.own); memset(drv.wrote, 0, sizeof drv.wrote); drv.took = drv.hidden = 0;
    aud_fe_clear_in(0x0F, aud_t + 4);   /* the write to $00F1: the input ports read 0 from its write cycle */
    AUD_RUN(0x0835, 0x0843);                    /* timer 0 target 16; tempo */
    uint64_t e = aud_t + 4;   /* the write to $00F1: timer 0 starts */
    AUD_RUN(0x0843, 0x0846);
    /* its first 128-cycle stage edge from the write's own cycle on (edges at 127): the write comes before that
     * cycle's timer step (the timer is advanced to the access cycle, then enabled, then the cycle steps it), so an
     * edge on the write's cycle already counts (duel_com_loss, 16th driver start: the write on an edge) */
    uint64_t b1 = e;
    b1 += (127u + 128u - (unsigned)(b1 % 128u)) % 128u;
    /* tick n is the 16th edge from b1 on: b1 + 1920 + 2048 (n - 1). The $FD read sees it from the next cycle on
     * (measured: attract's first driver run, passes 1-5, is exact only with tick0 = b1 - 127; b1 - 128 reads a
     * tick 8 cycles early at passes 3 and 5, b1 - 126 one turn late at pass 4) */
    tick0 = b1 - 127u;                          /* tick n is seen from tick0 + 2048 n on */
    ticks_taken = 0;
    loop_head();
}

void aud_seq_stop(void) { ph = PH_OFF; S.running = 0; }

int aud_seq_loader(void) { return ph == PH_LOADER ? loader_cmd : 0; }

void aud_seq_loader_return(uint64_t t)          /* $FE: back from $1940 and the port-3 handshake at $1B6C, at t */
{
    aud_t = t;
    S.running = 1;
    AUD_RUN(0x110F, 0x1113); AUD_TAKEN();       /* A = $FE: compared with $FF */
    AUD_RUN(0x1116, 0x111A); AUD_TAKEN();
    AUD_RUN(0x10EE, 0x10F1);
    keyoff_music();
    pass_after_tick();
}

int aud_seq_due_is_read(void) { return ph == PH_READ; }  /* (PH_LOADER: the front-end runs the loader) */

uint64_t aud_seq_due(void)
{
    if (ph == PH_READ) return aud_t + 8;        /* the second of the two reads */
    if (ph != PH_POLL) return AUD_NEVER;
    uint64_t want = tick0 + 2048u * (ticks_taken + 1), r = aud_t + 3;   /* the read of $00FD at its 4th cycle */
    if (r < want) r += (want - r + 7) / 8 * 8;  /* the poll loop: 8 cycles a turn */
    return r;
}

void aud_seq_step(void)
{
    if (ph == PH_POLL) {
        uint64_t r = aud_seq_due(), n = ticks_upto(r);
        uint8_t y = (uint8_t)((n - ticks_taken) & 0x0F);   /* the 4-bit counter, cleared by the read */
        ticks_taken = n;
        if (!y) { aud_t = r - 3 + 8; return; }
        aud_t = r - 3 + 6;   /* the read of $00FD; the branch not taken */
        iteration(y);
        return;
    }
    if (ph != PH_READ) return;
    int k = rd_port;
    /* $0982 reads port X at its 4th cycle, and so does the comparison at $0985: a read sees a CPU write from the
     * cycle after the write's on, like the loader's (story_password_loss run 21 pass 1253: the CPU's write logged in
     * the comparison's read cycle is not seen; aud_front.c: the reference runs whole instructions up to the CPU's access) */
    uint8_t v = aud_fe_in(k, aud_t + 3 - 1);
    if (aud_fe_in(k, aud_t + 8 - 1) != v) { aud_t += 14; return; }   /* read again */
    aud_t += 12;
    aud_fe_out(k, v, aud_t + 4);                /* $098A: the echo to port X */
    aud_fe_out_seen(k, aud_t + 4, aud_t + 5);   /* a 6-cycle instruction: the CPU sees it from its last cycle */
    aud_t += 6;
    uint8_t lat = S.lat[k], b7 = S.b7[k], fd = k ? S.fx_fade[k - 1] : 0;
    port_latch(k, meant(k, v));
    if (aud_read_hook)
        aud_read_hook(k, v, lat != S.lat[k] || b7 != S.b7[k] || fd != (k ? S.fx_fade[k - 1] : 0));
    pass_after_read(k);
}

void aud_seq_restart(void)                     /* $0800-$0843 */
{
    for (int c = 0; c < S.n; c++) {
        aud_chan *h = &S.ch[c];
        h->ptr = 0; h->cnt = 0; h->koff = 0; h->calls = 0; h->volfade_n = 0; h->panfade_n = 0;
        h->slide_n = 0; h->slide_delay = 0; h->vib_cnt = 0; h->vib_depth = 0; h->trem_cnt = 0; h->trem_depth = 0;
    }
    memset(S.lat, 0, sizeof S.lat);
    S.song = 0; memset(S.fx_cur, 0, sizeof S.fx_cur); S.last0 = 0; memset(S.fx_copy, 0, sizeof S.fx_copy);
    S.init_cnt = 0; S.ff = 0; memset(S.b7, 0, sizeof S.b7); memset(S.b7_last, 0, sizeof S.b7_last);
    S.ticks = 0; S.cpu_fade = 0; S.cpu_fade_lvl = 0; S.fx_flag = 0; S.mask29 = 0; S.seq = 0; S.loop = 0;
    S.fx_acc = 0; S.kon = 0; S.kof = 0; S.kof_now = 0; S.flg = 0; S.non = 0; S.eon = 0; S.ramp = 0; S.edl = 0;
    S.efb = 0; S.transpose = 0; S.mus_acc = 0; S.tempo = 0; S.tempo_n = 0; S.tempo_tgt = 0; S.tempo_step = 0;
    S.mvol = 0; S.mvol_n = 0; S.mvol_tgt = 0; S.mvol_step = 0; S.dirty = 0; S.percbase = 0; S.evol_l = 0;
    S.evol_r = 0; S.evol_step_l = 0; S.evol_step_r = 0; S.efade_n = 0; S.efade_tl = 0; S.efade_tr = 0;
    S.mode = 0;
    memset(S.prev, 0, sizeof S.prev);
    for (int k = 0; k < 4; k++) { S.port[k].latch = 0; S.port[k].qn = 0; S.port[k].qh = 0; }
    S.first_init = 1;
    echo_setup(1);
    S.flg |= 0x20;
    S.dsp_mvol_l = 0x60; S.dsp_mvol_r = 0x60;
    S.dir_page = (uint8_t)S.lay.dir_page;
    S.first_init = 0xF0;
    S.tempo = 0x1000;
    S.running = 1;
}
