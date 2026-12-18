/* aud_time.c - the sound side at the original's own times (pace = original): the caller's accesses to the four sound
 * ports carry their time, and the game's sound program (aud_seq.c) reads and answers them, and writes to the chip
 * (aud_mix_post), at the cycle at which the original's does. Nothing of the cartridge's program is run: the sequencer does in
 * C what it does and adds up what the path it takes costs, from the cycle counts of the instructions standing in the sound
 * memory. Without eng_audio_timed(1) nothing here acts.
 *
 * The time is the sound clock: 1,024,000 cycles a second since power-on, 32 for a sample. Holds no game data. */
#include "aud_internal.h"

#include <string.h>

int aud_timed;                                 /* 1 while the functions below work on the timed player */
uint64_t aud_t;                                /* the program's time */
uint32_t aud_code_gen = 1;
uint32_t aud_cost_err;

/* cycles per opcode (taken branches add 2) and instruction lengths, SPC700 (hardware constants; the cycles as published in
 * LakeSnes, MIT, licenses/lakesnes.txt) */
static const uint8_t op_cyc[256] = {
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 6, 8,
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 4, 6,
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 5, 4,
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 3, 8,
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 6, 6,
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 4, 5, 2, 2, 4, 3,
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 5, 5,
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 6,
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 2, 4, 5,
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 12, 5,
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 2, 4, 4,
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 4,
    2, 8, 4, 5, 4, 5, 4, 7, 2, 5, 6, 4, 5, 2, 4, 9,
    2, 8, 4, 5, 5, 6, 6, 7, 4, 5, 5, 5, 2, 2, 6, 3,
    2, 8, 4, 5, 3, 4, 3, 6, 2, 4, 5, 3, 4, 3, 4, 3,
    2, 8, 4, 5, 4, 5, 5, 6, 3, 4, 5, 4, 2, 2, 4, 3,
};
static const uint8_t op_len[256] = {
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 1, 3, 1,
    2, 1, 2, 3, 2, 3, 3, 2, 3, 1, 2, 2, 1, 1, 3, 3,
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 1, 3, 2,
    2, 1, 2, 3, 2, 3, 3, 2, 3, 1, 2, 2, 1, 1, 2, 3,
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 1, 3, 2,
    2, 1, 2, 3, 2, 3, 3, 2, 3, 1, 2, 2, 1, 1, 3, 3,
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 1, 3, 1,
    2, 1, 2, 3, 2, 3, 3, 2, 3, 1, 2, 2, 1, 1, 2, 1,
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 2, 1, 3,
    2, 1, 2, 3, 2, 3, 3, 2, 3, 1, 2, 2, 1, 1, 1, 1,
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 2, 1, 1,
    2, 1, 2, 3, 2, 3, 3, 2, 3, 1, 2, 2, 1, 1, 1, 1,
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 2, 1, 1,
    2, 1, 2, 3, 2, 3, 3, 2, 2, 2, 2, 2, 1, 1, 3, 1,
    1, 1, 2, 3, 2, 3, 1, 2, 2, 3, 3, 2, 3, 1, 1, 1,
    2, 1, 2, 3, 2, 3, 3, 2, 2, 2, 3, 2, 1, 1, 2, 1,
};

uint32_t aud_cost(uint16_t from, uint16_t to)
{
    uint32_t c = 0;
    uint16_t a = from;
    for (int n = 0; a != to; n++) {
        uint8_t op = aud_bank[a];
        if (n >= 512 || (uint16_t)(to - a) > 0x1000) {   /* `to` is not on an instruction boundary from `from` */
            aud_cost_err++;
            return c;
        }
        c += op_cyc[op];
        a = (uint16_t)(a + op_len[op]);
    }
    return c;
}

uint8_t aud_op_cycles(uint8_t op) { return op_cyc[op]; }
uint8_t aud_op_length(uint8_t op) { return op_len[op]; }


/* ------------------------------------------------------------------ the ports with their times
 * What the caller wrote is kept with its time, so that a read sees exactly what the port showed at its cycle, and what the
 * sound side wrote is seen by the caller from its cycle on (a read at the write's own cycle sees it: measured on the
 * reference, 13,871 of 13,871 such reads). */
#define FE_H 32
typedef struct { uint64_t t[FE_H]; uint8_t v[FE_H]; int n; uint8_t base; } fe_hist;
static fe_hist hin[4], hout[4];

static void h_reset(fe_hist *h, uint8_t v) { h->n = 0; h->base = v; }

static void h_put(fe_hist *h, uint64_t t, uint8_t v)
{
    if (h->n == FE_H) {                         /* the oldest becomes the value before the rest */
        h->base = h->v[0];
        memmove(h->t, h->t + 1, sizeof(uint64_t) * (FE_H - 1));
        memmove(h->v, h->v + 1, FE_H - 1);
        h->n--;
    }
    int i = h->n;
    while (i > 0 && h->t[i - 1] > t) { h->t[i] = h->t[i - 1]; h->v[i] = h->v[i - 1]; i--; }
    h->t[i] = t; h->v[i] = v; h->n++;
}

static uint8_t h_get(const fe_hist *h, uint64_t t)
{
    for (int i = h->n; i-- > 0;)
        if (h->t[i] <= t) return h->v[i];
    return h->base;
}

uint8_t aud_fe_in(int k, uint64_t t) { return h_get(&hin[k & 3], t); }
void aud_fe_out(int k, uint8_t v, uint64_t t) { h_put(&hout[k & 3], t, v); }

/* The reference runs the sound CPU in whole instructions up to the main CPU's access: an access at cycle c comes after
 * every instruction that ends by c + 1 and before the rest (measured on the port logs: a CPU read sees a write made
 * in an instruction's last cycle from that cycle on, the 6-cycle $098A echo from the cycle after its logged one; a
 * 4-cycle read in its last cycle sees a CPU write only from the next cycle on). */
void aud_fe_out_seen(int k, uint64_t t, uint64_t seen)   /* the write logged at t is seen by the CPU from `seen` on */
{
    fe_hist *h = &hout[k & 3];
    for (int i = h->n; i-- > 0;)
        if (h->t[i] == t) {
            uint8_t v = h->v[i];
            memmove(h->t + i, h->t + i + 1, sizeof(uint64_t) * (size_t)(h->n - i - 1));
            memmove(h->v + i, h->v + i + 1, (size_t)(h->n - i - 1));
            h->n--;
            h_put(h, seen, v);
            return;
        }
}
void aud_fe_clear_in(int mask, uint64_t t)
{
    for (int k = 0; k < 4; k++)
        if (mask >> k & 1) h_put(&hin[k], t, 0);
}

/* The upload loaders: one protocol, two codes. Times are cycles from the start of the loop or block named. */
typedef struct {
    uint16_t cc_rd, cc_per, cc_go;                      /* wait for $CC on port 0 */
    uint16_t r2, r3, r0, r1, w0, go_wait, go_end, clr;  /* a command: address, command, port 1, echo; next */
    uint16_t w_rd, w_per, w_go;                         /* wait for index 0 */
    uint16_t l_rd, d_rd, e_wr, next, wrap, wrap_rr, ne_loop, ne_rr;   /* a byte (index read, data, echo) */
    uint16_t rr_rd, rr_loop, rr_cmd;                    /* the index read again (a command or a late index) */
} ld_cost;
/* the boot ROM ($FFC0-$FFFF), from its code and the opcodes' cycles and access cycles */
static const ld_cost ipl_cost = { 3, 9, 11,  2, 4, 12, 14, 18, 27, 31, 0,  2, 7, 5,  2, 7, 11, 25, 31, 29, 11, 9,
                                  2, 7, 5 };
enum { LD_OFF, LD_CC, LD_CMD, LD_WAIT0, LD_LOOP, LD_REREAD, LD_HS };
static struct {
    int st, ipl, cmd;
    uint64_t t;
    uint8_t y;
    uint16_t addr;
    ld_cost c;
    uint16_t hs_rd, hs_per, hs_go, hs_w2, hs_ret, ret_jmp;
    uint8_t lag;                                /* 1: the reads are in their instruction's last cycle (see above) */
} ld;

static uint8_t ld_in(int k, uint64_t t) { return aud_fe_in(k, t - ld.lag); }

static void ld_costs_driver(void)              /* the driver's loader $1940-$198B and its port-3 handshake $1B6C */
{
    ld_cost *c = &ld.c;
    c->cc_rd = 3; c->cc_per = (uint16_t)(aud_cost(0x194A, 0x1951) + 2); c->cc_go = (uint16_t)aud_cost(0x194A, 0x1953);
    c->r2 = 3; c->r3 = (uint16_t)(aud_cost(0x1973, 0x1976) + 3);
    c->r0 = (uint16_t)(aud_cost(0x1973, 0x197B) + 3); c->r1 = (uint16_t)(aud_cost(0x1973, 0x197E) + 3);
    c->w0 = (uint16_t)(aud_cost(0x1973, 0x1981) + 4); c->go_wait = (uint16_t)(aud_cost(0x1973, 0x1986) + 2);
    c->go_end = (uint16_t)aud_cost(0x1973, 0x198C); c->clr = (uint16_t)(aud_cost(0x1973, 0x1988) + 4);
    c->w_rd = 3; c->w_per = (uint16_t)(aud_cost(0x1953, 0x1958) + 2); c->w_go = (uint16_t)aud_cost(0x1953, 0x1958);
    c->l_rd = 3; c->d_rd = (uint16_t)(aud_cost(0x1958, 0x195D) + 3); c->e_wr = (uint16_t)(aud_cost(0x1958, 0x1960) + 4);
    c->next = (uint16_t)(aud_cost(0x1958, 0x1968) + 2); c->wrap = (uint16_t)aud_cost(0x1958, 0x196C); c->wrap_rr = 0;
    uint16_t ne = (uint16_t)(aud_cost(0x1958, 0x195D) + 2 + aud_cost(0x196C, 0x196E));
    c->ne_loop = (uint16_t)(ne + 2); c->ne_rr = ne;
    c->rr_rd = 3; c->rr_loop = (uint16_t)(aud_cost(0x196E, 0x1973) + 2); c->rr_cmd = (uint16_t)aud_cost(0x196E, 0x1973);
    ld.hs_rd = 3; ld.hs_per = (uint16_t)(aud_cost(0x1B71, 0x1B78) + 2); ld.hs_go = (uint16_t)aud_cost(0x1B71, 0x1B78);
    ld.hs_w2 = (uint16_t)(aud_cost(0x1B78, 0x1B7A) + 4); ld.hs_ret = (uint16_t)aud_cost(0x1B78, 0x1B7E);
    ld.ret_jmp = (uint16_t)aud_cost(0x1045, 0x1048);    /* $1045: on to $0800 after the loader returns */
    ld.lag = 1;                                 /* every port read above is a 4-cycle read in its last cycle */
}

static void ld_enter_driver(uint64_t e, int cmd) /* the driver's call of $1940 has arrived there at e */
{
    ld_costs_driver();
    aud_fe_out(0, 0xAA, e + aud_cost(0x1940, 0x1942) + 4);
    aud_fe_out(1, 0xBB, e + aud_cost(0x1940, 0x1947) + 4);
    ld.t = e + aud_cost(0x1940, 0x194A);
    ld.st = LD_CC; ld.ipl = 0; ld.cmd = cmd;
}

static void ld_end(uint64_t e)                  /* the last command: the driver starts at e (or $FE returns) */
{
    if (ld.ipl) { ld.st = LD_OFF; aud_seq_start_at(e); return; }
    if (ld.cmd == 0xFE) {                       /* $1B6C: $FF on port 3, wait for the CPU's $FF, then $FE */
        e += aud_cost(0x110C, 0x110F);          /* the loader returned to $110C: its call of $1B6C */
        aud_fe_out(3, 0xFF, e + aud_cost(0x1B6C, 0x1B6E) + 4);
        ld.t = e + aud_cost(0x1B6C, 0x1B71);
        ld.st = LD_HS;
        return;
    }
    ld.st = LD_OFF;
    aud_seq_start_at(e + ld.ret_jmp);
}

static uint64_t ld_due(void)
{
    switch (ld.st) {
    case LD_CC: return ld.t + ld.c.cc_rd;
    case LD_CMD: return ld.t + ld.c.r1;
    case LD_WAIT0: return ld.t + ld.c.w_rd;
    case LD_LOOP: return ld.t + ld.c.d_rd;      /* the index read and, when it matches, the data read */
    case LD_REREAD: return ld.t + ld.c.rr_rd;
    case LD_HS: return ld.t + ld.hs_rd;
    }
    return AUD_NEVER;
}

static void ld_step(void)
{
    const ld_cost *c = &ld.c;
    uint64_t t = ld.t;
    switch (ld.st) {
    case LD_CC:
        if (ld_in(0, t + c->cc_rd) == 0xCC) { ld.t += c->cc_go; ld.st = LD_CMD; }
        else ld.t += c->cc_per;
        return;
    case LD_CMD: {
        uint8_t p2 = ld_in(2, t + c->r2), p3 = ld_in(3, t + c->r3);
        uint8_t p0 = ld_in(0, t + c->r0), p1 = ld_in(1, t + c->r1);
        aud_fe_out(0, p0, t + c->w0);
        ld.addr = (uint16_t)(p2 | p3 << 8);
        if (p1) { ld.t += c->go_wait; ld.st = LD_WAIT0; return; }
        if (c->clr) aud_fe_clear_in(0x0F, t + c->clr);   /* the write of $31 to $F1: input ports cleared */
        ld_end(t + c->go_end);
        return;
    }
    case LD_WAIT0:
        if (ld_in(0, t + c->w_rd) == 0) { ld.y = 0; ld.t += c->w_go; ld.st = LD_LOOP; }
        else ld.t += c->w_per;
        return;
    case LD_LOOP: {
        uint8_t v = ld_in(0, t + c->l_rd);
        if (v == ld.y) {
            aud_bank[(uint16_t)(ld.addr + ld.y)] = ld_in(1, t + c->d_rd);
            aud_fe_out(0, ld.y, t + c->e_wr);
            if (++ld.y) ld.t += c->next;
            else {                              /* $01 / $15 one up: the next page */
                ld.addr = (uint16_t)(ld.addr + 0x100);
                if (c->wrap_rr && (ld.addr & 0x8000)) { ld.t += c->wrap_rr; ld.st = LD_REREAD; }
                else ld.t += c->wrap;
            }
        } else if (!((uint8_t)(ld.y - v) & 0x80)) ld.t += c->ne_loop;
        else { ld.t += c->ne_rr; ld.st = LD_REREAD; }
        return;
    }
    case LD_REREAD: {
        uint8_t v = ld_in(0, t + c->rr_rd);
        if (!((uint8_t)(ld.y - v) & 0x80)) { ld.t += c->rr_loop; ld.st = LD_LOOP; }
        else { ld.t += c->rr_cmd; ld.st = LD_CMD; }
        return;
    }
    case LD_HS:
        if (ld_in(3, t + ld.hs_rd) == 0xFF) {
            uint64_t h = t + ld.hs_go;
            aud_fe_out(3, 0xFE, h + ld.hs_w2);
            ld.st = LD_OFF;
            aud_seq_loader_return(h + ld.hs_ret);
        } else ld.t += ld.hs_per;
        return;
    }
}

static uint64_t fe_due(void) { return ld.st != LD_OFF ? ld_due() : aud_seq_due(); }

void aud_time_to(uint64_t t)                   /* every step that is due before t */
{
    for (;;) {
        uint64_t d = fe_due();
        if (d == AUD_NEVER || d >= t) return;
        if (ld.st != LD_OFF) { ld_step(); continue; }
        aud_seq_step();
        int l = aud_seq_loader();
        if (l) ld_enter_driver(aud_t, l);
    }
}

void aud_time_reset(void)                      /* power-on */
{
    for (int k = 0; k < 4; k++) { h_reset(&hin[k], 0); h_reset(&hout[k], 0); }
    memset(&ld, 0, sizeof ld);
    aud_t = 0;
    aud_code_gen++;
    aud_seq_stop();
    /* the boot ROM clears its page, shows $AA/$BB and waits for $CC (the cycles of its first loop, from reset, as the
     * reference counts them); the reference's ports show $AA/$BB from the start */
    ld.c = ipl_cost;
    ld.ipl = 1;
    h_reset(&hout[0], 0xAA);
    h_reset(&hout[1], 0xBB);
    aud_fe_out(0, 0xAA, 2401);
    aud_fe_out(1, 0xBB, 2406);
    ld.t = 2407;
    ld.st = LD_CC;
}
void aud_time_from_plain(void)
{
    memset(&ld, 0, sizeof ld);
    for (int k = 0; k < 4; k++) { h_reset(&hin[k], aud_s.port[k].latch); h_reset(&hout[k], aud_s.port[k].latch); }
    aud_seq_from_plain();
}
void aud_time_to_plain(void)
{
    uint8_t shown[4];
    for (int k = 0; k < 4; k++) shown[k] = h_get(&hin[k], AUD_NEVER);
    memset(&ld, 0, sizeof ld);
    aud_seq_to_plain(shown);
}
void aud_time_anew(uint64_t t)
{
    if (!aud_s.running) {                       /* nothing was loaded yet: the boot program waits for the game */
        aud_time_reset();
        ld.t = t;
        for (int k = 0; k < 2; k++) h_reset(&hout[k], k ? 0xBB : 0xAA);
        aud_t = t;
        return;
    }
    aud_seq_anew(t);
}
void aud_time_start(uint64_t t)
{
    if (ld.st == LD_OFF && aud_t > t) t = aud_t;
    ld.st = LD_OFF;
    aud_seq_start_at(t);
}
void aud_time_write(int port, uint8_t v, uint64_t t) { h_put(&hin[port & 3], t, v); aud_seq_wrote(port); }
uint8_t aud_time_read(int port, uint64_t t) { return h_get(&hout[port & 3], t); }
void aud_time_settle(void)                     /* whatever the file says: so a step of it always takes time */
{
    if (ld.st == LD_OFF) return;
    if (ld.ipl) ld.c = ipl_cost; else ld_costs_driver();
}
const char *aud_time_odd(uint64_t now)
{
    for (int k = 0; k < 8; k++) { const fe_hist *h = k < 4 ? &hin[k] : &hout[k - 4]; if (h->n < 0 || h->n > FE_H) return "the ports' past is out of range"; }
    if (ld.st < LD_OFF || ld.st > LD_HS || (ld.ipl | 1) != 1 || ld.lag > 1) return "the loader stands nowhere";
    if (ld.st != LD_OFF) return ld.t > now + 2000000u || ld.t + 2000000u < now ? "the loader's time is another one" : NULL;
    if (aud_t > now + 2000000u || aud_t + 2000000u < now) return "the sound program's time is another one";
    return aud_seq_time_odd();
}
void aud_time_state(aud_io io)
{
    io(hin, sizeof hin); io(hout, sizeof hout); io(&ld, sizeof ld);
    io(&aud_t, sizeof aud_t);
}
