/* aud_internal.h - engine audio internals: sound bank, sequencer channels, mixer voices. Shared by the engine's
 * audio files and its tests; not part of the public API. Field comments give the original driver's variable for each
 * named field, as worked out from the original, so the two can be mapped one to the other. */
#ifndef AUD_INTERNAL_H
#define AUD_INTERNAL_H

#include <stdint.h>
#include <stddef.h>
#include "eng_audio.h"

/* Where the content's format keeps its tables inside the uploaded data (addresses only; the bytes come from the
 * player's uploads at run time). */
typedef struct aud_layout {
    uint16_t pcounts;      /* parameter count per command byte $80.. */
    uint16_t pitch;        /* pitch table (12 semitone words + 1) */
    uint16_t pan;          /* pan curve (21 levels) */
    uint16_t fir;          /* echo FIR sets, 8 bytes each */
    uint16_t fade;         /* CPU volume-fade lengths, 16 */
    uint16_t instr;        /* instrument records, 6 bytes each */
    uint16_t header;       /* song header: 8 quantise rates, 16 velocities */
    uint16_t songs;        /* song pointer table */
    uint16_t fx_start[3];  /* per effect channel: start pointer tables */
    uint16_t fx_chain[3];  /* per effect channel: chain pointer tables */
    uint16_t dir_page;     /* sample directory page (DIR) */
} aud_layout;

typedef struct aud_chan {      /* one sequencer channel (driver: X = 2*channel) */
    uint16_t ptr;              /* $30 track pointer */
    uint8_t cnt, koff;         /* $70 countdown, $71 key-off countdown */
    uint8_t calls;             /* $80 call repeat count */
    uint8_t volfade_n, panfade_n;   /* $90 $91 */
    uint8_t slide_n, slide_delay;   /* $A0 $A1 */
    uint8_t vib_cnt, vib_depth;     /* $B0 $B1 */
    uint8_t trem_cnt, trem_depth;   /* $C0 $C1 */
    uint8_t vib_fade_cnt;      /* $0100 */
    uint8_t bend_hi, bend_lo;  /* $0120 $0121 pitch cache for effect bends */
    uint8_t dur, qrate;        /* $0200 $0201 */
    uint8_t vel, instr;        /* $0210 $0211 */
    uint16_t tune;             /* $0220 (lo) / $0221 (hi) */
    uint16_t callret, callstart;    /* $0230 $0240 */
    uint8_t penv_len, penv_delay;   /* $0280 $0281 */
    uint8_t penv_dir, penv_semi;    /* $0290 $0291 */
    uint8_t vib_phase, vib_rate;    /* $02A0 $02A1 */
    uint8_t vib_delay, vib_fade_len;/* $02B0 $02B1 */
    uint8_t vib_fade_step, vib_depth0; /* $02C0 $02C1 */
    uint8_t trem_phase, trem_rate;  /* $02D0 $02D1 */
    uint8_t trem_delay;        /* $02E0 */
    uint8_t transp;            /* $02F0 */
    uint16_t vol;              /* $0300 8.8 */
    uint16_t vol_step;         /* $0310 */
    uint8_t vol_target;        /* $0320 */
    uint8_t vout;              /* $0321 */
    uint16_t pan;              /* $0330 8.8 */
    uint16_t pan_step;         /* $0340 */
    uint8_t pan_target;        /* $0350 */
    uint8_t pan_flags;         /* $0351 */
    uint16_t note;             /* $0360 (fraction) / $0361 (note) */
    uint16_t slide_step;       /* $0370 */
    uint8_t slide_target;      /* $0380 */
    uint8_t fine;              /* $0381 */
    uint8_t nokon;             /* $0400 */
} aud_chan;

/* What the sequencer sets for a voice (the mixer reads it). */
typedef struct aud_vout {
    uint8_t srcn, adsr1, adsr2, gain;
    uint16_t pitch;            /* 14-bit step */
    int8_t vol_l, vol_r;
    uint8_t written;           /* bits: 1 vol_l, 2 vol_r, 4 pitch lo, 8 pitch hi, 16 srcn, 32 adsr1, 64 adsr2, 128 gain */
    uint8_t pitch_more;        /* bits 16-23 of the step: only a pack's own sound can go that fast */
} aud_vout;

#define AUD_GUARD 4096      /* loop bound on song data that never yields (the original would hang its CPU) */
extern eng_audio_counts aud_counts;
#define AUD_FIFO 32
typedef struct aud_port {      /* a command channel as the sequencer reads it at each music tick */
    uint8_t latch;             /* the value currently presented (re-read every tick) */
    uint8_t q[AUD_FIFO];       /* pending writes, consumed one per read */
    int qh, qn;
} aud_port;

typedef struct aud_seq {
    int n;                     /* channels (= voices) */
    aud_chan *ch;
    aud_vout *vo;
    aud_layout lay;
    uint8_t mono;
    /* globals (driver variable in the comment) */
    uint8_t song;              /* $04 */
    uint8_t lat[4];            /* $00-$03 port values as latched */
    uint8_t fx_cur[3];         /* $05-$07 */
    uint8_t last0;             /* $08 */
    uint8_t fx_copy[3];        /* $09-$0B */
    uint8_t init_cnt;          /* $0C */
    uint8_t ff;                /* $1B fast-forward */
    uint8_t b7[4];             /* $1C-$1F bit-7 command latches */
    uint8_t b7_last[4];        /* $6B-$6E */
    uint8_t ticks;             /* $20 music tick counter */
    uint8_t cpu_fade, cpu_fade_lvl;  /* $21 $22 */
    uint8_t fx_flag;           /* $23 (effect pass) */
    uint8_t first_init;        /* $28 */
    uint32_t mask29;           /* $29 */
    uint16_t seq;              /* $40 */
    uint8_t loop;              /* $42 */
    uint8_t fx_acc;            /* $43 */
    uint32_t kon, kof;         /* $45 $46 shadows, flushed after the pass */
    uint32_t kof_now;          /* direct key-offs written during the pass */
    uint8_t flg;               /* $48 */
    uint32_t non, eon;         /* $49 $4A */
    uint8_t ramp, edl;         /* $4C $4D */
    uint8_t efb;               /* $4E */
    uint8_t transpose;         /* $50 */
    uint8_t mus_acc;           /* $51 */
    uint16_t tempo;            /* $52/$53 */
    uint8_t tempo_n, tempo_tgt;/* $54 $55 */
    uint16_t tempo_step;       /* $56 */
    uint16_t mvol;             /* $58/$59 */
    uint8_t mvol_n, mvol_tgt;  /* $5A $5B */
    uint16_t mvol_step;        /* $5C */
    uint32_t dirty;            /* $5E */
    uint8_t percbase;          /* $5F */
    uint16_t evol_l, evol_r;   /* $60 $62 (8.8) */
    uint16_t evol_step_l, evol_step_r; /* $64 $66 */
    uint8_t efade_n, efade_tl, efade_tr; /* $68 $69 $6A */
    uint8_t mode;              /* $6F */
    uint8_t prev[4];           /* $0110-$0113 */
    uint8_t fx_fade[3];        /* $0115-$0117 */
    uint8_t fade_speed, fade_speed0;   /* $0B7F $0B81 */
    uint8_t cpu_fade2;         /* $0CE8 */
    uint8_t fx_delay[3];       /* $0E5C $0EFC $0F99 */
    /* what the mixer reads (the driver wrote these to the voice hardware) */
    uint8_t dsp_flg, dsp_efb, dsp_edl, dsp_esa, dir_page;
    uint32_t dsp_non, dsp_eon;
    int8_t dsp_evol_l, dsp_evol_r, dsp_mvol_l, dsp_mvol_r;
    uint8_t fir[8];
    uint8_t fir_written;
    /* where it reads: the format's tables come from the bank, a song's tracks from data (the bank itself for the game's
     * own songs; a pack's song has data of its own, which starts at `start`) */
    const uint8_t *bank, *data;
    uint16_t start;
    uint32_t eon_more;         /* echo for the channels from 8 on */
    const eng_audio_sample *own;   /* sounds of a pack's song: sample numbers from AUD_OWN on */
    int nown;
    aud_port port[4];
    int running;               /* the sequencer has been started (driver entry reached) */
    uint32_t music_ticks;      /* engine counters (tests) */
} aud_seq;

enum { AUD_OWN = 64, AUD_PLAYERS = 2 };

/* ---------- sound bank and clock ---------- */
extern uint8_t aud_bank[0x10000];    /* the game's */
extern uint8_t aud_bank2[0x10000];   /* a pack song's: the instruments and sounds it uses */
extern uint64_t aud_clock_samp;      /* internal samples rendered (aud_front.c); in 32 bits it went round after 37 hours of play */
extern uint8_t aud_tick_phase;       /* internal samples since the last timer tick; a tick every 64 */

/* walks a block's parts: each once through `io` (a saved state writes or reads them) */
typedef void (*aud_io)(void *part, size_t n);

/* ---------- the original's times (aud_time.c) ---------- */
extern int aud_timed;                /* the sequencer keeps the original program's time and writes the chip's registers with it */
extern uint64_t aud_t;               /* that time: sound-clock cycles (1.024 MHz) since power-on */
extern uint32_t aud_code_gen;        /* changes whenever an upload may have changed the program's code */
extern uint32_t aud_cost_err;        /* annotations whose end is not an instruction boundary (must stay 0) */
uint32_t aud_cost(uint16_t from, uint16_t to);   /* cycles of the instructions from `from` up to (not incl.) `to` */
uint8_t aud_op_cycles(uint8_t op);
/* charge the program's straight-line code [from, to) / a branch the path takes (2 more cycles) */
#define AUD_RUN(from, to) do { if (aud_timed) { static uint32_t aud_g_, aud_c_; \
    if (aud_g_ != aud_code_gen) { aud_c_ = aud_cost((uint16_t)(from), (uint16_t)(to)); aud_g_ = aud_code_gen; } \
    aud_t += aud_c_; } } while (0)
#define AUD_TAKEN() do { if (aud_timed) aud_t += 2u; } while (0)
uint8_t aud_fe_in(int k, uint64_t t);           /* what the caller shows on port k at time t (the program reads) */
void aud_fe_out(int k, uint8_t v, uint64_t t);  /* the program writes its output port k at time t */
void aud_fe_out_seen(int k, uint64_t t, uint64_t seen);   /* that write is seen by the caller from `seen` on */
void aud_fe_clear_in(int mask, uint64_t t);     /* input ports (bit k) read 0 from t on */
void aud_time_reset(void);
void aud_time_to(uint64_t t);                   /* every step of the sound side that is due before t */
void aud_time_write(int port, uint8_t v, uint64_t t);
uint8_t aud_time_read(int port, uint64_t t);
void aud_time_state(aud_io io);
void aud_time_settle(void);                     /* after a state was read: the loader's costs again */
const char *aud_time_odd(uint64_t now);         /* as aud_mix_odd */
const char *aud_seq_time_odd(void);

/* ---------- sequencer (aud_seq.c) ---------- */
extern aud_seq aud_p[AUD_PLAYERS];      /* 0: the game's songs and effects; 1: the song of a pack */
extern aud_seq *aud_cur;                /* the one the functions below work on */
#define aud_s (*aud_cur)
void aud_seq_init(int voices);
void aud_seq_free(void);
void aud_seq_layout_default(aud_layout *l);
void aud_seq_restart(void);             /* the driver entry: everything cleared, timer tempo, echo set-up */
void aud_seq_timer_tick(void);          /* one 500 Hz timer period: effect clock, music clock, ticks, between-ticks */
void aud_seq_music_core(void);          /* the song part of one music tick */
void aud_seq_effect_tick(int ch);       /* one effect tick of one channel */
int  aud_seq_channels(void);            /* music channels of the current mode */
int  aud_seq_is_effect(int ch);
void aud_seq_push(int port, uint8_t v); /* command FIFO */
/* timed: the program's own loop on the sound clock. It runs its iterations as their time comes (the timer ticks it takes,
 * several at a time when it is late) and stops only where it reads a port, which needs the caller's side up to that time. */
#define AUD_NEVER UINT64_MAX
void aud_seq_start_at(uint64_t t);      /* the program's entry is reached at time t */
uint64_t aud_seq_due(void);             /* time of its next step (a port read or a timer tick it takes) */
void aud_seq_step(void);                /* take it, and run on to the next one */
void aud_seq_stop(void);
void aud_seq_own(int k);                /* a command of content was pushed for port k: it stands there until the game writes again */
void aud_seq_wrote(int k);
extern int (*aud_port0)(uint8_t v);     /* the game's commands on port 0 as the program takes them: 1: it must not play that song itself */
/* a state goes over into the other pace: from the game's sound without times to one with times, and back */
void aud_mix_to_posted(void);
void aud_mix_to_plain(void);
int aud_mix_is_posted(void);
void aud_mix_at(uint32_t sample);       /* posted: so many samples are made; the mixer only takes differences, so it may go round */
void aud_time_from_plain(void);         /* the ports show what was said last */
void aud_time_to_plain(void);
void aud_time_anew(uint64_t t);         /* the program goes on at t, in its loop */
void aud_seq_from_plain(void);
void aud_seq_to_plain(const uint8_t shown[4]);
void aud_seq_anew(uint64_t t);
void aud_time_start(uint64_t t);        /* content has put data in place: the program starts at t, or later if it is ahead */
uint64_t aud_seq_tick0(void);           /* timer tick n (n >= 1) at tick0 + 2048 n */
int aud_seq_loader(void);               /* $FF / $FE: the program has entered its loader at aud_t (0: no) */
void aud_seq_loader_return(uint64_t t); /* $FE: the loader and the port-3 handshake are done at t */
void aud_seq_time_state(aud_io io);
/* checks: every read of a port with the value and whether it changed the program's state of that port */
extern void (*aud_read_hook)(int k, uint8_t v, int changed);
unsigned aud_note_step(uint8_t note);   /* a note of the format in the pitch table's measure */

/* ---------- mixer (aud_mix.c) ---------- */
void aud_mix_init(int voices);                 /* the functions here work on the current player's voices (aud_cur) */
void aud_mix_free(void);
void aud_mix_keyon(uint32_t mask);
void aud_mix_keyoff(uint32_t mask);
void aud_mix_sample(int32_t *l, int32_t *r);   /* one internal-rate sample, 16-bit scale */
void aud_mix_reset(void);
/* the registers with the times they were written at (player 0; for the comparison with the original): cycles of the sound clock, 32 a sample */
void aud_mix_posted(int on);
void aud_mix_heard(uint8_t reg[128]);          /* checks */
static inline void aud_vout_regs(const aud_vout *o, uint8_t *to)    /* a voice's registers x0-x7 */
{
    to[0] = (uint8_t)o->vol_l; to[1] = (uint8_t)o->vol_r; to[2] = (uint8_t)o->pitch; to[3] = (uint8_t)(o->pitch >> 8);
    to[4] = o->srcn; to[5] = o->adsr1; to[6] = o->adsr2; to[7] = o->gain;
}
void aud_mix_post(uint8_t reg, uint8_t v, uint64_t cycle);
extern uint32_t aud_mix_lost;                  /* writes that found no room: 0 */
extern int aud_mix_as_1_2;                     /* checks: without the two registers the chip reads a sample early */
/* a state from a file, once it stands in memory: NULL, or what cannot be in it. What passes neither reads outside the mixer's
 * and the sequencer's memory nor makes them turn without an end */
const char *aud_mix_odd(void);
const char *aud_seq_odd(int voices);
void aud_mix_state_12(aud_io io);              /* as 1.2 wrote it */
void aud_mix_from_12(void);                    /* after it was read */
void aud_mix_state(aud_io io);
void aud_mix_peek(int v, int *env, int *outx);    /* diagnostics: envelope (11 bits), last output */

#endif
