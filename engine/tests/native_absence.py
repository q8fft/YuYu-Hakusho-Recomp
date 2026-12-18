#!/usr/bin/env python3
"""native_absence.py - evidence that the native exe links nothing of SNESRecomp, the recompiler the port began with.

Two checks on a built yyh tree:
  1. link inputs: the exe's link line in build.ninja names no file under third_party/ and no reference-build object;
  2. symbols: no global symbol the exe defines is one defined by the reference build's third-party objects
     (CMakeFiles/*/.../third_party/... and the snesrecomp-generated src/gen objects): runtime, interpreter, PPU, DMA,
     APU, SPC, DSP, CPU state, UI. Symbols every C program shares (main, CRT, SDL, Windows imports) are not in that set
     because they are not defined by those objects.

  native_absence.py --tree BUILD --exe NAME [--ref REFBUILD] [--nm NM] [--control]
REFBUILD: any build tree of snesrecomp (its objects under CMakeFiles/.../third_party/... and src/gen). Without it only check 1 runs
and the result is 77 (not complete), or 1 when check 1 fails.
--control plants one reference symbol into the exe's set (check 2), or without REFBUILD one third_party object into the link
line (check 1): it must fail. Exit 77 when an input is missing.
Holds no game data."""
import argparse
import os
import re
import subprocess
import sys

DEFINED = re.compile(r"^[0-9a-fA-F]+ ([TDBRC]) (\S+)$")


def symbols(nm, path):
    r = subprocess.run([nm, "--defined-only", path], capture_output=True, text=True)
    out = set()
    for line in r.stdout.splitlines():
        m = DEFINED.match(line.strip())
        if m and not m.group(2).startswith((".refptr.", ".rdata$", "__imp_")):
            out.add(m.group(2))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tree", required=True)
    ap.add_argument("--exe", default="yyh.exe")
    ap.add_argument("--ref")
    ap.add_argument("--nm", default="nm")
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    exe = os.path.join(a.tree, a.exe)
    ninja = os.path.join(a.tree, "build.ninja")
    objroot = os.path.join(a.ref, "CMakeFiles") if a.ref else None
    for p in (exe, ninja) + ((objroot,) if objroot else ()):
        if not os.path.exists(p):
            print("SKIP: missing", p)
            return 77
    fails = 0

    # 1. link inputs
    text = open(ninja, encoding="utf-8", errors="replace").read()
    m = re.search(r"^build %s: C_EXECUTABLE_LINKER__\S+ (.*?)(?:\n\S|\Z)" % re.escape(a.exe), text, re.M | re.S)
    if not m:
        print("FAIL: no link line for", a.exe)
        return 1
    inputs = m.group(1).replace("$\n", " ") + (" third_party/planted.o" if a.control and not a.ref else "")
    bad = [w for w in re.split(r"\s+", inputs) if "third_party" in w.replace("\\", "/") or
           (a.ref and os.path.normcase(a.ref).replace("\\", "/") in os.path.normcase(w).replace("\\", "/"))]
    if bad:
        fails += 1
        print("FAIL: link inputs from third_party or the reference build:", bad[:10])

    if not a.ref:
        print("%s: link inputs of %s%s; check 2 (symbols) needs --ref, a build of snesrecomp: not run" % ("FAIL" if fails else "held", a.exe, " (control: one planted)" if a.control else ""))
        return 1 if fails else 77

    # 2. symbols
    forbidden, nobj = set(), 0
    for dirpath, _, files in os.walk(objroot):
        d = dirpath.replace("\\", "/")
        if "third_party" not in d and not d.endswith("/src/gen"):
            continue
        for f in files:
            if f.endswith((".obj", ".o")):
                forbidden |= symbols(a.nm, os.path.join(dirpath, f))
                nobj += 1
    if nobj == 0:
        print("SKIP: no reference objects under", objroot)
        return 77
    mine = symbols(a.nm, exe)
    if a.control:
        mine.add(sorted(forbidden)[len(forbidden) // 2])
    both = sorted(mine & forbidden)
    if both:
        fails += 1
        print("FAIL: %d symbol(s) of the reference's third-party objects in %s: %s" % (len(both), a.exe, both[:20]))
    print("%s: %d reference objects, %d forbidden symbols, %d symbols in %s, %d shared%s" % (
        "FAIL" if fails else "PASS", nobj, len(forbidden), len(mine), a.exe, len(both),
        " (control: one planted)" if a.control else ""))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
