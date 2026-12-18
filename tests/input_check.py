#!/usr/bin/env python3
"""input_check.py - a file of presses (--input) with a line that is not one is refused, with the number of the line.

    input_check.py [--exe EXE] [--control]     --control: good files take the place of the bad ones; each must be found

Exit 0 held, 1 not, 77 no program. Holds no game data."""
import os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GOOD = ["10 8000\n20 0000 0000\n", "# a remark\n\n10 8000 0 # and one\r\n10 0\n20 ffff FFFF", "1 0"]
BAD = [("10 8000\nx\n20 0\n", 2), ("10 8000\n20\n", 2), ("10 8000 0 7\n", 1), ("10 8000 0x\n", 1), ("10 18000\n", 1), ("# a remark\n20 8000\n10 0\n", 3),
       ("10 8000\n" + " " * 300 + "20 8000\n", 2), ("10 8000\n20 80", 0), ("10 zz", 1)]


def main():
    exe = sys.argv[sys.argv.index("--exe") + 1] if "--exe" in sys.argv else os.environ.get("YYH_EXE") or ""
    exe, rom = os.path.abspath(exe) if exe else exe, os.path.join(ROOT, "original", "yyh.smc")
    if not os.path.exists(exe) or not os.path.exists(rom): print("missing:", exe or "the program (--exe or YYH_EXE)"); return 77
    bad = 0
    with tempfile.TemporaryDirectory(prefix="yyh-input-") as tmp:
        p = os.path.join(tmp, "presses")
        for text, line in [(t, 0) for t in GOOD] + [(GOOD[0], n or 1) if "--control" in sys.argv else (t, n) for t, n in BAD]:
            with open(p, "w", newline="") as f: f.write(text)
            r = subprocess.run([exe, "--rom", rom, "--headless", "--no-audio", "--scale", "1", "--hz", "100000", "--cfg", "none", "--frames", "5", "--input", p],
                               capture_output=True, text=True, timeout=60)
            ok = r.returncode == 2 and ": line %d " % line in r.stderr if line else r.returncode == 0
            print("%s %-40r exit %d %s" % ("ok  " if ok else "FAIL", text[:38], r.returncode, r.stderr.strip().splitlines()[-1][-80:] if r.returncode else "")); bad += not ok
    if "--control" in sys.argv: print("control: %d of %d faults found" % (bad, len(BAD))); return bad != len(BAD)
    print("input: %s" % ("held" if not bad else "%d not as they should be" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
