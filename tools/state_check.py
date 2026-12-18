#!/usr/bin/env python3
"""state_check.py - saved states (engine/game/game_state.c), through the program's own tool interface.

    state_check.py same --exe EXE                a state goes on exactly as the game did that wrote it, in the same run and in a new one: memory,
                                                 picture, sound, and at the end every section of the state written then
    state_check.py old  --exe EXE --from EXE12   a state of 1.2 goes on here as it does there
    state_check.py bad  --exe EXE                damaged files: each is refused with a sentence and the game goes on as if nobody had tried

--control: a planted difference must be found; same: a sound that goes on over the load, and each section emptied in turn, with the file's sum
right, so that only the going on can tell. Exit 0 held, 1 not, 77 an instrument is missing. Holds no game data; states stay in a temporary folder."""
import argparse, hashlib, json, os, random, shutil, struct, subprocess, sys, tempfile, threading

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from release_check import Engine, ROM, battle  # noqa: E402

PADS = [(0x0100 if k % 3 else 0x0200) | (0x8000 >> (k % 2) if k % 5 == 0 else 0) for k in range(400)]


PACKS = os.path.join(ROOT, "engine", "content", "packs")


class Guarded(Engine):
    """An engine that is ended when one answer takes too long: a hang is found, not waited for. What it says is read all the time:
    a program waits when nobody does and 4 KB stand there."""
    words = []                                                 # options for every engine here: --pace original
    def __init__(self, exe):
        self.p = subprocess.Popen([os.path.abspath(exe), "--rom", ROM, "--serve", "--packs", PACKS, *self.words], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8",
                                  errors="surrogateescape")             # an answer that is not UTF-8 is a fault found, not the check's end
        self.ticks = 0
        pipe, said = self.p.stderr, []
        t = threading.Thread(target=lambda: said.extend(pipe), daemon=True)
        t.start()
        class Said:
            def read(_): t.join(10); return "".join(said)
        self.p.stderr = Said()

    def __call__(self, cmd, **kw):
        if cmd == "load": kw.setdefault("packs", PACKS)        # it means none without
        t = threading.Timer(60, self.p.kill)
        t.start()
        try: r = super().__call__(cmd, **kw)
        finally: t.cancel()
        if any(0xDC80 <= ord(c) <= 0xDCFF for c in json.dumps(r, ensure_ascii=False)): raise SystemExit("FAIL an answer to %s that is not UTF-8: %r" % (cmd, r))
        return r


def memory(g):
    b = b"".join(bytes(g("read", at=0x7E0000 + a, n=0x10000)["bytes"]) for a in (0, 0x10000))
    return hashlib.sha256(b).hexdigest()


def go(g, d, ticks=400, parts=False):
    """Plays on with fixed pads: the memory at four places on the way, the last picture; parts: the sound too, and what a state written at the end holds."""
    out = []
    for part in range(4):
        n = ticks // 4
        pads = [[t, PADS[(part * n + t) // 4 % len(PADS)], PADS[(part * n + t) // 7 % len(PADS)]] for t in range(0, n, 4)]
        g("run", ticks=n, pads=pads, every=n, out=os.path.join(d, "go"), **({"sound": os.path.join(d, "go.wav")} if parts else {}))
        out.append(("memory %d" % part, memory(g)))
        if parts: out.append(("sound %d" % part, hashlib.sha256(open(os.path.join(d, "go.wav"), "rb").read()).hexdigest()))
    out.append(("picture", hashlib.sha256(open(os.path.join(d, "go_last.png"), "rb").read()).hexdigest()))
    if parts:
        assert g("save", file=os.path.join(d, "end"))["ok"]
        b = open(os.path.join(d, "end"), "rb").read()
        out += [(s.decode(), hashlib.sha256(b[at + 16:at + 16 + n]).hexdigest()) for s, at, n in sections(b) if s != b"SND "]          # it is heard above; what it holds may name places in this run's memory
    return out


PACK = {"fighter": "demo:dark_yusuke", "song": "demo:rooftop_theme"}         # a fighter and a song of a pack: content and its sound have something to keep


def fight(g):
    battle(g, {}, **PACK)
    s = g("state")
    if s["records"][0]["number"] < 20 or not s["song"] or not s["music"]: raise SystemExit("FAIL the pack's fighter or song is not in the battle: %s" % s)


def scenes(g):
    """Places to save at: the first screens, the menu, a battle, the middle of a move."""
    g("run", ticks=500); yield "opening"
    g("run", ticks=600); g.press(0x1000); g("run", ticks=200); yield "menu"
    fight(g); yield "battle"
    g.put(0x1020, 0x6000); g("run", ticks=40, pads=[[0, 0x0100, 0], [20, 0x0180, 0]]); yield "move"


def another(exe, name, ticks):
    """A new run as many ticks old: how a tick's sound is cut (798 or 799 samples) hangs on their number, not on the state. With the pack the state belongs to."""
    e = Guarded(exe)
    if name in ("battle", "move"): fight(e)
    e("run", ticks=ticks - 60 - e.ticks)
    e("play", song="@5")                                           # and full of noise when the state is loaded: another song, an attack, a pack's sound of 2.2 seconds
    if name in ("battle", "move"): e.put(0x1020, 0x6000)
    e("run", ticks=45, pads=[[0, 0x0100, 0], [10, 0x0180, 0x0080]])
    noise(e)
    e("run", ticks=15)
    return e


def noise(e): e("sound", pack="demo", value="spirit_drain.wav")


def cmd_same(a, d):
    g, bad, n = Guarded(a.exe), [], 0
    for name in scenes(g):
        f, at = os.path.join(d, name), g.ticks
        assert g("save", file=f)["ok"]
        was = go(g, d, parts=True)
        if a.control:
            b = open(f, "rb").read()
            for s, o, size in [("nothing", 0, 0), ("a sound goes on over the load", 0, 0)] + (sections(b) if name == "battle" else []):
                open(os.path.join(d, "h"), "wb").write(summed(b[:o + 16] + bytes(size) + b[o + 16 + size:]) if size else b)
                e = another(a.exe, name, at)
                r = e("restore", file=os.path.join(d, "h"))
                if s[0:1] == "a": noise(e)
                try: t = go(e, d, parts=True) if r["ok"] else None
                except SystemExit: t = ["the game stopped"]
                e.p.kill()
                print("%s: %s: %s" % (name, s if not size else s.decode() + " emptied", "goes on as it did" if t == was else "noticed" if t else "refused: " + r["error"]))
                if s == b"TIME" and "original" not in Guarded.words: print("        (the original's time is used only with --pace original: its control runs there)"); continue
                if (t == was) != (s == "nothing"): bad.append(s)
            g("restore", file=f)
            continue
        fresh = another(a.exe, name, at)
        for who, e in (("the same run", g), ("a new run", fresh)):
            r = e("restore", file=f)
            if not r["ok"]: bad.append("%s, %s: refused: %s" % (name, who, r.get("error"))); continue
            differs = [x[0] for x, y in zip(was, go(e, d, parts=True)) if x != y and not (e is g and x[0].startswith("sound"))]    # the same run is 400 ticks older: its samples are cut elsewhere; a new run loads in the middle of noise
            if differs: bad.append("%s, %s: it goes on differently: %s" % (name, who, differs))
            n += 1
        fresh.close()
        g("restore", file=f)
    g.close()
    if a.control: return [] if bad else ["every one"], ""
    return bad, "%d times the state went on as the game did" % n


def cmd_old(a, d):
    if not getattr(a, "from") or not os.path.exists(getattr(a, "from")): print("no program of 1.2 (--from)"); sys.exit(77)
    g, new, bad, n = Guarded(getattr(a, "from")), Guarded(a.exe), [], 0
    for name in scenes(g):
        f = os.path.join(d, name)
        assert g("save", file=f)["ok"]
        was = go(g, d)
        if name in ("battle", "move"): fight(new)
        if a.control: was[0] = ()
        r = new("restore", file=f)
        if not r["ok"]: bad.append("%s: refused: %s" % (name, r.get("error")))
        elif go(new, d) != was: bad.append("%s: it goes on differently" % name)
        n += 1
        g("restore", file=f)
    return bad, "%d states of 1.2 went on as they did there" % n


HEAD, SUM = 36, 28


def summed(b):
    """The file with its right sum: what somebody makes on purpose, so that the checks behind the sum are tried too."""
    b, h = bytearray(b), 0xCBF29CE484222325
    rest = bytes(b[HEAD:]) + bytes(-(len(b) - HEAD) % 8)
    for w in (*struct.unpack_from("<QQI", b, 8), *struct.unpack("<%dQ" % (len(rest) // 8), rest)):
        h = (h ^ w) * 0x100000001B3 & (1 << 64) - 1
        h ^= h >> 32
    struct.pack_into("<Q", b, SUM, h)
    return bytes(b)


def sections(b):
    out, at = [], HEAD
    for _ in range(struct.unpack_from("<I", b, 12)[0]):
        n = struct.unpack_from("<Q", b, at + 8)[0]
        out.append((bytes(b[at:at + 4]), at, n)); at += 16 + n
    return out


def damaged(b):
    """(what was done to it, the bytes). Everything here must be refused. Where it can be, the sum is right."""
    def put(at, fmt, v): c = bytearray(b); struct.pack_into(fmt, c, at, v); return summed(c)
    yield "another sum", b[:SUM] + bytes(8) + b[HEAD:]
    for at in (9, 17, 25, HEAD + 16 + 70000, len(b) - 1): yield "one bit at %d" % at, b[:at] + bytes([b[at] ^ 1]) + b[at + 1:]
    yield "nothing in it", b""
    yield "another file", b"PK\3\4" + bytes(5000)
    for n in (7, 8, 20, 27, 28, 35, 36, 48, 52, len(b) // 3, len(b) - 1): yield "cut at %d" % n, b[:n]
    yield "5,000 bytes behind its end", b + bytes(5000)
    yield "a later header", put(8, "<I", 2)
    yield "more sections than there are", put(12, "<I", 99)
    yield "no sections", put(12, "<I", 0)
    for name, at, n in sections(b):
        s = name.decode()
        yield s + " unknown", put(at, "4s", b"XXXX")
        yield s + " of a later version", put(at + 4, "<I", 1000)
        for v in (0, n - 1, n + 1, 1 << 40, (1 << 64) - 1): yield "%s says %d bytes" % (s, v), put(at + 8, "<Q", v)
        yield s + " left out", summed(b[:12] + struct.pack("<I", len(sections(b)) - 1) + b[16:at] + b[at + 16 + n:])
        yield s + " twice", summed(b[:12] + struct.pack("<I", len(sections(b)) + 1) + b[16:at] + b[at:at + 16 + n] + b[at:])
    at = {n: a + 16 for n, a, _ in sections(b)}
    yield "a line of the frame that is none", put(at[b"FRAM"] + 14, "<H", 0x7000)
    size = {n: k for n, _, k in sections(b)}.get(b"TIME", 0)
    if size and b[at[b"TIME"] + 60]:                           # made with pace = original: times that cannot be, or that the sound does not share
        t = at[b"TIME"]
        clock, band_at, band_from, sound_m, sound_s, frame = struct.unpack_from("<6Q", b, t)
        def times(**k):
            v = dict(clock=clock, band_at=band_at, band_from=band_from, sound_m=sound_m, sound_s=sound_s, frame=frame); v.update(k)
            c = bytearray(b); struct.pack_into("<6Q", c, t, *(x % (1 << 64) for x in v.values())); return summed(c)
        def later(n):                                          # all of the clock n frames on, n a multiple of 351: 1364 x 262 clocks a frame, 1364 of each 1404 the program's
            m = n * 1364 * 262
            return dict(clock=clock + m // 1404 * 1364, sound_m=sound_m + m, frame=frame + n, sound_s=sound_s + n * 17088)
        yield "the sound ten minutes behind", times(sound_s=sound_s + 600 * 1024000)
        yield "the sound one cycle behind", times(sound_s=sound_s + 1)
        yield "the sound 2^60 cycles behind", times(sound_s=1 << 60)
        yield "the last frame's begin at 0", times(sound_m=0)
        yield "a frame number of another time", times(frame=frame + (1 << 31))
        yield "2^31 frames on, the sound not", times(**later(351 << 23))
        yield "a frame from 2^40 on", times(**later(351 << 32))
        yield "a clock whose time goes round", times(clock=clock + (1 << 64) * 341 // 351)


def cmd_bad(a, d):
    g, bad, n = Guarded(a.exe), [], 0
    *_, _last = scenes(g)
    f, h = os.path.join(d, "s"), os.path.join(d, "h")
    g("save", file=f)
    b, was = open(f, "rb").read(), go(g, d, 40)
    if b[:8] != b"YYHST03\0": return ["the program writes %r" % b[:8]], ""
    for what, c in damaged(b):
        g("restore", file=f)
        open(h, "wb").write(b if a.control else c)
        r = g("restore", file=h)
        n += 1
        if r["ok"]: bad.append("%s: accepted" % what)
        elif not r.get("error"): bad.append("%s: refused without a word" % what)
        elif go(g, d, 40) != was: bad.append("%s: refused, but the game was changed" % what)
    parts = [s for s in sections(b) if s[2]]
    rng, taken, endless = random.Random(3), 0, 0
    for k in range(a.fuzz):                                    # any byte of each section in turn: the memory alone is most of the file
        c = bytearray(b)
        name, at, size = parts[k % len(parts)]
        for _ in range(rng.choice((1, 1, 8, 200))): c[at + 16 + rng.randrange(size)] = rng.choice((rng.randrange(256), 255, 0))
        if bytes(c) == b: continue
        open(h, "wb").write(c)                                 # damage: its sum gives it away
        if g("restore", file=h)["ok"]: bad.append("random damage %d (%s): accepted" % (k, name.decode()))
        open(h, "wb").write(summed(c))                         # made on purpose: taken or refused, but nothing may crash
        try:
            if g("restore", file=h)["ok"]:
                taken += 1
                g.p.stdin.write('{"cmd":"run","ticks":30}\n'); g.p.stdin.flush()
                t = threading.Timer(20, g.p.kill); t.start(); line = g.p.stdout.readline(); t.cancel()   # a fault of the game's logic is an answer too
                if not line: raise SystemExit
            if not g("restore", file=f)["ok"]: raise SystemExit
        except SystemExit:
            g.p.kill()
            said = g.p.stderr.read()                           # its report among it
            if name == b"RAM " and "takes longer than 2 seconds" in said and "has crashed" not in said: endless += 1   # the original logic on a memory that never was
            else: bad.append("made on purpose %d (%s) ended or hung the program: %s" % (k, name.decode(), said[-1500:]))
            if a.keep: shutil.copy(h, os.path.join(a.keep, "bad%d.sav" % k))
            g = Guarded(a.exe); fight(g); g("restore", file=f)
    return bad, ("%d damaged files refused, the game untouched; %d with random damage refused; the same with a right sum, as somebody could make them: no crash, %d of them taken, "
                 "and on %d the game's logic ran without end (reported)" % (n, a.fuzz, taken, endless))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=("same", "old", "bad"))
    ap.add_argument("--exe")
    ap.add_argument("--from")
    ap.add_argument("--pace", choices=("fast", "original"))
    ap.add_argument("--keep", help="bad: the files that ended the program are put here (they hold the game's memory: outside git)")
    ap.add_argument("--fuzz", type=int, default=100)
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    a.exe = a.exe or os.environ.get("YYH_EXE") or "the program (--exe or YYH_EXE)"
    a.exe = os.path.abspath(a.exe) if os.path.exists(a.exe) else a.exe
    for p in (a.exe, ROM):
        if not os.path.exists(p): print("missing:", p); return 77
    a.exe = os.path.abspath(a.exe)
    if getattr(a, "from"): setattr(a, "from", os.path.abspath(getattr(a, "from")))
    if a.pace: Guarded.words = ["--pace", a.pace]
    if a.control: a.fuzz = 0
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d: bad, good = globals()["cmd_" + a.cmd](a, d)
    for b in bad[:20]: print(("found: " if a.control else "FAIL ") + b)
    if a.control: print("control: " + ("found, as it must be" if bad else "NOT FOUND")); return 0 if bad else 1
    print("%s: %s" % (a.cmd, good if not bad else "%d FAILURES" % len(bad)))
    return 1 if bad else 0


if __name__ == "__main__": sys.exit(main())
