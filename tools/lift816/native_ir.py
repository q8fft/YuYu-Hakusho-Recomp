#!/usr/bin/env python3
"""native_ir.py - the game's logic as plain C for the engine, the form and its analysis; native.py writes it.

It reads the player's ROM, explores the program as lift.py does (the same functions, states and jump tables), and
builds its own intermediate form. What the processor needed and the game does not is taken out of that form:
  - registers and flags become local variables; one that nobody reads afterwards is dropped, a flag read by one branch
    becomes that branch's condition;
  - the stack is gone: what a routine saves and restores is a local variable, return addresses do not exist;
  - every routine takes the values it really uses and returns the values its callers really use (a fixpoint over the
    whole call graph);
  - the console's registers are gone: a write to one becomes a call of the engine's own interface by meaning (scroll,
    palette, upload, per-line effect, sound command, band schedule: engine/game/game_rt.h), multiply and divide become
    * and /, polls of a status the engine answers at once end at their first look (with pace = original they look again);
  - branches are put back into if / else / do-while where the shape allows it, goto elsewhere.
The output is ROM-derived: it stays outside git (in the build folder). This file holds code addresses only, no ROM bytes."""
import argparse
import collections
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lift as LF  # noqa: E402
from lift import ROOT, KEY_DEPTH, Lifter, Rom, is_ram_code, load_manifest, reg_name  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
DBG = {}

# ---- expressions: tuples ------------------------------------------------------------------------------------------
# ('c', n)  ('r', var)  ('m', kind, width, addr) kind: ram (offset in the 128 KiB work memory) rom any
# ('o', op, a, b)  ('t', bits, e) truncation  ('!', e)  ('e', name, args) an engine query (ordered like a memory read)
REG16 = ("A", "X", "Y", "D", "dvd", "prod", "quot")
BITS = {"A": 16, "AL": 8, "AH": 8, "X": 16, "Y": 16, "D": 16, "DB": 8, "c": 1, "z": 1, "n": 1, "v": 1, "mx": 8,
        "mpya": 8, "dvd": 16, "prod": 16, "quot": 16, "h": 2}
GLOBALS = ("AL", "AH", "X", "Y", "D", "DB", "c", "z", "n", "v", "mx", "mpya", "dvd", "prod", "quot")
C0, C1 = ("c", 0), ("c", 1)


def c(n): return ("c", n)
def r(v): return ("r", v)


def bits(e):
    k = e[0]
    if k == "c": return e[1].bit_length() if e[1] >= 0 else 32
    if k == "r":
        b = BITS.get(e[1])
        if b: return b
        return {"W": 16, "B": 8, "F": 1, "T": 32}[e[1][0]] if e[1][0] != "T" else TW.get(e[1], 32)
    if k == "m": return e[2] * 8
    if k == "t": return min(e[1], bits(e[2]))
    if k == "!": return 1
    if k == "e": return EW.get(e[1], 16)
    if k == "o":
        op, a, b = e[1:]
        if op in ("==", "!=", "<", ">=", ">", "<=", "&&", "||"): return 1
        if op == "&": return min(bits(a), bits(b))
        if op in ("|", "^"): return max(bits(a), bits(b))
        if op == "+": return min(32, max(bits(a), bits(b)) + 1)
        if op == "*": return min(32, bits(a) + bits(b))
        if op == ">>": return max(0, bits(a) - b[1]) if b[0] == "c" else bits(a)
        if op == "<<": return min(32, bits(a) + b[1]) if b[0] == "c" else 32
        if op in ("/", "%"): return bits(a)
        return 32
    raise ValueError(e)


TW = {}                     # temp name -> bits
EW = {"pad_state": 16, "entropy_byte": 8, "vid_get": 16, "vid_get_lo": 8, "vid_get_hi": 8, "slot_state": 16, "beam_line": 8,
      "beam_state": 8, "snd_port": 8, "snd_ports": 16, "clock_runs": 1, "clocks8": 8, "clocks16": 8, "page_left": 8, "song_from": 16, "song_shift": 32}


def t(w, e):
    """e truncated to w bits"""
    if bits(e) <= w: return e
    if e[0] == "c": return c(e[1] & ((1 << w) - 1))
    if e[0] == "t": return t(min(w, e[1]), e[2]) if e[1] > w else e
    if e[0] == "m" and w in (8, 16) and e[2] * 8 > w: return ("m", e[1], w // 8, e[3])
    if e[0] == "r" and e[1] == "A" and w == 8: return r("AL")
    if e[0] == "r" and e[1][0] == "W" and w == 8: return ("t", 8, e)
    if e[0] == "o" and e[1] in ("+", "-", "&", "|", "^", "*"):
        a, b = t(w, e[2]), t(w, e[3])
        if e[1] in ("+", "-", "*"):                           # the sum is cut anyway
            if a[0] == "t" and a[1] >= w: a = a[2]
            if b[0] == "t" and b[1] >= w: b = b[2]
        if a != e[2] or b != e[3]:
            q = o(e[1], a, b)
            return t(w, q) if q[0] != "o" or q[1] != e[1] else ("t", w, q) if bits(q) > w else q
    if e[0] == "o" and e[1] == "&" and e[3][0] == "c" and e[3][1] == (1 << w) - 1: return t(w, e[2])
    return ("t", w, e)


CMPNEG = {"==": "!=", "!=": "==", "<": ">=", ">=": "<", ">": "<=", "<=": ">"}


def o(op, a, b):
    if a[0] == "c" and b[0] == "c":
        x, y = a[1], b[1]
        f = {"+": lambda: x + y, "-": lambda: (x - y) & 0xFFFFFFFF, "&": lambda: x & y, "|": lambda: x | y,
             "^": lambda: x ^ y, "<<": lambda: (x << y) & 0xFFFFFFFF, ">>": lambda: x >> y, "==": lambda: int(x == y),
             "!=": lambda: int(x != y), "<": lambda: int(x < y), ">=": lambda: int(x >= y), "*": lambda: x * y}.get(op)
        if f: return c(f())
    if op in ("+", "|", "^", "*", "&", "==", "!=") and a[0] == "c" and b[0] != "c": a, b = b, a
    if b == C0:
        if op in ("+", "-", "|", "^", "<<", ">>"): return a
        if op in ("&", "*"): return C0
        if op == ">=": return C1
        if op == "<": return C0
        if op in ("==", "!=") and bits(a) == 1: return a if op == "!=" else neg(a)
    if op == "&" and b[0] == "c":
        if a[0] == "o" and a[1] == "&" and a[3][0] == "c": return o("&", a[2], c(a[3][1] & b[1]))
        if b[1] == (1 << bits(a)) - 1: return a
        if b[1] == 0xFF and bits(a) > 8 and a[0] == "r" and a[1] == "A": return r("AL")
    if op in ("+", "-") and b[0] == "c" and a[0] == "o" and a[1] in ("+", "-") and a[3][0] == "c":
        k = (a[3][1] if a[1] == "+" else -a[3][1]) + (b[1] if op == "+" else -b[1])
        return o("+", a[2], c(k)) if k >= 0 else o("-", a[2], c(-k))
    if op == ">>" and b[0] == "c":
        if bits(a) <= b[1]: return C0
        if a == ("r", "A") and b[1] == 8: return r("AH")
    if op in ("==", "!=") and b == C1 and bits(a) == 1: return a if op == "==" else neg(a)
    if op in ("==", "!=") and b[0] == "c" and a[0] == "t" and a[2][0] == "o" and a[2][1] == "-" and b == C0:
        x, y = a[2][2], a[2][3]                    # (w)(x - y) == 0
        if bits(x) <= a[1] and bits(y) <= a[1]: return o(op, x, y)
    return ("o", op, a, b)


def neg(e):
    if e[0] == "!": return e[1]
    if e[0] == "c": return c(int(not e[1]))
    if e[0] == "o" and e[1] in CMPNEG: return ("o", CMPNEG[e[1]], e[2], e[3])
    if e[0] == "o" and e[1] == "&&": return ("o", "||", neg(e[2]), neg(e[3]))
    if e[0] == "o" and e[1] == "||": return ("o", "&&", neg(e[2]), neg(e[3]))
    return ("!", e)


def neg_bit(e, w):
    """the sign bit of a w-bit value"""
    if e[0] == "c": return c(e[1] >> (w - 1) & 1)
    if bits(e) < w: return C0
    return ("o", ">>", t(w, e), c(w - 1))


def sub(e, m):
    """replaces variables (dict var -> expr), rebuilding so that constants fold"""
    k = e[0]
    if k == "c": return e
    if k == "r":
        v = e[1]
        if v in m: return m[v]
        if v == "AL" and "A" in m: return t(8, m["A"])
        if v == "AH" and "A" in m: return o(">>", m["A"], c(8))
        return e
    if k == "m": return ("m", e[1], e[2], sub(e[3], m))
    if k == "t": return t(e[1], sub(e[2], m))
    if k == "!": return neg(sub(e[1], m))
    if k == "e": return ("e", e[1], tuple(sub(x, m) for x in e[2]))
    return o(e[1], sub(e[2], m), sub(e[3], m))


def rvars(e, out):
    k = e[0]
    if k == "r":
        if e[1] == "A": out.add("AL"); out.add("AH")
        else: out.add(e[1])
    elif k == "m": rvars(e[3], out)
    elif k == "t": rvars(e[2], out)
    elif k == "!": rvars(e[1], out)
    elif k == "e":
        for x in e[2]: rvars(x, out)
    elif k == "o": rvars(e[2], out); rvars(e[3], out)
    return out


def effects(e):
    """(reads memory, has an ordered engine query)"""
    k = e[0]
    if k in ("c", "r"): return (False, False)
    if k == "m":
        a = effects(e[3])
        return (e[1] != "rom" or a[0], a[1])
    if k == "t": return effects(e[2])
    if k == "!": return effects(e[1])
    if k == "e": return (True, e[1] in ORDERED)
    a, b = effects(e[2]), effects(e[3])
    return (a[0] or b[0], a[1] or b[1])


ORDERED = {"entropy_byte", "vid_get", "vid_get_lo", "vid_get_hi", "snd_port"}


def size(e):
    k = e[0]
    if k in ("c", "r"): return 1
    if k == "m": return 1 + size(e[3])
    if k == "t": return size(e[2])
    if k == "!": return size(e[1])
    if k == "e": return 1 + sum(size(x) for x in e[2])
    return 1 + size(e[2]) + size(e[3])


# ---- statements: lists ---------------------------------------------------------------------------------------------
# ['set', var, e]   ['st', kind, width, addr, val]   ['call', fkey]   ['dyn', target, mx, db, d]   ['eng', name, [args]]
# ['hook', role, kind, ea, base, mx]   ['wait', site, clocks]   ['blk', dst, src, step, short, clocks]
# ['clk', (n0, n1, .. nk)]: the clock goes on by n0, a frame's event may fall here, n1, here, .. nk; n + 1: the step that
#   ends with it spoke to a device   ['rt', e]: by e
# terminators: ['go', k] ['br', cond, k1, k2] ['sw', e, [(v, k)], default] ['ret'] ['fault', code, pc]
#   default: ('fault', code, pc) or ('k', key)
def st_uses(s):
    """expressions a statement reads"""
    k = s[0]
    if k == "set": return [s[2]]
    if k == "st": return [s[3], s[4]]
    if k == "dyn": return [s[1]]
    if k == "eng": return list(s[2])
    if k == "hook": return [s[3]]
    if k in ("br", "sw"): return [s[1]]
    if k == "ccall": return [a for _, a in s[2]]
    if k == "cdyn": return [s[1]] + [a for _, a in s[2]]
    if k == "chook": return [s[3]] + [a for _, a in s[6]]
    if k == "blk": return [r("A"), r("X"), r("Y")]
    if k == "rt": return [s[1]]
    return []


def st_map(s, f):
    k = s[0]
    if k == "set": return ["set", s[1], f(s[2])] + s[3:]
    if k == "st": return ["st", s[1], s[2], f(s[3]), f(s[4])]
    if k == "dyn": return ["dyn", f(s[1])] + s[2:]
    if k == "eng": return ["eng", s[1], [f(x) for x in s[2]]]
    if k == "hook": return s[:3] + [f(s[3])] + s[4:]
    if k in ("br", "sw", "rt"): return [k, f(s[1])] + s[2:]
    if k == "ccall": return [k, s[1], [(n, f(a)) for n, a in s[2]]] + s[3:]
    if k == "cdyn": return [k, f(s[1]), [(n, f(a)) for n, a in s[2]]] + s[3:]
    if k == "chook": return s[:3] + [f(s[3])] + s[4:6] + [[(n, f(a)) for n, a in s[6]]] + s[7:]
    return s


BARRIER = ("call", "ccall", "dyn", "cdyn", "hook", "chook", "wait", "blk")


def event_here(s): return s[0] == "clk" and len(s[1]) > 1      # what is read before it is read before it


# ---- how long the original took (engine/game/clock.h) ---------------------------------------------------------------------
# cycles of every operation with byte values, and how many more word values in a / in x and y take; + 1 where the base
# address is not on a page (BASE) or the index leaves the page (PAGE); checked against the model in development
CYC = [int(q, 16) for q in "8684535632246465255754662422647566843356422544652557446624224475"
       "7624735632233465255774662432447566643356422654652557446624426475"
       "3644333622234445265744462522455526243336222444452557444624224445"
       "2634335622234465255764662433647526343356222344652557546624428475"]
CYC_A = [int(q) for q in "0101212101002121011121210100212101011121010011210111112101001121"
         "0101012111000121011101210100012101011121110001210111112101000121"
         "0101010101000101011101010100111101010101010001010111010101000101"
         "0101012101000121011101210100012101010121010001210111012101000121"]
CYC_XY = [int(q) for q in "0000000000000000010000000100010000000000000000000100000001001100"
          "0000000000000000010000000110010000000000000000000100000001100100"
          "0000101000001010000010100000000010101010000010100100101001002120"
          "1000100000001000010000000110010010001000000010000100000001100100"]
BASED = ("dp", "dpx", "dpy", "ind", "indx", "indy", "indl", "indly")
A_OPS = ("LDA", "STA", "ORA", "AND", "EOR", "ADC", "SBC", "CMP", "BIT", "STZ")
XY_OPS = ("LDX", "LDY", "STX", "STY", "CPX", "CPY")
RMW_OPS = ("ASL", "LSR", "ROL", "ROR", "INC", "DEC", "TSB", "TRB")
INNER = 6                                # clocks of a cycle that touches no memory


def speed(a):
    """clocks of one byte at a 24-bit address (the fast half of the cartridge's banks: set at the program's start)"""
    b, w = a >> 16 & 0xFF, a & 0xFFFF
    if 0x40 <= b < 0x80: return 8
    if b >= 0xC0: return 6
    if w >= 0x8000: return 8 if b < 0x40 else 6
    if w < 0x2000: return 8
    if w < 0x4000: return 6
    if w < 0x4200: return 12
    return 6 if w < 0x6000 else 8
BLOCKS = 0x88F29E                        # the fighters' move blocks: there in the original, wherever the engine says a pack's lies (content.c move8)
HOOK_IO = ("AL", "AH", "X", "Y")

# ---- the console's registers, by meaning ----------------------------------------------------------------------------
W8 = {  # 8-bit writes -> (engine call, constant first arguments)
    "INIDISP": ("vid_brightness", []), "OBSEL": ("vid_sprite_setup", []), "BGMODE": ("vid_layer_mode", []),
    "MOSAIC": ("vid_mosaic", []), "BG1SC": ("vid_layer_map", [0]), "BG2SC": ("vid_layer_map", [1]),
    "BG3SC": ("vid_layer_map", [2]), "BG4SC": ("vid_layer_map", [3]), "BG12NBA": ("vid_layer_tiles", [0]),
    "BG34NBA": ("vid_layer_tiles", [1]), "BG1HOFS": ("vid_scroll_x_part", [0]), "BG2HOFS": ("vid_scroll_x_part", [1]),
    "BG3HOFS": ("vid_scroll_x_part", [2]), "BG4HOFS": ("vid_scroll_x_part", [3]),
    "BG1VOFS": ("vid_scroll_y_part", [0]), "BG2VOFS": ("vid_scroll_y_part", [1]),
    "BG3VOFS": ("vid_scroll_y_part", [2]), "BG4VOFS": ("vid_scroll_y_part", [3]), "VMAIN": ("vid_tile_step", []),
    "VMDATAL": ("vid_put_lo", []), "VMDATAH": ("vid_put_hi", []), "M7SEL": ("vid_plane_setup", []),
    "M7A": ("vid_plane_part", [0]), "M7B": ("vid_plane_part", [1]), "M7C": ("vid_plane_part", [2]),
    "M7D": ("vid_plane_part", [3]), "M7X": ("vid_plane_part", [4]), "M7Y": ("vid_plane_part", [5]),
    "CGADD": ("vid_color_at", []), "CGDATA": ("vid_color_part", []), "W12SEL": ("vid_window_layers", [0]),
    "W34SEL": ("vid_window_layers", [1]), "WOBJSEL": ("vid_window_layers", [2]), "WH0": ("vid_window_edge", [0]),
    "WH1": ("vid_window_edge", [1]), "WH2": ("vid_window_edge", [2]), "WH3": ("vid_window_edge", [3]),
    "WBGLOG": ("vid_window_logic", [0]), "WOBJLOG": ("vid_window_logic", [1]), "TM": ("vid_show_main", []),
    "TS": ("vid_show_sub", []), "TMW": ("vid_mask_main", []), "TSW": ("vid_mask_sub", []),
    "CGWSEL": ("vid_math_source", []), "CGADSUB": ("vid_math_mode", []), "COLDATA": ("vid_fixed_color", []),
    "SETINI": ("vid_screen_setup", []), "MDMAEN": ("vid_transfer", []), "HDMAEN": ("vid_line_effects", []),
    "NMITIMEN": ("frame_events", []), "VTIMEL": ("band_line_lo", []), "VTIMEH": ("band_line_hi", []),
    "OAMADDL": ("vid_sprite_at_lo", []), "OAMADDH": ("vid_sprite_at_hi", []),
    "APUIO0": ("snd_command", [0]), "APUIO1": ("snd_command", [1]), "APUIO2": ("snd_command", [2]),
    "APUIO3": ("snd_command", [3])}
W16 = {"VMADDL": ("vid_tile_at", []), "VMDATAL": ("vid_put", []), "VTIMEL": ("band_line", []),
       "OAMADDL": ("vid_sprite_at", []), "WH0": ("vid_window", [0]), "WH2": ("vid_window", [1]), "TM": ("vid_show", []),
       "W12SEL": ("vid_window_layers12", [])}
DROP = {"MEMSEL", "WRIO", "HTIMEL", "HTIMEH", "JOYSER0", "WRDIVH"}
for _n in range(8):
    W8["A1B%d" % _n] = ("slot_bank", [_n])
    W8["DASB%d" % _n] = ("slot_data_bank", [_n])
    W8["DMAP%d" % _n] = ("slot_mode", [_n])
    W8["BBAD%d" % _n] = ("slot_port", [_n])
    W16["DMAP%d" % _n] = ("slot_target", [_n])
    W16["A1TL%d" % _n] = ("slot_address", [_n])
    W16["DASL%d" % _n] = ("slot_size", [_n])
R8 = {"RDVRAML": ("e", "vid_get_lo", ()), "RDVRAMH": ("e", "vid_get_hi", ()), "OPHCT": ("e", "entropy_byte", ()),
      "SLHV": C0, "STAT78": C0, "OPVCT": ("e", "beam_line", ()), "HVBJOY": ("e", "beam_state", ()), "RDNMI": C0, "TIMEUP": C0}
for _n in range(4): R8["APUIO%d" % _n] = ("e", "snd_port", (c(_n),))
R16 = {"JOY1L": ("e", "pad_state", (C0,)), "JOY2L": ("e", "pad_state", (C1,)), "RDVRAML": ("e", "vid_get", ()),
       "TIMEUP": C0, "APUIO0": ("e", "snd_ports", ())}

FAULT = {"RAMCODE": 1, "STACK": 2, "PLP": 3, "DECIMAL": 4, "VECTOR": 5, "TABLE": 6, "EXITMODE": 7, "NORETURN": 8,
         "RTI": 9, "OP": 10, "DEPTH": 11, "INTERNAL": 14}


class Native:
    def __init__(self, lf, over, listed=()):
        self.lf = lf
        self.listed = set(listed)            # stores through a picture setting's number (engine.json setting_lists)
        self.over = over                     # routine pc (low 23 bits) -> {name, in, out}: the engine does it itself
        self.fn = {}                         # fkey -> blocks {key: (stmts, term)}
        self.ntemp = 0
        self.hwsites = collections.Counter()
        self.hooked = set()
        self.syn = 0
        self.ticks = getattr(lf, "yield_sites", {})
        self.song = False                     # the routine that loads sound data: a pack may have moved the song
        self.trace = False                    # every step says where it is, for a developer's comparison of times

    def temp(self, w):
        self.ntemp += 1
        n = "T%d" % self.ntemp
        TW[n] = w
        return n

    # ---- one instruction -> (statements, terminator, extra blocks) ------------------------------------------------------
    def ea(self, mode, v, st, pc):
        """-> (kind, address, register); kind: ram / rom / any / hw / bad"""
        lf = self.lf
        db = c(st.db) if st.db is not None else r("DB")
        dpbase = (lambda k: c((st.d + v + k) & 0xFFFF)) if st.d is not None else \
            (lambda k: t(16, o("+", r("D"), c(v + k))))

        def bank0(e):                         # a bank-0 address known at build time or not
            if e[0] == "c":
                cl = lf.classify(0, e[1])
                return {"wlo": ("ram", e, None), "rom": ("rom", e, None), "hw": ("hw", None, e[1])}[cl]
            return ("any", e, None)
        if mode in ("dp", "dpx", "dpy"):
            if mode == "dp": return bank0(dpbase(0))
            return ("any", t(16, o("+", r("X" if mode == "dpx" else "Y"), dpbase(0))), None)
        if mode in ("sr", "sry"): return ("bad", None, None)
        if mode in ("abs", "absx", "absy", "absl", "abslx"):
            idx = {"absx": r("X"), "absy": r("Y"), "abslx": r("X")}.get(mode)
            if mode in ("absl", "abslx"): bank, w = v >> 16, v & 0xFFFF
            else: bank, w = st.db, v
            if bank is None:
                if not idx and w < 0x2000: return ("ram", c(w), None)      # the same memory in every bank that has any here
                if not idx and (0x2100 <= w < 0x2184 or 0x4016 <= w < 0x4380):
                    return ("hw", None, w)
                a = o("|", o("<<", db, c(16)), c(w))
                if self.song and mode == "absy": a = o("+", a, ("e", "song_shift", ()))
                return ("any", o("+", a, idx) if idx else a, None)
            cl = lf.classify(bank, w)
            a24 = bank << 16 | w
            if cl == "rom":
                q = lf.recipes[bank]; q[0] = min(q[0], w); q[1] = max(q[1], 0xFFFF if idx else w + 1)
            if idx:
                if cl == "hw": self.hwsites["indexed %06X" % pc] += 1
                if self.song and mode == "absy": idx = o("+", idx, ("e", "song_shift", ()))
                return ("any", o("+", idx, c(a24)), w if cl == "hw" else None)
            if cl == "wlo": return ("ram", c(w), None)
            if cl == "whi": return ("ram", c(a24 - 0x7E0000), None)
            if cl == "rom": return ("rom", c(a24), None)
            if cl == "hw": return ("hw", None, w)
            return ("any", c(a24), None)

        def ptr(w, k=None):
            e = dpbase(0) if k is None else t(16, o("+", k, dpbase(0)))
            kind, a, _ = bank0(e)
            return ("m", "ram" if kind == "ram" else "any", w, a)
        dbs = o("<<", db, c(16))
        if mode == "ind": return ("any", o("|", ptr(2), dbs), None)
        if mode == "indy": return ("any", o("+", o("|", ptr(2), dbs), r("Y")), None)
        if mode == "indx": return ("any", o("|", ptr(2, r("X")), dbs), None)
        if mode == "indl": return ("any", ptr(3), None)
        if mode == "indly": return ("any", o("&", o("+", ptr(3), r("Y")), c(0xFFFFFF)), None)
        raise ValueError(mode)

    def hw_read(self, reg, w, pc):
        n = reg_name(reg)
        if n in ("RDMPYL", "RDDIVL", "WRMPYA", "JOY1L", "JOY2L", "RDVRAML", "TIMEUP", "APUIO0") and w == 2 or \
                n in ("RDMPYL", "RDMPYH", "RDDIVL", "RDDIVH"):
            if n == "RDMPYL": return r("prod") if w == 2 else t(8, r("prod"))
            if n == "RDMPYH": return o(">>", r("prod"), c(8))
            if n == "RDDIVL": return r("quot") if w == 2 else t(8, r("quot"))
            if n == "RDDIVH": return o(">>", r("quot"), c(8))
            if n in R16: return R16[n]
        if w == 1 and n in R8: return R8[n]
        if w == 2 and n in ("HVBJOY", "RDNMI", "SLHV", "OPVCT"): return C0
        if n in W8 or n in DROP: self.hwsites["read of %s at %06X" % (n, pc)] += 1
        else: self.hwsites["no such device: read $%04X at %06X" % (reg, pc)] += 1
        return c((reg >> 8) * (0x101 if w == 2 else 1))        # nothing answers: the last byte on the wire

    def high_follows(self, pc):
        """after a store of a dividend's low byte: the high byte is stored too before anything divides or branches"""
        m, x = self.at.m, self.at.x
        for _ in range(16):
            try: op, mn, mode, sz, v = self.lf.decode(pc, m, x)
            except ValueError: return False
            if mn in ("STA", "STZ", "STX", "STY") and mode == "abs":
                if v == 0x4205: return True
                if v == 0x4206: return False
            if mn in ("REP", "SEP"):
                if v & 0x20: m = int(mn == "SEP")
                if v & 0x10: x = int(mn == "SEP")
            elif mn[0] == "B" and mn not in ("BIT",) or mn in ("JMP", "JML", "JSR", "JSL", "RTS", "RTL", "RTI", "PLP", "PLD"): return False
            pc = pc & 0xFF0000 | (pc + sz) & 0xFFFF
        return False

    def hw_write(self, L, reg, w, val, pc):
        n = reg_name(reg)
        lo, hi = t(8, val), t(8, o(">>", val, c(8)))
        if n == "WRMPYA":
            L.append(["set", "mpya", lo])
            if w == 2: self.hw_write(L, reg + 1, 1, hi, pc)
            return
        if n == "WRMPYB":
            L.append(["set", "prod", o("*", r("mpya"), lo)])
            L.append(["set", "quot", lo])
            if w == 2: self.hw_write(L, reg + 1, 1, hi, pc)
            return
        if n == "WRDIVL":
            if w == 2: L.append(["set", "dvd", t(16, val)])
            elif self.high_follows(pc): L.append(["set", "dvd", lo])
            else: L.append(["set", "dvd", o("|", o("&", r("dvd"), c(0xFF00)), lo)])
            return
        if n == "WRDIVH":
            L.append(["set", "dvd", o("|", t(8, r("dvd")), o("<<", lo, c(8)))])
            return
        if n == "WRDIVB":
            d = self.temp(8)
            L.append(["set", d, lo])
            L.append(["set", "quot", ("e", "div16", (r("dvd"), r(d)))])
            L.append(["set", "prod", ("e", "mod16", (r("dvd"), r(d)))])
            return
        if w == 2 and n in W16:
            f, a = W16[n]
            if f == "band_line": val = o("&", val, c(0x1FF))
            L.append(["eng", f, [c(x) for x in a] + [t(16, val)]])
            return
        if w == 2:
            self.hw_write(L, reg, 1, lo, pc)
            self.hw_write(L, reg + 1, 1, hi, pc)
            return
        if n in DROP: return
        if n in W8:
            f, a = W8[n]
            L.append(["eng", f, [c(x) for x in a] + [lo]])
            return
        self.hwsites["no such device: write $%04X at %06X" % (reg, pc)] += 1

    def clocks(self, pc, st):
        """what the step at pc took -> (clocks, [what depends on values of the moment])"""
        op, mn, mode, sz, v = self.lf.decode(pc, st.m, st.x)
        bank = pc & 0xFF0000
        cyc = CYC[op] + (0 if st.m else CYC_A[op]) + (0 if st.x else CYC_XY[op])
        if mode in BASED or mn == "PEI": cyc += int(bool(st.d and st.d & 0xFF))
        k = sz * speed(pc)
        W, WX = (1 if st.m else 2), (1 if st.x else 2)
        n, late = 0, []

        def data(a, n_=1):
            nonlocal k, n
            k += speed(a) * n_; n += n_
        stack = {"PHA": W, "PLA": W, "PHX": WX, "PLX": WX, "PHY": WX, "PLY": WX, "PHP": 1, "PLP": 1, "PHB": 1, "PLB": 1, "PHK": 1,
                 "PHD": 2, "PLD": 2, "PEA": 2, "PER": 2, "PEI": 4, "RTS": 2, "RTL": 3, "RTI": 4, "JSR": 2, "JSL": 3}.get(mn)
        if stack: data(0, stack)
        if mn in ("JSR", "JMP", "JML") and mode in ("absi", "absil", "absix"):
            data((bank if mode == "absix" else 0) | v, 3 if mode == "absil" else 2)
        if (mode in BASED or mn == "PEI") and st.d is None:
            late.append(o("*", o("!=", t(8, r("D")), C0), c(INNER)))
        if mn in A_OPS + XY_OPS + RMW_OPS and mode not in ("immM", "immX", "imm8", "acc", "imp"):
            w, times = WX if mn in XY_OPS else W, 2 if mn in RMW_OPS else 1
            if mode in ("ind", "indx", "indy"): data(0, 2)
            if mode in ("indl", "indly"): data(0, 3)
            kind, a, hw = self.ea(mode, v, st, pc)
            if kind == "ram": data(0, w * times)
            elif kind == "hw": data(hw, times); w > 1 and data(hw + 1, times)
            elif a[0] == "c": data(a[1], times); w > 1 and data(a[1] & 0xFF0000 | a[1] + 1 & 0xFFFF, times)
            elif (pc & 0x7FFFFF) in self.listed: data(0x2100, w * times)
            elif self.lf.content_hooks.get(pc & 0x7FFFFF) == "block_read": data(BLOCKS, w * times)
            else:
                n += w * times
                late.append(o("*", ("e", "clocks%d" % (8 * w), (a,)), c(times)))
            if st.x and mn not in RMW_OPS and mn[:2] != "ST":
                if mode in ("absx", "absy"): late.append(("e", "page_left", (c(v & 0xFF), r(mode[3].upper()))))
                if mode == "indy": late.append(("e", "page_left", (t(8, self.ea("ind", v, st, pc)[1]), r("Y"))))
        return k + INNER * (cyc - sz - n), late

    def speaks(self, pc, st):
        """the step has to do with a device's address: its time is settled with it (clock.c event). So the recorded original does
        with loads, stores and comparisons, and with whatever it leaves to its interpreter (a read and a write back in one step)"""
        _, mn, mode, _, v = self.lf.decode(pc, st.m, st.x)
        if mn not in A_OPS + XY_OPS + RMW_OPS or mode[:2] not in ("dp", "ab"): return False
        kind, _, hw = self.ea(mode, v, st, pc)
        return (pc & 0x7FFFFF) in self.listed or kind == "hw" and 0x2000 <= hw < 0x6000

    def loop_clocks(self, tgt, pc, st):
        """one turn of a short loop that ends with the branch at pc"""
        n = INNER
        while tgt <= pc:
            k, late = self.clocks(tgt, st)
            n += k + 8 * (2 - st.m) * len(late)
            tgt += self.lf.decode(tgt, st.m, st.x)[3]
        return n

    def insn(self, k, st, rec):
        """the step with what it took: the clock stands at the step's start while the step works"""
        L, term, extra = self.step(k, st, rec)
        if term[0] == "fault" and not L: return L, term, extra
        n, late = self.clocks(k[0], st) if not (L and L[-1][0] == "blk") else (0, [])
        if term[0] == "br" and self.lf.decode(k[0], st.m, st.x)[1][0] == "B":
            late = late + [o("*", term[1], c(INNER))]
        head, tail = [["clk", (0, 0)]] + [["rt", e] for e in late], [["clk", (n | 1, 0) if self.speaks(k[0], st) else (n,)]]
        if any(s[0] in ("call", "dyn") for s in L): head, tail = head + tail, []
        if self.trace: head.insert(1, ["eng", "clock_trace", [c(k[0])]])
        if self.ticks.get(k[0] & 0x7FFFFF) in ("tick_start", "logic_end"):
            head = [["eng", "game_" + self.ticks[k[0] & 0x7FFFFF], []]] + head
        return head + L + tail, term, extra

    def step(self, k, st, rec):
        lf = self.lf
        pc = k[0]
        self.at = st
        fk = rec["key"]
        if (pc & 0xFFFF) < 0x8000: return [], ["fault", "RAMCODE", pc], {}
        try:
            op, mn, mode, sz, v = lf.decode(pc, st.m, st.x)
        except ValueError:
            return [], ["fault", "RAMCODE", pc], {}
        bank = pc & 0xFF0000
        nxt = bank | ((pc + sz) & 0xFFFF)
        m8, x8 = st.m == 1, st.x == 1
        W, WX = (8 if m8 else 16), (8 if x8 else 16)
        L, extra = [], {}
        ns = st.copy()
        dep = st.depth
        ACC = r("AL") if m8 else r("A")
        fault = lambda code: (L, ["fault", code, pc], extra)

        def go(npc, s): return s.key(npc)

        def rd(w):
            if mode in ("immM", "immX", "imm8"): return c(v)
            kind, a, hw = self.ea(mode, v, st, pc)
            if kind == "hw" and reg_name(hw) == "SLHV": L.append(["eng", "beam_look", [c(self.clocks(pc, st)[0])]])
            if kind == "bad": raise Bad("STACK")
            if kind == "hw": return self.hw_read(hw, w // 8, pc)
            return ("m", {"block_read": "move", "kind_read": "kind", "cell_read": "cell"}.get(lf.content_hooks.get(pc & 0x7FFFFF), kind), w // 8, a)

        def wr(w, val):
            if (pc & 0x7FFFFF) in self.listed:          # a setting named by a number from a list
                L.append(["eng", "vid_setting", [r("X"), t(8, val)]]); return
            kind, a, hw = self.ea(mode, v, st, pc)
            if kind == "bad": raise Bad("STACK")
            if kind == "hw": self.hw_write(L, hw, w // 8, val, pc)
            elif kind != "rom": L.append(["st", kind, w // 8, a, t(w, val)])

        def flags(e, w):
            L.append(["set", "z", o("==", e, C0)])
            L.append(["set", "n", neg_bit(e, w)])

        def seta(e, w):
            L.append(["set", "AL" if w == 8 else "A", t(w, e)])
            return r("AL") if w == 8 else r("A")

        def push16(e, d):
            L.append(["set", "W%d" % d if d >= 0 else "Wm%d" % -d, e])
            L.append(["set", self.bn(d), o(">>", e, c(8))])
            L.append(["set", self.bn(d + 1), t(8, e)])

        def push8(e, d): L.append(["set", self.bn(d), e])

        def pull16(d):                        # bytes d (high) and d + 1 (low)
            kd = self.kinds.get(k, {})
            if kd.get(d) == "h" and kd.get(d + 1) == "l": return r("W%d" % d if d >= 0 else "Wm%d" % -d)
            return o("|", o("<<", r(self.bn(d)), c(8)), r(self.bn(d + 1)))

        def index(R, e):
            L.append(["set", R, e])
            flags(r(R), WX)
        succ = None
        if mn in ("LDA", "LDX", "LDY"):
            w = W if mn == "LDA" else WX
            e = rd(w)
            if mn == "LDA": flags(seta(e, w), w); ns.ak = v if mode == "immM" else None
            else: index(mn[2], e)
        elif mn in ("STA", "STX", "STY", "STZ"):
            w = W if mn in ("STA", "STZ") else WX
            wr(w, {"STA": ACC, "STX": r("X"), "STY": r("Y"), "STZ": C0}[mn])
        elif mn in ("ADC", "SBC"):
            e = rd(W)
            if e[0] != "c":
                tm = self.temp(W); L.append(["set", tm, e]); e = r(tm)
            T = self.temp(32)
            sign = lambda q: neg_bit(q, W)
            if mn == "ADC":
                L.append(["set", T, ("o", "+", o("+", ACC, e), r("c"))])
                L.append(["set", "v", neg_bit(t(W, o("&", ("o", "^", ACC, r(T)), ("o", "^", e, r(T)))), W)])
                L.append(["set", "c", ("o", ">", r(T), c((1 << W) - 1))])
            else:
                L.append(["set", T, ("o", "-", o("-", ACC, e), neg(r("c")))])
                L.append(["set", "v", neg_bit(t(W, o("&", ("o", "^", ACC, e), ("o", "^", ACC, r(T)))), W)])
                L.append(["set", "c", ("o", ">=", ACC, ("o", "+", e, neg(r("c"))))])
            flags(seta(r(T), W), W)
            ns.ak = None
        elif mn in ("CMP", "CPX", "CPY"):
            w = W if mn == "CMP" else WX
            reg = ACC if mn == "CMP" else r(mn[2])
            e = rd(w)
            if e[0] != "c":
                tm = self.temp(w); L.append(["set", tm, e]); e = r(tm)
            L.append(["set", "c", o(">=", reg, e)])
            L.append(["set", "z", o("==", reg, e)])
            L.append(["set", "n", neg_bit(t(w, o("-", reg, e)), w)])
        elif mn in ("AND", "ORA", "EOR"):
            flags(seta(o({"AND": "&", "ORA": "|", "EOR": "^"}[mn], ACC, rd(W)), W), W)
            ns.ak = None
        elif mn == "BIT":
            e = rd(W)
            if mode == "immM":
                L.append(["set", "z", o("==", o("&", ACC, e), C0)])
            else:
                tm = self.temp(W); L.append(["set", tm, e]); e = r(tm)
                L.append(["set", "z", o("==", o("&", ACC, e), C0)])
                L.append(["set", "n", neg_bit(e, W)])
                L.append(["set", "v", o("&", o(">>", e, c(W - 2)), C1)])
        elif mn in ("TSB", "TRB", "ASL", "LSR", "ROL", "ROR", "INC", "DEC"):
            if mode == "acc": e = ACC
            else:
                tm = self.temp(W); L.append(["set", tm, rd(W)]); e = r(tm)
            cy = None
            if mn == "TSB": L.append(["set", "z", o("==", o("&", ACC, e), C0)]); q = o("|", e, ACC)
            elif mn == "TRB":
                L.append(["set", "z", o("==", o("&", ACC, e), C0)]); q = o("&", e, o("^", ACC, c((1 << W) - 1)))
            elif mn == "ASL": cy = neg_bit(e, W); q = t(W, o("<<", e, C1))
            elif mn == "LSR": cy = o("&", e, C1); q = o(">>", e, C1)
            elif mn == "ROL": cy = neg_bit(e, W); q = t(W, o("|", o("<<", e, C1), r("c")))
            elif mn == "ROR": cy = o("&", e, C1); q = o("|", o(">>", e, C1), o("<<", r("c"), c(W - 1)))
            else: q = t(W, o("+" if mn == "INC" else "-", e, C1))
            if cy is not None:
                tq = self.temp(W); L.append(["set", tq, q]); q = r(tq)
                L.append(["set", "c", cy])
            elif mode != "acc" and mn in ("INC", "DEC"):
                tq = self.temp(W); L.append(["set", tq, q]); q = r(tq)
            if mode == "acc":
                flags(seta(q, W), W); ns.ak = None
            else:
                if mn not in ("TSB", "TRB"): flags(q, W)
                wr(W, q)
        elif mn in ("INX", "INY", "DEX", "DEY"):
            index(mn[2], t(WX, o("+" if mn[:2] == "IN" else "-", r(mn[2]), C1)))
        elif mn in ("TAX", "TAY"): index(mn[2], t(WX, r("A")))
        elif mn in ("TXA", "TYA"): flags(seta(r(mn[1]), W), W); ns.ak = None
        elif mn == "TXY": index("Y", r("X"))
        elif mn == "TYX": index("X", r("Y"))
        elif mn == "TCD":
            L.append(["set", "D", r("A")]); flags(r("D"), 16)
            ns.d = ns.ak if (ns.ak is not None and not m8) else None
        elif mn == "TDC":
            L.append(["set", "A", c(st.d) if st.d is not None else r("D")]); flags(r("A"), 16); ns.ak = st.d
        elif mn == "TXS": ns.depth = 0; ns.stk = ()
        elif mn in ("TSX", "TSC", "TCS", "SED"): return fault("STACK")
        elif mn == "XBA":
            L.append(["set", "A", ("o", "|", ("o", "<<", r("AL"), c(8)), r("AH"))]); flags(r("AL"), 8); ns.ak = None
        elif mn in ("REP", "SEP"):
            on = 1 if mn == "SEP" else 0
            for b, fl in ((1, "c"), (2, "z"), (0x40, "v"), (0x80, "n")):
                if v & b: L.append(["set", fl, c(on)])
            if v & 8 and on: return fault("DECIMAL")
            if v & 0x20: ns.m = on
            if v & 0x10: ns.x = on
            if ns.x == 1 and st.x == 0:
                L.append(["set", "X", t(8, r("X"))]); L.append(["set", "Y", t(8, r("Y"))])
            if ns.m != st.m: ns.ak = None
        elif mn in ("CLC", "SEC", "CLV"): L.append(["set", mn[2].lower(), c(1 if mn == "SEC" else 0)])
        elif mn in ("CLI", "SEI"): L.append(["eng", "frame_events_hold", [c(int(mn == "SEI"))]])
        elif mn in ("CLD", "NOP", "WDM"): pass
        elif mn in ("PHA", "PHX", "PHY"):
            R = {"PHA": "A", "PHX": "X", "PHY": "Y"}[mn]
            w = W if mn == "PHA" else WX
            if w == 16:
                push16(r(R), dep)
                syms = [("const", st.ak >> 8 & 0xFF), ("const", st.ak & 0xFF)] if mn == "PHA" and st.ak is not None \
                    else [("unk",), ("unk",)]
            else:
                push8(r("AL") if R == "A" else r(R), dep)
                syms = [("const", st.ak & 0xFF)] if mn == "PHA" and st.ak is not None else [("unk",)]
            ns.depth += len(syms); ns.stk = st.stk + tuple(syms)
        elif mn in ("PLA", "PLX", "PLY"):
            w = W if mn == "PLA" else WX
            n_ = w // 8
            e = r(self.bn(dep - 1)) if w == 8 else pull16(dep - 2)
            if mn == "PLA": flags(seta(e, w), w); ns.ak = None
            else: index(mn[2], e)
            ns.depth -= n_; ns.stk = st.stk[:-n_] if len(st.stk) >= n_ else ()
        elif mn == "PHB":
            push8(c(st.db) if st.db is not None else r("DB"), dep); ns.depth += 1; ns.stk = st.stk + (("db", st.db),)
        elif mn == "PHK":
            push8(c(pc >> 16), dep); ns.depth += 1; ns.stk = st.stk + (("const", pc >> 16),)
        elif mn == "PHP":
            for fl in "cznv": L.append(["set", "F%s%d" % (fl, dep), r(fl)])
            push8(o("|", o("|", o("|", o("<<", r("n"), c(7)), o("<<", r("v"), c(6))), o("<<", r("z"), C1)),
                    o("|", r("c"), c((st.m << 5) | (st.x << 4)))), dep)
            ns.depth += 1; ns.stk = st.stk + (("P", st.m, st.x),)
        elif mn == "PHD":
            push16(c(st.d) if st.d is not None else r("D"), dep)
            ns.depth += 2; ns.stk = st.stk + (("dh", st.d), ("dl", st.d))
        elif mn in ("PEA", "PER"):
            w_ = v if mn == "PEA" else (pc + sz + (v - 65536 if v > 32767 else v)) & 0xFFFF
            push16(c(w_), dep); ns.depth += 2; ns.stk = st.stk + (("const", w_ >> 8), ("const", w_ & 0xFF))
        elif mn == "PEI":
            kind, a, hw = self.ea("dp", v, st, pc)
            tm = self.temp(16); L.append(["set", tm, ("m", kind, 2, a)]); push16(r(tm), dep)
            ns.depth += 2; ns.stk = st.stk + (("unk",), ("unk",))
        elif mn == "PLB":
            top = st.stk[-1] if st.stk else ("unk",)
            ns.db = top[1] if top[0] in ("const", "db") else None
            if ns.db is None:
                L.append(["set", "DB", r(self.bn(dep - 1))]); flags(r("DB"), 8)
            else: flags(c(ns.db), 8)
            ns.depth -= 1; ns.stk = st.stk[:-1]
        elif mn == "PLD":
            a, b = (st.stk[-2], st.stk[-1]) if len(st.stk) >= 2 else (("unk",), ("unk",))
            if a[0] == "dh" and b[0] == "dl" and a[1] == b[1]: ns.d = a[1]
            elif a[0] == "const" and b[0] == "const": ns.d = a[1] << 8 | b[1]
            else: ns.d = None
            if ns.d is None: L.append(["set", "D", pull16(dep - 2)]); flags(r("D"), 16)
            else: flags(c(ns.d), 16)
            ns.depth -= 2; ns.stk = st.stk[:-2]
        elif mn == "PLP":
            top = st.stk[-1] if st.stk else ("unk",)
            if top[0] != "P": return fault("PLP")
            for fl in "cznv": L.append(["set", fl, r("F%s%d" % (fl, dep - 1))])
            if self.holds: L.append(["eng", "frame_events_hold", [C0]])
            ns.m, ns.x = top[1], top[2]
            if ns.x == 1 and st.x == 0:
                L.append(["set", "X", t(8, r("X"))]); L.append(["set", "Y", t(8, r("Y"))])
            if ns.m != st.m: ns.ak = None
            ns.depth -= 1; ns.stk = st.stk[:-1]
        elif mn in ("BRA", "BRL", "BEQ", "BNE", "BCC", "BCS", "BMI", "BPL", "BVC", "BVS"):
            lim = 32767 if mn == "BRL" else 127
            tgt = bank | ((pc + sz + (v - 2 * lim - 2 if v > lim else v)) & 0xFFFF)
            cond = {"BEQ": r("z"), "BNE": neg(r("z")), "BCC": neg(r("c")), "BCS": r("c"), "BMI": r("n"),
                    "BPL": neg(r("n")), "BVC": neg(r("v")), "BVS": r("v")}.get(mn)
            p23 = pc & 0x7FFFFF
            if cond is None: return L, ["go", go(tgt, ns)], extra
            if tgt <= pc and p23 in lf.poll_sites:              # answered at once, unless the original's time counts
                return L, ["br", o("&&", ("e", "clock_runs", ()), cond), go(tgt, ns), go(nxt, ns)], extra
            if tgt <= pc and p23 in lf.wait_sites:
                sk = self.synkey()
                extra[sk] = ([["wait", lf.wait_sites[p23], self.loop_clocks(tgt, pc, st)]], ["go", go(tgt, ns)])
                return L, ["br", cond, sk, go(nxt, ns)], extra
            return L, ["br", cond, go(tgt, ns), go(nxt, ns)], extra
        elif mn in ("JMP", "JML"): return self.jump(k, st, rec, L, extra, mn, mode, sz, v, ns)
        elif mn in ("JSR", "JSL"):
            if mode == "absix": return self.table(k, st, rec, L, extra, v, ns, nxt, True)
            tgt = (bank | v) if mn == "JSR" else v
            if is_ram_code(tgt): return fault("RAMCODE")
            return self.call(L, extra, pc, tgt, ns, nxt)
        elif mn in ("RTS", "RTL"):
            n_ = 2 if mn == "RTS" else 3
            top = st.stk[-n_:] if (dep >= n_ and len(st.stk) >= n_) else ()
            isc = lambda e: e[0] == "const" or (e[0] == "db" and e[1] is not None)
            if dep != 0 and top and all(isc(e) for e in top):
                tgt = (bank if n_ == 2 else top[-3][1] << 16) | (((top[-2][1] << 8 | top[-1][1]) + 1) & 0xFFFF)
                ns.depth -= n_; ns.stk = st.stk[:-n_]
                return L, ["go", go(tgt, ns)], extra
            if dep != 0 and top and all(lf.cvals(e) is not None for e in top):
                his, los = sorted(lf.cvals(top[-2])), sorted(lf.cvals(top[-1]))
                bks = sorted(lf.cvals(top[-3])) if n_ == 3 else [bank >> 16]
                ns.depth -= n_; ns.stk = st.stk[:-n_]
                e = pull16(dep - 2)
                if n_ == 3: e = o("|", e, o("<<", r(self.bn(dep - 3)), c(16)))
                cs = []
                for b_ in bks:
                    for h_ in his:
                        for l_ in los:
                            w_ = h_ << 8 | l_
                            if w_ in lf.pushed:
                                cs.append((w_ if n_ == 2 else b_ << 16 | w_, go(b_ << 16 | ((w_ + 1) & 0xFFFF), ns)))
                return L, ["sw", e, cs, ("fault", "STACK", pc)], extra
            if dep == n_ and top:
                e = pull16(dep - 2)
                if n_ == 2: tex = o("|", t(16, o("+", e, C1)), c(bank))
                else: tex = o("|", t(16, o("+", e, C1)), o("<<", r(self.bn(dep - 3)), c(16)))
                ns.depth = 0; ns.stk = ()
                return self.dyn(L, extra, pc, tex, ns)
            if dep != 0: return fault("STACK")
            return self.leave(L, st, rec), ["ret"], extra
        elif mn == "RTI":
            if dep != 0: return fault("RTI")
            return self.leave(L, st, rec), ["ret"], extra
        elif mn in ("MVN", "MVP"):
            L.append(["blk", v & 0xFF, v >> 8, 1 if mn == "MVN" else -1, x8, sz * speed(pc) + (CYC[op] - sz - 2) * INNER])
            ns.db = v & 0xFF; ns.ak = None
        elif mn == "XCE": L.append(["set", "c", C1])
        else: return fault("OP")
        return L, ["go", go(nxt, ns)], extra

    @staticmethod
    def bn(d): return "B%d" % d if d >= 0 else "Bm%d" % -d

    def synkey(self):
        self.syn += 1
        return ("syn", self.syn)

    def leave(self, L, st, rec):
        if st.db is not None: L.append(["set", "DB", c(st.db)])
        if st.d is not None: L.append(["set", "D", c(st.d)])
        if rec["exit"] == "multi": L.append(["set", "mx", c((st.m << 5) | (st.x << 4))])
        return L

    def enter(self, L, ns):
        """the callee may read the bank or the base as a value: constants become values here (dropped if unread)"""
        if ns.db is not None: L.append(["set", "DB", c(ns.db)])
        if ns.d is not None: L.append(["set", "D", c(ns.d)])

    def call(self, L, extra, pc, tgt, ns, nxt, tail=False):
        fk = (tgt, ns.m, ns.x, ns.db, ns.d)
        rec = self.lf.funcs[fk]
        self.enter(L, ns)
        L.append(["call", fk])
        ex = rec["exit"]
        if ex == "pending": ex = fk[1:]
        if tail: return L, ["ret"], extra
        if ex == "multi": return L, self.cont(pc, nxt, ns, rec["exits"], extra), extra
        if ex is None: return L, ["fault", "NORETURN", pc], extra
        return L, ["go", ns.copy(m=ex[0], x=ex[1], db=ex[2], d=ex[3], ak=None).key(nxt)], extra

    def cont(self, pc, nxt, ns, exits, extra):
        cs = []
        for (m_, x_), (db_, d_) in sorted(exits.items()):
            k2 = ns.copy(m=m_, x=x_, db=db_, d=d_, ak=None).key(nxt)
            if x_:
                sk = self.synkey()
                extra[sk] = ([["set", "X", t(8, r("X"))], ["set", "Y", t(8, r("Y"))]], ["go", k2])
                k2 = sk
            cs.append(((m_ << 5) | (x_ << 4), k2))
        return ["sw", r("mx"), cs, ("fault", "EXITMODE", pc)]

    def dyn(self, L, extra, pc, tex, ns):
        mx = (ns.m << 5) | (ns.x << 4)
        if ns.depth == 0:
            self.enter(L, ns)
            L.append(["dyn", tex, mx, ns.db, ns.d])
            if self.multi: L.append(["set", "mx", c(mx)])
            return L, ["ret"], extra
        top = ns.stk[-2:] if (len(ns.stk) >= 2 and ns.depth >= 2) else ()
        if top and all(e[0] == "const" for e in top):
            cont = (pc & 0xFF0000) | (((top[0][1] << 8 | top[1][1]) + 1) & 0xFFFF)
            ns2 = ns.copy(depth=ns.depth - 2, stk=ns.stk[:-2], ak=None)
            self.enter(L, ns)
            L.append(["dyn", tex, mx, ns.db, ns.d])
            return L, ["go", ns2.key(cont)], extra
        return L, ["fault", "VECTOR", pc], extra

    def table_target(self, bank, v): return o("|", ("m", "any", 2, o("|", t(16, o("+", r("X"), c(v))), c(bank))), c(bank))

    def jump(self, k, st, rec, L, extra, mn, mode, sz, v, ns):
        lf, pc = self.lf, k[0]
        bank = pc & 0xFF0000
        rom_ptr = mode in ("absi", "absil") and v >= 0x8000
        if mode in ("absj", "absl") or rom_ptr:
            if rom_ptr:
                p_ = lf.rom.r16(v) | ((lf.rom.r8(v + 2) << 16) if mode == "absil" else 0)
                tgt = (bank | p_) if mode == "absi" else p_
            else: tgt = (bank | v) if mode == "absj" else v
            if is_ram_code(tgt): return L, ["fault", "RAMCODE", pc], extra
            if (tgt & 0x7FFFFF) in lf.entries and st.depth == 0 and tgt != rec["key"][0]:
                return self.tail(L, extra, pc, tgt, ns, rec)
            return L, ["go", ns.key(tgt)], extra
        disp = lf.dispatch.get(pc & 0x7FFFFF)
        if mode == "absix" and not disp and st.depth > 0 and not lf.const_ret(st):
            cs = [(idx, ns.key(tg)) for idx, tg in lf.table_words(bank, v)]
            return L, ["sw", r("X"), cs, ("fault", "VECTOR", pc)], extra
        if mode == "absix" and not disp: return self.dyn(L, extra, pc, self.table_target(bank, v), ns)
        if mode == "absix": return self.table(k, st, rec, L, extra, v, ns, None, False)
        p = ("m", "ram", 2 if mode == "absi" else 3, c(v))
        tex = o("|", p, c(bank)) if mode == "absi" else p
        if disp:
            tset = sorted(set((bank | tg & 0xFFFF) if mode == "absi" else tg for tg in disp))
            tm = self.temp(24); L.append(["set", tm, tex])
            sk = self.synkey()
            L2, term, _ = self.dyn([], extra, pc, r(tm), ns)
            extra[sk] = (L2, term)
            return L, ["sw", r(tm), [(tg, ns.key(tg)) for tg in tset], ("k", sk)], extra
        return self.dyn(L, extra, pc, tex, ns)

    def tail(self, L, extra, pc, tgt, ns, rec):
        fk = (tgt, ns.m, ns.x, ns.db, ns.d)
        ex = self.lf.funcs[fk]["exit"]
        self.enter(L, ns)
        L.append(["call", fk])
        if rec["exit"] == "multi" and ex not in ("multi", None, "pending"):
            L.append(["set", "mx", c((ex[0] << 5) | (ex[1] << 4))])
        if ex not in ("multi", None, "pending"):
            if ex[2] is not None: L.append(["set", "DB", c(ex[2])])
            if ex[3] is not None: L.append(["set", "D", c(ex[3])])
        return L, ["ret"], extra

    def table(self, k, st, rec, L, extra, v, ns, nxt, iscall):
        lf, pc = self.lf, k[0]
        bank = pc & 0xFF0000
        tset = lf.dispatch.get(pc & 0x7FFFFF, set())
        if not tset:                                  # JSR (abs,X) the manifest does not resolve
            self.enter(L, ns)
            L.append(["dyn", self.table_target(bank, v), (ns.m << 5) | (ns.x << 4), ns.db, ns.d])
            return L, ["go", ns.copy(ak=None).key(nxt)], extra
        tlow = set(x & 0xFFFF for x in tset)
        cs, i = [], 0
        while i < 512:
            e = lf.rom.r16(bank | ((v + 2 * i) & 0xFFFF))
            if e not in tlow: break
            tg = bank | e
            if iscall:
                sk = self.synkey()
                q = self.call([], extra, pc, tg, ns.copy(), nxt)
                extra[sk] = (q[0], q[1])
                cs.append((2 * i, sk))
            else: cs.append((2 * i, ns.key(tg)))
            i += 1
        sk = self.synkey()
        if iscall:
            D = []
            self.enter(D, ns)
            D.append(["dyn", self.table_target(bank, v), (ns.m << 5) | (ns.x << 4), ns.db, ns.d])
            extra[sk] = (D, ["go", ns.copy(ak=None).key(nxt)])
        else:
            q = self.dyn([], extra, pc, self.table_target(bank, v), ns)
            extra[sk] = (q[0], q[1])
        return L, ["sw", r("X"), cs, ("k", sk)], extra

    # ---- a routine -------------------------------------------------------------------------------------------------
    def slot_kinds(self, rec):
        """per state: stack byte index -> h / l (the halves of one 16-bit push) / b (a single byte) / None (mixed)"""
        lf, states = self.lf, rec["states"]
        kinds, work = {}, [(rec["reach0"], {})]
        while work:
            k, kd = work.pop()
            if k in kinds:
                old = kinds[k]
                new = {i: (x if old.get(i) == x else None) for i, x in kd.items() if i in old}
                if new == old: continue
                kd = new
            kinds[k] = kd
            if k not in states or k in rec["conflicts"]: continue
            st = states[k]
            try: op, mn, mode, sz, v = lf.decode(k[0], st.m, st.x)
            except ValueError: continue
            out, d = kd, st.depth
            two = mn in ("PHD", "PEA", "PER", "PEI") or (mn == "PHA" and not st.m) or (mn in ("PHX", "PHY") and not st.x)
            one = mn in ("PHB", "PHK", "PHP") or (mn == "PHA" and st.m) or (mn in ("PHX", "PHY") and st.x)
            if two: out = dict(kd); out[d] = "h"; out[d + 1] = "l"
            elif one: out = dict(kd); out[d] = "b"
            for nk in rec["succ"].get(k, ()): work.append((nk, out))
        return kinds

    def build(self, fk):
        lf = self.lf
        rec = lf.funcs[fk]
        blocks = {}
        if "reach" not in rec:
            self.fn[fk] = ({0: ([], ["fault", "RAMCODE", fk[0]])}, 0)
            return
        pc0, m0, x0, db0, d0 = fk
        self.multi = rec["exit"] == "multi"
        self.holds = False                    # a routine that keeps the frame's events off until it puts the flags back
        for k in rec["reach"]:
            st = rec["states"].get(k)
            if st and st.depth and (k[0] & 0xFFFF) >= 0x8000 and k not in rec["conflicts"]:
                try: self.holds |= lf.decode(k[0], st.m, st.x)[1] == "SEI"
                except ValueError: pass
        entry = LF.St(m0, x0, db0, d0).key(pc0)
        rec["reach0"] = entry
        # successors first (the terminators name keys), then stack kinds, then the final form
        self.kinds = {}
        for pas in (0, 1):
            blocks, rec["succ"] = {}, {}
            for k in rec["reach"]:
                if k in rec["conflicts"]:
                    blocks[k] = ([], ["fault", "DEPTH", k[0]]); continue
                st = rec["states"][k]
                hk = lf.content_hooks.get(k[0] & 0x7FFFFF)
                n0 = self.ntemp
                try: L, term, extra = self.insn(k, st, rec)
                except Bad as e: L, term, extra = [], ["fault", e.args[0], k[0]], {}
                if hk in ("block_read", "kind_read", "cell_read"): self.hooked.add(k[0] & 0x7FFFFF); hk = None   # the read itself asks
                if hk and term[0] == "go" and pas:
                    self.hook(blocks, k, st, hk, L, term); self.hooked.add(k[0] & 0x7FFFFF)
                else: blocks[k] = (L, term)
                blocks.update(extra)
                s = set(targets(term))
                for q in extra.values(): s |= set(targets(q[1]))
                rec["succ"][k] = s
            if pas == 0: self.kinds = self.slot_kinds(rec)
        for k in list(blocks):
            for x in targets(blocks[k][1]):
                if x not in blocks: blocks[x] = ([], ["fault", "INTERNAL", pc0]); DBG.setdefault("missing", []).append((fk, k, x))
        self.fn[fk] = (blocks, entry)

    def hook(self, blocks, k, st, role, L, term):
        """an engine content hook before one instruction: 0 = run it, 1 = the engine did it, 2 = its inputs changed"""
        lf, pc = self.lf, k[0]
        op, mn, mode, sz, v = lf.decode(pc, st.m, st.x)
        ea = C0
        if mode not in ("immM", "immX", "imm8", "imp", "acc", "absj") and mn not in ("JSR", "JSL"):
            kind, a, hw = self.ea(mode, v, st, pc)
            if kind in ("ram", "rom", "any"): ea = a
            if kind == "ram" and a[0] == "c" and a[1] >= 0x2000: ea = c(a[1] + 0x7E0000)
        body, done = self.synkey(), term[1]
        blocks[body] = (L, term)
        if role.startswith("do_"): done = self.synkey(); blocks[done] = ([], ["ret"])   # done: leave the routine
        if role == "menu_top":                        # the engine answered the read: its flags
            done = self.synkey()
            blocks[done] = ([["set", "z", o("==", r("A"), C0)], ["set", "n", neg_bit(r("A"), 16)]], ["go", term[1]])
        blocks[k] = ([["hook", role, 0, ea, 0, 0]], ["br", o("==", r("h"), C1), done, body])


class Bad(Exception): pass


def targets(term):
    k = term[0]
    if k == "go": return [term[1]]
    if k == "br": return [term[2], term[3]]
    if k == "sw": return [x for _, x in term[2]] + ([term[3][1]] if term[3][0] == "k" else [])
    return []


def retarget(term, m):
    k = term[0]
    if k == "go": return ["go", m(term[1])]
    if k == "br": return ["br", term[1], m(term[2]), m(term[3])]
    if k == "sw": return ["sw", term[1], [(v, m(x)) for v, x in term[2]], ("k", m(term[3][1])) if term[3][0] == "k" else term[3]]
    return term


# ---- whole-program analysis --------------------------------------------------------------------------------------------
ALLG = frozenset(GLOBALS)


class Opt:
    def __init__(self, nat, dynamic):
        self.nat = nat
        self.fn = nat.fn
        self.dynamic = dynamic                # functions run-time dispatch may reach
        self.mod, self.livein, self.demand = {}, {}, {}
        self.dynin, self.dyndem = frozenset(), frozenset()

    @staticmethod
    def defs(s):
        if s[0] == "set": return ("AL", "AH") if s[1] == "A" else (s[1],)
        if s[0] == "blk": return ("AL", "AH", "X", "Y")
        return ()

    def simplify(self, blocks, entry):
        """jump threading over empty blocks, constant branches, merging of straight lines"""
        while True:
            alias = {}
            for k, (L, term) in blocks.items():
                if not L and term[0] == "go" and term[1] != k: alias[k] = term[1]

            def m(x):
                seen = set()
                while x in alias and x not in seen: seen.add(x); x = alias[x]
                return x
            for k in blocks:
                L, term = blocks[k]
                term = retarget(term, m)
                if term[0] == "br" and (term[1][0] == "c" or term[2] == term[3]):
                    term = ["go", term[2] if term[1] != C0 else term[3]]
                if term[0] == "sw" and term[1][0] == "c":
                    hit = [x for v, x in term[2] if v == term[1][1]]
                    if hit: term = ["go", hit[0]]
                    elif term[3][0] == "k": term = ["go", term[3][1]]
                blocks[k] = (L, term)
            entry = m(entry)
            seen, stack, preds = set(), [entry], collections.Counter()
            while stack:
                k = stack.pop()
                if k in seen: continue
                seen.add(k)
                for x in targets(blocks[k][1]): preds[x] += 1; stack.append(x)
            for k in list(blocks):
                if k not in seen: del blocks[k]
            merged = False
            for k in list(blocks):
                while k in blocks and blocks[k][1][0] == "go":
                    x = blocks[k][1][1]
                    if x == k or x == entry or preds[x] != 1: break
                    blocks[k] = (blocks[k][0] + blocks[x][0], blocks[x][1])
                    del blocks[x]; merged = True
            if not merged and not any(not L and t_[0] == "go" and t_[1] != k for k, (L, t_) in blocks.items() if k != entry):
                return blocks, entry

    @staticmethod
    def join_clocks(blocks):
        """steps that touch nothing anybody else sees are one stretch of time; where an event could fall in it stays known"""
        for k, (L, term) in blocks.items():
            out, have = [], None
            for s in L:
                if s[0] == "rt" and s[1][0] == "c": s = ["clk", (s[1][1],)]
                if s[0] == "clk":
                    if have and len(have) > 1 and have[-2] & 1 and have[-1] == 0 == s[1][0] and len(s[1]) > 1: s = ["clk", s[1][1:]]   # one place, not two
                    have = s[1] if have is None else have[:-1] + (have[-1] + s[1][0],) + s[1][1:]
                    continue
                if have is not None and not (s[0] == "set" and effects(s[2]) == (False, False)): out.append(["clk", have]); have = None
                out.append(s)
            if have is not None: out.append(["clk", have])
            blocks[k] = (out, term)

    def local_const(self, blocks):
        """forward substitution of constants and of copies inside each block (variables only)"""
        for k, (L, term) in blocks.items():
            env = {}
            out = []
            for s in L:
                if env: s = st_map(s, lambda e: sub(e, env))
                if s[0] == "set":
                    v, e = s[1], s[2]
                    kill = ("A", "AL", "AH") if v in ("A", "AL", "AH") else (v,)
                    if v == "AL" and "A" in env and env["A"][0] == "c" and e[0] == "c":
                        env["A"] = c(env["A"][1] & 0xFF00 | e[1]); s = ["set", "A", env["A"]]
                        env.pop("AL", None); out.append(s); self.kill_refs(env, v); continue
                    for x in kill: env.pop(x, None)
                    self.kill_refs(env, v)
                    if e[0] == "c": env[v] = e
                elif s[0] in ("call", "dyn", "hook", "blk"):
                    m = self.mod.get(s[1], ALLG) if s[0] == "call" else ALLG
                    for x in list(env):
                        if x in m or (x == "A" and ("AL" in m or "AH" in m)) or x == "h": env.pop(x)
                out.append(s)
            if env: term = st_map(term, lambda e: sub(e, env))
            blocks[k] = (out, term)

    @staticmethod
    def kill_refs(env, v):
        bad = {"AL", "AH"} if v == "A" else {v}
        for x in list(env):
            if rvars(env[x], set()) & bad: env.pop(x)

    def calc_mod(self):
        direct, callees = {}, {}
        for fk, (blocks, e) in self.fn.items():
            m, cs = set(), set()
            for L, term in blocks.values():
                for s in L:
                    if s[0] == "call": cs.add(s[1])
                    elif s[0] in ("dyn",): cs.add("dyn")
                    elif s[0] == "hook": m |= set(HOOK_IO)
                    else: m |= set(self.defs(s)) & ALLG
            direct[fk], callees[fk] = m, cs
        direct["dyn"], callees["dyn"] = set(), set(self.dynamic)
        mod = {k: set(v) for k, v in direct.items()}
        ch = True
        while ch:
            ch = False
            for k in mod:
                for q in callees[k]:
                    if q in mod and not mod[q] <= mod[k]: mod[k] |= mod[q]; ch = True
        self.mod = {k: frozenset(v) for k, v in mod.items()}

    def before(self, s, live, fkdem, rec):
        """live variables before statement s, given those after it; records what calls are asked for"""
        if s[0] == "set":
            ds = self.defs(s)
            if not any(d in live for d in ds): return live, False
            live = live - set(ds)
            if s[1] == "A":                                        # half-precise: an unread half asks for less
                pass
            return live | rvars(s[2], set()), True
        if s[0] == "call":
            q = s[1]
            m = self.mod[q]
            if rec is not None: rec[q] = rec.get(q, frozenset()) | (live & m)
            return (live - m) | self.livein.get(q, frozenset()), True
        if s[0] == "dyn":
            m = self.mod["dyn"]
            if rec is not None: rec["dyn"] = rec.get("dyn", frozenset()) | (live & m)
            return (live - m) | self.dynin | rvars(s[1], set()), True
        if s[0] == "hook":
            return (live - {"h"}) | set(HOOK_IO) | rvars(s[3], set()), True
        live = live - set(self.defs(s))
        u = set()
        for e in st_uses(s): rvars(e, u)
        return live | u, True

    def live_blocks(self, fk, blocks, rec):
        order = list(blocks)[::-1]
        lin = {k: frozenset() for k in blocks}
        dem = self.demand.get(fk, frozenset())
        preds = collections.defaultdict(set)
        for k, (L, term) in blocks.items():
            for x in targets(term): preds[x].add(k)
        work, inq = collections.deque(order), set(order)
        while work:
            k = work.popleft(); inq.discard(k)
            L, term = blocks[k]
            live = self.out_live(term, lin, dem)
            for s in reversed(L): live, _ = self.before(s, live, dem, None)
            live = frozenset(live)
            if live != lin[k]:
                lin[k] = live
                for p in preds[k]:
                    if p not in inq: inq.add(p); work.append(p)
        if rec is not None:
            for k, (L, term) in blocks.items():
                live = self.out_live(term, lin, dem)
                for s in reversed(L): live, _ = self.before(s, live, dem, rec)
        return lin

    @staticmethod
    def out_live(term, lin, dem):
        if term[0] == "ret": return set(dem)
        live = set()
        for x in targets(term): live |= lin[x]
        for e in st_uses(term): rvars(e, live)
        return live

    def interproc(self):
        self.calc_mod()
        self.livein = {fk: frozenset() for fk in self.fn}
        self.dynin, self.dyndem = frozenset(), frozenset(["mx"])       # the mode a multi-exit routine came back in
        self.demand = {fk: (self.dyndem & self.mod[fk]) if fk in self.dynamic else frozenset() for fk in self.fn}
        callers = collections.defaultdict(set)
        for fk, (blocks, e) in self.fn.items():
            for L, term in blocks.values():
                for s in L:
                    if s[0] == "call": callers[s[1]].add(fk)
                    elif s[0] == "dyn": callers["dyn"].add(fk)
        work = collections.deque(self.fn); inq = set(self.fn)
        n = 0
        while work:
            fk = work.popleft(); inq.discard(fk); n += 1
            blocks, entry = self.fn[fk]
            rec = {}
            lin = self.live_blocks(fk, blocks, rec)
            li = frozenset(lin[entry] & ALLG)

            def push(x):
                if x not in inq: inq.add(x); work.append(x)
            if li != self.livein[fk]:
                self.livein[fk] = li
                for p in callers[fk]: push(p)
                if fk in self.dynamic and not li <= self.dynin:
                    self.dynin |= li
                    for p in callers["dyn"]: push(p)
            for q, want in rec.items():
                if q == "dyn":
                    if not want <= self.dyndem:
                        self.dyndem |= want
                        for f in self.dynamic:
                            w = self.demand[f] | (self.dyndem & self.mod[f])
                            if w != self.demand[f]: self.demand[f] = w; push(f)
                elif q in self.demand and not want <= self.demand[q]:
                    self.demand[q] |= want; push(q)
        return n

    def dce(self, fk):
        blocks, entry = self.fn[fk]
        lin = self.live_blocks(fk, blocks, None)
        dem = self.demand.get(fk, frozenset())
        n = 0
        for k, (L, term) in blocks.items():
            live = self.out_live(term, lin, dem)
            out = []
            for s in reversed(L):
                if s[0] == "set" and s[1] == "A" and "AH" not in live and "AL" in live:
                    s = ["set", "AL", t(8, s[2])]
                if s[0] == "set" and not effects(s[2])[1] and not any(d in live for d in self.defs(s)): n += 1; continue
                live2, keep = self.before(s, live, dem, None)
                if s[0] == "set" and s[1] == "AL": s = ["set", "AL", s[2], "AH" in live]    # keeps the high byte
                live = live2
                out.append(s)
            blocks[k] = (out[::-1], term)
        return n

    # ---- calls with their real values, then one-use values into their place ---------------------------------------------
    def concrete(self, fk):
        blocks, entry = self.fn[fk]
        lin = self.live_blocks(fk, blocks, None)
        dem = self.demand.get(fk, frozenset())
        for k, (L, term) in blocks.items():
            live = self.out_live(term, lin, dem)
            out = []
            for s in reversed(L):
                live2, _ = self.before(s, live, dem, None)
                if s[0] == "set" and s[1] == "A" and "AH" not in live: s = ["set", "AL", t(8, s[2])]
                if s[0] == "set" and s[1] == "AL": s = ["set", "AL", s[2], "AH" in live]    # keeps the high byte
                if s[0] == "call":
                    q = s[1]
                    ins = [(v, half(v, self.livein[q])) for v in order_vars(self.livein[q])]
                    outs = [half(v, self.demand[q])[1] for v in order_vars(self.demand[q])]
                    s = ["ccall", q, ins, outs, frozenset(live)]
                elif s[0] == "dyn":
                    ins = [(v, half(v, self.dynin)) for v in order_vars(self.dynin)]
                    s = ["cdyn", s[1], ins, [half(v, self.dyndem)[1] for v in order_vars(self.dyndem)], s[2], s[3], s[4], frozenset(live)]
                elif s[0] == "hook":
                    s = ["chook", s[1], s[2], s[3], s[4], s[5], [(v, r(v)) for v in ("A", "X", "Y")]]
                live = live2
                out.append(s)
            blocks[k] = (out[::-1], term)
        self.lin = lin

    @staticmethod
    def cdefs(s):
        if s[0] == "set": return set(Opt.defs(s))
        if s[0] == "ccall": return atoms(s[3])
        if s[0] == "cdyn": return atoms(s[3])
        if s[0] == "chook": return {"AL", "AH", "X", "Y", "h"}
        if s[0] == "blk": return {"AL", "AH", "X", "Y"}
        return set()

    def forward(self, fk):
        blocks, entry = self.fn[fk]
        lin = self.clive(fk)
        dem = self.demand.get(fk, frozenset())
        for k, (L, term) in blocks.items():
            lout = set(dem) if term[0] == "ret" else set()          # live past the terminator's own condition
            for x in targets(term): lout |= lin[x]
            S = L + [term]
            i = 0
            changed = True
            while changed:
                changed = False
                i = 0
                while i < len(S) - 1:
                    s = S[i]
                    if s[0] != "set": i += 1; continue
                    v, e = s[1], s[2]
                    ds = set(self.defs(s))
                    hb = v == "AL" and len(s) > 3 and s[3]
                    uses, j, stop = [], i + 1, None
                    while j < len(S):
                        u = set()
                        for q in st_uses(S[j]): rvars(q, u)
                        if u & ds: uses.append(j)
                        if self.cdefs(S[j]) & ds: stop = j; break
                        j += 1
                    dead_after = (stop is not None and (ds <= self.cdefs(S[stop]) or not self.partial_live(S, stop, ds, lout))) \
                        or (stop is None and not (ds & lout))
                    if stop is not None and S[stop][0] == "set" and S[stop][1] == "AL" and len(S[stop]) > 3 and S[stop][3] \
                            and "AH" in ds: dead_after = False
                    if S[-1][0] == "ret" and stop is None and ds & set(dem): dead_after = False
                    if not uses:
                        if dead_after and not effects(e)[1]: del S[i]; changed = True; continue
                        i += 1; continue
                    if hb or any(S[x][0] == "blk" for x in uses): i += 1; continue     # a block move works on the variables
                    if v == "AL":                               # a later read of both halves needs the variable
                        if any("AH" in self.uvars(S[x]) for x in uses): i += 1; continue
                    cnt = sum(self.count(S[x], v) for x in uses)
                    simple = e[0] in ("c",) or (e[0] == "r" and e[1] not in ("AL", "AH", "A"))
                    if not dead_after or (cnt > 1 and not simple) or (size(e) > 14 and not simple):
                        i += 1; continue
                    ok = all(self.clear(S, i, x, e) for x in uses)
                    if not ok: i += 1; continue
                    mp = {v: e}
                    for x in uses:
                        keep = S[x][3:] if S[x][0] == "set" else None
                        S[x] = st_map(S[x], lambda q: sub(q, mp))
                        if keep: S[x] = S[x] + keep
                    del S[i]; changed = True
            blocks[k] = (S[:-1], S[-1])

    def partial_live(self, S, stop, ds, lout):
        """some of ds that statement `stop` does not define is still read later"""
        rest = ds - self.cdefs(S[stop])
        for j in range(stop, len(S)):
            if self.uvars(S[j]) & rest and j > stop: return True
            rest = rest - self.cdefs(S[j])
            if not rest: return False
        return bool(rest & lout)

    @staticmethod
    def uvars(s):
        u = set()
        for q in st_uses(s): rvars(q, u)
        return u

    @staticmethod
    def count(s, v):
        names = {"A": ("A", "AL", "AH"), "AL": ("AL",)}.get(v, (v,))

        def n(e):
            k = e[0]
            if k == "r": return int(e[1] in names)
            if k == "m": return n(e[3])
            if k == "t": return n(e[2])
            if k == "!": return n(e[1])
            if k == "e": return sum(n(x) for x in e[2])
            if k == "o": return n(e[2]) + n(e[3])
            return 0
        return sum(n(q) for q in st_uses(s))

    def clear(self, S, i, x, e):
        """nothing between statement i and the reader x changes what e reads"""
        rv = rvars(e, set())
        mem, ordered = effects(e)
        for j in range(i + 1, x):
            s = S[j]
            if self.cdefs(s) & rv: return False
            if mem and (s[0] in BARRIER or s[0] == "st" or s[0] == "eng" or event_here(s)): return False
            if ordered and any(effects(q)[1] for q in st_uses(s)): return False
        if ordered and any(effects(q)[1] for q in st_uses(S[x])): return False
        return True

    def clive(self, fk):
        """liveness on the concrete form"""
        blocks, entry = self.fn[fk]
        dem = self.demand.get(fk, frozenset())
        lin = {k: frozenset() for k in blocks}
        ch = True
        order = list(blocks)[::-1]
        while ch:
            ch = False
            for k in order:
                L, term = blocks[k]
                live = self.out_live(term, lin, dem)
                for s in reversed(L):
                    d = self.cdefs(s)
                    live = live - d
                    if s[0] == "chook": live |= {"AL", "AH", "X", "Y"}
                    if s[0] == "set" and s[1] == "AL" and len(s) > 3 and s[3]: live = live | {"AH"}
                    live = live | self.uvars(s)
                live = frozenset(live)
                if live != lin[k]: lin[k] = live; ch = True
        return lin


def atoms(vs):
    out = set()
    for v in vs: out |= {"AL", "AH"} if v == "A" else {v}
    return out


def order_vars(s):
    """interface order; both halves of A travel as A"""
    out = []
    if "AL" in s or "AH" in s: out.append("A")
    for v in ("X", "Y", "c", "z", "n", "v", "DB", "D", "mx", "mpya", "dvd", "prod", "quot"):
        if v in s: out.append(v)
    return out


def half(v, live):
    """A as the half of it that is live"""
    if v != "A" or ("AL" in live and "AH" in live): return r(v)
    return r("AL") if "AL" in live else r("AH")
