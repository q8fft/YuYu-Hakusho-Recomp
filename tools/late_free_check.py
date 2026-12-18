#!/usr/bin/env python3
"""late_free_check.py - a picture the game gives up is freed only when no list on its way to the screen holds it any more.

    late_free_check.py --exe GUARDED [--packs DIR,DIR] [--frames 6000] [--control]

GUARDED is a program built with cmake -DYYH_GUARD=ON: there image_free_now and fine.c's frees ask every holder (scene.c pictures_hold,
vid.c vid_holds) and stop the program on a yes; at its end it prints how many clears of the screen a given-up picture was still held
("given up pictures were held at most N clears after"): the measured need beside the 3 the engine waits (image.c, fine.c).
The route: tests/content/fuzz_run1.inp (pad presses of a fuzz run, seed 145497504) with the packs, in fast and original pace.
Holds: the program runs through in both paces. --control: YYH_LATE_TEST=0 frees at once, so each pace must stop
("a picture is freed while a list still holds it"): the check fails, as a control must.
Exit 0 held, 1 not, 77 no program, ROM or route, or not a guard build. About 1 minute. Holds no game data."""
import argparse, os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.environ.get("YYH_ROM") or os.path.join(ROOT, "original", "yyh.smc")
ROUTE = os.path.join(ROOT, "tests", "content", "fuzz_run1.inp")
SAID = "given up pictures were held at most"


def play(exe, packs, frames, pace, control):
    env = dict(os.environ)
    env.pop("YYH_LATE_TEST", None)
    if control: env["YYH_LATE_TEST"] = "0"
    cmd = [exe, "--rom", ROM, "--cfg", "none", "--headless", "--no-audio", "--scale", "1", "--hz", "100000", "--frames", str(frames), "--input", ROUTE,
           "--seed", "145497504", "--pace", pace, "--sprite_limit", "no", "--packs", packs]
    try: r = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=1200, env=env)
    except subprocess.TimeoutExpired: return "timeout", "no end within 1200 s: unknown"
    said = [l for l in r.stderr.splitlines() if SAID in l or "freed while" in l]
    return r.returncode & 0xFFFFFFFF, (said or r.stderr.strip().splitlines()[-1:] or [""])[0]


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--exe", required=True, type=os.path.abspath)
    p.add_argument("--packs", default=os.path.join(ROOT, "engine", "content", "packs"), help="pack folders, comma between")
    p.add_argument("--frames", type=int, default=6000)
    p.add_argument("--control", action="store_true")
    a = p.parse_args()
    for f, what in ((a.exe, "the program"), (ROM, "the ROM (YYH_ROM)"), (ROUTE, "the route")):
        if not os.path.isfile(f): print("MISSING", what, f); return 77
    bad = 0
    for packs in a.packs.split(","):
        for pace in ("fast", "original"):
            rc, said = play(a.exe, packs, a.frames, pace, a.control)
            if rc == 0 and SAID not in said: print("MISSING the guard: %s says nothing of what it freed (built without -DYYH_GUARD=ON?)" % a.exe); return 77
            ok = rc == 0
            bad += not ok
            print("%-4s %s, %s pace: %s %s" % ("ok" if ok else "FAIL", os.path.basename(packs.rstrip("/\\")), pace, "ran through" if ok else "exit %s" % (rc if isinstance(rc, str) else "0x%08X" % rc), said))
    print("%s%s" % ("held" if not bad else "FAIL: %d runs stopped" % bad, " (the control: freed at once, every run must stop)" if a.control else ""))
    return 1 if bad else 0


if __name__ == "__main__": sys.exit(main())
