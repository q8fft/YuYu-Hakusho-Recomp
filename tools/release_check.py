#!/usr/bin/env python3
"""release_check.py - the program that is handed over plays the whole game: the installed package itself, with its own files.

    release_check.py story  --exe EXE     the original story from its first scene to its last, chapter after chapter
    release_check.py moves  --exe EXE     every move of every fighter, to its end (--turn N: against the Nth fighter after him)
    release_check.py content --exe EXE    new things beside the original ones: 600 fighters, a move's own damage, parts, scene and
                                          rules, a transformation, the computer's rules, a chapter to its end, a new fighter in a team

    --keep                                story, moves: write what the work RAM was on the way (tests/golden/play-1.2.json); only
                                          from the unchanged 1.2. Without it the run is compared with that: every 600 ticks of the
                                          story, every fighter's moves
    --blind                               story, moves: without drawing and sound, about twice as fast; for work on the game's rules. What is
                                          handed over is judged without it, so that the drawing is run too
    --control                             story, moves: a short run with one changed byte must be found, and a program that does
                                          not answer must be given up

Every answer has a deadline: past it the program is ended and the result is UNKNOWN (exit 124), which is not a pass.
The tool presses the pads; in story battles it keeps the player's health up and the opponent's low, so that the story goes
on. Nothing else of the game is touched. Exit 0 held, 1 not, 77 no program. Prints no game data."""
import argparse, hashlib, json, os, random, shutil, subprocess, sys, tempfile, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.environ.get("YYH_ROM") or os.path.join(ROOT, "original", "yyh.smc")
B, Y, SELECT, START, UP, DOWN, LEFT, RIGHT, A, X, L, R = (0x8000 >> k for k in range(12))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from ref_classes import LEAVE  # noqa: E402
GOLDEN = os.path.join(ROOT, "tests", "golden", "play-1.2.json")
DOWN2 = 0x74                                                        # the record: the second move of a direction is ready


class Engine:
    until, late, blind = None, False, False                         # here, so that a check's own kind of engine has them too
    def __init__(self, exe, packs=None, blind=False):
        cmd = [exe, "--rom", ROM, "--serve"] + (["--packs", packs] if packs else [])
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8")
        self.ticks, self.blind = 0, blind
        threading.Thread(target=self.watch, daemon=True).start()

    def watch(self):
        while self.p.poll() is None:
            if self.until and time.monotonic() > self.until: self.late = True; self.p.kill(); return
            time.sleep(0.2)

    def __call__(self, cmd, **kw):
        wait = kw.pop("wait", 60 + kw.get("ticks", 0) / 50)            # a tick takes 1-2 ms: fifty a second is past any doubt
        self.until = time.monotonic() + wait
        if cmd == "run" and self.blind: kw["blind"] = 1
        try:
            self.p.stdin.write(json.dumps(dict(cmd=cmd, **kw)) + "\n")
            self.p.stdin.flush()
            line = self.p.stdout.readline()
        except OSError: line = ""
        self.until = None
        if not line and self.late: print("UNKNOWN: no answer to %s in %d s; the program was ended" % (cmd, wait), flush=True); raise SystemExit(124)
        if not line: raise SystemExit("FAIL the program ended: " + self.p.stderr.read()[-400:])
        a = json.loads(line)
        if cmd == "run":
            self.ticks += a["ticks"]
            if not a["ok"]: raise SystemExit("FAIL the game stopped: " + a["fault"])
        return a

    def word(self, at): b = self("read", at=0x7E0000 + at, n=2)["bytes"]; return b[0] | b[1] << 8
    def put(self, at, v): self("write", at=0x7E0000 + at, bytes=[v & 255, v >> 8])
    def press(self, p1, p2=0, hold=4, rest=10): self("run", ticks=hold + rest, pads=[[0, p1, p2], [hold, 0, 0]])
    def digest(self):
        """The work RAM but what no tick defines."""
        b = bytearray(self("read", at=0x7E0000, n=0x10000)["bytes"] + self("read", at=0x7F0000, n=0x10000)["bytes"])
        for lo, hi, _ in LEAVE: b[lo:hi + 1] = bytes(hi + 1 - lo)
        return hashlib.sha256(b).hexdigest()[:12]
    def close(self): self.p.stdin.close(); self.p.wait(20)


def held(a, what, got):
    """The run against the one of the unchanged 1.2: a list of [where, digest]. 0 ok"""
    all_ = json.load(open(GOLDEN)) if os.path.exists(GOLDEN) else {}
    if a.keep:
        with open(GOLDEN, "w", newline="\n") as f: json.dump({**all_, what: got}, f, indent=0)
        print("kept: %s, %d places" % (what, len(got))); return 0
    if what not in all_: print("missing: %s of the unchanged 1.2 in %s" % (what, GOLDEN)); return 77
    was = all_[what][:len(got)] if a.control else all_[what]
    for x, y in zip(got, was):
        if list(x) != list(y): print("FAIL %s: at %s the work RAM is not that of 1.2 (%s)" % (what, x[0], y)); return 1
    if len(got) != len(was): print("FAIL %s: %d places, 1.2 has %d" % (what, len(got), len(was))); return 1
    print("%s: the work RAM equals 1.2's at %d places" % (what, len(got)))
    return 0


def control(a):
    """One byte changed in a short run is found; a program that says nothing is given up."""
    import contextlib, io
    bad = 0
    for what, poke in (("nothing changed", False), ("one byte changed", True)):
        out = io.StringIO()
        with contextlib.redirect_stdout(out): rc = globals()[a.cmd](a, (0x7F0000 + 0xFFF0) if poke else None)
        ok = rc == (1 if poke else 0) and (not poke or "is not that of 1.2" in out.getvalue())
        print("%s  %s: %s" % ("ok   " if ok else "FAIL ", what, out.getvalue().strip().splitlines()[-1])); bad += not ok
    g = Engine(a.exe)
    g.p.stdin.close(); g.p.wait(20)
    g.p = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    threading.Thread(target=g.watch, daemon=True).start()
    t = time.time()
    try: g("state", wait=2); rc = 0
    except SystemExit as e: rc = e.code
    ok = rc == 124 and time.time() - t < 10
    print("%s  a program that does not answer: exit %s after %.1f s" % ("ok   " if ok else "FAIL ", rc, time.time() - t)); bad += not ok
    print("control: " + ("every fault found" if not bad else "%d NOT found" % bad))
    return 1 if bad else 0


def story(a, poke=None):
    g, rng = Engine(a.exe, blind=a.blind), random.Random(5)
    for wait, b in ((1000, START), (300, START), (350, A), (150, A)): g("run", ticks=wait); g.press(b)
    seen, mains, last, t0, quiet, got = [], {}, None, time.time(), 0, []
    while g.ticks < 2_000_000:
        if g.ticks >= 600 * (len(got) + 1):
            if poke and len(got) == 5: g("write", at=poke, bytes=[g("read", at=poke, n=1)["bytes"][0] ^ 1])
            got.append([g.ticks, g.digest()])
        if a.control and len(got) == 12: g.close(); return held(a, "story", got)
        s = g("state")
        main, ch = s["main"], g.word(0x12C)
        mains[main] = mains.get(main, 0) + 1
        if (main, ch) != last:
            last = (main, ch); quiet = g.ticks
            if main == 8 and ch not in seen: seen.append(ch)
            print("tick %7d main %2d sub %2d chapter %2d" % (g.ticks, main, s["sub"], ch), flush=True)
            if main == 18:                                        # the last screen
                g("run", ticks=4000)
                s = g("state")
                ok = s["main"] == 18 and len(seen) >= 15
                print("story: %s; %d battles, %d ticks, %.0f s" % ("held, to its last screen" if ok else "FAIL", len(seen), g.ticks, time.time() - t0))
                g.close()
                return held(a, "story", got) if ok else 1
        if g.ticks - quiet > 60000: print("FAIL stuck at", last, s["sub"], s["step"]); g("run", ticks=2, every=2, out=a.shot); return 1
        if main == 8:
            g.put(0x1000 + 0x1E, 24576)
            if s["sub"] == 2: g.put(0x1180 + 0x26, 0x6000)                # what a hit leaves to be taken from the health
            g.press(rng.choice((LEFT, RIGHT, DOWN)) | rng.choice((A, B, X, Y)), 0, 6, 14)
        else: g.press(A, 0, 4, 16)
    print("FAIL no end after %d ticks" % g.ticks)
    return 1


HOLD = {"forward": RIGHT, "back": LEFT, "up": UP, "down": DOWN, "down2": DOWN}


def moves(a, poke=None):
    """Every move of every fighter, from the command to the moment both stand again, against one opponent after another."""
    g, t0, state = Engine(a.exe, blind=a.blind), time.time(), os.path.join(tempfile.mkdtemp(), "s")
    g("run", ticks=120)
    done, unseen, got = 0, [], []
    for f in range(2 if a.control else 20):
        place = hashlib.sha256()
        them = (f + a.turn) % 20
        pack = {"yyh_pack": 2, "id": "preview", "name": "p", "battles": {"now": {"name": "P", "fighter": "@%d" % f, "opponent": "@%d" % them, "players": 2,
                "stage": f % 3, "power": {"fighter": 20, "opponent": 20}, "spirit": {"fighter": 20, "opponent": 20}}}}
        g("load", **{"with": json.dumps(pack)})
        if not g("start", what="preview:now")["ok"]: print("FAIL no battle", f); return 1
        g("run", ticks=1500, stop={"main": 8, "sub": 2})
        g("run", ticks=12)
        if g("state")["main"] != 8: print("FAIL the battle did not begin", f); return 1
        g("save", file=state)
        for d in HOLD:
            for k, b in enumerate((A, B, X, Y)):
                g("restore", file=state)
                answer = d == "back"
                if d == "down2": g.put(0x1000 + DOWN2, 1)
                g("run", ticks=20, pads=[[0, HOLD[d], LEFT if answer else 0]])
                if answer: g.put(0x1180 + 0x20, 0x6000); g("run", ticks=4, pads=[[0, LEFT, LEFT | A]])
                ok = False
                for _ in range(40):
                    g.put(0x1000 + 0x20, 0x6000)
                    if d == "down2": g.put(0x1000 + DOWN2, 1)
                    g("run", ticks=8, pads=[[0, HOLD[d] | b, LEFT if answer else 0], [4, HOLD[d], LEFT if answer else 0]])
                    s = g("state")
                    if s["records"][0]["move"] or s["records"][0]["state"] >= 6: ok = True; break
                n = g("run", ticks=4000, stop={"main": 8, "sub": 2})["ticks"]
                s = g("state")
                if n >= 4000 and s["main"] == 8: print("FAIL fighter %d %s.%s does not end" % (f, d, "abxy"[k])); return 1
                g("run", ticks=60)
                if poke and (f, d, b) == (1, "up", A): g("write", at=poke, bytes=[g("read", at=poke, n=1)["bytes"][0] ^ 1])
                place.update(g.digest().encode())
                done += ok
                if not ok: unseen.append("%d:%s.%s" % (f, d, "abxy"[k]))
        got.append(["fighter %d" % f, place.hexdigest()[:12]])
    print("moves: %d carried out to their end, %d not called %s; %d ticks, %.0f s" % (done, len(unseen), " ".join(unseen[:20]), g.ticks, time.time() - t0))
    g.close()
    if a.control: return held(a, "moves", got)
    if unseen: print("FAIL every move must be carried out")
    return held(a, "moves" if a.turn == 3 else "moves %d" % a.turn, got) or (1 if unseen else 0)


def below(g, out, name):
    """The picture now, from under the names down (the line above them talks), as a hash."""
    from PIL import Image
    g("run", ticks=5, every=5, out=out + name)
    d = os.path.dirname(out)
    f = [x for x in os.listdir(d) if x.startswith(os.path.basename(out) + name + "_")]
    if not f: raise SystemExit("FAIL no picture")
    im = Image.open(os.path.join(d, sorted(f)[-1])).convert("RGB")
    return hashlib.sha256(im.crop((0, im.height * 3 // 7, im.width, im.height)).tobytes()).hexdigest()


def battle(g, pack, **b):
    """The pack (a dictionary) and one battle of it, at the first moment somebody may press."""
    b = {"name": "P", "fighter": "@0", "opponent": "@3", "players": 2, "power": {"fighter": 20, "opponent": 20}, "spirit": {"fighter": 20, "opponent": 20}, **b}
    a = g("load", **{"with": json.dumps({"yyh_pack": 2, "id": "t", "name": "t", **pack, "battles": {"now": b}})})
    if a["errors"]: raise SystemExit("FAIL the pack: " + a["messages"])
    if not g("start", what="t:now")["ok"]: raise SystemExit("FAIL no battle")
    g("run", ticks=1500, stop={"main": 8, "sub": 2}); g("run", ticks=12)
    if g("state")["main"] != 8: raise SystemExit("FAIL the battle did not begin")


def strike(g, hold, button, who=0):
    """One command until it lands: what the other one lost, the steps he lost it in, the length of its own scene."""
    rec, other = 0x1000 + who * 0x180, 0x1180 - who * 0x180
    two = lambda w: [w, 0] if not who else [0, w]
    g("run", ticks=20, pads=[[0, *two(hold)]])
    was, steps, clock, move = g.word(other + 0x1E), [], 0, 0
    full = was
    for k in range(700):
        if not move:
            g.put(rec + 0x20, 0x6000)
            g("run", ticks=2, pads=[[0, *two(hold | (button if k % 4 < 2 else 0))]])
        else: g("run", ticks=2, pads=[[0, 0, 0]])
        s = g("state")
        move = move or s["records"][who]["move"]
        if s["part"] == 0: clock = max(clock, s["clock"])
        hp = s["records"][1 - who]["hp"]
        if hp < was: steps.append(was - hp); was = hp
        if move and steps and s["main"] == 8 and s["sub"] == 2: break
    return full - was, steps, clock, s


def content(a):
    g, t0, bad = Engine(a.exe), time.time(), []
    def hold(ok, what): print(("ok    " if ok else "FAIL  ") + what, flush=True); bad.extend([] if ok else [what])
    g("run", ticks=120)
    scene = {"length": 70, "background": "@0/down.b", "actors": [{"who": "self", "keys": [{"t": 0, "frame": "self/forward.a/0/0", "x": 220, "y": 110}, {"t": 70, "x": 120}]}]}
    mv = lambda **k: {"base": "@0/down.b", "name": "M", "scene": "s", **k}
    many = {"fighters": {"f%d" % n: {"base": "@%d" % (n % 17), "name": "F%d" % n, "cell": "@%d" % (n % 17), "palette": {"1": "#%02X40%02X" % (n % 256, n // 256 * 80)},
            "moves": {"down.r": "m%d" % n, "down.l": "n%d" % n}} for n in range(600)},
            "moves": {**{"m%d" % n: mv(damage="+%d" % (n % 40)) for n in range(600)}, **{"n%d" % n: mv(power="+5") for n in range(600)}}, "scenes": {"s": scene}}
    for n in (0, 255, 256, 511, 599):
        battle(g, many, fighter="f%d" % n, opponent="f%d" % (599 - n))
        who = {f["number"]: f["id"] for f in g("list")["fighters"]}
        r = g("state")["records"]
        right = who.get(r[0]["number"], "").endswith("f%d" % n) and who.get(r[1]["number"], "").endswith("f%d" % (599 - n))
        lost, _, clock, _ = strike(g, DOWN, R)
        hold(right and lost > 0 and clock >= 70, "fighter %d of 600 against %d: in the ring as himself, his move lands (%d); the strike took %d ticks" % (n + 1, 600 - n, lost, clock))
    one = lambda m, **f: {"fighters": {"n": {"base": "@0", "moves": {"down.r": "m"}, **f}}, "moves": {"m": m}, "scenes": {"s": scene}}
    loss = {}
    for k, m in (("plain", mv()), ("double", mv(damage="x2")), ("parts", mv(hits={"count": 4, "every": 8})), ("drain", mv(rules=[{"on": "hit", "do": {"hurt": 10, "who": "self"}}]))):
        battle(g, one(m), fighter="n")
        loss[k] = strike(g, DOWN, R) + (g.word(0x101E),)
    battle(g, {**one(mv()), "scenes": {"s": {**scene, "length": 140}}}, fighter="n")
    longer = strike(g, DOWN, R)[2]
    hold(abs(longer - loss["plain"][2] - 70) <= 2, "timing of its own: a scene of 70 ticks holds the strike for %d, one of 140 for %d" % (loss["plain"][2], longer))
    hold(loss["double"][0] > loss["plain"][0] * 3 // 2, "damage of its own: %d, twice as given %d" % (loss["plain"][0], loss["double"][0]))
    hold(len(loss["parts"][1]) >= 4 > len(loss["plain"][1]), "one blow lands in %d part(s), a move of four in %d" % (len(loss["plain"][1]), len(loss["parts"][1])))
    hold(loss["drain"][4] < loss["plain"][4], "a rule of the move: its user pays %d" % (loss["plain"][4] - loss["drain"][4]))
    battle(g, {**one(mv(), rules=[{"on": "hit", "do": {"transform": "@7"}}])}, fighter="n")
    before = g("state")["records"][0]["number"]; strike(g, DOWN, R); g("run", ticks=200)
    after = g("state")["records"][0]
    hold(before >= 64 and after["number"] != before, "a transformation in the battle: number %d becomes %d" % (before, after["number"]))
    used = {}
    for k, ai in (("his rule", [{"use": "down.r", "act": 100}]), ("no rule", [])):
        battle(g, one(mv(), ai=ai), fighter="@3", opponent="n", players=1)
        n = 0
        for _ in range(900):
            g("run", ticks=4); s = g("state"); n += bool(s["records"][1]["move"] and s["part"] >= 0)
            for at in (0x101E, 0x119E): g.put(at, 24576)
            for at in (0x11A2, 0x11A4): g.put(at, 20)
        used[k] = n
    hold(used["his rule"] > used["no rule"], "the computer: by a rule he is in his new move at %d of 900 looks, without it at %d" % (used["his rule"], used["no rule"]))
    story = {"chapters": {"c": {"name": "C", "fighter": "@0", "steps": [{"say": ["One."]}, {"battle": "now", "win": "two", "lose": "again"}, {"say": ["Skipped."]}, {"label": "two"},
             {"say": ["Two."]}, {"battle": "now", "win": "next", "lose": "last"}, {"label": "last"}, {"say": ["Three."]}, {"end": True}]}}}
    for name, ends in (("won", (1, 1)), ("lost, again, won, lost", (0, 1, 0))):
        g("load", **{"with": json.dumps({"yyh_pack": 2, "id": "t", "name": "t", **story, "battles": {"now": {"name": "P", "fighter": "@0", "opponent": "@3"}}})})
        g("start", what="t:c")
        fights, mode, out, said = 0, 0, False, set()
        for k in range(6000):
            s = g("state")
            if s["main"] == 8 and s["sub"] == 2 and fights < len(ends): g.put((0x1180 if ends[fights] else 0x1000) + 0x26, 0x6000)
            over = s["main"] == 8 and s["sub"] == 8       # the end of a battle stays for 48 ticks; what follows may be gone between two looks
            fights += over and not mode; mode = over
            if s["main"] in (0, 2, 4) and fights: out = True; break
            if s["main"] == 12: said.add(fights)
            g.press(0 if s["main"] == 8 else A, 0, 4, 12)
        hold(out and fights == len(ends) and fights in said, "a chapter (%s): %d battles, its last page, then the menu" % (name, fights))
    g("reset"); g("start", what="t:c"); seen = set()
    for _ in range(90): g.press(0 if g("state")["main"] == 8 else A, 0, 4, 12); seen.add(g("state")["main"])
    hold(8 in seen and 2 not in seen, "a chapter asked for while the game is starting begins")
    # the select screen looks the same from the game's own menu, from the studio's button and after a chapter's words
    g("load", **{"with": json.dumps({"yyh_pack": 2, "id": "t", "name": "t", "battles": {"now": {"name": "P", "fighter": "select", "opponent": "@3"}},
                                     "chapters": {"c": {"menu": False, "name": "C", "fighter": "select", "steps": [{"say": ["One."]}, {"battle": "now"}, {"end": True}]}}})})
    out, seen = os.path.join(tempfile.mkdtemp(prefix="yyh-release-"), "p"), {}
    def cells(name):
        for _ in range(400):
            s = g("state")
            if s["main"] == 4 and s["sub"] == 36: break
            g.press(A if s["main"] == 12 else 0, 0, 4, 12)
        g("run", ticks=300)
        seen[name] = {below(g, out, "%s%d" % (name, k)) for k in range(8)}
    g("reset")
    for wait, b in ((1000, START), (300, START), (350, UP), (60, A)): g("run", ticks=wait); g.press(b)
    cells("menu")
    g("reset"); g("run", ticks=120); g("start", what="t:now"); cells("button")
    g("start", what="t:c"); cells("chapter")
    hold(all(seen["menu"] & v for v in seen.values()), "the select screen from the menu, from the studio's button and after a chapter's words: the same picture")
    # and the versus screen after it shows the one picked against the one the battle names, not the one picked twice
    for other, n in (("@3", 6), ("t:x", None)):
        g("load", **{"with": json.dumps({"yyh_pack": 2, "id": "t", "name": "t", "fighters": {"x": {"base": "@2", "name": "X"}}, "battles": {"now": {"name": "P", "fighter": "select", "opponent": other}}})})
        n = n or next(f["number"] for f in g("list")["fighters"] if f["id"] == "t:x")
        g("reset"); g("run", ticks=120); g("start", what="t:now"); cells("pick"); g.press(RIGHT); g("run", ticks=30); g.press(A)
        for _ in range(60):
            g("run", ticks=10); s = g("state")
            if s["sub"] == 44: break
        g("run", ticks=60); two = [r["number"] for r in g("state")["records"][:2]]
        hold(s["sub"] == 44 and two == [2, n], "the versus screen after the select screen: the one picked and the battle's opponent %s" % other)
    g.close()
    shutil.rmtree(os.path.dirname(out), ignore_errors=True)
    print("%s: %.0f s" % ("content: held" if not bad else "content: %d FAILED" % len(bad), time.time() - t0))
    return 1 if bad else 0


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=("story", "moves", "content")); ap.add_argument("--exe", help="else YYH_EXE"); ap.add_argument("--turn", type=int, default=3); ap.add_argument("--keep", action="store_true"); ap.add_argument("--control", action="store_true"); ap.add_argument("--blind", action="store_true"); ap.add_argument("--shot", default=os.path.join(tempfile.gettempdir(), "yyh_stuck"))
    a = ap.parse_args()
    if a.control and a.cmd == "content": ap.error("--control is for story and moves; content has none (each of its checks says what it holds)")
    a.exe = a.exe or os.environ.get("YYH_EXE") or "the program (--exe or YYH_EXE)"
    a.exe = os.path.abspath(a.exe) if os.path.exists(a.exe) else a.exe
    if not os.path.exists(a.exe) or not os.path.exists(ROM): print("missing:", a.exe); sys.exit(77)
    sys.exit(control(a) if a.control else globals()[a.cmd](a))
