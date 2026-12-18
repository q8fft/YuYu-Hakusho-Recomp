#!/usr/bin/env python3
"""lift816/lift.py - lift 65816 routines of the player's ROM into C over an engine-owned state image.

The output runs without any emulated machine: no CpuState, no bus or I/O model, no cycle accounting, no interpreter.
  * registers are C locals of each lifted function (A, X, Y, S, D, DB and the flags c z n v i); M and X are static:
    every instruction is decoded and lifted for the M/X it runs with (REP/SEP change the static state; PLP restores
    the state its matching PHP saved, checked at run time);
  * WRAM-range data is the engine's byte image l816_wram[128 KiB] (the stack lives there too, so stack-relative data
    and pushed return addresses are bytes the routines can see, as in the game);
  * ROM data is read only through recipe tables (l816_rom8): (bank, lo, hi) regions the lifter lists and the engine
    loads from the player's ROM at start-up; a read outside them traps. The lifted C holds no ROM data, only the code's
    own immediates, addresses and resolved jump-table targets (it is generated from the player's ROM: never in git);
  * hardware registers ($21xx, $40xx-$43xx) become calls to named engine hooks (l816_hw_w_WRMPYA(v), ...);
  * pointer-indirect data accesses, whose target class is known only at run time, go through l816_rd8/l816_wr8
    (WRAM image, recipe table or a hardware hook; no open bus, no timing).
Calls are C calls with a small register record at the boundary (L816Io); JSR/JSL still push the game's return address
bytes into the stack image and RTS/RTL pop them, so the stack bytes equal the game's. A function is specialised on
(entry pc, M, X, DB): DB is propagated statically like M/X (PHK;PLB, LDA #imm;PHA;PLB, PHB..PLB); D is assumed 0
at entry (checked at run time) and becomes dynamic after TCD/PLD of an unknown value.

What it cannot lift yet is emitted as l816_trap(code, pc) and counted (census): JMP (abs)/JML [abs] vectors, calls or
jumps into RAM-resident code, RTS/RTL at a non-zero stack depth (PLA;PLA;RTS and similar), TXS/TCS, PLP without a
static matching PHP, functions with several exit M/X, decimal mode, BRK/COP/WAI/STP/RTI/XCE, stack depth conflicts
at a merge, JMP/JSR (abs,X) tables the manifest does not resolve.

usage:
  lift.py lift --entry 80A77A:00:81 [--entry ...] --out FILE.c [--mutate PC24] [--rom FILE]
  lift.py census [--out FILE.c] [--json FILE]       every entry of port/src/gen/program_manifest.json (merged on
                                                    pc & $7FFFFF), constructs counted per kind
"""
import argparse
import collections
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from dis816 import T, to_file  # noqa: E402  opcode -> (mnemonic, mode)


def _pinned_cycles():
    """SNESRecomp's cycle model, when its source is in third_party/: snes65816 (opcode table), snes_cycles (static cycles, region
    speeds, run-time charges) and v2.region_pacing (data bytes of a region-paced instruction)"""
    rp = os.path.join(ROOT, "third_party", "snesrecomp", "recompiler")
    if not os.path.isdir(rp): return None, None, None       # only the sound clock of the old checks needs it
    sys.path.insert(0, rp)
    try:
        import snes65816 as sd
        import snes_cycles as sc
        from v2 import region_pacing as pac
    finally:
        sys.path.remove(rp)
    return sd, sc, pac


_SD, _SC, _PAC = _pinned_cycles()

sys.setrecursionlimit(20000)
# where the game's routines begin and the targets of its jump tables: the whole analysis when it was made on this computer
# (port/src/gen), else its addresses-only form that comes with the source (port/program_entries.json, all that the lifter reads of it)
MANIFEST = next((p for p in (os.path.join(ROOT, "port", "src", "gen", "program_manifest.json"), os.path.join(ROOT, "port", "program_entries.json"))
                 if os.path.exists(p)), os.path.join(ROOT, "port", "program_entries.json"))
SIZE = {"imp": 1, "acc": 1, "imm8": 2, "dp": 2, "dpx": 2, "dpy": 2, "ind": 2, "indx": 2, "indy": 2, "indl": 2,
        "indly": 2, "sr": 2, "sry": 2, "abs": 3, "absx": 3, "absy": 3, "absl": 4, "abslx": 4, "rel8": 2, "rel16": 3,
        "absi": 3, "absix": 3, "absil": 3, "bm": 3, "absj": 3}

# public SNES register names (hardware documentation; nothing from the game)
REG = {0x2100: "INIDISP", 0x2101: "OBSEL", 0x2102: "OAMADDL", 0x2103: "OAMADDH", 0x2104: "OAMDATA", 0x2105: "BGMODE",
       0x2106: "MOSAIC", 0x2107: "BG1SC", 0x2108: "BG2SC", 0x2109: "BG3SC", 0x210A: "BG4SC", 0x210B: "BG12NBA",
       0x210C: "BG34NBA", 0x210D: "BG1HOFS", 0x210E: "BG1VOFS", 0x210F: "BG2HOFS", 0x2110: "BG2VOFS",
       0x2111: "BG3HOFS", 0x2112: "BG3VOFS", 0x2113: "BG4HOFS", 0x2114: "BG4VOFS", 0x2115: "VMAIN", 0x2116: "VMADDL",
       0x2117: "VMADDH", 0x2118: "VMDATAL", 0x2119: "VMDATAH", 0x211A: "M7SEL", 0x211B: "M7A", 0x211C: "M7B",
       0x211D: "M7C", 0x211E: "M7D", 0x211F: "M7X", 0x2120: "M7Y", 0x2121: "CGADD", 0x2122: "CGDATA",
       0x2123: "W12SEL", 0x2124: "W34SEL", 0x2125: "WOBJSEL", 0x2126: "WH0", 0x2127: "WH1", 0x2128: "WH2",
       0x2129: "WH3", 0x212A: "WBGLOG", 0x212B: "WOBJLOG", 0x212C: "TM", 0x212D: "TS", 0x212E: "TMW", 0x212F: "TSW",
       0x2130: "CGWSEL", 0x2131: "CGADSUB", 0x2132: "COLDATA", 0x2133: "SETINI", 0x2134: "MPYL", 0x2135: "MPYM",
       0x2136: "MPYH", 0x2137: "SLHV", 0x2138: "RDOAM", 0x2139: "RDVRAML", 0x213A: "RDVRAMH", 0x213B: "RDCGRAM",
       0x213C: "OPHCT", 0x213D: "OPVCT", 0x213E: "STAT77", 0x213F: "STAT78", 0x2140: "APUIO0", 0x2141: "APUIO1",
       0x2142: "APUIO2", 0x2143: "APUIO3", 0x2180: "WMDATA", 0x2181: "WMADDL", 0x2182: "WMADDM", 0x2183: "WMADDH",
       0x4016: "JOYSER0", 0x4017: "JOYSER1", 0x4200: "NMITIMEN", 0x4201: "WRIO", 0x4202: "WRMPYA", 0x4203: "WRMPYB",
       0x4204: "WRDIVL", 0x4205: "WRDIVH", 0x4206: "WRDIVB", 0x4207: "HTIMEL", 0x4208: "HTIMEH", 0x4209: "VTIMEL",
       0x420A: "VTIMEH", 0x420B: "MDMAEN", 0x420C: "HDMAEN", 0x420D: "MEMSEL", 0x4210: "RDNMI", 0x4211: "TIMEUP",
       0x4212: "HVBJOY", 0x4213: "RDIO", 0x4214: "RDDIVL", 0x4215: "RDDIVH", 0x4216: "RDMPYL", 0x4217: "RDMPYH",
       0x4218: "JOY1L", 0x4219: "JOY1H", 0x421A: "JOY2L", 0x421B: "JOY2H", 0x421C: "JOY3L", 0x421D: "JOY3H",
       0x421E: "JOY4L", 0x421F: "JOY4H"}
for _ch in range(8):
    for _k, _nm in enumerate(("DMAP", "BBAD", "A1TL", "A1TH", "A1B", "DASL", "DASH", "DASB", "A2AL", "A2AH", "NTRL",
                              "UNUSED")):
        REG[0x4300 + _ch * 16 + _k] = "%s%d" % (_nm, _ch)
    REG[0x430F + _ch * 16] = "UNUSEDB%d" % _ch


PROVIDED = {"WRMPYA", "WRMPYB", "WRDIVL", "WRDIVH", "WRDIVB", "RDMPYL", "RDMPYH", "RDDIVL", "RDDIVH"}


def reg_name(w):
    return REG.get(w, "REG_%04X" % w)


def hw_group(w):
    if 0x2100 <= w < 0x2140: return "$21xx PPU"
    if 0x2140 <= w < 0x2180: return "$214x APU ports"
    if 0x2180 <= w < 0x2184: return "$218x WRAM port"
    if 0x4000 <= w < 0x4200: return "$40xx joypad serial"
    if 0x4200 <= w < 0x4220: return "$42xx CPU I/O"
    if 0x4300 <= w < 0x4380: return "$43xx DMA"
    return "other $2000-$7FFF"


class Rom:
    def __init__(self, path):
        b = open(path, "rb").read()
        if len(b) % 1024 == 512: b = b[512:]
        self.b = b

    def r8(self, a): return self.b[to_file(a) % len(self.b)]
    def r16(self, a): return self.r8(a) | self.r8((a & 0xFF0000) | ((a + 1) & 0xFFFF)) << 8


def is_ram_code(pc24):
    b, o = pc24 >> 16, pc24 & 0xFFFF
    return b in (0x7E, 0x7F) or ((b & 0x7F) < 0x40 and o < 0x8000) or ((b & 0x7F) >= 0x70 and o < 0x8000)


KEY_DEPTH = [False]          # program mode: the stack depth is part of a state's key (no depth conflicts at merges)


class St:
    """static machine state at an instruction: key part (m, x, db, d) and attribute part (depth, stk, ak)"""
    __slots__ = ("m", "x", "db", "d", "depth", "stk", "ak")

    def __init__(self, m, x, db, d, depth=0, stk=(), ak=None):
        self.m, self.x, self.db, self.d, self.depth, self.stk, self.ak = m, x, db, d, depth, stk, ak

    def key(self, pc):
        if KEY_DEPTH[0]:
            return (pc, self.m, self.x, self.db, self.d, self.depth)
        return (pc, self.m, self.x, self.db, self.d)
    def attrs(self): return (self.depth, self.stk, self.ak)
    def copy(self, **kw):
        s = St(self.m, self.x, self.db, self.d, self.depth, self.stk, self.ak)
        for k, v in kw.items(): setattr(s, k, v)
        return s


def label(key):
    pc, m, x, db, d = key[:5]
    s = "L_%06X_%d%d_%s_%s" % (pc, m, x, "dd" if db is None else "%02X" % db, "D" if d is None else "%04X" % d)
    if len(key) > 5:
        s += "_s%d" % key[5] if key[5] >= 0 else "_sm%d" % -key[5]
    return s


def fname(key):
    pc, m, x, db, d = key
    s = "F_%06X_%d%d_%s" % (pc, m, x, "dd" if db is None else "%02X" % db)
    if d != 0:                                   # D-variants (interrupt entries, dispatch targets); 0 keeps old names
        s += "_D" if d is None else "_D%04X" % d
    return s


class Lifter:
    def __init__(self, rom, manifest=None, mutate=None, census=False):
        self.rom = rom
        self.mutate = mutate
        self.census = census
        self.funcs = {}            # fkey -> dict(code=[...], exit=(m,x,db,d) or 'multi'/None, status)
        self.order = []
        self.stats = collections.Counter()      # construct counts
        self.sites = collections.defaultdict(set)   # construct -> set of pc24 (unique static sites)
        self.hw = collections.Counter()          # (group, rw) -> static site count
        self.hwsites = collections.defaultdict(set)
        self.recipes = collections.defaultdict(lambda: [0x10000, -1])    # bank -> [lo, hi] of static ROM data reads
        self.hooks = set()
        self.dispatch = collections.defaultdict(set)   # site pc24 (low 23 bits) -> set of target pc24
        self.entries = set()
        self.lifted_insns = 0
        self.unique_pcs = set()
        self.quiet = False
        self.depth_hist = collections.Counter()
        self.rts_const = True
        self.cur_rec_db_unknown = self.cur_entry_db_unknown = False                     # lift RTS/RTL to a constant pushed address as a jump
        self.insn_state = {}                      # pc & $7FFFFF -> first lifted key (pc24, m, x, db, d)
        self.called = set()                       # pc24 & $7FFFFF of every function called or tail-called
        self.stub_hooks = False
        self.backedge = True
        # program mode (whole-program lift for the engine, `lift.py program`); all off for lift/census
        self.prog = False
        self.csets = False                        # merge differing constant stack bytes into sets (RTS dispatch)
        self.wait_sites = {}                      # pc & $7FFFFF -> kind: a WRAM wait loop's back edge yields
        self.poll_sites = set()                   # pc & $7FFFFF: a hardware status poll answered at once
        self.yield_sites = {}                     # pc & $7FFFFF -> kind: the program yields to the engine before it
        self.pushed = set()                       # 16-bit words pushed by PEA/PER (RTS candidates of a const set)
        self.dyn_sites = collections.Counter()    # kind -> run-time dispatch sites emitted
        # RAM-vector targets (program mode, dispatch_candidates): the vector sites, the constants stored to low-RAM
        # words, the routines whose first instruction stores a register to one (setters) and calls with a known A
        self.vec_sites = set()                    # (site pc24, m, x, d, vector address, mode)
        self.const_stores = set()                 # (low-RAM word address, 16-bit constant): LDA #imm .. STA addr
        self.entry_stores = set()                 # (routine pc & $7FFFFF, address, register): the entry stores it
        self.ak_calls = set()                     # (callee pc & $7FFFFF, A): JSR/JSL with a known 16-bit A
        # content hooks (`program --content-hooks FILE`): pc & $7FFFFF -> note; empty = output unchanged
        self.content_hooks = {}
        self.content_bases = {}                   # role -> 24-bit base passed to the hook (a table the role reads)
        self.hook_emitted = collections.Counter()  # pc & $7FFFFF -> lifted instances wrapped
        # sound clock (program mode unless --no-clock): per-instruction master-clock charges
        self.clock = False
        self.clock_stats = collections.Counter()
        self.poll_info = {}                       # read pc & $7FFFFF -> (loop k, loop r, kind, site)
        self.poll_desc = {}                       # site pc & $7FFFFF -> the override's description (names the kind)
        self.wait_info = {}                       # wait site pc & $7FFFFF -> [[k, r] per loop instruction]
        if manifest:
            for nk, node in manifest["nodes"].items():
                self.entries.add(node["key"]["pc24"] & 0x7FFFFF)
                for dm in node["demands"]:
                    if dm["kind"] == "static_dispatch":
                        self.dispatch[dm["site_pc24"] & 0x7FFFFF].add(dm["target"]["pc24"])

    def note(self, kind, pc):
        if self.quiet:
            return
        self.stats[kind] += 1
        self.sites[kind].add(pc & 0x7FFFFF)

    # ---- decode -------------------------------------------------------------------------------------------------
    def decode(self, pc, m, x):
        op = self.rom.r8(pc)
        mn, mode = T[op]
        size = SIZE.get(mode)
        if mode == "immM": size = 2 if m else 3
        if mode == "immX": size = 2 if x else 3
        v = 0
        for i in range(size - 1):
            v |= self.rom.r8((pc & 0xFF0000) | ((pc + 1 + i) & 0xFFFF)) << (8 * i)
        return op, mn, mode, size, v

    # ---- function lifting ---------------------------------------------------------------------------------------
    def func(self, fkey):
        """lift (or return) function fkey=(pc24, m, x, db, d); returns its record"""
        if fkey in self.funcs:
            return self.funcs[fkey]
        rec = {"key": fkey, "code": None, "exit": "pending", "traps": collections.Counter(), "insns": 0}
        self.funcs[fkey] = rec
        pc0, m0, x0, db0, d0 = fkey
        if is_ram_code(pc0):
            self.note("call into RAM-resident code", pc0)
            rec["exit"] = None
            rec["code"] = ["  l816_trap(L816_T_RAMCODE, 0x%06X); return;" % pc0]
            rec["traps"]["ram code"] += 1
            self.order.append(fkey)
            return rec
        states = {}
        work = [(pc0, St(m0, x0, db0, d0))]
        insn = {}
        exits = set()
        while work:
            pc, st = work.pop()
            if KEY_DEPTH[0] and abs(st.depth) > 96:
                insn[st.key(pc)] = ("conflict",)
                continue
            k = st.key(pc)
            if k in states:
                old = states[k]
                merged = self.merge(old, st)
                if merged is None:
                    insn[k] = ("conflict",)
                    continue
                if merged.attrs() == old.attrs():
                    continue
                st = merged
            states[k] = st
            res = self.step(pc, st, rec)
            insn[k] = res
            for (npc, nst) in res[1]:
                work.append((npc, nst))
            if res[2] is not None:
                exits.add(res[2])
        # final emission pass over keys reachable from entry with final states
        reach = []
        seen = set()
        stack = [St(m0, x0, db0, d0).key(pc0)]
        while stack:
            k = stack.pop()
            if k in seen or k not in insn:
                continue
            seen.add(k)
            reach.append(k)
            r = insn[k]
            if r[0] == "conflict":
                continue
            for (npc, nst) in r[1]:
                stack.append(nst.key(npc))
        reach.sort(key=lambda k: tuple(-1 if e is None else e for e in k))
        code = []
        exit_modes = set()
        for k in reach:
            r = insn[k]
            if r[0] == "conflict":
                code.append("%s: l816_trap(L816_T_DEPTH, 0x%06X); return;" % (label(k), k[0]))
                self.note("stack depth conflict at a merge", k[0])
                continue
            # re-emit with final state (attributes may have merged since the first visit)
            r2 = self.step(k[0], states[k], rec, final=True)
            code.append("%s: /* %s */" % (label(k), r2[3]))
            lines = r2[0]
            if self.content_hooks and (k[0] & 0x7FFFFF) in self.content_hooks:
                lines = self.hook_wrap(k, states[k], r2)
            if self.clock and r2[3] != "not ROM":
                # the instruction's charge at its start, after a yield point (interrupts the engine runs there come
                # before the instruction, as at an instruction boundary)
                mc = self.clock_line(k[0], states[k])
                if mc:
                    lines = list(lines)
                    at = 1 if lines and lines[0].startswith("l816_wait(") else 0
                    lines.insert(at, mc)
            code.extend("  " + ln for ln in lines)
            if r2[2] is not None:
                exit_modes.add(r2[2])
            rec["insns"] += 1
            self.unique_pcs.add(k[0] & 0x7FFFFF)
            self.insn_state.setdefault(k[0] & 0x7FFFFF, k[:5])
        multi = "multi" in exit_modes
        exit_modes.discard("multi")
        modes = set((e[0], e[1]) for e in exit_modes)
        if self.prog and (len(modes) > 1 or multi):
            # program mode: the callers continue by the run-time M/X of the return (a switch on P)
            exits = {}
            for m_, x_, db_, d_ in exit_modes:
                if (m_, x_) in exits:
                    o = exits[(m_, x_)]
                    exits[(m_, x_)] = (o[0] if o[0] == db_ else None, o[1] if o[1] == d_ else None)
                else:
                    exits[(m_, x_)] = (db_, d_)
            for mx_ in rec.get("sub_exits", {}):  # exits of multi-exit callees in tail position
                for (m_, x_), (db_, d_) in mx_.items():
                    if (m_, x_) in exits:
                        o = exits[(m_, x_)]
                        exits[(m_, x_)] = (o[0] if o[0] == db_ else None, o[1] if o[1] == d_ else None)
                    else:
                        exits[(m_, x_)] = (db_, d_)
            self.note("function with several exit M/X (callers switch on P)", pc0)
            rec["exit"] = "multi"
            rec["exits"] = exits
        elif len(modes) > 1 or multi:
            self.note("function with several exit M/X", pc0)
            rec["exit"] = "multi"
        elif modes:
            dbs = set(e[2] for e in exit_modes); ds = set(e[3] for e in exit_modes)
            m_, x_ = modes.pop()
            rec["exit"] = (m_, x_, dbs.pop() if len(dbs) == 1 else None, ds.pop() if len(ds) == 1 else None)
        else:
            rec["exit"] = None          # never returns normally (loops, traps or tail calls only)
        rec["code"] = code
        rec["reach"], rec["states"] = reach, states      # native.py builds its own form from these
        rec["conflicts"] = set(k for k in reach if insn[k][0] == "conflict")
        self.lifted_insns += rec["insns"]
        self.order.append(fkey)
        return rec

    HOOK_KIND = {"LDA": 1, "LDX": 2, "LDY": 3, "CMP": 4, "CPX": 5, "CPY": 6, "ADC": 7, "SBC": 8, "STA": 9, "STX": 10,
                 "STY": 11, "JSR": 12, "JSL": 13}

    # the roles the engine content module knows (engine/content/content.h YC_R_*, same order, from 1)
    HOOK_ROLES = ["confirm", "setup1", "setup2", "battle_start", "block_offset", "stat0", "stat1", "stat2", "stat3",
                  "stat4", "stat5", "stat6", "palette1", "palette2", "block_read",
                  "pad_fresh", "commit", "hit_apply", "menu_top", "stage", "song", "exit_main", "exit_sub"]

    def hook_wrap(self, k, st, r2):
        """content hook around one lifted instruction: the engine sees its role, the registers, the effective
        address of a memory operand and the base of the table the role reads (content.json "bases") before the instruction and answers 0 = run it unchanged, 1 = it did the instruction itself
        (registers and flags taken from it, continue at the next instruction), 2 = registers changed, run it with them.
        Only straight-line instructions with one successor; the instruction's own C is kept as is behind the hook."""
        pc = k[0]
        lines, succ, text = list(r2[0]), r2[1], r2[3]
        mn = text.split()[0]
        if len(succ) != 1 or not lines or not lines[-1].startswith("goto ") or mn not in self.HOOK_KIND:
            raise SystemExit("content hook at %06X: not a hookable instruction (%s, %d successors)" %
                             (pc, text, len(succ)))
        nxt_goto = lines[-1]
        head = []
        if lines[0].startswith("ea = "):
            head.append(lines.pop(0))
        ea = "ea" if head else "0"
        mx = (0x20 if st.m else 0) | (0x10 if st.x else 0)
        role = self.content_hooks[pc & 0x7FFFFF]
        if role not in self.HOOK_ROLES:
            raise SystemExit("content hook at %06X: unknown role %r (lift.py HOOK_ROLES)" % (pc, role))
        base = self.content_bases.get(role, 0)
        head.append("{ int h_; L816_SAVE(io2, 0x%02X); h_ = l816_hook(%d, %d, %s, 0x%06XU, &io2); /* %s at %06X */"
                    % (mx, self.HOOK_ROLES.index(role) + 1, self.HOOK_KIND[mn], ea, base, role, pc))
        head.append("  if (h_) { L816_LOAD(io2); if (h_ == 1) { %s } } }" % nxt_goto)
        self.hook_emitted[pc & 0x7FFFFF] += 1
        return head + lines

    @staticmethod
    def cvals(e):
        """the constant byte values a stack entry may hold, or None"""
        if e[0] == "const": return {e[1]}
        if e[0] == "cset": return set(e[1])
        if e[0] == "db" and e[1] is not None: return {e[1]}
        return None

    def merge_e(self, x, y):
        if x == y:
            return x
        if self.csets:
            cx, cy = self.cvals(x), self.cvals(y)
            if cx is not None and cy is not None and len(cx | cy) <= 64:
                return ("cset", frozenset(cx | cy))
        return ("unk",)

    def merge(self, a, b):
        if a.depth != b.depth:
            return None
        stk = tuple(self.merge_e(x, y) for x, y in zip(a.stk, b.stk)) if len(a.stk) == len(b.stk) else \
            tuple(("unk",) for _ in a.stk)
        return a.copy(stk=stk, ak=a.ak if a.ak == b.ak else None)

    # ---- addressing ---------------------------------------------------------------------------------------------
    def classify(self, bank, w):
        """static class of a data address with a known bank"""
        if bank in (0x7E, 0x7F):
            return "whi"
        if (bank & 0x7F) < 0x40:
            if w < 0x2000: return "wlo"
            if w < 0x8000: return "hw"
            return "rom"
        if w >= 0x8000: return "rom"
        return "dyn"

    def ea(self, mode, v, st, pc):
        """-> (cls, expr, hwreg) for a memory operand. expr is a C expression of the 24-bit (or bank-0 16-bit for wlo
        dp-type) address; wlo exprs are 32-bit sums checked < $2000 at run time."""
        X, Y = "X", "Y"
        if mode in ("dp", "dpx", "dpy"):
            idx = {"dp": "", "dpx": " + X", "dpy": " + Y"}[mode]
            if st.d is not None:
                base = (st.d + v) & 0xFFFF
                if not idx:
                    if base < 0x2000: return ("wlo", "0x%04X" % base, None)
                    return ("dyn", "0x%04XU" % base, None)
                return ("x", "(uint32_t)(uint16_t)(0x%04X%s)" % (base, idx), None)
            return ("x" if idx else "dyn", "(uint32_t)(uint16_t)(D + 0x%02X%s)" % (v, idx), None)
        if mode == "sr":
            return ("wlo16", "(uint16_t)(S + 0x%02X)" % v, None)
        if mode in ("abs", "absx", "absy", "absl", "abslx"):
            idx = {"abs": "", "absx": " + X", "absy": " + Y", "absl": "", "abslx": " + X"}[mode]
            if mode in ("absl", "abslx"):
                bank, w = v >> 16, v & 0xFFFF
            else:
                bank, w = st.db, v
            if bank is None:
                self.note("data access with dynamic DB", pc)
                self.note("  dynamic DB: %s" % ("inherited from an unknown entry DB (root or orphan)" if self.cur_entry_db_unknown
                                                else "after a PLB of an unknown value"), pc)
                return ("x" if idx else "dyn", "(((uint32_t)DB << 16 | 0x%04X)%s)" % (w, idx), None)
            cls = self.classify(bank, w)
            a24 = bank << 16 | w
            if cls == "rom":
                r = self.recipes[bank]
                r[0] = min(r[0], w); r[1] = max(r[1], 0xFFFF if idx else w + 1)
            if idx:          # indexed: the effective address may leave the base's class (pointer-in-X idiom)
                return ("x", "(0x%06XU%s)" % (a24, idx), w if cls == "hw" else None)
            if cls == "wlo":
                return ("wlo", "0x%04XU" % w, None)
            if cls == "whi":
                return ("whi", "0x%06XU" % a24, None)
            if cls == "rom":
                return ("rom", "0x%06XU" % a24, None)
            if cls == "hw":
                return ("hw", None, w)
            return ("dyn", "0x%06XU" % a24, None)
        # pointer-indirect: class known only at run time
        dbx = "0x%02XU" % st.db if st.db is not None else "(uint32_t)DB"
        dpa = ("(uint16_t)(0x%04X + %%s)" % ((st.d + v) & 0xFFFF)) if st.d is not None else \
            "(uint16_t)(D + 0x%02X + %%s)" % v
        P16 = "l816_p16(%s)"
        P24 = "l816_p24(%s)"
        if mode == "ind":
            return ("dyn", "(%s << 16 | %s)" % (dbx, P16 % (dpa % "0")), None)
        if mode == "indy":
            return ("dyn", "(((%s << 16) | %s) + Y)" % (dbx, P16 % (dpa % "0")), None)
        if mode == "indx":
            return ("dyn", "(%s << 16 | %s)" % (dbx, P16 % (dpa % "X")), None)
        if mode == "indl":
            return ("dyn", "%s" % (P24 % (dpa % "0")), None)
        if mode == "indly":
            return ("dyn", "((%s + Y) & 0xFFFFFFU)" % (P24 % (dpa % "0")), None)
        if mode == "sry":
            return ("dyn", "(((%s << 16) | %s) + Y)" % (dbx, P16 % "(uint16_t)(S + 0x%02X)" % v), None)
        raise ValueError(mode)

    def rd(self, cls, expr, hw, off, rw_note=True):
        """C expression reading one byte at expr + off of class cls"""
        o = "" if off == 0 else " + %d" % off
        if cls == "wlo": return "WLO(%s%s)" % (expr, o)
        if cls == "wlo16": return "WLO((uint16_t)(%s%s))" % (expr, o)
        if cls == "whi": return "WHI(%s%s)" % (expr, o)
        if cls == "rom": return "l816_rom8(%s%s)" % (expr, o)
        c = "c" if self.clock else ""             # sound clock: a run-time address pays its region speed at access
        if cls == "b0dyn": return "l816_rd8%s((uint16_t)(%s%s))" % (c, expr, o)
        if cls == "dyn": return "l816_rd8%s(%s%s)" % (c, expr, o)
        if cls == "x": return "l816_rdx%s(%s%s)" % (c, expr, o)
        if cls == "hw":
            nm = reg_name(hw + off)
            self.hooks.add(("r", nm))
            return "l816_hw_r_%s()" % nm
        raise ValueError(cls)

    def wr(self, cls, expr, hw, off, val):
        o = "" if off == 0 else " + %d" % off
        if cls == "wlo": return "WLO(%s%s) = (uint8_t)(%s);" % (expr, o, val)
        if cls == "wlo16": return "WLO((uint16_t)(%s%s)) = (uint8_t)(%s);" % (expr, o, val)
        if cls == "whi": return "WHI(%s%s) = (uint8_t)(%s);" % (expr, o, val)
        if cls == "rom": return "l816_rom_w(%s%s, (uint8_t)(%s));" % (expr, o, val)
        c = "c" if self.clock else ""
        if cls == "b0dyn": return "l816_wr8%s((uint16_t)(%s%s), (uint8_t)(%s));" % (c, expr, o, val)
        if cls == "dyn": return "l816_wr8%s(%s%s, (uint8_t)(%s));" % (c, expr, o, val)
        if cls == "x": return "l816_wrx%s(%s%s, (uint8_t)(%s));" % (c, expr, o, val)
        if cls == "hw":
            nm = reg_name(hw + off)
            self.hooks.add(("w", nm))
            return "l816_hw_w_%s((uint8_t)(%s));" % (nm, val)
        raise ValueError(cls)

    # ---- one instruction ------------------------------------------------------------------------------------------
    def step(self, pc, st, rec, final=False):
        """-> (lines, successors [(pc, St)], exit_state or None, text)"""
        if self.prog and (pc & 0xFFFF) < 0x8000:
            # a static path into a non-ROM address (RAM code, or an infeasible path of the over-approximation)
            if final: self.note("static path to a non-ROM address (trap)", pc)
            return ["l816_trap(L816_T_RAMCODE, 0x%06X); return;" % pc], [], None, "not ROM"
        try:
            op, mn, mode, size, v = self.decode(pc, st.m, st.x)
        except ValueError:
            if not self.prog:
                raise
            # an instruction whose operand runs past the bank's end (a path the over-approximation reaches only)
            if final: self.note("static path to a non-ROM address (trap)", pc)
            return ["l816_trap(L816_T_RAMCODE, 0x%06X); return;" % pc], [], None, "not ROM"
        self.cur_rec_db_unknown = rec["key"][3] is None
        bank = pc & 0xFF0000
        nxt = bank | ((pc + size) & 0xFFFF)
        m8, x8 = st.m == 1, st.x == 1
        L = []
        succ = []
        exit_ = None
        if self.prog and (pc & 0x7FFFFF) in self.yield_sites:
            # a yield point (overrides): the engine may run interrupts here, before the instruction
            L.append("l816_wait(0x%06X, S);" % pc)
            if final: self.note("yield point (%s)" % self.yield_sites[pc & 0x7FFFFF], pc)
        mut = final and self.mutate is not None and (pc & 0x7FFFFF) == (self.mutate & 0x7FFFFF)
        if mut and mode in ("immM", "immX", "imm8") and mn not in ("REP", "SEP"):
            v ^= 1                                     # mutant: immediate operand changed by one bit
        text = "%s %s%s" % (mn, mode, " [MUTANT]" if mut else "")
        note = self.note if final else (lambda *a: None)
        hwnote = final

        def trap(kind, code):
            note(kind, pc)
            if final:
                rec["traps"][kind] += 1
            L.append("l816_trap(%s, 0x%06X); return;" % (code, pc))

        def go(npc, nst):
            succ.append((npc, nst))
            if self.backedge and npc <= pc:
                L.append("L816_BACKEDGE(0x%06X);" % pc)
            L.append("goto %s;" % label(nst.key(npc)))

        W = 8 if m8 else 16
        WX = 8 if x8 else 16

        def mask(w): return "0xFF" if w == 8 else "0xFFFF"
        def top(w): return "0x80" if w == 8 else "0x8000"
        def nz(e, w): return "z = ((%s) & %s) == 0; n = ((%s) & %s) != 0;" % (e, mask(w), e, top(w))
        def geta(w): return "(A & 0xFF)" if w == 8 else "A"
        def seta(e, w): return ("A = (uint16_t)((A & 0xFF00) | ((%s) & 0xFF));" % e) if w == 8 else \
            ("A = (uint16_t)(%s);" % e)

        def hwcount(rw, w_):
            if hwnote:
                g = hw_group(w_)
                self.hw[(g, rw)] += 1
                self.hwsites[(g, rw)].add(pc & 0x7FFFFF)

        def load(w):
            """C statements putting the operand (width w) into t"""
            if mode in ("immM", "immX", "imm8"):
                L.append("t = 0x%X;" % v)
                return
            cls, expr, hw = self.ea_f(mode, v, st, pc, final)
            if cls == "hw": hwcount("read", hw)
            if cls == "x" and hw is not None and final: note("indexed hardware register access", pc)
            if cls in ("hw",):
                L.append("t = %s;" % self.rd(cls, None, hw, 0) if w == 8 else
                         "t = %s; t |= (uint32_t)%s << 8;" % (self.rd(cls, None, hw, 0), self.rd(cls, None, hw, 1)))
                return
            L.append("ea = %s;" % expr)
            if w == 8:
                L.append("t = %s;" % self.rd(cls, "ea", hw, 0))
            else:
                L.append("t = %s; t |= (uint32_t)%s << 8;" % (self.rd(cls, "ea", hw, 0), self.rd(cls, "ea", hw, 1)))

        def store(val, w):
            cls, expr, hw = self.ea_f(mode, v, st, pc, final)
            if self.prog and cls == "wlo" and w == 16 and expr.startswith("0x"):
                addr = int(expr.rstrip("U"), 16)
                if val == "A" and st.ak is not None and not st.m:
                    self.const_stores.add((addr, st.ak))
                if (pc & 0x7FFFFF) == (rec["key"][0] & 0x7FFFFF) and val in ("A", "X", "Y"):
                    self.entry_stores.add((pc & 0x7FFFFF, addr, val))
            if cls == "hw": hwcount("write", hw)
            if cls == "x" and hw is not None and final: note("indexed hardware register access", pc)
            if cls == "rom" and final: note("store to a ROM-class address", pc)
            if cls == "hw":
                L.append(self.wr(cls, None, hw, 0, "(%s)" % val))
                if w == 16: L.append(self.wr(cls, None, hw, 1, "(%s) >> 8" % val))
                return
            L.append("ea = %s;" % expr)
            L.append(self.wr(cls, "ea", hw, 0, "(%s)" % val))
            if w == 16: L.append(self.wr(cls, "ea", hw, 1, "(%s) >> 8" % val))

        def rmw(fn, w):
            """fn(code-var) -> list of statements computing r from t; sets flags"""
            if mode == "acc":
                L.append("t = %s;" % geta(w))
                L.extend(fn())
                L.append(seta("r", w))
                return
            cls, expr, hw = self.ea_f(mode, v, st, pc, final)
            if cls == "hw":
                hwcount("read", hw); hwcount("write", hw)
                L.append("t = %s;" % self.rd(cls, None, hw, 0) if w == 8 else
                         "t = %s; t |= (uint32_t)%s << 8;" % (self.rd(cls, None, hw, 0), self.rd(cls, None, hw, 1)))
                L.extend(fn())
                L.append(self.wr(cls, None, hw, 0, "r"))
                if w == 16: L.append(self.wr(cls, None, hw, 1, "r >> 8"))
                return
            L.append("ea = %s;" % expr)
            L.append("t = %s;" % self.rd(cls, "ea", hw, 0) if w == 8 else
                     "t = %s; t |= (uint32_t)%s << 8;" % (self.rd(cls, "ea", hw, 0), self.rd(cls, "ea", hw, 1)))
            L.extend(fn())
            L.append(self.wr(cls, "ea", hw, 0, "r"))
            if w == 16: L.append(self.wr(cls, "ea", hw, 1, "r >> 8"))

        def push8(e, sym):
            L.append("WLO(S) = (uint8_t)(%s); S = (uint16_t)(S - 1);" % e)
            return sym

        def pull8(dst):
            L.append("S = (uint16_t)(S + 1); %s = WLO(S);" % dst)

        ns = st.copy()
        if mn in ("LDA", "LDX", "LDY"):
            w = W if mn == "LDA" else WX
            load(w)
            L.append(nz("t", w))
            if mn == "LDA":
                L.append(seta("t", w))
                ns.ak = (v if mode == "immM" else None)
            else:
                L.append("%s = (uint16_t)t;" % mn[2])
            go(nxt, ns)
        elif mn in ("STA", "STX", "STY", "STZ"):
            w = W if mn in ("STA", "STZ") else WX
            store({"STA": "A", "STX": "X", "STY": "Y", "STZ": "0"}[mn], w)
            go(nxt, ns)
        elif mn in ("ADC", "SBC"):
            if mut and mode not in ("immM",):
                L.append("/* mutant: carry in inverted */ c ^= 1;")
            load(W)
            if mn == "SBC": L.append("t ^= %s;" % mask(W))
            L.append("r = %s + t + c;" % geta(W))
            L.append("v = ((~(%s ^ t) & (%s ^ r) & %s) != 0); c = r > %s;" % (geta(W), geta(W), top(W), mask(W)))
            L.append(nz("r", W)); L.append(seta("r", W))
            ns.ak = None
            go(nxt, ns)
        elif mn in ("CMP", "CPX", "CPY"):
            w = W if mn == "CMP" else WX
            reg = geta(W) if mn == "CMP" else ("(%s & %s)" % (mn[2], mask(w)))
            load(w)
            L.append("c = %s >= t; r = %s - t;" % (reg, reg))
            L.append(nz("r", w))
            go(nxt, ns)
        elif mn in ("AND", "ORA", "EOR"):
            load(W)
            opc = {"AND": "&", "ORA": "|", "EOR": "^"}[mn]
            L.append("r = %s %s t;" % (geta(W), opc))
            L.append(nz("r", W)); L.append(seta("r", W))
            ns.ak = None
            go(nxt, ns)
        elif mn == "BIT":
            load(W)
            L.append("z = (%s & t) == 0;" % geta(W))
            if mode != "immM":
                L.append("n = (t & %s) != 0; v = (t & %s) != 0;" % (top(W), "0x40" if W == 8 else "0x4000"))
            go(nxt, ns)
        elif mn in ("TSB", "TRB"):
            rmw(lambda: ["z = (%s & t) == 0;" % geta(W),
                         ("r = t | %s;" % geta(W)) if mn == "TSB" else ("r = t & ~%s;" % geta(W))], W)
            go(nxt, ns)
        elif mn in ("ASL", "LSR", "ROL", "ROR"):
            def f():
                if mn == "ASL": return ["c = (t & %s) != 0; r = (t << 1) & %s;" % (top(W), mask(W)), nz("r", W)]
                if mn == "LSR": return ["c = t & 1; r = t >> 1;", nz("r", W)]
                if mn == "ROL": return ["r = ((t << 1) | c) & %s; c = (t & %s) != 0;" % (mask(W), top(W)), nz("r", W)]
                return ["r = (t >> 1) | (c ? %s : 0); c = t & 1;" % top(W), nz("r", W)]
            rmw(f, W)
            if mode == "acc": ns.ak = None
            go(nxt, ns)
        elif mn in ("INC", "DEC"):
            rmw(lambda: ["r = (t %s 1) & %s;" % ("+" if mn == "INC" else "-", mask(W)), nz("r", W)], W)
            if mode == "acc": ns.ak = None
            go(nxt, ns)
        elif mn in ("INX", "INY", "DEX", "DEY"):
            R = mn[2]
            L.append("%s = (uint16_t)((%s %s 1) & %s);" % (R, R, "+" if mn[:2] == "IN" else "-", mask(WX)))
            L.append(nz(R, WX))
            go(nxt, ns)
        elif mn in ("TAX", "TAY"):
            R = mn[2]
            L.append("%s = (uint16_t)(A & %s);" % (R, mask(WX))); L.append(nz(R, WX))
            go(nxt, ns)
        elif mn in ("TXA", "TYA"):
            R = mn[1]
            L.append(seta(R, W)); L.append(nz(R, W)); ns.ak = None
            go(nxt, ns)
        elif mn == "TXY":
            L.append("Y = (uint16_t)(X & %s);" % mask(WX)); L.append(nz("Y", WX)); go(nxt, ns)
        elif mn == "TYX":
            L.append("X = (uint16_t)(Y & %s);" % mask(WX)); L.append(nz("X", WX)); go(nxt, ns)
        elif mn == "TCD":
            L.append("D = A;"); L.append(nz("D", 16))
            ns.d = ns.ak if (ns.ak is not None and not m8) else None
            if ns.d is None and final: note("TCD to a dynamic D", pc)
            go(nxt, ns)
        elif mn == "TDC":
            L.append("A = D;"); L.append(nz("A", 16)); ns.ak = st.d; go(nxt, ns)
        elif mn == "TSX":
            L.append("X = (uint16_t)(S & %s);" % mask(WX)); L.append(nz("X", WX)); go(nxt, ns)
        elif mn == "TSC":
            L.append("A = S;"); L.append(nz("A", 16)); ns.ak = None; go(nxt, ns)
        elif mn in ("TXS", "TCS") and self.prog:
            # a new stack (the reset code): the static depth restarts; a later RTS at depth 0 would be a real return
            L.append("S = %s;" % ("X" if mn == "TXS" else "A"))
            if final: note("TXS/TCS (new stack: static depth restarts)", pc)
            ns.depth = 0; ns.stk = ()
            go(nxt, ns)
        elif mn in ("TXS", "TCS"):
            trap("TXS/TCS (stack pointer set from a register)", "L816_T_STACK")
        elif mn == "XBA":
            L.append("A = (uint16_t)((A >> 8) | (A << 8));"); L.append(nz("A", 8)); ns.ak = None; go(nxt, ns)
        elif mn in ("REP", "SEP"):
            on = mn == "SEP"
            for bit, fl in ((0x01, "c"), (0x02, "z"), (0x04, "i"), (0x40, "v"), (0x80, "n")):
                if v & bit: L.append("%s = %d;" % (fl, 1 if on else 0))
            if v & 0x08 and on:
                trap("decimal mode (SED / SEP #$08)", "L816_T_DECIMAL")
                return L, [], None, text
            if v & 0x20: ns.m = 1 if on else 0
            if v & 0x10: ns.x = 1 if on else 0
            if ns.x == 1 and st.x == 0: L.append("X &= 0xFF; Y &= 0xFF;")
            if ns.m != st.m or ns.x != st.x:
                if final: note("REP/SEP changing M or X (static, handled)", pc)
            if ns.m != st.m: ns.ak = None
            go(nxt, ns)
        elif mn in ("CLC", "SEC", "CLI", "SEI", "CLD", "CLV"):
            fl = {"C": "c", "I": "i", "D": None, "V": "v"}[mn[2]]
            if fl: L.append("%s = %d;" % (fl, 1 if mn[:2] == "SE" else 0))
            go(nxt, ns)
        elif mn == "SED":
            trap("decimal mode (SED / SEP #$08)", "L816_T_DECIMAL")
        elif mn in ("PHA", "PHX", "PHY"):
            R = {"PHA": "A", "PHX": "X", "PHY": "Y"}[mn]
            w = W if mn == "PHA" else WX
            syms = []
            if w == 16:
                push8("%s >> 8" % R, None)
                if mn == "PHA" and st.ak is not None:
                    syms = [("const", (st.ak >> 8) & 0xFF), ("const", st.ak & 0xFF)]
                else:
                    syms = [("unk",), ("unk",)]
            else:
                syms = [("const", st.ak & 0xFF)] if (mn == "PHA" and st.ak is not None) else [("unk",)]
            push8(R, None)
            ns.depth += len(syms); ns.stk = st.stk + tuple(syms)
            go(nxt, ns)
        elif mn in ("PLA", "PLX", "PLY"):
            R = {"PLA": "A", "PLX": "X", "PLY": "Y"}[mn]
            w = W if mn == "PLA" else WX
            k = 1 if w == 8 else 2
            if w == 8:
                pull8("t")
            else:
                pull8("t"); L.append("S = (uint16_t)(S + 1); t |= (uint32_t)WLO(S) << 8;")
            L.append(nz("t", w))
            if mn == "PLA":
                L.append(seta("t", w)); ns.ak = None
            else:
                L.append("%s = (uint16_t)t;" % R)
            ns.depth -= k; ns.stk = st.stk[:-k] if len(st.stk) >= k else ()
            go(nxt, ns)
        elif mn == "PHB":
            push8("DB", None); ns.depth += 1; ns.stk = st.stk + (("db", st.db),); go(nxt, ns)
        elif mn == "PHK":
            push8("0x%02X" % (pc >> 16), None); ns.depth += 1; ns.stk = st.stk + (("const", pc >> 16),); go(nxt, ns)
        elif mn == "PHP":
            L.append("WLO(S) = L816_P(0x%02X); S = (uint16_t)(S - 1);" % ((st.m << 5) | (st.x << 4)))
            ns.depth += 1; ns.stk = st.stk + (("P", st.m, st.x),); go(nxt, ns)
        elif mn == "PHD":
            push8("D >> 8", None); push8("D", None)
            ns.depth += 2; ns.stk = st.stk + (("dh", st.d), ("dl", st.d)); go(nxt, ns)
        elif mn == "PEA":
            self.pushed.add(v)
            push8("0x%02X" % (v >> 8), None); push8("0x%02X" % (v & 0xFF), None)
            ns.depth += 2; ns.stk = st.stk + (("const", v >> 8), ("const", v & 0xFF)); go(nxt, ns)
        elif mn == "PEI":
            cls, expr, hw = ("wlo16", "(uint16_t)(%s)" % ("0x%04X" % ((st.d + v) & 0xFFFF) if st.d is not None
                                                          else "D + 0x%02X" % v), None)
            L.append("t = l816_p16(%s);" % expr)
            push8("t >> 8", None); push8("t", None)
            ns.depth += 2; ns.stk = st.stk + (("unk",), ("unk",)); go(nxt, ns)
        elif mn == "PER":
            tgt = (pc + size + (v - 65536 if v > 32767 else v)) & 0xFFFF
            self.pushed.add(tgt)
            push8("0x%02X" % (tgt >> 8), None); push8("0x%02X" % (tgt & 0xFF), None)
            ns.depth += 2; ns.stk = st.stk + (("const", tgt >> 8), ("const", tgt & 0xFF)); go(nxt, ns)
        elif mn == "PLB":
            pull8("t"); L.append("DB = (uint8_t)t;"); L.append(nz("t", 8))
            top_ = st.stk[-1] if st.stk else ("unk",)
            if top_[0] == "const": ns.db = top_[1]
            elif top_[0] == "db": ns.db = top_[1]
            else: ns.db = None
            if ns.db is None and final: note("PLB of an unknown value (DB becomes dynamic)", pc)
            ns.depth -= 1; ns.stk = st.stk[:-1]
            go(nxt, ns)
        elif mn == "PLD":
            pull8("t"); L.append("S = (uint16_t)(S + 1); t |= (uint32_t)WLO(S) << 8; D = (uint16_t)t;")
            L.append(nz("t", 16))
            a, b = (st.stk[-2], st.stk[-1]) if len(st.stk) >= 2 else (("unk",), ("unk",))
            if a[0] == "dh" and b[0] == "dl" and a[1] == b[1]: ns.d = a[1]
            elif a[0] == "const" and b[0] == "const": ns.d = a[1] << 8 | b[1]
            else:
                ns.d = None
                if final: note("PLD of an unknown value (D becomes dynamic)", pc)
            ns.depth -= 2; ns.stk = st.stk[:-2]
            go(nxt, ns)
        elif mn == "PLP":
            top_ = st.stk[-1] if st.stk else ("unk",)
            if top_[0] != "P":
                trap("PLP without a static matching PHP", "L816_T_PLP")
                return L, [], None, text
            pull8("t")
            L.append("if ((t & 0x30) != 0x%02X) { l816_trap(L816_T_PLP, 0x%06X); return; }" %
                     ((top_[1] << 5) | (top_[2] << 4), pc))
            L.append("c = t & 1; z = (t >> 1) & 1; i = (t >> 2) & 1; v = (t >> 6) & 1; n = (t >> 7) & 1;")
            L.append("if (t & 0x08) { l816_trap(L816_T_DECIMAL, 0x%06X); return; }" % pc)
            ns.m, ns.x = top_[1], top_[2]
            if ns.x == 1 and st.x == 0: L.append("X &= 0xFF; Y &= 0xFF;")
            if ns.m != st.m: ns.ak = None
            ns.depth -= 1; ns.stk = st.stk[:-1]
            if final and (ns.m != st.m or ns.x != st.x): note("PLP restoring M/X (static via PHP, checked)", pc)
            go(nxt, ns)
        elif mn in ("BRA", "BEQ", "BNE", "BCC", "BCS", "BMI", "BPL", "BVC", "BVS", "BRL"):
            if mn == "BRL":
                tgt = bank | ((pc + size + (v - 65536 if v > 32767 else v)) & 0xFFFF)
            else:
                tgt = bank | ((pc + size + (v - 256 if v > 127 else v)) & 0xFFFF)
            cond = {"BRA": None, "BRL": None, "BEQ": "z", "BNE": "!z", "BCC": "!c", "BCS": "c", "BMI": "n",
                    "BPL": "!n", "BVC": "!v", "BVS": "v"}[mn]
            if mut and cond:
                cond = "!(%s)" % cond
            p23 = pc & 0x7FFFFF
            mcb = "L816_MCB(); " if self.clock else ""     # a taken conditional branch: +1 cycle (6 master)
            if self.prog and cond and tgt <= pc and p23 in self.poll_sites:
                # a hardware status poll: the engine answers at once, so the loop runs once (a miss is counted) -
                # unless the engine asks for another iteration (l816_poll nonzero: a sound-port poll on a timed sound
                # side), when the branch is taken as in the ROM (no back-edge count)
                succ.append((tgt, ns.copy()))
                L.append("if (%s && l816_poll(0x%06X)) { %sgoto %s; }" % (cond, pc, mcb, label(ns.key(tgt))))
                if self.clock and final:
                    self.poll_loop(tgt, pc, st)
                if final: note("hardware status poll (answered at once)", pc)
                go(nxt, ns.copy())
            elif self.prog and cond and tgt <= pc and p23 in self.wait_sites:
                # a WRAM wait loop: the engine runs the interrupts the loop waits for, then the loop re-checks
                succ.append((tgt, ns.copy()))
                L.append("if (%s) { %sl816_wait(0x%06X, S); goto %s; }" % (cond, mcb, pc, label(ns.key(tgt))))
                if self.clock and final:
                    self.wait_loop(tgt, pc, st)
                if final: note("WRAM wait loop (yields to the engine: %s)" % self.wait_sites[p23], pc)
                go(nxt, ns.copy())
            elif cond is None:
                go(tgt, ns.copy())
            else:
                succ.append((tgt, ns.copy()))
                be = ("L816_BACKEDGE(0x%06X); " % pc) if (self.backedge and tgt <= pc) else ""
                L.append("if (%s) { %s%sgoto %s; }" % (cond, mcb, be, label(ns.key(tgt))))
                go(nxt, ns.copy())
        elif mn in ("JMP", "JML"):
            rom_ptr = self.prog and mode in ("absi", "absil") and v >= 0x8000
            if mode in ("absj", "absl") or rom_ptr:
                if rom_ptr:    # the pointer is read from bank 0 at $8000+: ROM, a constant - a static jump
                    p_ = self.rom.r16(v) | ((self.rom.r8(v + 2) << 16) if mode == "absil" else 0)
                    tgt = (bank | p_) if mode == "absi" else p_
                    if final: note("JMP (abs) / JML [abs] through a pointer in ROM (static target)", pc)
                else:
                    tgt = (bank | v) if mode == "absj" else v
                if is_ram_code(tgt):
                    trap("jump into RAM-resident code", "L816_T_RAMCODE")
                elif (tgt & 0x7FFFFF) in self.entries and st.depth == 0 and (tgt != rec["key"][0]):
                    self.emit_call(L, tgt, ns, rec, final, tail=True)
                    ex = self.call_exit(tgt, ns)
                    if ex == "multi" and self.prog:
                        rec.setdefault("sub_exits", []).append(self.funcs[(tgt, ns.m, ns.x, ns.db, ns.d)]["exits"])
                    if ex is not None:
                        exit_ = ex
                else:
                    go(tgt, ns)
            elif mode == "absix" and self.prog and not self.dispatch.get(pc & 0x7FFFFF) and st.depth > 0 and \
                    not self.const_ret(st):
                # a switch inside the function (its pushes still on the stack): the handlers come back to its own code,
                # so the table's words are read from ROM and become gotos at the same depth; other indexes trap
                cases = self.table_words(bank, v)
                r = self.recipes[bank >> 16]
                r[0] = min(r[0], v); r[1] = max(r[1], min(0xFFFF, v + 0x200))
                self.peek_table(bank, v, ns.copy(depth=0, stk=()))   # the entries stay dispatch targets too
                if final: note("JMP (abs,X) in-function switch (table read from ROM)", pc)
                L.append("switch (X) {")
                for idx, tg in cases:
                    succ.append((tg, ns.copy()))
                    L.append("case 0x%X: goto %s;" % (idx, label(ns.key(tg))))
                L.append("default: l816_trap(L816_T_VECTOR, 0x%06X); return; }" % pc)
            elif mode == "absix" and self.prog and not self.dispatch.get(pc & 0x7FFFFF):
                r = self.recipes[bank >> 16]
                r[0] = min(r[0], v); r[1] = max(r[1], min(0xFFFF, v + 0x200))
                self.peek_table(bank, v, ns if ns.depth == 0 else ns.copy(depth=0, stk=()))
                ex = self.dyn_transfer(L, succ, pc, "(0x%06XU | (uint32_t)(l816_rom8(0x%02X0000U | (uint16_t)(0x%04X + X)) | "
                                       "l816_rom8(0x%02X0000U | (uint16_t)(0x%04X + X + 1)) << 8))" %
                                       (bank, bank >> 16, v, bank >> 16, v), ns, rec, final,
                                       "JMP (abs,X) table not resolved by the manifest (run-time dispatch)")
                if ex is not None: exit_ = ex
            elif mode == "absix":
                ex = self.table(L, succ, pc, v, ns, rec, final, call=False, note=note)
                if ex is not None: exit_ = ex
            elif self.dispatch.get(pc & 0x7FFFFF):
                # RAM vector whose possible targets the manifest resolved: a switch on the vector's run-time value
                tset = sorted(self.dispatch[pc & 0x7FFFFF])
                if final: note("JMP (abs) / JML [abs] RAM vector (switch from manifest targets)", pc)
                if mode == "absi":
                    L.append("switch (l816_p16(0x%04X)) {" % v)
                    tset = sorted(set(tg & 0xFFFF for tg in tset))
                    for tg in tset:
                        succ.append((bank | (tg & 0xFFFF), ns.copy()))
                        L.append("case 0x%04X: goto %s;" % (tg & 0xFFFF, label(ns.key(bank | (tg & 0xFFFF)))))
                else:
                    L.append("switch (l816_p24(0x%04X)) {" % v)
                    for tg in tset:
                        succ.append((tg, ns.copy()))
                        L.append("case 0x%06X: goto %s;" % (tg, label(ns.key(tg))))
                if self.prog:          # a target the manifest never saw: run-time dispatch
                    self.vec_sites.add((pc, ns.m, ns.x, ns.d, v, mode))
                    L.append("default: break; }")
                    tex = ("(0x%06XU | l816_p16(0x%04X))" % (bank, v)) if mode == "absi" else "l816_p24(0x%04X)" % v
                    ex = self.dyn_transfer(L, succ, pc, tex, ns, rec, final, None)
                    if ex is not None: exit_ = ex
                else:
                    L.append("default: l816_trap(L816_T_VECTOR, 0x%06X); return; }" % pc)
            elif self.prog and mode in ("absi", "absil"):
                self.vec_sites.add((pc, ns.m, ns.x, ns.d, v, mode))
                tex = ("(0x%06XU | l816_p16(0x%04X))" % (bank, v)) if mode == "absi" else "l816_p24(0x%04X)" % v
                ex = self.dyn_transfer(L, succ, pc, tex, ns, rec, final,
                                       "JMP (abs) / JML [abs] RAM vector (run-time dispatch)")
                if ex is not None: exit_ = ex
            else:
                trap("JMP (abs) / JML [abs] through a RAM vector", "L816_T_VECTOR")
        elif mn in ("JSR", "JSL"):
            if mode == "absix":
                L.append("WLO(S) = 0x%02X; S = (uint16_t)(S - 1); WLO(S) = 0x%02X; S = (uint16_t)(S - 1);" %
                         (((pc + 2) >> 8) & 0xFF, (pc + 2) & 0xFF))
                if self.prog and not self.dispatch.get(pc & 0x7FFFFF):
                    r = self.recipes[bank >> 16]
                    r[0] = min(r[0], v); r[1] = max(r[1], min(0xFFFF, v + 0x200))
                    self.peek_table(bank, v, ns.copy(depth=0, stk=()))
                    self.dyn_call(L, succ, pc, "(0x%06XU | (uint32_t)(l816_rom8(0x%02X0000U | (uint16_t)(0x%04X + X)) | "
                                  "l816_rom8(0x%02X0000U | (uint16_t)(0x%04X + X + 1)) << 8))" %
                                  (bank, bank >> 16, v, bank >> 16, v), ns, nxt, ns, final,
                                  "JSR (abs,X) table not resolved by the manifest (run-time dispatch)")
                else:
                    self.table(L, succ, pc, v, ns, rec, final, call=True, note=note)
            else:
                tgt = (bank | v) if mn == "JSR" else v
                if self.prog and st.ak is not None and not st.m:
                    self.ak_calls.add((tgt & 0x7FFFFF, st.ak))
                ret = (pc + size - 1) & 0xFFFF
                if mn == "JSL":
                    L.append("WLO(S) = 0x%02X; S = (uint16_t)(S - 1);" % (pc >> 16))
                L.append("WLO(S) = 0x%02X; S = (uint16_t)(S - 1); WLO(S) = 0x%02X; S = (uint16_t)(S - 1);" %
                         (ret >> 8, ret & 0xFF))
                if is_ram_code(tgt):
                    trap("call into RAM-resident code", "L816_T_RAMCODE")
                    return L, [], None, text
                self.emit_call(L, tgt, ns, rec, final, tail=False)
                ex = self.call_exit(tgt, ns)
                if ex == "multi" and self.prog:
                    self.cont_switch(L, succ, pc, nxt, ns, self.funcs[(tgt, ns.m, ns.x, ns.db, ns.d)]["exits"])
                elif ex == "multi":
                    trap("return from a function with several exit M/X", "L816_T_EXITMODE")
                elif ex is None:
                    L.append("l816_trap(L816_T_NORETURN, 0x%06X); return;" % pc)
                else:
                    ns2 = ns.copy(m=ex[0], x=ex[1], db=ex[2], d=ex[3], ak=None)
                    go(nxt, ns2)
        elif mn in ("RTS", "RTL"):
            k = 2 if mn == "RTS" else 3
            top_ = st.stk[-k:] if (st.depth >= k and len(st.stk) >= k) else ()
            isc = lambda e: e[0] == "const" or (e[0] == "db" and e[1] is not None)
            if self.rts_const and st.depth != 0 and top_ and all(isc(e) for e in top_):
                # return-address dispatch to a constant (PEA ret-1; JMP (tbl,X) ... RTS): a jump inside the function
                lo, hi = top_[-1][1], top_[-2][1]
                tgt = (bank if k == 2 else top_[-3][1] << 16) | (((hi << 8 | lo) + 1) & 0xFFFF)
                if final: note("RTS/RTL to a constant pushed address (lifted as a jump)", pc)
                L.append("S = (uint16_t)(S + %d);" % k)
                ns.depth -= k; ns.stk = st.stk[:-k]
                go(tgt, ns)
            elif self.prog and self.csets and st.depth != 0 and top_ and \
                    all(self.cvals(e) is not None for e in top_):
                # return-address dispatch to one of several constant pushed addresses: a switch on the stack bytes
                his, los = sorted(self.cvals(top_[-2])), sorted(self.cvals(top_[-1]))
                banks = sorted(self.cvals(top_[-3])) if k == 3 else [bank >> 16]
                cands = []
                for b_ in banks:
                    for h_ in his:
                        for l_ in los:
                            w_ = h_ << 8 | l_
                            if w_ in self.pushed:
                                cands.append((b_, w_))
                if final: note("RTS/RTL to one of several constant pushed addresses (switch)", pc)
                ns.depth -= k; ns.stk = st.stk[:-k]
                if k == 2:
                    L.append("t = (uint32_t)WLO((uint16_t)(S + 1)) | (uint32_t)WLO((uint16_t)(S + 2)) << 8; "
                             "S = (uint16_t)(S + 2);")
                else:
                    L.append("t = (uint32_t)WLO((uint16_t)(S + 1)) | (uint32_t)WLO((uint16_t)(S + 2)) << 8 | "
                             "(uint32_t)WLO((uint16_t)(S + 3)) << 16; S = (uint16_t)(S + 3);")
                L.append("switch (t) {")
                for b_, w_ in cands:
                    tgt = b_ << 16 | ((w_ + 1) & 0xFFFF)
                    succ.append((tgt, ns.copy()))
                    L.append("case 0x%06X: goto %s;" % (w_ if k == 2 else (b_ << 16 | w_), label(ns.key(tgt))))
                L.append("default: l816_trap(L816_T_STACK, 0x%06X); return; }" % pc)
            elif self.prog and st.depth == k and top_:
                # a computed return address (pushed from data): a tail transfer by run-time dispatch
                if k == 2:
                    L.append("t = (uint32_t)WLO((uint16_t)(S + 1)) | (uint32_t)WLO((uint16_t)(S + 2)) << 8; "
                             "S = (uint16_t)(S + 2);")
                    tex = "(0x%06XU | ((t + 1) & 0xFFFF))" % bank
                else:
                    L.append("t = (uint32_t)WLO((uint16_t)(S + 1)) | (uint32_t)WLO((uint16_t)(S + 2)) << 8 | "
                             "(uint32_t)WLO((uint16_t)(S + 3)) << 16; S = (uint16_t)(S + 3);")
                    tex = "((t & 0xFF0000) | ((t + 1) & 0xFFFF))"
                ns.depth = 0; ns.stk = ()
                ex = self.dyn_transfer(L, succ, pc, tex, ns, rec, final,
                                       "RTS/RTL to a computed address (run-time dispatch)")
                if ex is not None: exit_ = ex
            elif st.depth != 0:
                if st.depth > 0:
                    trap("RTS/RTL with data left on the stack (depth > 0: return-address dispatch)", "L816_T_STACK")
                else:
                    trap("RTS/RTL after popping its own return address (depth < 0: PLA;PLA;RTS-type exit)",
                         "L816_T_STACK")
                if final:
                    self.depth_hist[st.depth] += 1
            else:
                k = 2 if mn == "RTS" else 3
                L.append("S = (uint16_t)(S + %d); L816_STORE(io, 0x%02X); return;" % (k, (st.m << 5) | (st.x << 4)))
                exit_ = (st.m, st.x, st.db, st.d)
        elif mn in ("MVN", "MVP"):
            dst, src = v & 0xFF, v >> 8
            cs = self.classify(src, 0x0000) if False else None
            L.append("DB = 0x%02X;" % dst)
            bmc = ""
            if self.clock:      # region-paced block move: every byte is one 7-cycle step (3 fetches, read, write, 2 int.)
                fk_, fr_ = self.fetch_cost(pc, size)
                bmc = " l816_mclk += %du + %du * l816_rs + l816_spd(0x%02X0000U | X) + l816_spd(0x%02X0000U | Y);" % (
                    fk_ + 12, fr_, src, dst)
            # every byte is its own step of the instruction: an interrupt is taken between bytes, the move goes on
            # after the handler's return (L816_MVSTEP: the edge check and the diagnosis log of each step)
            L.append("do { L816_MVSTEP(0x%06X);%s l816_wr8(0x%02X0000U | Y, l816_rd8(0x%02X0000U | X)); "
                     "X = (uint16_t)(X %s 1); Y = (uint16_t)(Y %s 1);%s A = (uint16_t)(A - 1); } while (A != 0xFFFF);" %
                     (pc, bmc, dst, src, "+" if mn == "MVN" else "-", "+" if mn == "MVN" else "-",
                      " X &= 0xFF; Y &= 0xFF;" if x8 else ""))
            ns.db = dst; ns.ak = None
            if final: note("block move MVN/MVP (lifted as a loop)", pc)
            go(nxt, ns)
        elif mn in ("NOP", "WDM"):
            go(nxt, ns)
        elif mn == "RTI" and self.prog and st.depth == 0:
            # interrupt entries run as plain calls from the engine; their wrapper pushed the 4-byte native frame
            L.append("S = (uint16_t)(S + 4); L816_STORE(io, 0x%02X); return;" % ((st.m << 5) | (st.x << 4)))
            if final: note("RTI (return of an interrupt entry called by the engine)", pc)
            exit_ = (st.m, st.x, st.db, st.d)
        elif mn == "RTI":
            trap("RTI (interrupt return)", "L816_T_RTI")
        elif mn == "XCE" and self.prog:
            # only the reset code's CLC;XCE (emulation -> native): the old E (1) goes to carry
            L.append("if (c) { l816_trap(L816_T_OP, 0x%06X); return; } c = 1;" % pc)
            if final: note("XCE (to native mode at reset)", pc)
            go(nxt, ns)
        else:   # BRK COP WAI STP XCE
            trap("%s (not liftable)" % mn, "L816_T_OP")
        return L, succ, exit_, text

    def ea_f(self, mode, v, st, pc, final):
        q = self.quiet
        self.cur_entry_db_unknown = self.cur_rec_db_unknown
        self.quiet = not final
        try:
            return self.ea(mode, v, st, pc)
        finally:
            self.quiet = q

    # ---- sound clock ------------------------------------------------------------------------------------------
    # The reference (SNESRecomp, region-paced) charges per instruction: every fetched byte at the
    # region speed of its address, every data byte at the region speed of its address when it is made, 6 master clocks
    # per internal cycle (static cycles - fetch bytes - data bytes), +6 for D.l != 0 on a direct-page mode, for an
    # abs,X/abs,Y/(dp),Y read crossing a page with an 8-bit index and for a taken conditional branch. Instructions it
    # runs on the interpreter (pointer jumps, PEI, MVN/MVP, RTI) pay the same per-access rule on its counted bus.
    _M_OPS = {"LDA", "STA", "ORA", "AND", "EOR", "ADC", "SBC", "CMP", "BIT", "STZ"}
    _X_OPS = {"LDX", "LDY", "STX", "STY", "CPX", "CPY"}
    _RMW_OPS = {"ASL", "LSR", "ROL", "ROR", "INC", "DEC", "TSB", "TRB"}
    _DP_MODES = {"dp", "dpx", "dpy", "ind", "indx", "indy", "indl", "indly"}
    _PTR_MODES = {"ind", "indx", "indy", "indl", "indly", "sry"}

    @staticmethod
    def _speed(a24):
        """(fixed master clocks, 0) or (0, 1) for a FastROM-capable byte, from the pinned region_speed"""
        s0, s1 = _SC.region_speed(a24 & 0xFFFFFF, 0), _SC.region_speed(a24 & 0xFFFFFF, 1)
        return (0, 1) if s0 != s1 else (s0, 0)

    def fetch_cost(self, pc, size):
        k = r = 0
        for n in range(size):
            a, b = self._speed((pc & 0xFF0000) | ((pc + n) & 0xFFFF))
            k += a; r += b
        return k, r

    def clock_cost(self, pc, st):
        """-> (k, r, run-time C statements, t0) for the instruction at pc in state st; None for one charged elsewhere
        (MVN/MVP per byte in its loop)"""
        op, mn, mode, size, v = self.decode(pc, st.m, st.x)
        if mn in ("MVN", "MVP"):
            return None
        k, r = self.fetch_cost(pc, size)
        cyc = _SC.instr_static_cycles(op, st.m, st.x)
        W, WX = (1 if st.m else 2), (1 if st.x else 2)
        nd, dyn, t0, rt = 0, [], False, 0

        def data(a24, n=1):
            nonlocal k, r, nd
            a_, b_ = self._speed(a24)
            k += a_ * n; r += b_ * n; nd += n

        def stack(n):                      # the stack is low WRAM ($00:0000-$1FFF, 8 per byte)
            data(0x000100, n)
        bank = pc & 0xFF0000
        if mn in ("PHA", "PLA"): stack(W)
        elif mn in ("PHX", "PLX", "PHY", "PLY"): stack(WX)
        elif mn in ("PHP", "PLP", "PHB", "PLB", "PHK"): stack(1)
        elif mn in ("PHD", "PLD", "PEA", "PER"): stack(2)
        elif mn == "PEI": stack(4)        # pointer word from the direct page (low WRAM) + the pushed word
        elif mn == "RTS": stack(2)
        elif mn == "RTL": stack(3)
        elif mn == "RTI": stack(4)        # native mode: P, PCL, PCH, PB
        elif mn in ("JSR", "JSL"):
            stack(2 if mn == "JSR" else 3)
            if mode == "absix": data(bank | v, 2)          # pointer from the program bank (ROM)
        elif mn in ("JMP", "JML"):
            if mode == "absi": data(v, 2)                    # pointer in bank 0
            elif mode == "absil": data(v, 3)
            elif mode == "absix": data(bank | v, 2)          # pointer from the program bank (ROM)
        elif (mn in self._M_OPS or mn in self._X_OPS or mn in self._RMW_OPS) and \
                mode not in ("immM", "immX", "imm8", "acc", "imp"):
            w = WX if mn in self._X_OPS else W
            acc = 2 if mn in self._RMW_OPS else 1
            if mode in self._PTR_MODES:
                data(0x000000, 3 if mode in ("indl", "indly") else 2)   # pointer bytes in low WRAM
            q = self.quiet
            self.quiet = True
            try:
                cls, expr, hw = self.ea(mode, v, st, pc)
            finally:
                self.quiet = q
            if cls in ("wlo", "wlo16", "whi"):
                data(0x7E0000, w * acc)
            elif cls == "rom":
                a24 = int(expr.rstrip("U"), 16)
                for i in range(w):
                    data((a24 & 0xFF0000) | ((a24 + i) & 0xFFFF), acc)
            elif cls == "hw":
                for i in range(w):
                    data(hw + i, acc)
                t0 = True
            else:                                            # run-time address: the l816_*c accessors charge it
                nd += w * acc
                rt += w * acc
                if cls != "x" or hw is not None:
                    t0 = True
            if mode in ("absx", "absy") and st.x and _SC.xcross_add(op):
                dyn.append("if ((0x%04XU ^ (0x%04XU + %s)) & 0xFF00U) l816_mclk += 6;" %
                           (v & 0xFFFF, v & 0xFFFF, "X" if mode == "absx" else "Y"))
            if mode == "indy" and st.x and _SC.xcross_add(op):
                dpa = ("0x%04X" % ((st.d + v) & 0xFFFF)) if st.d is not None else "(uint16_t)(D + 0x%02X)" % v
                dyn.append("{ uint32_t p_ = l816_p16(%s); if ((p_ ^ (p_ + Y)) & 0xFFFFFF00U) l816_mclk += 6; }" % dpa)
        if (mode in self._DP_MODES or mn == "PEI") and _SC.dp_add(op):
            if st.d is None:
                dyn.append("if (D & 0xFF) l816_mclk += 6;")
            elif st.d & 0xFF:
                cyc += 1
        internal = cyc - size - nd
        if internal < 0:
            self.clock_stats["negative internal (%s %s)" % (mn, mode)] += 1
            internal = 0
        self.clock_last = (mn, mode, size, nd, internal)       # kept for checks of the clock model
        self.clock_rt = rt                                       # data bytes the accessors charge at run time
        k += 6 * internal
        return k, r, dyn, t0

    def wait_loop(self, tgt, pc, st):
        """the sound clock's view of a WRAM wait loop (tgt..pc, the taken branch back at pc): its instructions' charges
        (k + r x l816_rs each, the branch with its taken +6), for the engine to place an interrupt at the boundary
        where the reference took it (the first instruction end at or after the interrupt's time)"""
        ins = []
        a = tgt
        while a <= pc and len(ins) < 5:
            op, mn, mode, size, v = self.decode(a, st.m, st.x)
            c = self.clock_cost(a, st)
            if c is None or c[2]:                    # run-time parts (D.l, page cross): not a fixed loop
                return
            ins.append([c[0] + 8 * self.clock_rt, c[1]])     # run-time data: WRAM (8 per byte)
            a = (a & 0xFF0000) | ((a + size) & 0xFFFF)
        if not ins or len(ins) > 4 or a != ((pc & 0xFF0000) | ((pc + 2) & 0xFFFF)):
            return
        ins[-1][0] += 6
        self.wait_info[pc & 0x7FFFFF] = ins

    def poll_loop(self, tgt, pc, st):
        """the sound clock's view of a poll loop (tgt..pc, the branch back at pc): its hardware read and the cost of
        one iteration, for the engine to charge the iterations the reference ran (beam-timed polls only)"""
        desc = self.poll_desc.get(pc & 0x7FFFFF, "")
        kind = 1 if "auto-read busy" in desc else 2 if "h-blank" in desc else 0
        k = r = 0
        rd = None
        a = tgt
        while a <= pc:
            op, mn, mode, size, v = self.decode(a, st.m, st.x)
            c = self.clock_cost(a, st)
            if c is None:
                return
            k += c[0] + 6 * self.clock_rt; r += c[1]     # run-time data: the poll's hardware read (6 per byte)
            if rd is None and c[3]:                  # the instruction that may touch hardware: the poll's read
                rd = a
            a = (a & 0xFF0000) | ((a + size) & 0xFFFF)
        if rd is None or a != ((pc & 0xFF0000) | ((pc + 2) & 0xFFFF)):
            return
        self.poll_info[rd & 0x7FFFFF] = (k + 6, r, kind, pc & 0x7FFFFF)    # + 6: the taken branch

    def clock_line(self, pc, st):
        c = self.clock_cost(pc, st)
        if c is None:
            return None
        k, r, dyn, t0 = c
        self.clock_stats["instructions"] += 1
        if t0: self.clock_stats["with instruction-start record (hardware possible)"] += 1
        if dyn: self.clock_stats["with run-time charges"] += 1
        return "%s(0x%06X, %d, %d);%s" % ("L816_MCT" if t0 else "L816_MC", pc, k, r, "".join(" " + d for d in dyn))

    def call_exit(self, tgt, ns):
        fk = (tgt, ns.m, ns.x, ns.db, ns.d)
        rec = self.func(fk)
        ex = rec["exit"]
        if ex == "pending":                       # recursion: assume the callee keeps the entry state
            self.note("recursive call (exit state assumed = entry)", tgt)
            return (ns.m, ns.x, ns.db, ns.d)
        return ex

    def emit_call(self, L, tgt, ns, rec, final, tail):
        fk = (tgt, ns.m, ns.x, ns.db, ns.d)
        self.called.add(tgt & 0x7FFFFF)
        self.func(fk)
        mx = (ns.m << 5) | (ns.x << 4)
        if tail:
            L.append("L816_SAVE(io2, 0x%02X); %s(&io2); *io = io2; return;" % (mx, fname(fk)))
        else:
            L.append("L816_SAVE(io2, 0x%02X); %s(&io2); L816_LOAD(io2);" % (mx, fname(fk)))

    # ---- program mode: run-time dispatch (computed transfers the manifest does not resolve) -------------------------
    @staticmethod
    def dyn_check(ns, pc):
        """C condition that is true when a dispatched routine returned in a state other than the static one"""
        c = ["(io2.p & 0x30) != 0x%02X" % ((ns.m << 5) | (ns.x << 4))]
        if ns.db is not None: c.append("io2.db != 0x%02X" % ns.db)
        if ns.d is not None: c.append("io2.d != 0x%04X" % ns.d)
        return " || ".join(c)

    def dyn_transfer(self, L, succ, pc, tex, ns, rec, final, kind):
        """JMP through a computed address. At depth 0 it is a tail call by run-time dispatch (returns the exit state);
        with a constant return address on top of the stack (PER/PEA ret-1) it is a call that continues there; else a
        trap. The dispatched routine must come back in the static state (checked at run time)."""
        if final and kind: self.note(kind, pc)
        mx = (ns.m << 5) | (ns.x << 4)
        if ns.depth == 0:
            L.append("L816_SAVE(io2, 0x%02X); if (!l816_dispatch(%s, &io2)) { l816_trap(L816_T_VECTOR, 0x%06X); return; }"
                     % (mx, tex, pc))
            L.append("if (%s) { l816_trap(L816_T_EXITMODE, 0x%06X); return; }" % (self.dyn_check(ns, pc), pc))
            L.append("*io = io2; return;")
            if final: self.dyn_sites["tail"] += 1
            return (ns.m, ns.x, ns.db, ns.d)
        top = ns.stk[-2:] if (len(ns.stk) >= 2 and ns.depth >= 2) else ()
        if top and all(e[0] == "const" for e in top):
            ret = top[0][1] << 8 | top[1][1]
            cont = (pc & 0xFF0000) | ((ret + 1) & 0xFFFF)
            ns2 = ns.copy(depth=ns.depth - 2, stk=ns.stk[:-2], ak=None)
            self.dyn_call(L, succ, pc, tex, ns, cont, ns2, final, None)
            return None
        L.append("l816_trap(L816_T_VECTOR, 0x%06X); return;" % pc)
        if final: self.dyn_sites["trap"] += 1
        return None

    def const_ret(self, ns):
        """a constant return address on top of the stack (PER/PEA ret-1): dyn_transfer makes the jump a call"""
        top = ns.stk[-2:] if (len(ns.stk) >= 2 and ns.depth >= 2) else ()
        return bool(top) and all(e[0] == "const" for e in top)

    def table_words(self, bank, v):
        """(index, target) of a jump table in ROM, read as peek_table reads it: words while they point into ROM (null
        words skipped), up to the first handler that begins after the table"""
        lim, out = 0x10000, []
        for i in range(128):
            at = (v + 2 * i) & 0xFFFF
            if at >= lim or at < 0x8000 or at == 0xFFFF:
                break
            e = self.rom.r16(bank | at)
            if e == 0:
                continue
            if e < 0x8000:
                break
            if e > v:
                lim = min(lim, e)
            out.append((2 * i, bank | e))
        return out

    def peek_table(self, bank, v, ns, start=0):
        """program mode: lift the entries of a jump table the manifest does not resolve in the state of the transfer,
        so run-time dispatch finds DB-exact variants: words from index start on, read while they point into ROM (null
        words skipped), up to the first handler that begins after the table (its end); manifest entries also past
        that"""
        lim = 0x10000
        for i in range(128):
            at = (v + 2 * i) & 0xFFFF
            if at >= lim or at < 0x8000 or at == 0xFFFF:   # a table outside ROM: nothing to read statically
                break
            e = self.rom.r16(bank | at)
            if e == 0:
                continue
            if e < 0x8000:
                break
            if e > v:
                lim = min(lim, e)          # the table ends where the first handler after it begins
            if i >= start and (((bank | e) & 0x7FFFFF) in self.entries or at < lim):
                self.func((bank | e, ns.m, ns.x, ns.db, ns.d))

    def dyn_call(self, L, succ, pc, tex, ns, cont, ns2, final, kind):
        """a call by run-time dispatch (the return address is on the stack); continues at cont in state ns2"""
        if final and kind: self.note(kind, pc)
        mx = (ns.m << 5) | (ns.x << 4)
        L.append("L816_SAVE(io2, 0x%02X); if (!l816_dispatch(%s, &io2)) { l816_trap(L816_T_VECTOR, 0x%06X); return; }"
                 % (mx, tex, pc))
        L.append("if (%s) { l816_trap(L816_T_EXITMODE, 0x%06X); return; }" % (self.dyn_check(ns, pc), pc))
        L.append("L816_LOAD(io2);")
        ns2 = ns2.copy(ak=None)
        succ.append((cont, ns2))
        L.append("goto %s;" % label(ns2.key(cont)))
        if final: self.dyn_sites["call"] += 1

    def cont_switch(self, L, succ, pc, nxt, ns, exits):
        """after a call to a function with several exit M/X: continue by the M/X it returned with"""
        L.append("switch (io2.p & 0x30) {")
        for (m_, x_), (db_, d_) in sorted(exits.items()):
            ns2 = ns.copy(m=m_, x=x_, db=db_, d=d_, ak=None)
            succ.append((nxt, ns2))
            L.append("case 0x%02X: %sgoto %s;" % ((m_ << 5) | (x_ << 4), "X &= 0xFF; Y &= 0xFF; " if x_ else "",
                                                 label(ns2.key(nxt))))
        L.append("default: l816_trap(L816_T_EXITMODE, 0x%06X); return; }" % pc)

    def table(self, L, succ, pc, v, ns, rec, final, call, note):
        """JMP/JSR (abs,X): targets from the manifest's static_dispatch demands, ordered by reading the table"""
        tset = self.dispatch.get(pc & 0x7FFFFF, set())
        bank = pc & 0xFF0000
        if not tset:
            note("JMP/JSR (abs,X) table not resolved by the manifest", pc)
            L.append("l816_trap(L816_T_TABLE, 0x%06X); return;" % pc)
            return
        tlow = set(t & 0xFFFF for t in tset)
        cases = []
        covered = set()
        i = 0
        while i < 512:
            e = self.rom.r16(bank | ((v + 2 * i) & 0xFFFF))
            if e not in tlow:
                break
            cases.append((2 * i, bank | e)); covered.add(e); i += 1
        if covered != tlow:
            note("JMP/JSR (abs,X) table whose order could not be read", pc)
        note("JMP/JSR (abs,X) table (switch from manifest targets)", pc)
        if final:
            self.stats["  table entries"] += len(cases)
        L.append("switch (X) {")
        for idx, tg in cases:
            if call:
                fk = (tg, ns.m, ns.x, ns.db, ns.d)
                self.called.add(tg & 0x7FFFFF)
                self.func(fk)
                ex = self.call_exit(tg, ns)
                L.append("case 0x%X: L816_SAVE(io2, 0x%02X); %s(&io2); L816_LOAD(io2);" %
                         (idx, (ns.m << 5) | (ns.x << 4), fname(fk)))
                nxt = (pc & 0xFF0000) | ((pc + 3) & 0xFFFF)
                if ex == "multi" and self.prog:
                    self.cont_switch(L, succ, pc, nxt, ns, self.funcs[fk]["exits"])
                elif ex in ("multi", None):
                    L.append("  l816_trap(L816_T_EXITMODE, 0x%06X); return;" % pc)
                else:
                    ns2 = ns.copy(m=ex[0], x=ex[1], db=ex[2], d=ex[3], ak=None)
                    succ.append((nxt, ns2))
                    L.append("  goto %s;" % label(ns2.key(nxt)))
            else:
                succ.append((tg, ns.copy()))
                L.append("case 0x%X: goto %s;" % (idx, label(ns.key(tg))))
        if self.prog:                 # an entry the manifest never saw: run-time dispatch on the table's own word
            r = self.recipes[bank >> 16]
            r[0] = min(r[0], v); r[1] = max(r[1], min(0xFFFF, v + 0x200))
            L.append("default: break; }")
            # the words past the manifest's cases (sub-states it never saw) are lifted as dispatch targets
            self.peek_table(bank, v, ns.copy(depth=0, stk=()) if (call or ns.depth) else ns, start=len(cases))
            tex = ("(0x%06XU | (uint32_t)(l816_rom8(0x%02X0000U | (uint16_t)(0x%04X + X)) | "
                   "l816_rom8(0x%02X0000U | (uint16_t)(0x%04X + X + 1)) << 8))" % (bank, bank >> 16, v, bank >> 16, v))
            if call:
                nxt = (pc & 0xFF0000) | ((pc + 3) & 0xFFFF)
                self.dyn_call(L, succ, pc, tex, ns, nxt, ns, final, None)
                return None
            return self.dyn_transfer(L, succ, pc, tex, ns, rec, final, None)
        L.append("default: l816_trap(L816_T_TABLE, 0x%06X); return; }" % pc)
        return None

    # ---- output -------------------------------------------------------------------------------------------------
    def emit(self, path, header=""):
        out = [header, '#include "l816_rt.h"', ""]
        for nm in sorted(self.hooks):
            out.append("uint8_t l816_hw_r_%s(void);" % nm[1] if nm[0] == "r" else "void l816_hw_w_%s(uint8_t v);" % nm[1])
        if self.stub_hooks:                       # test builds: every hook the harness does not provide traps
            for rw, nm in sorted(self.hooks):
                if nm in PROVIDED:
                    continue
                if rw == "r":
                    out.append("uint8_t l816_hw_r_%s(void) { l816_trap(L816_T_HOOK, 0); return 0; }" % nm)
                else:
                    out.append("void l816_hw_w_%s(uint8_t v) { (void)v; l816_trap(L816_T_HOOK, 0); }" % nm)
        for fk in self.order:
            out.append("static void %s(L816Io *io);" % fname(fk))
        out.append("")
        for fk in self.order:
            out.extend(self.fn_body(fk, "static "))
        open(path, "w").write("\n".join(out))
        return len(out)

    def fn_body(self, fk, storage):
        rec = self.funcs[fk]
        out = ["%svoid %s(L816Io *io) {" % (storage, fname(fk)), "  L816_LOCALS(io); L816Io io2; (void)io2;"]
        if self.prog:
            out.append("  L816_ENTER(0x%06X);" % fk[0])
        pc0, m0, x0, db0, d0 = fk
        chk = []
        if db0 is not None: chk.append("DB != 0x%02X" % db0)
        if d0 is not None: chk.append("D != 0x%04X" % d0)
        if chk:
            out.append("  if (%s) { l816_trap(L816_T_ENTRY, 0x%06X); return; }" % (" || ".join(chk), pc0))
        if rec["code"] and not rec["code"][0].startswith("  l816_trap"):
            out.append("  goto %s;" % label(St(m0, x0, db0, d0).key(pc0)))
        code = rec["code"] or []
        defined = set(ln.split(":")[0] for ln in code if ln.startswith("L_"))
        used = set(re.findall(r"goto (L_[0-9A-Za-z_]+);", "\n".join(code)))
        out.extend(code)
        for lb in sorted(used - defined):      # successor whose state changed after the fixpoint (should not occur)
            out.append("%s: l816_trap(L816_T_INTERNAL, 0x%06X); return;" % (lb, pc0))
            self.stats["internal: undefined label"] += 1
        out.append("}")
        out.append("")
        return out

    def emit_program(self, outdir, nsplit, exports, irq_entries, header):
        """program mode: l816_prog.h (prototypes), nsplit files of functions, l816_prog_tab.c (exports, recipes, the
        run-time dispatch table, the interrupt-entry wrappers and the wait/poll glue)"""
        os.makedirs(outdir, exist_ok=True)
        for f in os.listdir(outdir):
            if f.startswith("l816_prog") and (f.endswith(".c") or f.endswith(".h")):
                os.remove(os.path.join(outdir, f))
        h = [header, "#ifndef L816_PROG_H", "#define L816_PROG_H", '#include "l816_rt.h"', ""]
        for nm in sorted(self.hooks):
            h.append("uint8_t l816_hw_r_%s(void);" % nm[1] if nm[0] == "r" else "void l816_hw_w_%s(uint8_t v);" % nm[1])
        for fk in self.order:
            h.append("void %s(L816Io *io);" % fname(fk))
        h.append("#endif")
        open(os.path.join(outdir, "l816_prog.h"), "w").write("\n".join(h) + "\n")
        bodies = [self.fn_body(fk, "") for fk in self.order]
        total = sum(len(b) for b in bodies)
        per = total / max(1, nsplit)
        files, cur, n = [], [], 0
        for b in bodies:
            cur.extend(b); n += len(b)
            if n >= per * (len(files) + 1) and len(files) < nsplit - 1:
                files.append(cur); cur = []
        files.append(cur)
        lines = 0
        for i, body in enumerate(files):
            out = [header, '#include "l816_prog.h"', ""] + body
            open(os.path.join(outdir, "l816_prog_%02d.c" % i), "w").write("\n".join(out) + "\n")
            lines += len(out)
        t = [header, '#include "l816_prog.h"', "", "/* interrupt entries: the engine calls them as plain functions; the "
             "wrapper pushes the native interrupt frame (PB, PC, P) that RTI pops */"]
        for pc, fk in irq_entries:
            t.append("static void W_%06X(L816Io *io) {" % pc)
            t.append("  uint16_t s = io->s; l816_wram[s] = 0x80; s--; l816_wram[s] = 0x8E; s--; l816_wram[s] = 0x13; s--;")
            t.append("  l816_wram[s] = io->p; s--; io->s = s; %s(io); }" % fname(fk))
        t.append("const L816Export l816_exports[] = {")
        for pc, fk in exports:
            t.append("  {0x%06X, %s}," % (pc, fname(fk)))
        for pc, fk in irq_entries:
            t.append("  {0x%06X, W_%06X}," % (pc, pc))
        t.append("  {0, 0}};")
        t.append("const L816Recipe l816_recipes[] = {")
        for b, lo, hi in self.recipe_list():
            t.append("  {0x%02X, 0x%04X, 0x%04X}," % (b, lo, hi))
        t.append("  {0, 0, 0}};")
        t.append("typedef struct { uint32_t pc; uint8_t mx; int16_t db; int32_t d; void (*fn)(L816Io *); } L816Fn;")
        t.append("static const L816Fn fns[] = {")
        rows = sorted(((fk[0] & 0x7FFFFF), (fk[1] << 5) | (fk[2] << 4), -1 if fk[3] is None else fk[3],
                       -1 if fk[4] is None else fk[4], fname(fk)) for fk in self.order if self.funcs[fk]["code"])
        for r in rows:
            t.append("  {0x%06X, 0x%02X, %d, %d, %s}," % r)
        t.append("};")
        t.append("void eng_trap_note(const char *fmt, ...);")
        t.append("void eng_wait_frame_s(uint16_t s);")
        t.append("""uint32_t l816_dispatch_count, l816_poll_misses, l816_poll_last;
volatile uint32_t l816_wait_site;
volatile uint16_t l816_wait_s;
int l816_yield_enabled;   /* the yield points (kinds 3, 4) yield only when a driver asks (yyh --gate); else no-ops */
int l816_wait_kind(uint32_t site);
int l816_dispatch(uint32_t pc24, L816Io *io) {
  uint32_t pc = pc24 & 0x7FFFFF; uint8_t mx = io->p & 0x30;
  int lo = 0, hi = (int)(sizeof fns / sizeof fns[0]);
  while (lo < hi) { int mid = (lo + hi) / 2; if (fns[mid].pc < pc) lo = mid + 1; else hi = mid; }
  const L816Fn *best = 0;
  for (int k = lo; k < (int)(sizeof fns / sizeof fns[0]) && fns[k].pc == pc; k++) {
    const L816Fn *e = &fns[k];
    if (e->mx != mx || (e->db >= 0 && e->db != io->db) || (e->d >= 0 && e->d != io->d)) continue;
    if (!best || (best->db < 0 && e->db >= 0)) best = e;
  }
  l816_dispatch_count++;
  if (!best) {
    eng_trap_note("run-time dispatch: no lifted function at $%06X for M/X $%02X DB $%02X D $%04X (lift it: "
                  "tools/lift816 overrides extra_entries)", (unsigned)pc24, mx, io->db, io->d);
    return 0;
  }
  best->fn(io);
  return 1;
}
void l816_wait(uint32_t site, uint16_t s) {
  if (!l816_yield_enabled && l816_wait_kind(site) >= 3) return;
  l816_wait_site = site; l816_wait_s = s; eng_wait_frame_s(s);
}
int (*l816_poll_hook)(uint32_t site);   /* the engine's: nonzero = take the poll's branch again */
int l816_poll(uint32_t site) { l816_poll_misses++; l816_poll_last = site; return l816_poll_hook ? l816_poll_hook(site) : 0; }""")
        t.append("/* sound clock: the poll loops' hardware reads, for the engine to charge the iterations a beam-timed poll")
        t.append(" * runs in the reference (kind 1 = HVBJOY auto-read busy, 2 = HVBJOY h-blank, 0 = not beam-timed): read pc,")
        t.append(" * the branch, one iteration = loop_k + loop_r x l816_rs (empty without the clock) */")
        t.append("const L816PollInfo l816_poll_info[] = {")
        for rpc, (k, r, kind, site) in sorted(self.poll_info.items()):
            t.append("  {0x%06X, 0x%06X, %d, %d, %d}," % (rpc, site, k, r, kind))
        t.append("  {0, 0, 0, 0, 0}};")
        t.append("const int l816_poll_info_n = %d;" % len(self.poll_info))
        t.append("/* sound clock: the WRAM wait loops (a wait site's loop from its branch target: per instruction k + r x")
        t.append(" * l816_rs, the taken branch's +6 included; empty without the clock) */")
        t.append("const L816WaitInfo l816_wait_info[] = {")
        for site, ins in sorted(self.wait_info.items()):
            ks = ins + [[0, 0]] * (4 - len(ins))
            t.append("  {0x%06X, %d, {%s}, {%s}}," % (site, len(ins), ", ".join(str(x[0]) for x in ks),
                                                     ", ".join(str(x[1]) for x in ks)))
        t.append("  {0, 0, {0, 0, 0, 0}, {0, 0, 0, 0}}};")
        t.append("const int l816_wait_info_n = %d;" % len(self.wait_info))
        t.append("/* wait sites (overrides): 1 = the frame wait that ends a logic tick, 2 = a mid-logic wait for an IRQ,")
        t.append(" * 3 = a yield at the logic's end ($80:8E2B, before STZ $0E), 4 = a yield at a sound-port poll,")
        t.append(" * 5 = a yield where a tick's logic starts ($80:8E17, past the frame wait) */")
        t.append("int l816_wait_kind(uint32_t site);")
        t.append("int l816_wait_kind(uint32_t site) {")
        t.append("  switch (site & 0x7FFFFF) {")
        for site, kind in sorted(self.wait_sites.items()):
            t.append("  case 0x%06X: return %d;" % (site, 1 if kind == "frame" else 2))
        for site, kind in sorted(self.yield_sites.items()):
            t.append("  case 0x%06X: return %d; /* %s */" % (site, {"logic_end": 3, "apu_wait": 4, "tick_start": 5}.get(kind, 0), kind))
        t.append("  }")
        t.append("  return 0; }")
        open(os.path.join(outdir, "l816_prog_tab.c"), "w").write("\n".join(t) + "\n")
        return lines + len(t) + len(h)

    def recipe_list(self):
        return sorted((b, lo, hi) for b, (lo, hi) in self.recipes.items() if hi >= 0)


def wait_loops(lf):
    """short backward conditional loops (span <= 16 bytes) that store nothing: those reading a hardware register
    poll the machine (vblank, APU handshake, divide); those reading only WRAM wait for an interrupt handler to change
    a variable. Neither can run as lifted straight-line C: the engine loop or a hook must own them."""
    out = collections.Counter()
    sites = collections.defaultdict(list)
    for pc, k in lf.insn_state.items():
        pc24, m, x, db, d = k[:5]
        if (pc24 & 0xFFFF) < 0x8000 or (pc24 & 0xFFFF) > 0xFFFC:
            continue
        op, mn, mode, size, v = lf.decode(pc24, m, x)
        if mode != "rel8" or mn == "BRA":
            continue
        tgt = (pc24 & 0xFF0000) | ((pc24 + 2 + (v - 256 if v > 127 else v)) & 0xFFFF)
        if not (pc24 - 16 <= tgt <= pc24):
            continue
        a, ok, hw, store, other = tgt, True, False, False, False
        mm, xx = m, x
        while a < pc24:
            o2, mn2, mode2, size2, v2 = lf.decode(a, mm, xx)
            if mn2 in ("STA", "STX", "STY", "STZ", "INC", "DEC", "ASL", "LSR", "ROL", "ROR", "TSB", "TRB", "JSR",
                       "JSL", "MVN", "MVP", "PHA", "PHX", "PHY", "PLA", "PLX", "PLY", "INX", "INY", "DEX", "DEY"):
                if mode2 in ("acc", "imp") and mn2 in ("INX", "INY", "DEX", "DEY", "INC", "DEC", "ASL", "LSR"):
                    other = True                  # a counted loop, not a wait
                else:
                    store = True
            if mode2 in ("abs", "absl") and ((v2 & 0xFFFF) >= 0x2100 and (v2 & 0xFFFF) < 0x4400) and \
                    (mode2 == "absl" and ((v2 >> 16) & 0x7F) < 0x40 or mode2 == "abs" and db is not None and (db & 0x7F) < 0x40):
                hw = True
            a = (a & 0xFF0000) | ((a + size2) & 0xFFFF)
        if store or other:
            continue
        kind = "hardware polling loop" if hw else "WRAM wait loop (waits for an interrupt handler)"
        out[kind] += 1
        sites[kind].append("%06X" % pc24)
    return {k: {"count": c, "sites": sorted(sites[k])[:400]} for k, c in out.items()}


def load_manifest():
    return json.load(open(MANIFEST))


def cmd_lift(a):
    rom = Rom(a.rom)
    lf = Lifter(rom, load_manifest(), mutate=int(a.mutate, 16) if a.mutate else None)
    lf.stub_hooks = a.stub_hooks
    exports = []
    for e in a.entry:
        pc, mx, db = e.split(":")
        fk = (int(pc, 16), int(mx[0]), int(mx[1]), int(db, 16) if db != "dd" else None, 0)
        lf.func(fk)
        exports.append(fk)
    hdr = "/* lifted by tools/lift816/lift.py from the player's ROM: ROM-derived, never commit */"
    n = lf.emit(a.out, hdr)
    with open(a.out, "a") as f:
        f.write("\n/* exports */\n")
        f.write("const L816Export l816_exports[] = {\n")
        for fk in exports:
            f.write("  {0x%06X, %s},\n" % (fk[0], fname(fk)))
        f.write("  {0, 0}};\n")
        f.write("const L816Recipe l816_recipes[] = {\n")
        for b, lo, hi in lf.recipe_list():
            f.write("  {0x%02X, 0x%04X, 0x%04X},\n" % (b, lo, hi))
        f.write("  {0, 0, 0}};\n")
    summ = {"functions": len(lf.order), "lifted_insns": lf.lifted_insns, "unique_pcs": len(lf.unique_pcs),
            "c_lines": n, "constructs": dict(lf.stats), "hw": {"%s %s" % k: c for k, c in lf.hw.items()},
            "recipes": ["%02X:%04X-%04X" % r for r in lf.recipe_list()],
            "traps": {fname(k): dict(lf.funcs[k]["traps"]) for k in lf.order if lf.funcs[k]["traps"]},
            "pcs": sorted(lf.unique_pcs)}
    if a.json:
        json.dump(summ, open(a.json, "w"), indent=1)
    print(json.dumps({k: v for k, v in summ.items() if k != "pcs"}, indent=1))
    return 0


def cmd_census(a):
    """Phase 1 lifts every merged manifest entry with an unknown entry DB, to learn the call graph. Phase 2 lifts only
    the roots (entries no lifted code calls or contains) with an unknown DB, so every other function is specialised
    on the DB its callers really have; entries phase 2 does not reach are lifted afterwards with an unknown DB
    (orphans: reached only through paths the lifter traps on, or dead)."""
    rom = Rom(a.rom)
    man = load_manifest()
    keys = {}
    for nk, node in man["nodes"].items():
        k = node["key"]
        mk = (k["pc24"] & 0x7FFFFF, k["m"], k["x"])
        if mk not in keys:
            keys[mk] = node
    static = sum(n["instruction_count"] for n in keys.values())
    by_pc = {}
    for (pc, m, x), n_ in keys.items():
        by_pc.setdefault(pc, n_["instruction_count"])
    static_pc = sum(by_pc.values())

    def pc24(pc):
        return pc | 0x800000 if (pc >> 16) < 0x40 else pc
    lf1 = Lifter(rom, man, census=True)
    lf1.rts_const = not a.no_rts_const
    body = {}
    for (pc, m, x) in sorted(keys):
        rec = lf1.func((pc24(pc), m, x, None, 0))
    for fk in lf1.order:
        pass
    inside = set()
    for fk in lf1.order:                       # entry pcs that sit inside another function's lifted body
        code = lf1.funcs[fk]["code"] or []
        for ln in code:
            if ln.startswith("L_"):
                p = int(ln[2:8], 16) & 0x7FFFFF
                if p != fk[0] & 0x7FFFFF:
                    inside.add(p)
    roots = sorted(k for k in keys if k[0] not in lf1.called and k[0] not in inside)
    lf = Lifter(rom, man, census=True)
    lf.rts_const = not a.no_rts_const
    for (pc, m, x) in roots:
        lf.func((pc24(pc), m, x, None, 0))
    reached_pcs = set(lf.unique_pcs)
    reached_fn = len(lf.order)
    insn_reached = lf.lifted_insns
    orphans = sorted(k for k in keys if k[0] not in reached_pcs)
    for (pc, m, x) in orphans:
        lf.func((pc24(pc), m, x, None, 0))
    n = lf.emit(a.out, "/* census lift of every manifest entry: ROM-derived, never commit */") if a.out else 0
    nlle = sum(1 for n_ in keys.values() if n_["disposition"] != "aot_eligible")
    pcs_entries = set(pc for pc, m, x in keys)
    trapped = collections.Counter()
    fn_with_trap = 0
    trap_pcs = set()
    for k in lf.order:
        if lf.funcs[k]["traps"]:
            fn_with_trap += 1
            for t, c in lf.funcs[k]["traps"].items():
                trapped[t] += c
    for kind, ss in lf.sites.items():
        if kind in trapped:
            trap_pcs |= ss
    summ = {"manifest_nodes": len(man["nodes"]), "merged_entries_mx": len(keys),
            "merged_entry_pcs": len(pcs_entries), "manifest_static_insns_merged_mx": static,
            "manifest_static_insns_merged_pc": static_pc,
            "lle_only_merged": nlle, "phase1_functions_unknown_db": len(lf1.order),
            "phase1_unique_insn_pcs": len(lf1.unique_pcs),
            "roots": len(roots), "roots_list": ["%06X:M%dX%d" % (pc24(p), m, x) for p, m, x in roots],
            "functions_reached_from_roots": reached_fn, "insns_reached_from_roots": insn_reached,
            "unique_insn_pcs_reached_from_roots": len(reached_pcs),
            "orphan_entries": len(orphans), "lifted_functions": len(lf.order), "functions_with_a_trap": fn_with_trap,
            "lifted_insns_incl_specialisations": lf.lifted_insns, "unique_insn_pcs": len(lf.unique_pcs),
            "unique_insn_pcs_at_trap_sites": len(trap_pcs),
            "c_lines": n,
            "constructs_sites": {k: len(s) for k, s in sorted(lf.sites.items())},
            "constructs_count": dict(sorted(lf.stats.items())),
            "traps_by_kind": dict(trapped),
            "rts_depth_hist": {str(k): v for k, v in sorted(lf.depth_hist.items())},
            "hw_static_sites": {"%s %s" % k: len(s) for k, s in sorted(lf.hwsites.items())},
            "hooks": len(lf.hooks),
            "wait_loops": wait_loops(lf)}
    if a.json:
        json.dump(summ, open(a.json, "w"), indent=1)
    print(json.dumps({k: v for k, v in summ.items() if k != "roots_list"}, indent=1))
    return 0


BAD_START = {0x00, 0x02, 0x42, 0xDB}          # BRK, COP, WDM, STP: data, not the first instructions of a routine


def plausible_entry(lf, pc, m, x, n=6):
    """a cheap sanity filter: the first n instructions on the fall-through path decode inside the bank, none is
    BRK/COP/WDM/STP, and none is a REP/SEP-free run into an invalid branch target below $8000"""
    for _ in range(n):
        if (pc & 0xFFFF) < 0x8000:
            return False
        try:
            op, mn, mode, size, v = lf.decode(pc, m, x)
        except (ValueError, KeyError):
            return False
        if op in BAD_START:
            return False
        if mn in ("RTS", "RTL", "RTI", "JMP", "JML", "BRA", "BRL"):
            return True
        if mn == "REP":
            m, x = (0 if v & 0x20 else m), (0 if v & 0x10 else x)
        elif mn == "SEP":
            m, x = (1 if v & 0x20 else m), (1 if v & 0x10 else x)
        if (pc & 0xFFFF) + size > 0x10000:
            return False
        pc = (pc & 0xFF0000) | ((pc + size) & 0xFFFF)
    return True


def dispatch_candidates(lf):
    """program mode: a JMP (abs) / JML [abs] through a RAM vector lands where some code stored a routine address. The
    address is a constant in the code, but often not at the jump: the caller passes it in A to a setter whose entry
    stores A to the vector (LDA #r; JSR setter). So the targets of a vector V are the constants stored to V
    (LDA #imm .. STA V) and the known A of every call into a routine whose first instruction stores A to V; each is
    lifted in the jump's static state (M/X, D; DB generic), repeated until no new function appears. JML [abs] takes
    the bank from the site's own bank only (a bank byte stored apart is not followed: such sites are listed)."""
    done, lifted, rounds, per_site = set(), 0, 0, {}
    while True:
        rounds += 1
        new = 0
        setters = collections.defaultdict(set)              # vector address -> routines storing A there at entry
        for (fpc, addr, reg) in lf.entry_stores:
            if reg == "A":
                setters[addr].add(fpc)
        for (site, m, x, d, va, mode) in sorted(lf.vec_sites):
            vals = {c for (a_, c) in lf.const_stores if a_ == va}
            for fpc in setters.get(va, ()):
                vals |= {c for (callee, c) in lf.ak_calls if callee == fpc}
            per_site[site] = (va, mode, sorted(vals))
            bank = site & 0xFF0000
            for c in sorted(vals):
                key = (bank | c, m, x, None, d)
                if c < 0x8000 or key in done:
                    continue
                done.add(key)
                if not plausible_entry(lf, bank | c, m, x):
                    continue
                n0 = len(lf.order)
                lf.func(key)
                if len(lf.order) > n0:
                    new += 1
        lifted += new
        if not new or rounds >= 8:
            break
    unresolved = ["%06X (%s $%04X)" % (s_, md, va) for s_, (va, md, vals) in sorted(per_site.items()) if not vals]
    return {"vector_sites": len(per_site), "targets_tried": len(done), "lifted": lifted, "rounds": rounds,
            "sites_without_targets": unresolved}


def cmd_program(a):
    """the whole program for the engine: roots are the reset, NMI and IRQ vectors (read from the player's ROM), lifted
    with their real entry states, so DB/D propagate from the start; then every manifest entry that the roots do not
    reach (targets of computed transfers) as a DB-generic variant for run-time dispatch; plus overrides."""
    rom = Rom(a.rom)
    man = load_manifest()
    ov = json.load(open(a.overrides)) if a.overrides else {}
    KEY_DEPTH[0] = True
    lf = Lifter(rom, man)
    lf.prog = lf.csets = True
    lf.clock = not a.no_clock
    lf.wait_sites = {int(k, 16) & 0x7FFFFF: v for k, v in ov.get("wait_sites", {}).items() if not k.startswith("_")}
    lf.poll_sites = set(int(k, 16) & 0x7FFFFF for k in ov.get("poll_sites", {}) if not k.startswith("_"))
    lf.poll_desc = {int(k, 16) & 0x7FFFFF: v for k, v in ov.get("poll_sites", {}).items() if not k.startswith("_")}
    lf.yield_sites = {int(k, 16) & 0x7FFFFF: v for k, v in ov.get("yield_sites", {}).items() if not k.startswith("_")}
    if a.content_hooks:                      # engine content hooks at named instructions (none: output unchanged)
        ch = json.load(open(a.content_hooks))
        lf.content_hooks = {int(k, 16) & 0x7FFFFF: v for k, v in ch.get("hooks", {}).items() if not k.startswith("_")}
        lf.content_bases = {k: int(v, 16) for k, v in ch.get("bases", {}).items() if not k.startswith("_")}
    vec = lambda o: rom.r16(o)
    reset, nmi, irq = vec(0x00FFFC), vec(0x00FFEA), vec(0x00FFEE)
    fk_reset = (reset, 1, 1, 0x00, 0)
    fk_nmi = (nmi, 1, 1, None, 0)
    fk_irq = (irq, 1, 1, None, 0)
    for fk in (fk_reset, fk_nmi, fk_irq):
        lf.func(fk)
    reached = set(lf.unique_pcs)
    nfn_roots = len(lf.order)

    def pc24(pc):
        return pc | 0x800000 if (pc >> 16) < 0x40 else pc
    keys = set()
    for nk, node in man["nodes"].items():
        k = node["key"]
        keys.add((k["pc24"] & 0x7FFFFF, k["m"], k["x"]))
    orphans = sorted(k for k in keys if k[0] not in reached)
    for (pc, m, x) in orphans:
        lf.func((pc24(pc), m, x, None, 0))
    extra = []
    for e in ov.get("extra_entries", []):
        pc, mx, db = e.split(":")
        fk = (int(pc, 16), int(mx[0]), int(mx[1]), None if db == "dd" else int(db, 16), 0)
        lf.func(fk); extra.append(fk)
    cand = dispatch_candidates(lf) if not a.no_dispatch_candidates else {"lifted": 0}
    hdr = "/* lifted by tools/lift816/lift.py program from the player's ROM: ROM-derived, never commit */"
    n = lf.emit_program(a.out_dir, a.split, [(reset, fk_reset)], [(nmi, fk_nmi), (irq, fk_irq)], hdr)
    traps = collections.Counter()
    tsites = collections.defaultdict(set)
    for k in lf.order:
        for t, c in lf.funcs[k]["traps"].items():
            traps[t] += c
    for kind, ss in lf.sites.items():
        if kind in traps:
            tsites[kind] |= ss
    summ = {"vectors": {"reset": "%06X" % reset, "nmi": "%06X" % nmi, "irq": "%06X" % irq},
            "functions": len(lf.order), "functions_from_vectors": nfn_roots,
            "unique_pcs_from_vectors": len(reached), "orphan_entries": len(orphans), "extra_entries": len(extra),
            "lifted_insns": lf.lifted_insns, "unique_pcs": len(lf.unique_pcs), "c_lines": n,
            "constructs_sites": {k: len(v) for k, v in sorted(lf.sites.items())},
            "traps_by_kind": dict(traps),
            "trap_sites": {k: ["%06X" % x for x in sorted(v)] for k, v in tsites.items()},
            "dyn_sites": dict(lf.dyn_sites), "dispatch_candidates": cand,
            "recipes": ["%02X:%04X-%04X" % r for r in lf.recipe_list()],
            "hooks": len(lf.hooks), "wait_loops": wait_loops(lf),
            "clock": dict(lf.clock_stats, poll_loops=len(lf.poll_info), wait_loops=len(lf.wait_info)) if lf.clock
            else "off (--no-clock)"}
    if lf.content_hooks:
        missing = sorted(pc for pc in lf.content_hooks if not lf.hook_emitted[pc])
        summ["content_hooks"] = {"sites": len(lf.content_hooks), "instances": sum(lf.hook_emitted.values()),
                                 "not_lifted": ["%06X" % pc for pc in missing]}
        if missing:
            print("content hooks never lifted: %s" % " ".join("%06X" % pc for pc in missing))
            return 3
    if a.json:
        json.dump(summ, open(a.json, "w"), indent=1)
    print(json.dumps({k: v for k, v in summ.items() if k not in ("recipes", "wait_loops")}, indent=1))
    return 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("lift")
    p.add_argument("--entry", action="append", required=True, help="PC24:MX:DB e.g. 80A77A:00:81")
    p.add_argument("--out", required=True)
    p.add_argument("--json")
    p.add_argument("--mutate")
    p.add_argument("--stub-hooks", action="store_true", help="test builds: hooks the harness lacks trap")
    p.add_argument("--rom", default=os.path.join(ROOT, "original", "yyh.smc"))
    p = sub.add_parser("census")
    p.add_argument("--out")
    p.add_argument("--json")
    p.add_argument("--no-rts-const", action="store_true", help="control: trap on every RTS/RTL at a non-zero depth")
    p.add_argument("--rom", default=os.path.join(ROOT, "original", "yyh.smc"))
    p = sub.add_parser("program", help="the whole program for the engine (reset/NMI/IRQ roots), split into files")
    p.add_argument("--out-dir", required=True)
    p.add_argument("--split", type=int, default=8)
    p.add_argument("--json")
    p.add_argument("--overrides", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "overrides",
                                                         "yyh.json"))
    p.add_argument("--content-hooks", help="JSON {hooks: {PC24: note}}; the engine content module (engine/content)"
                   " is called at those instructions; absent = the original output")
    p.add_argument("--no-clock", action="store_true",
                   help="no sound-clock charges: the output before the clock")
    p.add_argument("--no-dispatch-candidates", action="store_true",
                   help="do not lift the address-taken constants at run-time dispatch sites (the old output)")
    p.add_argument("--rom", default=os.path.join(ROOT, "original", "yyh.smc"))
    a = ap.parse_args()
    if not os.path.exists(a.rom):
        print("ROM not found: %s" % a.rom); return 77
    return {"lift": cmd_lift, "census": cmd_census, "program": cmd_program}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
