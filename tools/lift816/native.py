#!/usr/bin/env python3
"""native.py - writes the game's logic as plain C for the engine.

    native.py build --out-dir DIR [--split N] [--rom FILE]

It reads the player's ROM, explores the program as lift.py does (the same routines, states and jump tables), builds
the form of native_ir.py (registers, flags and the stack become local variables, hardware becomes calls of the engine
by meaning), removes what nothing reads, and writes C with if / else / do / switch where the shape allows it.
The output is ROM-derived: it stays outside git (in the build folder). This file holds no ROM bytes."""
import argparse
import collections
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lift as LF  # noqa: E402
import native_ir as IR  # noqa: E402
from lift import ROOT, KEY_DEPTH, Lifter, Rom, load_manifest  # noqa: E402
from native_ir import (C0, C1, CMPNEG, DBG, FAULT, TW, Native, Opt, atoms, bits, c, effects, half, neg, order_vars, r,  # noqa: E402
                       rvars, targets)

HERE = os.path.dirname(os.path.abspath(__file__))

# ---- C text ------------------------------------------------------------------------------------------------------------
CV = {"A": "a", "AL": "a", "AH": "a", "X": "x", "Y": "y", "D": "base", "DB": "bank", "c": "c", "z": "z", "n": "n",
      "v": "v", "mx": "mode", "mpya": "factor", "dvd": "dividend", "prod": "product", "quot": "quotient", "h": "h"}
CT = {"DB": "u8", "c": "u8", "z": "u8", "n": "u8", "v": "u8", "mx": "u8", "mpya": "u8", "h": "int"}
PREC = {"*": 12, "/": 12, "%": 12, "+": 11, "-": 11, "<<": 10, ">>": 10, "<": 9, "<=": 9, ">": 9, ">=": 9, "==": 8,
        "!=": 8, "&": 7, "^": 6, "|": 5, "&&": 4, "||": 3}
BOOL = ("==", "!=", "<", ">=", ">", "<=", "&&", "||")
# the engine's names for the numbers of picture settings and for how a transfer slot moves (engine/video)
CONTRACT = 2                             # what the engine has to make of the output: engine/game/game_rt.h GAME_CONTRACT says when it changes
SETTING = re.findall(r"SET_\w+", open(os.path.join(ROOT, "engine", "video", "vid_codes.h")).read().split("VID_CODE[0x34]")[1])
UNIT = ("UNIT_ONE", "UNIT_PAIR", "UNIT_ONE_TWICE", "UNIT_PAIR_TWICE", "UNIT_FOUR", "UNIT_PAIR", "UNIT_ONE_TWICE", "UNIT_PAIR_TWICE")


def feed_of(v):
    if v >= len(SETTING): raise SystemExit("a transfer slot feeds $%02X: no engine name (engine/video/vid_codes.h)" % v)
    return SETTING[v]


def unit_of(v):
    how = [n for b, n in ((0x08, "SLOT_FILL"), (0x10, "SLOT_BACKWARD"), (0x40, "SLOT_INDIRECT")) if v & b]
    return "%s, %s" % (UNIT[v & 7], " | ".join(how) or "SLOT_COPY")


def cvar(v):
    if v in CV: return CV[v]
    k, n = v[0], v[1:]
    if k == "T": return "t" + n
    if k == "W": return "saved" + n.replace("m", "_")
    if k == "B": return "keep" + n.replace("m", "_")
    return "flag_" + n.replace("m", "_")                    # a saved flag: F<flag><depth>


def ctype(v):
    if v in CT: return CT[v]
    if v in CV: return "u16"
    if v[0] == "T": return "u8" if TW.get(v, 32) <= 8 else "u16" if TW.get(v, 32) <= 16 else "u32"
    return {"W": "u16", "B": "u8", "F": "u8"}[v[0]]


def num(n): return str(n) if n < 10 else "0x%X" % n


def load_tables():
    """engine/content/tables.def: address -> (name, offset in the row) of the per-fighter tables"""
    t_ = {}
    for m in re.finditer(r"^TAB\((\w+),\s*0x([0-9A-F]{6}),\s*(\d+),", open(os.path.join(ROOT, "engine", "content", "tables.def")).read(), re.M):
        for i in range(int(m[3])): t_.setdefault(int(m[2], 16) + i, (m[1], i))
        t_[int(m[2], 16)] = (m[1], 0)
    return t_


class Emit:
    def __init__(self, nat, opt, names):
        self.nat, self.opt, self.names = nat, opt, names
        self.fnames = {}
        self.tables, self.tables_used = load_tables(), collections.Counter()

    def table(self, a):
        """a read in one of the per-fighter tables: the index and the table's present place, or None"""
        idx = None
        if a[0] == "o" and a[1] == "+":
            k, i = a[3], a[2]
            if k[0] != "c": k, i = i, k
            if k[0] == "c": base, idx = k[1], i
            elif k[0] == "o" and k[1] == "|" and k[3][0] == "c" and k[2] == ("o", "<<", ("r", "DB"), ("c", 16)):
                base, idx = 0x810000 | k[3][1], i             # the data bank is the table's own
        elif a[0] == "o" and a[1] == "|" and a[3][0] == "c" and a[2][0] == "t" and a[2][1] == 16 and \
                a[2][2][0] == "o" and a[2][2][1] == "+" and a[2][2][3][0] == "c":
            base, idx = a[3][1] | a[2][2][3][1], a[2][2][2]
        if idx is None or base not in self.tables: return None
        nm, off = self.tables[base]
        self.tables_used[nm] += 1
        return "%s + game_table[TAB_%s]%s" % (self.e(idx, 11), nm, " + %d" % off if off else "")

    # ---- expressions
    def mem(self, kind, w, a):
        if kind == "ram":
            if a[0] == "c":
                nm = self.names["ram"].get((a[1], w))
                if nm: return nm
            return "%s(%s)" % ({1: "B", 2: "W", 3: "P"}[w], self.e(a))
        if kind == "rom": return "data%d(%s)" % (8 * w, self.e(a))
        if kind == "move": return "move%d(%s)" % (8 * w, self.e(a))
        if kind in ("kind", "cell"):
            return "fighter_%s(%s)" % (kind, self.mem("ram" if a[0] == "c" and a[1] < 0x20000 else "any", w, a))
        tb = self.table(a)
        if tb: return "mem%d(%s)" % (8 * w, tb)
        if a[0] == "o" and a[1] == "+" and a[3][0] == "c" and w < 3:
            base, idx = a[3][1], a[2]
            lo = base & 0xFFFF
            if 0x1000 <= lo < 0x1180 and (base >> 16 & 0x7F) < 0x40 and bits(idx) <= 16:     # a fighter's record
                nm = self.names["rec"].get((lo - 0x1000, w), num(lo - 0x1000))
                return "REC%d(%s, %s)" % (8 * w, self.e(idx), nm)
        return "mem%d(%s)" % (8 * w, self.e(a))

    def cond(self, e, p=0):
        """e as a truth value"""
        if e[0] == "o" and e[1] in ("==", "!=") and e[3] == C0 and not self.signed(e):
            return self.cond(e[2], p) if e[1] == "!=" else "!" + self.cond(e[2], 14)
        if e[0] == "!" and not self.signed(e[1]): return "!" + self.cond(e[1], 14)
        if e[0] == "o" and e[1] in ("&&", "||"):
            q = PREC[e[1]]
            s = "%s %s %s" % (self.cond(e[2], q), e[1], self.cond(e[3], q + 1))
            return "(" + s + ")" if p > q or (p and p != q) else s
        return self.e(e, p)

    def e(self, e, p=0):
        k = e[0]
        if k == "c": return num(e[1])
        if k == "r":
            v = e[1]
            if v == "AL": return "(u8)a"
            if v == "AH": return "(a >> 8)" if p else "a >> 8"
            return cvar(v)
        if k == "m": return self.mem(e[1], e[2], e[3])
        if k == "t": return "(u%d)%s" % (e[1] if e[1] in (8, 16) else 32, self.e(e[2], 14)) if e[1] in (8, 16) else \
            "(%s & 0x%X)" % (self.e(e[2], 7), (1 << e[1]) - 1)
        if k == "!":
            if self.signed(e[1]): return self.par("%s >= 0" % self.sig(e[1]), 9, p)
            return "!" + self.cond(e[1], 14)
        if k == "e": return "%s(%s)" % (e[1], ", ".join(self.e(x) for x in e[2]))
        op, a, b = e[1:]
        if self.signed(e): return self.par("%s < 0" % self.sig(e), 9, p)
        if op in ("&&", "||"): return self.cond(e, p)
        q = PREC[op]
        s = "%s %s %s" % (self.e(a, q), op, self.e(b, q + 1))
        if op == "-" and not self.u32(a) and not self.u32(b): s = "(u32)" + s     # differences wrap as unsigned
        mixed = p and p != q and (op in ("&", "|", "^", "<<", ">>") or p in (5, 6, 7, 8, 10))
        return "(" + s + ")" if p > q or mixed else s

    def u32(self, e):
        """the C expression already has an unsigned 32-bit type"""
        k = e[0]
        if k == "o": return e[1] not in BOOL and (e[1] == "-" or self.u32(e[2]) or (e[1] not in ("<<", ">>") and self.u32(e[3])))
        if k == "r": return ctype(e[1]) == "u32"
        if k == "m": return e[2] == 3
        return False

    @staticmethod
    def par(s, q, p): return "(" + s + ")" if p else s

    @staticmethod
    def signed(e): return e[0] == "o" and e[1] == ">>" and e[3] in (("c", 7), ("c", 15)) and bits(e[2]) <= e[3][1] + 1

    def sig(self, e):
        x = e[2][2] if e[2][0] == "t" else e[2]
        if x == ("r", "AL"): return "(s8)a"
        return "(s%d)%s" % (e[3][1] + 1, self.e(x, 14))

    # ---- statements
    def put(self, lhs, me, e, w, out, shr=True):
        """lhs = e, as ++ / -- / op= when e starts from lhs itself"""
        if e[0] == "t" and e[1] == w: e = e[2]
        if e[0] == "o" and e[2] == me and e[1] in ("+", "-", "&", "|", "^", "<<", ">>", "*") and not self.signed(e) \
                and (shr or e[1] != ">>"):
            if e[1] in "+-" and e[3] == C1: out.append("%s%s;" % (lhs, e[1] * 2))
            else: out.append("%s %s= %s;" % (lhs, e[1], self.e(e[3])))
        else: out.append("%s = %s;" % (lhs, self.e(e)))

    def get_a(self, v, txt, live):
        """the half of A a callee gives back, joined to the half the caller still holds"""
        if v == "AL" and "AH" in live: return "a = (a & 0xFF00) | (u8)%s;" % txt
        if v == "AH" and "AL" in live: return "a = (u8)a | (%s & 0xFF00);" % txt
        return "%s = %s;" % (cvar(v), txt)

    def stmt(self, s, out):
        k = s[0]
        E_ = self.e
        if k == "set":
            v, e = s[1], s[2]
            if v == "AL" and len(s) > 3 and s[3]: out.append("a = (a & 0xFF00) | %s;" % E_(e, 5)); return
            w = {"u8": 8, "u16": 16, "u32": 32}.get(ctype(v), 32)
            self.put(cvar(v), ("r", v), e, w if BITSOF(v) == w else 0, out, v != "AL")
        elif k == "st":
            w, a, e = s[2], s[3], s[4]
            lhs = self.mem(s[1], w, a)
            if s[1] == "ram": self.put(lhs, ("m", "ram", w, a), e, 8 * w, out)
            else:
                if e[0] == "t" and e[1] == 8 * w: e = e[2]
                if lhs.startswith("REC"): out.append("SET_%s, %s);" % (lhs[:-1], E_(e)))
                else: out.append("set%d(%s, %s);" % (8 * w, E_(a), E_(e)))
        elif k == "ccall":
            q, ins, outs, live = s[1:]
            args = [E_(x) for _, x in ins]
            ret, post = None, []
            for i, v in enumerate(outs):
                used = any(x in live for x in atoms([v]))
                if i == 0: ret = v if used else None
                else: args.append("&" + cvar(v) if used else "0")
            txt = "%s(%s)" % (self.fname(q), ", ".join(args))
            out.append(self.get_a(ret, txt, live) if ret else txt + ";")
        elif k == "cdyn":
            tg, ins, outs, mx, db, d, live = s[1:]
            out.append("{ GameRegs q = {%s};" % (", ".join(".%s = %s" % (cvar(v), E_(x)) for v, x in ins) or "0"))
            t_ = "  game_run(%s, 0x%02X, %s, %s, &q);" % (E_(tg), mx, "-1" if db is None else "0x%02X" % db,
                                                         "-1" if d is None else "0x%04X" % d)
            t_ += "".join(" " + self.get_a(v, "q." + cvar(v), live) for v in outs if any(x in live for x in atoms([v])))
            out.append(t_ + " }")
        elif k == "clk":
            if max(s[1]) > 255: raise SystemExit("a step of %d clocks" % max(s[1]))
            if len(s[1]) > 1: out.append("CLOCK(%d, %s);" % (sum(n & ~1 for n in s[1]), ", ".join(str(n) for n in s[1])))
            elif s[1][0]: out.append("game_clock += %d;" % s[1][0])
        elif k == "rt": out.append("game_clock += %s;" % E_(s[1]))
        elif k == "eng":
            if s[1].startswith(("vid_", "slot_")): out.append("at_beam();")
            out.append(self.engine(s))
        elif k == "wait": out.append("game_wait(%s, %d);" % ("WAIT_FRAME" if s[1] == "frame" else "WAIT_BAND", s[2]))
        elif k == "blk":
            out.append("block_move(0x%02X, 0x%02X, %d, %d, %d, &a, &x, &y);" % (s[1], s[2], s[3], int(s[4]), s[5]))
        elif k == "chook":
            role, _, ea, _, _, ins = s[1:]
            out.append("{ clock_aside(1); GameRegs q = {%s};" % ", ".join(".%s = %s" % (cvar(v), E_(x)) for v, x in ins))
            out.append("  h = %s(%s, &q); clock_aside(0); %s }" % (
                role if role.startswith("do_") else "on_" + role, E_(ea), " ".join("%s = q.%s;" % (cvar(v), cvar(v)) for v, _ in ins)))
        else: raise ValueError(s)

    def engine(self, s):
        name, args = s[1], [x[2] if x[0] == "t" and x[1] in (8, 16) else x for x in s[2]]
        tx = [self.e(x) for x in args]
        if name in ("slot_target", "slot_mode", "slot_port"):
            n_, v = args
            if v[0] != "c":
                return "%s(%s);" % ({"slot_target": "slot_code", "slot_mode": "slot_unit_code", "slot_port": "slot_feed_code"}[name],
                                    ", ".join(tx))
            if name == "slot_target": return "slot_setup(%s, %s, %s);" % (tx[0], feed_of(v[1] >> 8), unit_of(v[1] & 0xFF))
            if name == "slot_mode": return "slot_unit(%s, %s);" % (tx[0], unit_of(v[1]))
            return "slot_feed(%s, %s);" % (tx[0], feed_of(v[1]))
        return "%s(%s);" % (name, ", ".join(tx))

    # ---- names
    def set_names(self, order):
        by = collections.defaultdict(list)
        for fk in order: by[fk[0] & 0x7FFFFF].append(fk)
        taken = set()
        for pc, fks in by.items():
            base = self.names["fn"].get(pc) or "f_%06X" % fks[0][0]
            for fk in fks:
                s = base
                if fk != fks[0]:
                    s += "_%d%d" % (fk[1], fk[2]) + ("" if fk[3] is None else "_%02X" % fk[3]) + \
                        ("" if fk[4] == 0 else "_d" + ("" if fk[4] is None else "%X" % fk[4]))
                    if fk[0] != fks[0][0] or s in taken: s += "_at%02X" % (fk[0] >> 16)
                    while s in taken: s += "x"
                taken.add(s)
                self.fnames[fk] = s

    def fname(self, fk): return self.fnames[fk]

    def sig_of(self, fk):
        ins, outs = order_vars(self.opt.livein[fk]), order_vars(self.opt.demand[fk])
        a = ["%s %s" % (ctype(v), cvar(v)) for v in ins]
        a += ["%s *out_%s" % (ctype(v), cvar(v)) for v in outs[1:]]
        return "%s %s(%s)" % (ctype(outs[0]) if outs else "void", self.fname(fk), ", ".join(a) or "void")

    # ---- shape
    def body(self, fk):
        blocks, entry = self.nat.fn[fk]
        outs = order_vars(self.opt.demand[fk])
        order, seen = [], {entry}
        stack = [(entry, iter(self.succ_order(blocks[entry][1])))]
        while stack:
            k, it = stack[-1]
            for x in it:
                if x not in seen:
                    seen.add(x); stack.append((x, iter(self.succ_order(blocks[x][1])))); break
            else:
                order.append(k); stack.pop()
        order.reverse()
        N = []
        fault = lambda code, pc: ("X", "game_fault(%d, 0x%06X);" % (FAULT[code], pc))
        for i, k in enumerate(order):
            L, term = blocks[k]
            N.append(("L", k))
            txt = []
            for s in L: self.stmt(s, txt)
            N += [("s", x) for x in txt]
            nx = order[i + 1] if i + 1 < len(order) else None
            if term[0] == "go": N.append(("G", term[1]))
            elif term[0] == "br":
                if term[2] == nx: N.append(("IG", neg(term[1]), term[3])); N.append(("G", term[2]))
                else: N.append(("IG", term[1], term[2])); N.append(("G", term[3]))
            elif term[0] == "ret":
                for v in outs[1:]: N.append(("s", "if (out_%s) *out_%s = %s;" % (cvar(v), cvar(v), cvar(v))))
                N.append(("X", "return%s;" % (" " + cvar(outs[0]) if outs else "")))
            elif term[0] == "fault": N.append(fault(term[1], term[2]))
            else:
                d = term[3]
                cs = collections.OrderedDict()
                for v, x in term[2]: cs.setdefault(x, []).append(v)
                N.append(("sw", term[1], [(sorted(set(vs)), [("G", x)]) for x, vs in cs.items()],
                          [("G", d[1])] if d[0] == "k" else [fault(d[1], d[2])]))
        return shape(N)

    @staticmethod
    def succ_order(term):
        if term[0] == "br": return [term[2], term[3]]
        return targets(term)[::-1]

    def function(self, fk):
        tree = self.body(fk)
        lines = []
        self.labels = {}
        self.render(tree, 1, lines)
        text = "\n".join(lines)
        ins = order_vars(self.opt.livein[fk])
        used = set()
        for L, term in self.nat.fn[fk][0].values():
            for s in L + [term]:
                for v in self.opt.uvars(s) | self.opt.cdefs(s): used.add("A" if v in ("AL", "AH") else v)
        used |= set(order_vars(self.opt.demand[fk]))
        decl = collections.defaultdict(list)
        for v in sorted(used, key=lambda q: (len(q), q)):
            if v in ins: continue
            nm = cvar(v)
            if re.search(r"\b%s\b" % nm, text): decl[ctype(v)].append(nm + " = 0")
        d = []
        for ty, vs in sorted(decl.items()):
            for i in range(0, len(vs), 10): d.append("  %s %s;" % (ty, ", ".join(vs[i:i + 10])))
        return [self.sig_of(fk) + " {"] + d + lines + ["}", ""]

    def lab(self, k):
        if k not in self.labels:
            s = "L%04X" % (k[0] & 0xFFFF) if k[0] != "syn" else "S%d" % k[1]
            if s in self.labels.values(): s += "_%d" % len(self.labels)
            self.labels[k] = s
        return self.labels[k]

    def render(self, N, d, out):
        I = "  " * d
        for i, x in enumerate(N):
            k = x[0]
            if k in "sX": out.append(I + x[1])
            elif k == "L":
                last = all(q[0] == "L" for q in N[i + 1:])
                out.append("  " * (d - 1) + self.lab(x[1]) + ":" + (";" if last else ""))
            elif k == "G": out.append(I + "goto %s;" % self.lab(x[1]))
            elif k in ("break", "continue"): out.append(I + k + ";")
            elif k == "IG": out.append(I + "if (%s) goto %s;" % (self.cond(x[1]), self.lab(x[2])))
            elif k == "if":
                q = []
                self.render(x[2], d + 1, q)
                if not x[3] and len(x[2]) == 1 and len(q) == 1 and x[2][0][0] in ("s", "X", "G", "break", "continue") and len(q[0]) < 90:
                    out.append(I + "if (%s) %s" % (self.cond(x[1]), q[0].strip())); continue
                out.append(I + "if (%s) {" % self.cond(x[1])); out.extend(q)
                y = x[3]
                while len(y) == 1 and y[0][0] == "if":
                    out.append(I + "} else if (%s) {" % self.cond(y[0][1])); self.render(y[0][2], d + 1, out); y = y[0][3]
                if y: out.append(I + "} else {"); self.render(y, d + 1, out)
                out.append(I + "}")
            elif k == "do":
                out.append(I + ("for (;;) {" if x[2] is None else "do {"))
                self.render(x[1], d + 1, out)
                out.append(I + "}" if x[2] is None else I + "} while (%s);" % self.cond(x[2]))
            elif k == "sw":
                out.append(I + "switch (%s) {" % self.e(x[1]))
                for vs, b in x[2]: self.arm(I + " ".join("case %s:" % num(v) for v in vs), b, d, out)
                self.arm(I + "default:", x[3], d, out)
                out.append(I + "}")

    def arm(self, head, b, d, out):
        q = []
        self.render(b, d + 1, q)
        if len(q) == 1: out.append(head + " " + q[0].strip())
        else: out.append(head + " {"); out.extend(q); out.append("  " * d + "}")


def BITSOF(v):
    if v in IR.BITS: return IR.BITS[v]
    return TW.get(v, 32) if v[0] == "T" else {"W": 16, "B": 8, "F": 1}[v[0]]


# ---- gotos into shape ------------------------------------------------------------------------------------------------------
def refs(N, cnt):
    for x in N:
        k = x[0]
        if k == "G": cnt[x[1]] += 1
        elif k == "IG": cnt[x[2]] += 1
        elif k == "if": refs(x[2], cnt); refs(x[3], cnt)
        elif k == "do": refs(x[1], cnt)
        elif k == "sw":
            for _, b in x[2]: refs(b, cnt)
            refs(x[3], cnt)
    return cnt


def labels_in(N, out):
    for x in N:
        k = x[0]
        if k == "L": out.add(x[1])
        elif k == "if": labels_in(x[2], out); labels_in(x[3], out)
        elif k == "do": labels_in(x[1], out)
        elif k == "sw":
            for _, b in x[2]: labels_in(b, out)
            labels_in(x[3], out)
    return out


def ends(N): return bool(N) and (N[-1][0] in ("G", "X", "break", "continue") or
                                 (N[-1][0] == "do" and N[-1][2] is None and not has_break(N[-1][1])) or
                                 (N[-1][0] == "if" and bool(N[-1][3]) and ends(N[-1][2]) and ends(N[-1][3])) or
                                 (N[-1][0] == "sw" and all(ends(b) for _, b in N[-1][2]) and ends(N[-1][3])))


def has_break(N): return any(x[0] in ("break", "continue") or (x[0] == "if" and (has_break(x[2]) or has_break(x[3]))) for x in N)


def breaks(N, after, total):
    out = []
    for x in N:
        if x[0] == "G" and x[1] in after: total[x[1]] -= 1; out.append(("break",))
        elif x[0] == "IG" and x[2] in after: total[x[2]] -= 1; out.append(("if", x[1], [("break",)], []))
        elif x[0] == "if": out.append(("if", x[1], breaks(x[2], after, total), breaks(x[3], after, total)))
        else: out.append(x)
    return out


def continues(N, head, total):
    out = []
    for x in N:
        if x[0] == "G" and x[1] == head: total[head] -= 1; out.append(("continue",))
        elif x[0] == "IG" and x[2] == head: total[head] -= 1; out.append(("if", x[1], [("continue",)], []))
        elif x[0] == "if": out.append(("if", x[1], continues(x[2], head, total), continues(x[3], head, total)))
        else: out.append(x)
    return out


def short_exits(N):
    """a jump to a place that only leaves (a few plain statements, then return) becomes that exit itself"""
    small = {}
    for i, x in enumerate(N):
        if x[0] != "L": continue
        j = i + 1
        while j < len(N) and N[j][0] == "L": j += 1
        q = j
        while q < len(N) and N[q][0] == "s" and q - j < 4: q += 1
        if q < len(N) and N[q][0] == "X": small[x[1]] = N[j:q + 1]
    out = []
    for x in N:
        if x[0] == "G" and x[1] in small: out += small[x[1]]
        elif x[0] == "IG" and x[2] in small: out.append(("if", x[1], list(small[x[2]]), []))
        elif x[0] == "sw":
            f = lambda b: list(small[b[0][1]]) if len(b) == 1 and b[0][0] == "G" and b[0][1] in small else b
            out.append(("sw", x[1], [(vs, f(b)) for vs, b in x[2]], f(x[3])))
        else: out.append(x)
    return out


def shape(N):
    """gotos and labels of one routine into if / else / do-while / switch arms where a region has one entry"""
    N = short_exits(N)
    total = refs(N, collections.Counter())

    def closed(R):
        ls = labels_in(R, set())
        if not ls: return True
        c_ = refs(R, collections.Counter())
        return all(total[x] == c_[x] for x in ls)

    def drop(R):
        for k, n_ in refs(R, collections.Counter()).items(): total[k] -= n_

    def clean(N):
        out = []
        for x in N:
            if x[0] == "L" and not total[x[1]]: continue
            if x[0] != "L" and ends(out): drop([x]); continue          # never reached
            out.append(x)
        return out
    guard = 0
    while guard < 6000:
        guard += 1
        N = clean(N)
        ch = False
        i = 0
        while i < len(N):                                             # a jump to the next place
            x = N[i]
            if x[0] in ("G", "IG"):
                tg = x[1] if x[0] == "G" else x[2]
                j = i + 1
                while j < len(N) and N[j][0] == "L":
                    if N[j][1] == tg: total[tg] -= 1; del N[i]; ch = True; break
                    j += 1
                else: i += 1
                continue
            i += 1
        if ch: continue
        at = {x[1]: i for i, x in enumerate(N) if x[0] == "L"}
        cand = []
        for i, x in enumerate(N):
            if x[0] == "IG":
                j = at.get(x[2], -1)
                if j > i: cand.append((j - i, i, j, "if"))
                elif j >= 0: cand.append((i - j, j, i, "do"))
            elif x[0] == "if" and not x[3] and x[2] and x[2][-1][0] == "G":
                j = at.get(x[2][-1][1], -1)
                if j > i: cand.append((j - i, i, j, "else"))
                elif j >= 0: cand.append((i - j, j, i, "while"))
            elif x[0] == "G":
                j = at.get(x[1], -1)
                if 0 <= j < i: cand.append((i - j, j, i, "for"))
        for _, i, j, kind in sorted(cand):
            loop = kind in ("do", "for", "while")
            if not closed(N[i:j + 1] if loop and total[N[i][1]] > 1 else N[i + 1:j + (kind == "while")]): continue
            ch = True
            if kind == "if":
                body = N[i + 1:j]
                total[N[i][2]] -= 1
                if body: N[i:j] = [("if", neg(N[i][1]), body, [])]
                else: del N[i]
            elif kind == "else":
                total[N[i][2][-1][1]] -= 1
                th, el = N[i][2][:-1], N[i + 1:j]
                if th: N[i:j] = [("if", N[i][1], th, el)]
                elif el: N[i:j] = [("if", neg(N[i][1]), el, [])]
                else: del N[i]
            else:
                head = N[i][1]
                total[head] -= 1
                after, q = set(), j + 1
                while q < len(N) and N[q][0] == "L": after.add(N[q][1]); q += 1
                body = N[i + 1:j]
                if kind == "while": body = body + [("if", neg(N[j][1]), [("break",)], [])] + N[j][2][:-1]
                body = breaks(body, after, total)
                if total[head]:
                    if kind != "do": body = continues(body, head, total)
                    if total[head]: body = [("L", head)] + body
                N[i:j + 1] = [("do", body, N[j][1] if kind == "do" else None)]
            break
        if ch: continue
        for i, x in enumerate(N):                                     # switch arms: a region behind a label used once
            if x[0] != "sw": continue
            for b in [b for _, b in x[2]] + [x[3]]:
                if len(b) != 1 or b[0][0] != "G" or total[b[0][1]] != 1: continue
                j = at.get(b[0][1], -1)
                if j <= i or not ends(N[:j]): continue
                q = j + 1
                while q < len(N) and N[q][0] != "L": q += 1
                R = N[j + 1:q]
                if not ends(R) or len(R) > 60 or has_break(R): continue
                total[b[0][1]] -= 1
                b[:] = R
                del N[j:q]
                ch = True
                break
            if ch: break
        if not ch: break
    return N


# ---- program ---------------------------------------------------------------------------------------------------------------
class Explorer(Lifter):
    """lift.py's exploration, recording which routines a jump through data may reach"""
    def __init__(self, *a):
        super().__init__(*a)
        self.prog = self.csets = True
        self.byaddr = set()

    def peek_table(self, bank, v, ns, start=0):
        lim = 0x10000
        for i in range(128):
            at = (v + 2 * i) & 0xFFFF
            if at >= lim or at < 0x8000 or at == 0xFFFF: break
            e = self.rom.r16(bank | at)
            if e == 0: continue
            if e < 0x8000: break
            if e > v: lim = min(lim, e)
            if i >= start and (((bank | e) & 0x7FFFFF) in self.entries or at < lim):
                fk = (bank | e, ns.m, ns.x, ns.db, ns.d)
                self.byaddr.add(fk)
                self.func(fk)


def explore(rom, overrides, hooks):
    """vectors, the manifest's entries they do not reach, the targets of jumps through data"""
    man = load_manifest()
    ov = json.load(open(overrides))
    KEY_DEPTH[0] = True
    lf = Explorer(rom, man)
    eng = json.load(open(os.path.join(HERE, "overrides", "engine.json")))
    not_entries = set(int(k, 16) & 0x7FFFFF for k in eng.get("not_entries", []))
    clean = lambda d: {int(k, 16) & 0x7FFFFF: v for k, v in d.items() if not k.startswith("_")}
    lf.wait_sites = clean(ov.get("wait_sites", {}))
    lf.poll_sites = set(clean(ov.get("poll_sites", {})))
    lf.yield_sites = clean(ov.get("yield_sites", {}))
    reset, nmi, irq = rom.r16(0xFFFC), rom.r16(0xFFEA), rom.r16(0xFFEE)
    roots = {"boot": (reset, 1, 1, 0, 0), "frame": (nmi, 1, 1, None, 0), "band": (irq, 1, 1, None, 0)}
    for fk in roots.values(): lf.func(fk)
    # the main loop as its own start: a saved state goes on from here (engine/game)
    for nm, e in eng.get("starts", {}).items():
        pc, mx, db = e.split(":")
        roots[nm] = (int(pc, 16), int(mx[0]), int(mx[1]), int(db, 16), 0)
        lf.func(roots[nm])
    reached = set(lf.unique_pcs)
    keys = set((n["key"]["pc24"] & 0x7FFFFF, n["key"]["m"], n["key"]["x"]) for n in man["nodes"].values())
    up = lambda pc: pc | 0x800000 if (pc >> 16) < 0x40 else pc
    for (pc, m, x) in sorted(k for k in keys if k[0] not in reached):
        fk = (up(pc), m, x, None, 0); lf.func(fk); lf.byaddr.add(fk)
    ch = json.load(open(hooks))
    for e in ov.get("extra_entries", []) + ch.get("entries", []):
        pc, mx, db = e.split(":")
        fk = (int(pc, 16), int(mx[0]), int(mx[1]), None if db == "dd" else int(db, 16), 0)
        lf.func(fk); lf.byaddr.add(fk)
    n0 = set(lf.funcs)
    LF.dispatch_candidates(lf)
    lf.byaddr |= set(lf.funcs) - n0
    # a routine whose address the code stores, passes or pushes as a constant, or a jump table names
    consts = set(a_ for _, a_ in lf.const_stores) | set(a_ for _, a_ in lf.ak_calls) | set(w + 1 for w in lf.pushed)
    consts |= set(tg & 0xFFFF for s in lf.dispatch.values() for tg in s)
    lf.byaddr |= set(fk for fk in lf.funcs if (fk[0] & 0xFFFF) in consts)
    lf.byaddr = set(fk for fk in lf.byaddr if (fk[0] & 0x7FFFFF) not in not_entries)
    lf.content_hooks = clean(ch.get("hooks", {}))
    lf.content_bases = {k: int(v, 16) for k, v in ch.get("bases", {}).items() if not k.startswith("_")}
    return lf, roots


def load_names(path):
    nm = {"ram": {}, "rec": {}, "fn": {}}
    if os.path.exists(path):
        j = json.load(open(path))
        for sec in ("ram", "rec"):
            for k, v in j.get(sec, {}).items():
                if k.startswith("_"): continue
                a, w = k.split(":"); nm[sec][(int(a, 16), int(w))] = v
        for k, v in j.get("fn", {}).items():
            if not k.startswith("_"): nm["fn"][int(k, 16) & 0x7FFFFF] = v
    return nm


PAIR = {"vid_scroll_x_part": "vid_scroll_x", "vid_scroll_y_part": "vid_scroll_y", "vid_plane_part": "vid_plane",
        "vid_color_part": "vid_color"}


def fold_pairs(blocks):
    """two halves of one value given one after the other become one call"""
    for k, (L, term) in blocks.items():
        out, pend = [], {}
        for s in L:
            if s[0] == "eng" and s[1] in PAIR:
                key = (s[1], str(s[2][:-1]))
                if key in pend:
                    i = pend.pop(key)
                    lo, hi = out[i][2][-1], s[2][-1]
                    rv = rvars(lo, set())
                    if all(q[0] == "set" and not (Opt.cdefs(q) & rv) for q in out[i + 1:]):
                        del out[i]
                        s = ["eng", PAIR[s[1]], s[2][:-1] + [join(lo, hi)]]
                else: pend = {key: len(out)}
            elif s[0] != "set": pend = {}
            out.append(s)
        blocks[k] = (out, term)


def join(lo, hi):
    if lo[0] == "m" and hi[0] == "m" and lo[1] == hi[1] and lo[3][0] == "c" and hi[3] == ("c", lo[3][1] + 1):
        return ("m", lo[1], 2, lo[3])
    if lo[0] == "c" and hi[0] == "c": return c(lo[1] | hi[1] << 8)
    x = lo[2] if lo[0] == "t" else lo
    if hi == ("o", ">>", x, ("c", 8)) and bits(x) <= 16: return x
    if lo == ("r", "AL") and hi == ("r", "AH"): return r("A")
    return IR.o("|", IR.o("<<", hi, c(8)), lo)


def cmd_build(a):
    t0 = time.time()
    say = lambda s: print("%s; %.0f s" % (s, time.time() - t0), flush=True)
    rom = Rom(a.rom)
    lf, roots = explore(rom, a.overrides, a.content_hooks)
    say("explored: %d routines, %d instructions (%d addresses), %d reachable by address" % (
        len(lf.order), lf.lifted_insns, len(lf.unique_pcs), len(lf.byaddr)))
    eng = json.load(open(a.engine))
    over = {int(k, 16) & 0x7FFFFF: v for k, v in eng.get("routines", {}).items() if not k.startswith("_")}
    nat = Native(lf, over, [int(k, 16) & 0x7FFFFF for k in eng.get("setting_lists", [])])
    nat.trace = a.trace
    for fk in lf.order:
        o_ = over.get(fk[0] & 0x7FFFFF)
        nat.song = bool(o_ and o_.get("song"))
        nat.build(fk)
        if not o_: continue
        ex = lf.funcs[fk]["exit"]
        L = [["eng", o_["name"], [c(fk[3]) if v == "DB" and fk[3] is not None else r(v) for v in o_["in"]]]]
        if ex and ex not in ("multi", "pending"):
            if ex[2] is not None: L.append(["set", "DB", c(ex[2])])
            if ex[3] is not None: L.append(["set", "D", c(ex[3])])
        b, e = nat.fn[fk]                                     # where the original's time counts, its own steps
        top, own = nat.synkey(), nat.synkey()
        if nat.song:
            first, e = e, nat.synkey()
            b[e] = ([["set", "Y", ("e", o_["song"], tuple(L[0][2]))]], ["go", first])
        b.update({top: ([], ["br", ("e", "clock_runs", ()), e, own]), own: (L, ["ret"])})
        nat.fn[fk] = (b, top)
    missing = set(lf.content_hooks) - nat.hooked
    if missing: print("content hooks never placed: %s" % " ".join("%06X" % x for x in sorted(missing))); return 3
    dyn = set(fk for fk in lf.byaddr if fk in nat.fn)
    opt = Opt(nat, dyn)
    opt.calc_mod()
    for fk in nat.fn:
        b, e = opt.simplify(*nat.fn[fk]); opt.local_const(b)
        nat.fn[fk] = opt.simplify(b, e); opt.join_clocks(nat.fn[fk][0])
    say("form built")
    for rnd in range(4):
        visits = opt.interproc()
        gone = sum(opt.dce(fk) for fk in nat.fn)
        for fk in nat.fn:
            b, e = nat.fn[fk]
            opt.local_const(b); nat.fn[fk] = opt.simplify(b, e)
        say("round %d: %d visits, %d dead values removed" % (rnd, visits, gone))
        if not gone: break
    opt.interproc()
    for fk in nat.fn: opt.concrete(fk)
    for fk in nat.fn:
        opt.forward(fk)
        nat.fn[fk] = opt.simplify(*nat.fn[fk])
        fold_pairs(nat.fn[fk][0])
        opt.join_clocks(nat.fn[fk][0])
    # further routines a jump through data could name at no cost: what they read and give back is already carried
    more = set(fk for fk in nat.fn if fk not in dyn and opt.livein[fk] <= opt.dynin and
               (opt.dyndem & opt.mod[fk]) <= opt.demand[fk])
    live, stack = set(), list(roots.values()) + sorted(dyn, key=str)
    while stack:
        fk = stack.pop()
        if fk in live: continue
        live.add(fk)
        for L, term in nat.fn[fk][0].values(): stack += [s[1] for s in L if s[0] == "ccall"]
    order = [fk for fk in lf.order if fk in live]
    em = Emit(nat, opt, load_names(a.names))
    em.set_names(order)
    say("values placed; %d routines (%d by address, %d more at no cost; carried in: %s; out: %s)" % (
        len(order), len(dyn), len(more & live), " ".join(sorted(opt.dynin)), " ".join(sorted(opt.dyndem))))
    n = write(a, nat, opt, em, order, roots, (dyn | more) & live)
    say("%d lines, %d gotos" % n)
    gone = set(nm for nm, _ in em.tables.values()) - set(em.tables_used)
    if gone - {"VARIANT_BASE"}: print("tables never read: %s" % " ".join(sorted(gone)))
    for k, v in sorted(nat.hwsites.items()): print("  note: %s (%d)" % (k, v))
    if DBG.get("missing"): print("missing states:", len(DBG["missing"]), DBG["missing"][:3])
    return 0


def write(a, nat, opt, em, order, roots, dyn):
    os.makedirs(a.out_dir, exist_ok=True)
    for f in os.listdir(a.out_dir):
        if f.startswith("game_") and f.endswith((".c", ".h")): os.remove(os.path.join(a.out_dir, f))
    save = lambda f, ls: open(os.path.join(a.out_dir, f), "w", newline="\n").write("\n".join(ls) + "\n")
    hdr = "/* the game's logic, made by tools/lift816/native.py from the player's ROM: ROM-derived, never commit */"
    save("game_code.h", [hdr, "#ifndef GAME_CODE_H", "#define GAME_CODE_H", "#define GAME_CODE_FOR %d" % CONTRACT, '#include "game_rt.h"',
                         "#if GAME_CONTRACT + 0 != GAME_CODE_FOR", "#error this logic was made for another engine", "#endif", ""] +
         [em.sig_of(fk) + ";" for fk in order] + ["#endif"])
    bodies = [em.function(fk) for fk in order]
    total = sum(len(b) for b in bodies)
    files, cur, n = [], [], 0
    for b in bodies:
        cur += b; n += len(b)
        if n >= total / a.split * (len(files) + 1) and len(files) < a.split - 1: files.append(cur); cur = []
    files.append(cur)
    for i, b in enumerate(files): save("game_code_%02d.c" % i, [hdr, '#include "game_code.h"', ""] + b)
    t_, rows = [hdr, '#include "game_code.h"', "", "/* routines the game's data names by address */"], []
    key = lambda q: (q[0] & 0x7FFFFF, q[1], q[2], -1 if q[3] is None else q[3], -1 if q[4] is None else q[4])
    for fk in sorted(dyn, key=key):
        ins, outs = order_vars(opt.livein[fk]), order_vars(opt.demand[fk])
        call = "%s(%s)" % (em.fname(fk), ", ".join(["q->" + cvar(v) for v in ins] + ["&q->" + cvar(v) for v in outs[1:]]))
        ex = nat.lf.funcs[fk]["exit"]
        body = call + ";"
        if outs:
            h_ = half(outs[0], opt.demand[fk])[1]
            body = {"AL": "q->a = (q->a & 0xFF00) | (u8)%s;", "AH": "q->a = (u8)q->a | (%s & 0xFF00);"}.get(
                h_, "q->%s = %%s;" % cvar(outs[0])) % call
        t_.append("static void run_%s(GameRegs *q) { %s }" % (em.fname(fk), body))
        if ex in ("multi", None, "pending"): emx, edb, ed = (0xFF if ex == "multi" else 0xFE), -1, -1
        else: emx, edb, ed = ex[0] << 5 | ex[1] << 4, -1 if ex[2] is None else ex[2], -1 if ex[3] is None else ex[3]
        rows.append("  {0x%06X, 0x%02X, %d, %d, 0x%02X, %d, %d, run_%s}," % (
            key(fk)[0], fk[1] << 5 | fk[2] << 4, key(fk)[3], key(fk)[4], emx, edb, ed, em.fname(fk)))
    t_ += ["static const GameRoutine ROUTINES[] = {"] + rows + ["};", ""]
    for nm, fk in roots.items():
        ins, outs = order_vars(opt.livein[fk]), order_vars(opt.demand[fk])
        t_.append("static void game_%s(void) { %s(%s); }" % (nm, em.fname(fk), ", ".join("0" for _ in ins + outs[1:])))
    t_.append("const u32 game_contract = %d;" % CONTRACT)
    t_.append("const GameLogic game_logic = {ROUTINES, %d, %s};" % (len(rows), ", ".join("game_" + nm for nm in ("boot", "resume", "frame", "band"))))
    save("game_tab.c", t_)
    return total, sum(ln.count("goto ") for b in bodies for ln in b)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=("build",))
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--split", type=int, default=8)
    ap.add_argument("--trace", action="store_true", help="for a comparison of times: each step calls clock_trace(address), which the build must bring")
    ap.add_argument("--rom", default=os.path.join(ROOT, "original", "yyh.smc"))
    ap.add_argument("--overrides", default=os.path.join(HERE, "overrides", "yyh.json"))
    ap.add_argument("--content-hooks", default=os.path.join(HERE, "overrides", "content.json"))
    ap.add_argument("--engine", default=os.path.join(HERE, "overrides", "engine.json"))
    ap.add_argument("--names", default=os.path.join(HERE, "overrides", "names.json"))
    a = ap.parse_args()
    if not os.path.exists(a.rom): print("ROM not found: %s" % a.rom); return 77
    return cmd_build(a)


if __name__ == "__main__":
    sys.exit(main())
