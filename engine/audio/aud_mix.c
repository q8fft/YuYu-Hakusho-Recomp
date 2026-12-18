/* SPDX-License-Identifier: LGPL-2.1-or-later
 * This one file is not under the project's PolyForm Noncommercial licence: it follows SPC_DSP.cpp of snes_spc 0.9.0 by Shay
 * Green (blargg), http://www.slack.net/~ant/ (BRR decoding, interpolation, envelopes, the rate counter, noise, echo, output).
 * Copyright (C) 2007 Shay Green; changes and additions for this project Copyright (c) 2026 AthbiStudio. Free software under the
 * GNU Lesser General Public License, version 2.1 or (at your option) any later version: licenses/lgpl-2.1.txt, licenses/spc_dsp.txt.
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. */
/* aud_mix.c - the engine mixer: engine voices (aud_vout, set by the sequencer) rendered at the internal rate.
 *
 * It follows the hardware voice pipeline as far as the game's sound needs: BRR decoding from the
 * sound bank (DIR page of the content), 4-tap Gaussian interpolation, pitch counter, the shared rate counter for
 * ADSR / GAIN envelopes and noise, key-on delay, end-of-sample silence, voice volume, echo (delay buffer, 8-tap FIR,
 * feedback, echo volume) and master volume. The echo delay line is the mixer's own memory, not the sound bank.
 *
 * The chip makes a sample in 32 clocks and reads each register at a clock of its own, some of them for the sample after the
 * one it is making: so when a register was written decides from which sample on it is heard. aud_mix_sample works on the
 * registers as they were read (mregs). Two ways in:
 *   - the sequencer's values as they stand (the game without the original's slowness): everything written before a sample
 *     is heard in it, but for voice 0's sound, pitch and first envelope byte and voice 1's sound, which the chip has read
 *     a sample earlier;
 *   - aud_mix_post: a register, its value and the clock of the write; READ_AT says what that is heard from.
 * During development both were compared with a model of the chip that goes clock by clock, over the original's own writes. */
#include "aud_internal.h"

#include <stdlib.h>
#include <string.h>

extern const uint16_t aud_gauss[512];

enum { ENV_RELEASE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN };

typedef struct mvoice {
    int buf[24];               /* 12 decoded samples + a second copy for wrap-around */
    int buf_pos;
    int interp_pos;
    uint16_t brr_addr;
    int brr_offset;
    uint32_t own_pos;          /* the place in a pack's own sound */
    int kon_delay;
    int env, hidden_env, env_mode;
    int outx;                  /* the last output, after the envelope (diagnostics) */
} mvoice;

typedef struct mregs {         /* the registers as the chip has read them for this sample */
    uint8_t flg, flg_echo, flg_mute, efb, edl, esa, dir;   /* FLG is read at three clocks: noise and reset, echo writes, mute */
    uint8_t fir[8];
    uint32_t non, eon;
    int8_t evol_l, evol_r, mvol_l, mvol_r;
    uint8_t kon, kon_new, kof; /* posted writes only: the key registers as they stand */
} mregs;
typedef struct mwrite { uint32_t at; uint8_t reg, v, part; } mwrite;
enum { POSTS = 2048 };

typedef struct mixer {         /* one player's voices, noise and echo */
    mvoice *v;
    aud_vout *vo;              /* the voices' registers as read */
    mregs r;
    mwrite *q;                 /* writes that are not heard yet (player 0) */
    uint32_t nq, made;         /* how many; samples made since the start of the clock */
    aud_vout ahead[2];         /* what stood in voices 0 and 1 a sample ago */
    int posted;                /* the registers come from aud_mix_post */
    int nv, counter, every_other, noise;
    uint32_t kon_pending, kof_pending;
    uint8_t *echo_mem;
    int echo_hist[8][2];
    int hist_pos, echo_offset, echo_length;
} mixer;
static mixer mixers[AUD_PLAYERS];
#define M (mixers[aud_cur - aud_p])

static const unsigned rate_period[32] = {
    0x7801, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
    64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1
};
static const unsigned rate_offset[32] = {
    1, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536,
    0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 0, 0
};

uint32_t aud_mix_lost;         /* posted writes that found no room (must stay 0) */
int aud_mix_as_1_2;            /* checks: the voices' registers as release 1.2 read them, none of them a sample early */

static inline int fires(const mixer *m, int rate) { return ((unsigned)m->counter + rate_offset[rate]) % rate_period[rate] == 0; }
static inline int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

void aud_mix_init(int voices)
{
    aud_mix_free();
    M.nv = voices;
    M.v = (mvoice *)calloc((size_t)voices, sizeof(mvoice));
    M.vo = (aud_vout *)calloc((size_t)voices, sizeof(aud_vout));
    if (aud_cur == aud_p) M.q = (mwrite *)calloc(POSTS, sizeof(mwrite));
    M.echo_mem = (uint8_t *)calloc(0x10000, 1);
    aud_mix_reset();
}

void aud_mix_free(void)
{
    free(M.v);
    free(M.vo);
    free(M.q);
    free(M.echo_mem);
    memset(&M, 0, sizeof M);
}

void aud_mix_reset(void)
{
    mixer *m = &M;
    if (m->v) memset(m->v, 0, sizeof(mvoice) * (size_t)m->nv);
    if (m->vo) memset(m->vo, 0, sizeof(aud_vout) * (size_t)m->nv);
    memset(&m->r, 0, sizeof m->r);
    m->nq = 0; m->made = 0;
    if (m->posted) m->r.flg = m->r.flg_echo = m->r.flg_mute = 0xE0;   /* as the chip stands after a reset */
    if (m->echo_mem) memset(m->echo_mem, 0, 0x10000);
    memset(m->echo_hist, 0, sizeof m->echo_hist);
    m->counter = 0; m->every_other = 0; m->noise = 0x4000; m->kon_pending = 0; m->kof_pending = 0;
    m->hist_pos = 0; m->echo_offset = 0; m->echo_length = 0;
}

void aud_mix_keyon(uint32_t mask) { M.kon_pending |= mask; }
void aud_mix_keyoff(uint32_t mask) { M.kof_pending |= mask; }

/* ------------------------------------------------------------------ the registers as read */
/* the clocks (0-31 of the sample) at which the chip reads a voice's SRCN, PITCHL + ADSR1, PITCHH + ADSR2 / GAIN, VOLL, VOLR.
 * A voice's reads run on from one sample into the next: the first ones of voices 0 and 1 are for the next sample */
static const uint8_t READ_AT[8][5] = {{17, 21, 22, 31, 0}, {20, 0, 1, 2, 3}, {31, 3, 4, 5, 6}, {2, 6, 7, 8, 9},
    {5, 9, 10, 11, 12}, {8, 12, 13, 14, 15}, {11, 15, 16, 17, 18}, {14, 18, 19, 20, 21}};
static const uint8_t FIR_AT[8] = {22, 23, 23, 24, 24, 24, 25, 25};
enum { FIRST = 28 };                             /* the clock at which the count of a sample's clocks begins here */

static void post(mixer *m, int reg, int v, int part, int read, int later, uint32_t sample, int clock)
{
    if (m->nq == POSTS) { aud_mix_lost++; return; }
    m->q[m->nq++] = (mwrite){sample + (uint32_t)later + (clock > ((read - FIRST) & 31)), (uint8_t)reg, (uint8_t)v, (uint8_t)part};
}
void aud_mix_post(uint8_t reg, uint8_t v, uint64_t cycle)   /* player 0: a write to the chip at this cycle of the sound clock */
{
    mixer *m = &mixers[0];
    const uint32_t n = (uint32_t)(cycle / 32u) + 1u;
    const int clock = (int)(cycle % 32u), c = reg >> 4, k = reg & 15;
    if (c >= 8) return;
    if (k < 8) {
        int at, later = 0;
        switch (k) {
        case 4: at = READ_AT[c][0]; later = c < 2; break;
        case 2: case 5: at = READ_AT[c][1]; later = c < 1; break;
        case 3: at = READ_AT[c][2]; later = c < 1; break;
        case 6: case 7: at = c ? READ_AT[c][2] : 30; break;
        case 0: at = READ_AT[c][3]; break;
        default: at = READ_AT[c][4]; break;
        }
        post(m, reg, v, 0, at, later, n, clock);
        return;
    }
    if (k == 15) { post(m, reg, v, 0, FIR_AT[c], 0, n, clock); return; }
    switch (reg) {
    case 0x0C: case 0x2C: case 0x0D: post(m, reg, v, 0, 26, 0, n, clock); break;
    case 0x1C: case 0x3C: post(m, reg, v, 0, 27, 0, n, clock); break;
    case 0x3D: case 0x4D: case 0x5D: post(m, reg, v, 0, 28, 0, n, clock); break;
    case 0x4C: case 0x5C: post(m, reg, v, 0, 30, 0, n, clock); break;
    case 0x6D: post(m, reg, v, 0, 29, 0, n, clock); break;
    case 0x7D: post(m, reg, v, 0, 29, -1, n, clock); break;
    case 0x6C:
        post(m, reg, v, 0, 30, 0, n, clock);     /* noise clock, reset */
        post(m, reg, v, 1, 28, -1, n, clock);    /* echo writes */
        post(m, reg, v, 2, 27, 0, n, clock);     /* mute */
        break;
    }
}
static void heard(mixer *m, const mwrite *w)
{
    const int c = w->reg >> 4, k = w->reg & 15;
    const uint8_t v = w->v;
    mregs *r = &m->r;
    if (k < 8) {
        if (c >= m->nv) return;
        aud_vout *o = &m->vo[c];
        switch (k) {
        case 0: o->vol_l = (int8_t)v; break;
        case 1: o->vol_r = (int8_t)v; break;
        case 2: o->pitch = (uint16_t)((o->pitch & 0xFF00) | v); break;
        case 3: o->pitch = (uint16_t)((o->pitch & 0xFF) | v << 8); break;
        case 4: o->srcn = v; break;
        case 5: o->adsr1 = v; break;
        case 6: o->adsr2 = v; break;
        default: o->gain = v; break;
        }
        return;
    }
    if (k == 15) { r->fir[c] = v; return; }
    switch (w->reg) {
    case 0x0C: r->mvol_l = (int8_t)v; break;
    case 0x1C: r->mvol_r = (int8_t)v; break;
    case 0x2C: r->evol_l = (int8_t)v; break;
    case 0x3C: r->evol_r = (int8_t)v; break;
    case 0x4C: r->kon_new = v; break;
    case 0x5C: r->kof = v; break;
    case 0x6C: *(w->part == 1 ? &r->flg_echo : w->part == 2 ? &r->flg_mute : &r->flg) = v; break;
    case 0x0D: r->efb = v; break;
    case 0x3D: r->non = v; break;
    case 0x4D: r->eon = v; break;
    case 0x5D: r->dir = v; break;
    case 0x6D: r->esa = v; break;
    case 0x7D: r->edl = v; break;
    }
}
static void read_posted(mixer *m)
{
    uint32_t left = 0;
    for (uint32_t i = 0; i < m->nq; i++)
        if ((int32_t)(m->q[i].at - m->made) <= 0) heard(m, &m->q[i]); else m->q[left++] = m->q[i];
    m->nq = left;
}
static void read_now(mixer *m, const aud_seq *s)
{
    mregs *r = &m->r;
    const int n = m->nv < s->n ? m->nv : s->n;
    memcpy(m->vo, s->vo, sizeof(aud_vout) * (size_t)n);
    if (s == aud_p && !aud_mix_as_1_2) {         /* the chip's 8 voices: what it has read ahead is the last sample's */
        m->vo[0].srcn = m->ahead[0].srcn; m->vo[0].pitch = m->ahead[0].pitch; m->vo[0].adsr1 = m->ahead[0].adsr1;
        if (n > 1) m->vo[1].srcn = m->ahead[1].srcn;
    }
    for (int i = 0; i < 2 && i < n; i++) m->ahead[i] = s->vo[i];
    r->flg = r->flg_echo = r->flg_mute = s->dsp_flg;
    r->efb = s->dsp_efb; r->edl = s->dsp_edl; r->esa = s->dsp_esa; r->dir = s->dir_page;
    r->non = s->dsp_non; r->eon = s->dsp_eon;
    r->evol_l = s->dsp_evol_l; r->evol_r = s->dsp_evol_r; r->mvol_l = s->dsp_mvol_l; r->mvol_r = s->dsp_mvol_r;
    memcpy(r->fir, s->fir, sizeof r->fir);
}
void aud_mix_heard(uint8_t reg[128])             /* checks: the chip's registers, but for the keys, as player 0's last sample was made with them */
{
    const mixer *m = &mixers[0];
    const mregs *r = &m->r;
    memset(reg, 0, 128);
    for (int c = 0; c < 8; c++) {
        if (c < m->nv) aud_vout_regs(&m->vo[c], reg + 16 * c);
        reg[16 * c + 15] = r->fir[c];
    }
    reg[0x0C] = (uint8_t)r->mvol_l; reg[0x1C] = (uint8_t)r->mvol_r; reg[0x2C] = (uint8_t)r->evol_l; reg[0x3C] = (uint8_t)r->evol_r;
    reg[0x6C] = r->flg; reg[0x0D] = r->efb; reg[0x3D] = (uint8_t)r->non; reg[0x4D] = (uint8_t)r->eon; reg[0x5D] = r->dir; reg[0x6D] = r->esa; reg[0x7D] = r->edl;
}
void aud_mix_to_posted(void)
{
    mixer *m = &mixers[0];
    read_now(m, aud_p);
    for (int i = 0; i < m->nv && i < aud_p[0].n; i++) m->vo[i] = aud_p[0].vo[i];
    m->r.kon = m->r.kon_new = m->r.kof = 0;
    m->nq = 0; m->made = 0; m->posted = 1;
}
void aud_mix_to_plain(void)                      /* what was written and not read yet stands in the sequencer's values but for the keys */
{
    mixer *m = &mixers[0];
    m->kon_pending |= m->r.kon_new & ~(uint32_t)m->r.kon;
    m->kof_pending |= m->r.kof;
    for (uint32_t i = 0; i < m->nq; i++) { if (m->q[i].reg == 0x4C) m->kon_pending |= m->q[i].v; if (m->q[i].reg == 0x5C) m->kof_pending |= m->q[i].v; }
    m->nq = 0; m->posted = 0;
}
int aud_mix_is_posted(void) { return mixers[0].posted; }
void aud_mix_at(uint32_t sample) { mixers[0].made = sample; }
void aud_mix_posted(int on)                      /* player 0, from a reset on: the registers come from aud_mix_post */
{
    mixers[0].posted = on;
    aud_seq *was = aud_cur;
    aud_cur = aud_p;
    aud_mix_reset();
    aud_cur = was;
}

/* the next four samples of a pack's own sound; 0: it is over */
static int next_own(mvoice *v, const eng_audio_sample *s)
{
    int *pos = &v->buf[v->buf_pos];
    if ((v->buf_pos += 4) >= 12) v->buf_pos = 0;
    for (int i = 0; i < 4; i++) {
        if (v->own_pos >= s->frames && s->loops && s->loop_at < s->frames) v->own_pos = s->loop_at;
        pos[12 + i] = pos[i] = v->own_pos < s->frames ? s->pcm[v->own_pos] & ~1 : 0;
        v->own_pos++;
    }
    return v->own_pos < s->frames + 12 || s->loops;
}

static void decode_brr(mvoice *v, int header, const uint8_t *bank)
{
    int nybbles = bank[(uint16_t)(v->brr_addr + v->brr_offset)] << 8 |
                  bank[(uint16_t)(v->brr_addr + v->brr_offset + 1)];
    int *pos = &v->buf[v->buf_pos];
    if ((v->buf_pos += 4) >= 12) v->buf_pos = 0;
    int shift = header >> 4, filter = header & 0x0C;
    for (int *end = pos + 4; pos < end; pos++, nybbles <<= 4) {
        int s = (int16_t)nybbles >> 12;
        s = (s << shift) >> 1;
        if (shift >= 0xD) s = (s >> 25) << 11;
        int p1 = pos[12 - 1], p2 = pos[12 - 2] >> 1;
        if (filter >= 8) {
            s += p1;
            s -= p2;
            if (filter == 8) { s += p2 >> 4; s += (p1 * -3) >> 6; }
            else { s += (p1 * -13) >> 7; s += (p2 * 3) >> 4; }
        } else if (filter) {
            s += p1 >> 1;
            s += (-p1) >> 5;
        }
        s = clamp16(s);
        s = (int16_t)(s * 2);
        pos[12] = pos[0] = s;
    }
}

static int interpolate(const mvoice *v)
{
    int offset = v->interp_pos >> 4 & 0xFF;
    const uint16_t *fwd = aud_gauss + 255 - offset;
    const uint16_t *rev = aud_gauss + offset;
    const int *in = &v->buf[(v->interp_pos >> 12) + v->buf_pos];
    int out = (fwd[0] * in[0]) >> 11;
    out += (fwd[256] * in[1]) >> 11;
    out += (rev[256] * in[2]) >> 11;
    out = (int16_t)out;
    out += (rev[0] * in[3]) >> 11;
    return clamp16(out) & ~1;
}

static void run_envelope(const mixer *m, mvoice *v, const aud_vout *o)
{
    int env = v->env;
    if (v->env_mode == ENV_RELEASE) {
        env -= 0x8;
        if (env < 0) env = 0;
        v->env = env;
        return;
    }
    int rate, env_data = o->adsr2;
    if (o->adsr1 & 0x80) {
        if (v->env_mode >= ENV_DECAY) {
            env--;
            env -= env >> 8;
            rate = env_data & 0x1F;
            if (v->env_mode == ENV_DECAY) rate = ((o->adsr1 >> 3) & 0x0E) + 0x10;
        } else {
            rate = (o->adsr1 & 0x0F) * 2 + 1;
            env += rate < 31 ? 0x20 : 0x400;
        }
    } else {
        env_data = o->gain;
        int mode = env_data >> 5;
        if (mode < 4) {
            env = env_data * 0x10;
            rate = 31;
        } else {
            rate = env_data & 0x1F;
            if (mode == 4) env -= 0x20;
            else if (mode < 6) { env--; env -= env >> 8; }
            else {
                env += 0x20;
                if (mode > 6 && (unsigned)v->hidden_env >= 0x600) env += 0x8 - 0x20;
            }
        }
    }
    if ((env >> 8) == (env_data >> 5) && v->env_mode == ENV_DECAY) v->env_mode = ENV_SUSTAIN;
    v->hidden_env = env;
    if ((unsigned)env > 0x7FF) {
        env = env < 0 ? 0 : 0x7FF;
        if (v->env_mode == ENV_ATTACK) v->env_mode = ENV_DECAY;
    }
    if (fires(m, rate)) v->env = env;
}

void aud_mix_sample(int32_t *outl, int32_t *outr)
{
    const aud_seq *s = aud_cur;
    const uint8_t *bank = s->bank;
    mixer *m = &M;
    const mregs *r = &m->r;
    m->made++;
    if (m->posted) read_posted(m); else read_now(m, s);
    if (--m->counter < 0) m->counter = 0x7800 - 1;
    if (fires(m, r->flg & 0x1F)) {
        int fb = (m->noise << 13) ^ (m->noise << 14);
        m->noise = (fb & 0x4000) ^ (m->noise >> 1);
    }
    m->every_other ^= 1;
    uint32_t kon = 0, kof = 0;
    if (m->every_other) {
        kon = m->kon_pending; kof = m->kof_pending; m->kon_pending = 0; m->kof_pending = 0;
        if (m->posted) {                         /* a key-on counts once, a key-off as long as it stands */
            m->r.kon_new &= (uint8_t)~m->r.kon;
            m->r.kon = m->r.kon_new;
            kon |= m->r.kon;
            kof |= m->r.kof;                     /* and what content has stopped without a register */
        }
    }

    int main_l = 0, main_r = 0, echo_l = 0, echo_r = 0;
    unsigned dir = (unsigned)r->dir << 8;
    int n = m->nv < s->n ? m->nv : s->n;
    for (int i = 0; i < n; i++) {
        mvoice *v = &m->v[i];
        const aud_vout *o = &m->vo[i];
        uint32_t bit = 1u << i;
        const eng_audio_sample *own = o->srcn >= AUD_OWN && o->srcn - AUD_OWN < s->nown ? &s->own[o->srcn - AUD_OWN] : NULL;
        unsigned entry = (dir + o->srcn * 4u) & 0xFFFF;
        uint16_t next_addr = (uint16_t)(bank[(entry + (v->kon_delay ? 0 : 2)) & 0xFFFF] |
                                        bank[(entry + (v->kon_delay ? 1 : 3)) & 0xFFFF] << 8);
        int header = own ? 0 : bank[v->brr_addr];
        int pitch = own ? o->pitch_more << 16 | o->pitch : o->pitch & 0x3FFF;
        if (v->kon_delay) {
            if (v->kon_delay == 5) {
                v->brr_addr = next_addr;
                v->brr_offset = 1;
                v->own_pos = 0;
                v->buf_pos = 0;
                header = 0;
            }
            v->env = 0;
            v->hidden_env = 0;
            v->interp_pos = 0;
            if (--v->kon_delay & 3) v->interp_pos = 0x4000;
            pitch = 0;
        }
        int output = interpolate(v);
        if (r->non & bit) output = (int16_t)(m->noise * 2);
        int vout = (output * v->env) >> 11 & ~1;
        v->outx = vout;
        if ((r->flg & 0x80) || (header & 3) == 1) {
            v->env_mode = ENV_RELEASE;
            v->env = 0;
        }
        if (kof & bit) v->env_mode = ENV_RELEASE;
        if (kon & bit) { v->kon_delay = 5; v->env_mode = ENV_ATTACK; }
        if (!v->kon_delay) run_envelope(m, v, o);
        if (v->interp_pos >= 0x4000) {
            int hdr = bank[v->brr_addr];
            if (own) {
                if (!next_own(v, own) && !v->kon_delay) { v->env_mode = ENV_RELEASE; v->env = 0; }
            } else {
            decode_brr(v, hdr, bank);
            if ((v->brr_offset += 2) >= 9) {
                v->brr_addr = (uint16_t)(v->brr_addr + 9);
                if (hdr & 1) v->brr_addr = next_addr;
                v->brr_offset = 1;
            }
            }
        }
        v->interp_pos = (v->interp_pos & 0x3FFF) + pitch;
        while (own && v->interp_pos > 0x7FFF) { next_own(v, own); v->interp_pos -= 0x4000; }   /* faster than the chip could go */
        if (v->interp_pos > 0x7FFF) v->interp_pos = 0x7FFF;
        int al = (vout * o->vol_l) >> 7, ar = (vout * o->vol_r) >> 7;
        main_l = clamp16(main_l + al);
        main_r = clamp16(main_r + ar);
        if (r->eon & bit) { echo_l = clamp16(echo_l + al); echo_r = clamp16(echo_r + ar); }
    }

    /* echo: read the delay line, FIR, mix, feedback, write */
    unsigned ptr = ((unsigned)r->esa * 0x100u + (unsigned)m->echo_offset) & 0xFFFF;
    m->hist_pos = (m->hist_pos + 1) & 7;
    for (int ch = 0; ch < 2; ch++) {
        unsigned a = (ptr + 2u * ch) & 0xFFFF;
        int16_t smp = (int16_t)(m->echo_mem[a] | m->echo_mem[(a + 1) & 0xFFFF] << 8);
        m->echo_hist[m->hist_pos][ch] = smp >> 1;
    }
    int ein[2];
    for (int ch = 0; ch < 2; ch++) {
        int acc = 0;
        for (int t = 0; t < 7; t++) acc += (m->echo_hist[(m->hist_pos + t + 1) & 7][ch] * (int8_t)r->fir[t]) >> 6;
        acc = (int16_t)acc;
        acc += (int16_t)((m->echo_hist[m->hist_pos][ch] * (int8_t)r->fir[7]) >> 6);
        ein[ch] = clamp16(acc) & ~1;
    }
    int ol = clamp16((int16_t)((main_l * r->mvol_l) >> 7) + (int16_t)((ein[0] * r->evol_l) >> 7));
    int or_ = clamp16((int16_t)((main_r * r->mvol_r) >> 7) + (int16_t)((ein[1] * r->evol_r) >> 7));
    int fl = clamp16(echo_l + (int16_t)((ein[0] * (int8_t)r->efb) >> 7)) & ~1;
    int fr = clamp16(echo_r + (int16_t)((ein[1] * (int8_t)r->efb) >> 7)) & ~1;
    if (!(r->flg_echo & 0x20)) {
        m->echo_mem[ptr] = (uint8_t)fl; m->echo_mem[(ptr + 1) & 0xFFFF] = (uint8_t)(fl >> 8);
        m->echo_mem[(ptr + 2) & 0xFFFF] = (uint8_t)fr; m->echo_mem[(ptr + 3) & 0xFFFF] = (uint8_t)(fr >> 8);
    }
    if (!m->echo_offset) m->echo_length = (r->edl & 0x0F) * 0x800;
    m->echo_offset += 4;
    if (m->echo_offset >= m->echo_length) m->echo_offset = 0;
    if (r->flg_mute & 0x40) { ol = 0; or_ = 0; }
    *outl = ol;
    *outr = or_;
}

void aud_mix_peek(int v, int *env, int *outx)
{
    *env = (M.v && v < M.nv) ? M.v[v].env : 0;
    *outx = (M.v && v < M.nv) ? M.v[v].outx : 0;
}

const char *aud_mix_odd(void)
{
    const mixer *m = &M;
    for (int i = 0; i < m->nv; i++) {
        const mvoice *v = &m->v[i];
        if ((v->buf_pos != 0 && v->buf_pos != 4 && v->buf_pos != 8) || v->interp_pos < 0 || v->interp_pos > 0x7FFF || v->brr_offset < 0 ||
            v->brr_offset > 8 || v->kon_delay < 0 || v->kon_delay > 5) return "a voice stands where none can stand";
        if (v->env < 0 || v->env > 0x7FF || v->hidden_env < -0x1000 || v->hidden_env > 0x1000 || v->env_mode < ENV_RELEASE || v->env_mode > ENV_SUSTAIN)
            return "a voice is as loud as none can be";
        for (int k = 0; k < 24; k++) if (v->buf[k] != (int16_t)v->buf[k]) return "a sample has more than 16 bits";
    }
    for (int k = 0; k < 16; k++) if (m->echo_hist[k / 2][k % 2] != (int16_t)m->echo_hist[k / 2][k % 2]) return "a sample of the echo has more than 16 bits";
    if (m->counter < 0 || m->counter >= 0x7800 || (m->every_other | 1) != 1 || m->noise < 0 || m->noise > 0xFFFF) return "the mixer's counters are out of range";
    if (m->hist_pos < 0 || m->hist_pos > 7 || m->echo_offset < 0 || m->echo_offset > 0x7800 || m->echo_length < 0 || m->echo_length > 0x7800)
        return "the echo's places are out of range";
    if ((m->posted | 1) != 1 || (m->posted && !m->q) || m->nq > POSTS) return "the writes to the chip are out of range";
    for (uint32_t i = 0; m->q && i < m->nq; i++) if (m->q[i].reg > 0x7F) return "a write to the chip names no register";
    return NULL;
}
void aud_mix_from_12(void)                      /* what 1.2 did not write follows from the sequencer's values */
{
    mixer *m = &M;
    const int n = m->nv < aud_cur->n ? m->nv : aud_cur->n;
    memset(m->vo, 0, sizeof(aud_vout) * (size_t)m->nv);
    memset(m->ahead, 0, sizeof m->ahead);
    for (int i = 0; i < n; i++) { aud_cur->vo[i].pitch_more = 0; m->vo[i] = aud_cur->vo[i]; if (i < 2) m->ahead[i] = aud_cur->vo[i]; }
    m->nq = 0; m->made = 0; m->posted = 0;
}
void aud_mix_state_12(aud_io io)
{
    mixer *m = &M;
    io(m->v, sizeof(mvoice) * (size_t)m->nv);
    io(m->echo_mem, 0x10000);
    io(m->echo_hist, sizeof m->echo_hist);
    io(&m->counter, sizeof m->counter); io(&m->every_other, sizeof m->every_other); io(&m->noise, sizeof m->noise);
    io(&m->kon_pending, sizeof m->kon_pending); io(&m->kof_pending, sizeof m->kof_pending); io(&m->hist_pos, sizeof m->hist_pos);
    io(&m->echo_offset, sizeof m->echo_offset); io(&m->echo_length, sizeof m->echo_length);
}
void aud_mix_state(aud_io io)
{
    mixer *m = &M;
    io(m->v, sizeof(mvoice) * (size_t)m->nv);
    io(m->echo_mem, 0x10000);
    io(m->echo_hist, sizeof m->echo_hist);
    io(&m->counter, sizeof m->counter); io(&m->every_other, sizeof m->every_other); io(&m->noise, sizeof m->noise);
    io(&m->kon_pending, sizeof m->kon_pending); io(&m->kof_pending, sizeof m->kof_pending); io(&m->hist_pos, sizeof m->hist_pos);
    io(&m->echo_offset, sizeof m->echo_offset); io(&m->echo_length, sizeof m->echo_length);
    io(m->vo, sizeof(aud_vout) * (size_t)m->nv);
    io(&m->r, sizeof m->r);
    io(m->ahead, sizeof m->ahead);
    if (m->q) { io(m->q, sizeof(mwrite) * POSTS); io(&m->nq, sizeof m->nq); }
    io(&m->made, sizeof m->made); io(&m->posted, sizeof m->posted);
}
