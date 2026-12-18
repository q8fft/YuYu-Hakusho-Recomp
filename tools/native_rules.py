"""native_rules.py - scan: the engine's own systems carry no SNES coupling.

Rules, on C/H files under engine/ (outside the folders in ALLOW: translation layers, check-only code and tests, where present):
  R1 no reference-runtime names: CpuState, g_ram, snesrecomp headers (cpu_state.h, common_rtl.h, snes/...)
  R2 no SNES register numbers $21xx / $42xx / $43xx (0x21.., 0x42.., 0x43.. as 16-bit literals)
  R3 no 24-bit ROM addresses (bank $80-$FF, offset $8000-$FFFF, as 0x literals or $BB:AAAA; 0xFFFFFF is the bound)
  python tools/native_rules.py [--root engine] [--control]     exit 0 clean, 1 findings, 77 no engine folder
--control plants one line breaking each rule into a temporary copy of a scanned file; the scan must then fail.
Holds no game data."""
import argparse
import os
import re
import shutil
import sys
import tempfile

# folders the rules do not apply to, where a tree has them: translation layers (hal, core, bind), check-only code (gate),
# tests; none of them is linked into yyh (native_absence.py)
ALLOW = ("hal", "gate", "tests", "test", "game_stub", "core", "bind")
RULES = [
    ("R1", re.compile(r"\bCpuState\b|\bg_ram\b|#\s*include\s*[<\"](?:cpu_state\.h|common_rtl\.h|snes/)")),
    ("R2", re.compile(r"\b0x(?:21|42|43)[0-9A-Fa-f]{2}\b|\$(?:21|42|43)[0-9A-Fa-f]{2}\b")),
    ("R3", re.compile(r"\b0x(?!FFFFFF\b)[89A-Fa-f][0-9A-Fa-f][89A-Fa-f][0-9A-Fa-f]{3}\b|\$[89A-Fa-f][0-9A-Fa-f]:[89A-Fa-f][0-9A-Fa-f]{3}\b")),
]
COMMENT = re.compile(r"//.*?$|/\*.*?\*/", re.S | re.M)


def scanned(root):
    for d, sub, files in os.walk(root):
        rel = os.path.relpath(d, root).replace("\\", "/")
        if any(p in ALLOW for p in rel.split("/")):
            sub[:] = []
            continue
        for f in files:
            if f.endswith((".c", ".h")):
                yield os.path.join(d, f)


def scan(root):
    out = []
    for p in scanned(root):
        text = open(p, encoding="utf-8", errors="replace").read()
        code = COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)   # comments may name registers
        for n, line in enumerate(code.splitlines(), 1):
            for rid, rx in RULES:
                if rx.search(line):
                    out.append((rid, os.path.relpath(p, root), n, line.strip()[:100]))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "engine"))
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    if not os.path.isdir(a.root):
        print("native_rules: no engine folder"); return 77
    root = a.root
    tmp = None
    if a.control:
        tmp = tempfile.mkdtemp(prefix="nr_")
        root = os.path.join(tmp, "engine")
        shutil.copytree(a.root, root)
        victim = next(iter(scanned(root)), None)
        if not victim:
            print("native_rules: nothing to plant into"); return 77
        with open(victim, "a", encoding="utf-8") as f:
            f.write("\nstatic CpuState *planted_a; static int planted_b = 0x2118; static long planted_c = 0x9F8000;\n")
    try:
        found = scan(root)
    finally:
        if tmp:
            shutil.rmtree(tmp, ignore_errors=True)
    rules = sorted({r for r, *_ in found})
    for rid, p, n, line in found:
        print("%s %s:%d  %s" % (rid, p, n, line))
    print("%s: %d findings %s" % ("FAIL" if found else "PASS", len(found), rules if found else ""))
    if a.control and rules != ["R1", "R2", "R3"]:
        print("control: the planted line did not trip every rule"); return 0
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
