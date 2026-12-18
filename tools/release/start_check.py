#!/usr/bin/env python3
"""start_check.py - the delivered program as a player meets it: the first start, words in a shortcut, its logs and reports, a newer zip over an older folder.

    start_check.py --zip NEW.zip [--over OLD.zip]   works on copies in a folder of its own with a long name (--work DIR; it is removed at the end unless --keep)

  first start     the cartridge named by --prepare, everything made ready; yyh.cfg and the example pack stand in their places
  shortcut words  --scale 2 and the like start the game it was given; a cartridge named elsewhere makes it the tool of the development build
  logs            last.log and the four before it; a start while another one runs does not lose its own
  reports         memory, stack, abort, a long step, each in a file of game/ with its place, its pads and no folder's or user's name
  over            NEW unpacked over a played and changed copy of OLD: the player's yyh.cfg, packs, states and cartridge stay byte for byte

--control: a file of the player is changed and a report is taken away: both must be found. Exit 0 held, 1 not, 77 missing. Holds no game data."""
import argparse, getpass, glob, hashlib, os, re, shutil, subprocess, sys, tempfile, time, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ROM = os.path.join(ROOT, "original", "yyh.smc")
NAME = "YuYu-Hakusho"
bad, done = [], 0


def must(ok, what):
    global done
    done += 1
    print(("  ok    " if ok else "  WRONG ") + what, flush=True)
    if not ok: bad.append(what)


def long(p): return "\\\\?\\" + os.path.abspath(p)


def sums(top, *parts):
    out = {}
    for part in parts:
        p = os.path.join(top, part)
        for f in [p] if os.path.isfile(long(p)) else [os.path.join(d, n) for d, _, ns in os.walk(p) for n in ns]:
            out[os.path.relpath(f, top)] = hashlib.sha256(open(long(f), "rb").read()).hexdigest()
    return out


def start(home, *words, quiet=True, cwd=None, wait=120, exe=NAME + ".exe"):
    """quiet: as from the desktop, with nowhere to write to; else what it says is returned"""
    cmd = [os.path.join(home, exe), *words]
    if quiet:
        si = subprocess.STARTUPINFO(); si.dwFlags = 0
        p = subprocess.Popen(cmd, cwd=cwd or home, creationflags=subprocess.DETACHED_PROCESS, close_fds=True, startupinfo=si)
        if not wait: return p
        return p.wait(wait), ""
    r = subprocess.run(cmd, cwd=cwd or home, capture_output=True, timeout=wait)
    return r.returncode, (r.stdout + r.stderr).decode("utf-8", "replace")


def unzip(z, to):
    with zipfile.ZipFile(z) as f:
        for i in f.infolist():
            p = long(os.path.join(to, *i.filename.split("/")))
            if i.is_dir(): os.makedirs(p, exist_ok=True); continue
            os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(f.read(i))


def text(p):
    try: return open(long(p), encoding="utf-8", errors="replace").read()
    except OSError: return ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zip", required=True)
    ap.add_argument("--over")
    ap.add_argument("--work", default=tempfile.gettempdir())
    ap.add_argument("--keep", action="store_true")
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    for p in [a.zip, ROM] + ([a.over] if a.over else []):
        if not os.path.exists(p): print("missing:", p); return 77
    work = tempfile.mkdtemp(prefix="start-", dir=a.work)
    try:
        print("first start, in a folder whose name is as long as can be and not only Latin")
        home = os.path.join(work, "\u0644\u0639\u0628\u0629 a long name")
        home = os.path.join(home, "x" * (238 - len(home) - len(NAME)))     # as long as Windows lets a program's folder be; what it makes in it is longer
        os.makedirs(long(home))
        unzip(a.zip, home)
        home = os.path.join(home, NAME)
        t = time.time()
        rc, said = start(home, "--headless", "--frames", "5", quiet=False)
        must(rc == 2 and "no copy of the game" in said, "without a cartridge it says so and ends (%d)" % rc)
        rc, said = start(home, "--prepare", ROM, quiet=False, wait=600)
        must(rc == 0, "made ready in %.0f s (%d %s)" % (time.time() - t, rc, said[-200:]))
        rc, _ = start(home, "--headless", "--frames", "60", "--hz", "1000")
        log = text(os.path.join(home, "game", "last.log"))
        must(rc == 0 and "mode enhanced" in log, "it plays, and last.log says the mode (%d)" % rc)
        demo = sums(home, "packs")
        must(os.path.exists(long(os.path.join(home, "yyh.cfg"))) and len(demo) > 1, "yyh.cfg and the example pack are in their places (%d files)" % len(demo))
        print("words in a shortcut")
        rc, said = start(home, "--headless", "--frames", "30", "--hz", "1000", "--scale", "2", cwd=work, quiet=False)
        must(rc == 0 and "needs your" not in said, "with --scale 2, from another folder (%d)" % rc)
        rc, said = start(home, "--help", quiet=False)
        must(rc == 0 and "scale: a whole number" in said and "--studio" in said, "--help")
        rc, said = start(home, "--rom", ROM, "--cfg", "none", "--headless", "--frames", "30", "--hz", "1000", cwd=work, quiet=False)
        must(rc == 0, "with a cartridge named it is the tool of the development build (%d)" % rc)
        print("logs")
        for k in range(6): start(home, "--headless", "--frames", "2", "--hz", "1000", "--seed", str(k), "--key%d" % k)
        logs = [text(os.path.join(home, "game", "last%s.log" % n)) for n in ("", "-2", "-3", "-4", "-5")]
        must(all("--key%d" % (5 - i) in logs[i] for i in range(5)) and len(glob.glob(glob.escape(os.path.join(home, "game")) + "/last*.log")) == 5, "the last five, the newest first")
        p = start(home, "--headless", "--frames", "400", "--hz", "60", "--running", wait=0)
        time.sleep(2.5)
        start(home, "--headless", "--frames", "2", "--hz", "1000", "--second")
        p.wait(60)
        logs = [text(f) for f in glob.glob(glob.escape(os.path.join(home, "game")) + "/last*.log")]
        must(len([x for x in logs if "--running" in x]) == 1 and len([x for x in logs if "--second" in x]) == 1, "two programs at once, a log for each")
        print("reports")
        pads = os.path.join(work, "pads.txt")
        open(pads, "w").writelines("%d %04X\n" % (t, 16 * t) for t in range(1, 140))   # every tick its own value: which one a line means is known
        who = [getpass.getuser().lower(), "users\\", "users/", "a long name"]
        for kind, rcs, word in (("memory", (0xC0000005,), "code C0000005, writing 10"), ("early-memory", (0xC0000005,), "code C0000005, writing 10"), ("stack", (0xC00000FD,), "its stack is full"), ("early-stack", (0xC00000FD,), "its stack is full"),
                                ("abort", (3,), "abort"), ("heap", (0xC0000005,), "code C0000005"), ("early-print", (0xC0000005,), "code C0000005"), ("stop", (6,), "the game stopped"), ("early-stop", (6,), "the game stopped"),
                                ("long", (0,), "longer than 2 seconds"), ("early-long", (0,), "longer than 2 seconds")):
            old = set(glob.glob(glob.escape(os.path.join(home, "game")) + "/report-*.txt"))
            rc, _ = start(home, "--headless", "--frames", "130", "--hz", "1000", "--input", pads, "--test-fault", kind + "@120")
            new = [text(f) for f in set(glob.glob(glob.escape(os.path.join(home, "game")) + "/report-*.txt")) - old]
            if a.control and kind == "memory": new = []
            r = new[0] if new else ""
            must(rc & 0xFFFFFFFF in rcs, "%s: the program ends as Windows expects it (%X)" % (kind, rc & 0xFFFFFFFF))
            last = [x.split() for x in re.findall(r"^\d+ [0-9A-F]{4} 0000$", r, re.M)]
            must(len(new) == 1 and word in r and "tick 1" in r and "game's logic" in r and (kind in ("abort", "stop", "early-stop") or re.search(r"^  in   .+ \+ [0-9A-F]+$", r, re.M) is not None),
                 "%s: a report with the place" % kind)
            must(len(last) > 99 and all(int(t) == int(v, 16) // 16 for t, v, _ in last) and last[-1][0] == "121", "%s: the pads by the numbers --input knows them by" % kind)
            must(not any(w in r.lower() for w in who), "%s: nobody's name in it" % kind)
            time.sleep(1.1)                                       # the name is the second
        if a.over:
            print("a newer zip over an older folder")
            old = os.path.join(work, "old")
            unzip(a.over, old)
            h = os.path.join(old, NAME)
            rc, said = start(h, "--prepare", ROM, quiet=False, wait=600)
            must(rc == 0, "the old one was made ready (%d)" % rc)
            open(os.path.join(h, "yyh.cfg"), "ab").write(b"\r\nscale = 2\r\n# mine\r\n")
            demo_dir = os.path.join(h, "packs", "demo")
            j = [f for f in os.listdir(demo_dir) if f.endswith(".json")][0]
            open(os.path.join(demo_dir, j), "ab").write(b"\r\n")
            os.makedirs(os.path.join(h, "packs", "mine"))
            open(os.path.join(h, "packs", "mine", "pack.json"), "w").write('{"name": "mine"}')
            open(os.path.join(h, "packs", "packs.json"), "w").write('{}')
            open(os.path.join(h, "moment.sav"), "wb").write(b"x" * 100)
            mine = ("yyh.cfg", "packs", "moment.sav", "game/cartridge.sfc")
            before = sums(h, *mine)
            unzip(a.zip, old)
            rc, said = start(h, "--headless", "--frames", "30", "--hz", "1000", quiet=False, wait=600)
            must(rc == 0, "it starts, and makes its new pieces by itself (%d %s)" % (rc, said[-300:] if rc else ""))
            if a.control: open(os.path.join(h, "yyh.cfg"), "ab").write(b"#")
            after = sums(h, *mine)
            must(before == after, "%d files of the player are as they were: %s" % (len(before), [k for k in set(before) | set(after) if before.get(k) != after.get(k)][:5]))
            shutil.rmtree(long(os.path.join(h, "packs", "demo")))
            start(h, "--headless", "--frames", "2", "--hz", "1000")
            must(not os.path.exists(os.path.join(h, "packs", "demo")), "a pack he deleted stays deleted")
    finally:
        if not a.keep: shutil.rmtree(long(work), ignore_errors=True)
    if a.control: print("control: " + ("found, as it must be" if len(bad) >= (2 if a.over else 1) else "NOT FOUND")); return 0 if len(bad) >= (2 if a.over else 1) else 1
    print("start: " + ("%d things as they must be" % done if not bad else "%d WRONG of %d" % (len(bad), done)))
    return 1 if bad else 0


if __name__ == "__main__": sys.exit(main())
