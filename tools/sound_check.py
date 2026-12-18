#!/usr/bin/env python3
"""sound_check.py - the sounds and songs of packs, through the program's own tool interface (yyh --serve).

    sound_check.py --exe EXE [--only NAME,...] [--control]

  bad      WAV files with lengths that are not true, cut off or of another kind: no hang, and each is named when the pack is loaded
  obey     a WAV in place of one of the game's effects: the game's stop ends it, its fade fades it, the next effect replaces it, "loop" goes round
  click    that stop comes down within 5 ms and without a step
  peaks    two loud sounds at once: nothing is cut off at full scale, and the sum stays clean; the game's own sound is the same to the bit
           with and without the limiter
  high     an instrument recorded at 48 kHz, 0 to 30 half tones above its key: each note has its pitch
  rate     audio_internal_rate 16000, 44100, 96000: the same pitch and the same length of notes as at 32000
  state    a state taken anywhere while a pack's effect, loop, fade or song plays: what is heard afterwards is the same to the bit, in
           the same run and in a new one
  says     40 commands at once, and a song whose data never comes to a note: the program says so
  odd      the sound's part of a state with numbers that cannot be: refused, no hang

It proves nothing about how it sounds in a room. --control: every check looks at something that must be found wrong.
Exit 0 held, 1 not, 77 the program or the cartridge is missing. It makes its own sounds in a temporary folder."""
import argparse, array, hashlib, json, math, os, random, struct, subprocess, sys, tempfile, threading, wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from release_check import Engine, ROM  # noqa: E402

RATE = 48000


class Guarded(Engine):
    """An engine that is ended when an answer takes too long; cfg: its yyh.cfg."""
    def __init__(self, exe, packs=None, cfg=None):
        d = tempfile.mkdtemp(dir=os.path.dirname(packs) if packs else None)
        with open(os.path.join(d, "yyh.cfg"), "w") as f: f.write(cfg or "")
        self.p = subprocess.Popen([exe, "--rom", ROM, "--serve"] + (["--packs", packs] if packs else []), cwd=d, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf-8")
        self.ticks, self.hung = 0, False

    def stop(self): self.hung = True; self.p.kill()

    def __call__(self, cmd, **kw):
        t = threading.Timer(20, self.stop); t.start()
        try:
            self.p.stdin.write(json.dumps(dict(cmd=cmd, **kw)) + "\n"); self.p.stdin.flush()
            line = self.p.stdout.readline()
        except OSError: line = ""
        finally: t.cancel()
        if not line: raise RuntimeError("it hangs" if self.hung else "it ended")
        return json.loads(line)

    def hear(self, ticks, path):
        self("run", ticks=ticks, sound=path)
        with wave.open(path) as w: return array.array("h", w.readframes(w.getnframes()))

    def quiet(self):
        """A place in the opening where the game itself is silent: its song stopped, no effect on."""
        self("run", ticks=300); self("play"); self("run", ticks=60)

    def close(self):
        try: self.p.stdin.close(); self.p.wait(5)
        except (OSError, subprocess.TimeoutExpired): self.p.kill()


def sine(secs, f=440, rate=RATE, amp=0.8): return [amp * math.sin(2 * math.pi * f * i / rate) for i in range(int(secs * rate))]


def wav(path, x, rate=RATE, data=None, before=b"", cut=0):
    b = struct.pack("<%dh" % len(x), *(int(v * 32767) for v in x))
    out = b"RIFF" + struct.pack("<I", 36 + len(b)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, 2 * rate, 2, 16) + before
    out += b"data" + struct.pack("<I", len(b) if data is None else data) + b
    with open(path, "wb") as f: f.write(out[:len(out) - cut] if cut else out)


def left(a): return a[0::2]
def rms(a): return math.sqrt(sum(v * v for v in a) / max(1, len(a)))


def pitch(a):
    """Cycles a second by the rising crossings of zero, between the first and the last one."""
    z = [i + a[i] / (a[i] - a[i + 1]) for i in range(len(a) - 1) if a[i] < 0 <= a[i + 1]]
    return (len(z) - 1) * RATE / (z[-1] - z[0]) if len(z) > 2 else 0


def pack(d, **parts):
    os.makedirs(os.path.join(d, "packs", "t"), exist_ok=True)
    with open(os.path.join(d, "packs", "t", "pack.json"), "w") as f: json.dump(dict(yyh_pack=2, id="t", name="t", **parts), f)
    return os.path.join(d, "packs")


def song(ins, notes): return {"order": ["a", ["loop", 0, 0]], "from": "@3", "instruments": {"own": ins},
                              "patterns": {"a": [[["instr", "own"], ["vol", 200], ["echooff"], *notes]]}}


def check_bad(a, d, bad):
    f = lambda n: os.path.join(pack(d), "t", n)
    pack(d)
    x = sine(0.2)
    wav(f("good.wav"), x)
    wav(f("part.wav"), x, before=b"LIST" + struct.pack("<I", 0xFFFFFFF8))             # nearly 4 GB; read as a signed length it leads back to itself
    wav(f("part2.wav"), x, before=b"LIST" + struct.pack("<I", 0x7FFFFFF0))
    wav(f("long.wav"), x, data=0xFFFFFFFF)                                              # a stream's: what is there is played
    wav(f("cut.wav"), x, cut=len(x))
    open(f("none.wav"), "wb").write(b"")
    open(f("ogg.wav"), "wb").write(b"OggS" + bytes(60))
    names = ["part", "part2", "none", "ogg", "gone"]
    if a.control: names.append("good")
    p = pack(d, sounds={n: {"file": n + ".wav"} for n in names + ["good", "long", "cut"]})
    g = Guarded(a.exe, p)
    try:
        m = g("load", packs=p)["messages"]; g.quiet()
        for n in names:
            if n + ".wav" not in m: bad.append("%s.wav: nothing is said when the pack is loaded" % n)
        said = [json.loads(x) for x in m.split("\n") if x]                               # a warning (a stream's length, a cut recording) is no refusal
        for n in ("good", "long", "cut"):
            if any(n + ".wav" in x["text"] and x["level"] == "error" for x in said) and n not in names: bad.append("%s.wav: refused, though there is sound in it" % n)
        for n in ("good", "long", "cut") + tuple(names):
            g("run", ticks=30); g("sound", value=n, pack="t")
            v = rms(g.hear(10, os.path.join(d, "s.wav")))
            if n in ("good", "long", "cut") and v < 100 and n not in names: bad.append("%s.wav: not heard" % n)
    except RuntimeError as e: bad.append("a damaged sound: " + str(e))
    g.close()


def obey_pack(d):
    pack(d)
    t = os.path.join(d, "packs", "t")
    wav(os.path.join(t, "long.wav"), sine(6)); wav(os.path.join(t, "short.wav"), sine(0.3, 500)); wav(os.path.join(t, "low.wav"), sine(6, 250))
    return pack(d, sounds={"@5": {"file": "long.wav"}, "@6": {"file": "short.wav", "loop": True}, "@7": {"file": "low.wav"}})


def check_obey(a, d, bad):
    p = obey_pack(d)
    s, quiet, all_ = os.path.join(d, "s.wav"), 40, []
    def fresh():
        for g in all_: g.close()
        g = Guarded(a.exe, p); all_[:] = [g]; g("load", packs=p); g.quiet()
        return g, lambda v: g("sound", value="@%d" % v)
    g, say = fresh(); say(5); on = rms(g.hear(20, s))
    if on < 1000: bad.append("the sound is not heard in the effect's place (%.0f)" % on)
    if not a.control: say(0)
    g.hear(2, s); off = rms(g.hear(20, s))
    if off > quiet: bad.append("the game's stop does not end it (%.0f, before %.0f)" % (off, on))
    g, say = fresh(); say(5); g.hear(5, s); say(0x71)                # 16 ticks of the effect clock, a quarter of a second
    half = rms(g.hear(8, s)); g.hear(10, s); after = rms(g.hear(10, s))
    if not quiet < half < 0.9 * on or after > quiet: bad.append("the game's fade does not fade it (%.0f, then %.0f, then %.0f)" % (on, half, after))
    g, say = fresh(); say(6); g.hear(40, s); v = rms(g.hear(20, s))   # a sound of 0.3 seconds
    if v < 1000: bad.append("\"loop\" does not go round (%.0f after 0.7 seconds)" % v)
    say(0); say(7); g.hear(3, s); f = pitch(left(g.hear(10, s)))
    if abs(f - 250) > 3: bad.append("the next effect does not take its place (%.0f Hz, not 250)" % f)
    g.close()


def check_click(a, d, bad):
    p = obey_pack(d)
    g, s = Guarded(a.exe, p), os.path.join(d, "s.wav")
    g("load", packs=p); g.quiet(); g("sound", value="@7"); g("run", ticks=5); x = left(g.hear(5, s))
    step = max(abs(x[i + 1] - x[i]) for i in range(len(x) // 2, len(x) - 1))
    g("sound", value="@0"); y = left(g.hear(3, s))
    y = list(x[-1:]) + list(y)
    most = max(abs(y[i + 1] - y[i]) for i in range(len(y) - 1))
    end = max((i for i, v in enumerate(y) if abs(v) > 8), default=0) / RATE
    if a.control: end = 1
    if most > 2 * step or end > 0.0055: bad.append("the stop: a step of %d (the sound's own are %d), %.1f ms long" % (most, step, 1000 * end))
    g.close()


def check_peaks(a, d, bad):
    pack(d)
    t = os.path.join(d, "packs", "t")
    for n, f in (("a", 330), ("b", 470)): wav(os.path.join(t, n + ".wav"), sine(1.5, f, amp=0.9))
    p = pack(d, sounds={"a": {"file": "a.wav", "volume": 1}, "b": {"file": "b.wav", "volume": 1}})
    s = os.path.join(d, "s.wav")
    g = Guarded(a.exe, p, "limiter = no" if a.control else None)
    g("load", packs=p); g.quiet(); g("sound", value="a", pack="t"); g("sound", value="b", pack="t")
    x = left(g.hear(60, s)); g.close()
    x = x[len(x) // 4:]
    cut = 100 * sum(abs(x[i]) >= 32766 and abs(x[i + 1]) >= 32766 for i in range(len(x) - 1)) / len(x)   # flat tops, not the top of a peak
    # what is neither 330 nor 470 Hz, against the whole
    n, e = len(x) // 4800 * 4800, sum(v * v for v in x)
    part = 0
    for f in (330, 470):
        c, q = (sum(x[i] * w(2 * math.pi * f * i / RATE) for i in range(n)) * 2 / n for w in (math.cos, math.sin)); part += (c * c + q * q) / 2 * n
    rest = 10 * math.log10(max(1e-9, (sum(v * v for v in x[:n]) - part) / part)) if part else 0
    print("  peaks: %.2f %% of the samples at full scale, what does not belong there %.1f dB" % (cut, rest))
    if cut > 1 or rest > -14: bad.append("two loud sounds: %.1f %% of the samples are cut off, %.1f dB of noise" % (cut, rest))
    h = []
    for o in ("no", "yes"):
        g = Guarded(a.exe, None, "limiter = " + o); g("run", ticks=600); g.press(0x1000)
        g("run", ticks=900, sound=s); h.append(hashlib.sha256(open(s, "rb").read()).hexdigest()); g.close()
    if h[0] != h[1]: bad.append("the limiter changes the game's own sound")


def check_high(a, d, bad):
    pack(d)
    wav(os.path.join(d, "packs", "t", "own.wav"), sine(0.1, 480)); steps = (0, 7, 12, 16, 17, 24, 30)
    p = pack(d, songs={"s%d" % k: song({"sound": "own.wav", "key": 36, "loop": 0, "adsr": [15, 7, 7, 0]}, [[96, 36 + k, 15, 7]]) for k in steps})
    g, s = Guarded(a.exe, p), os.path.join(d, "s.wav")
    g("load", packs=p); g.quiet(); g("play", song="s0", pack="t"); g("run", ticks=20)      # as the program does it: packs before the game has loaded its sound
    if not a.control and abs(pitch(left(g.hear(20, s))) - 480) > 4: bad.append("a song with an instrument of its own is silent or out of tune when its pack is there from the start")
    g("load", packs=p)
    for k in steps:
        g("play", song="s%d" % k, pack="t"); g("run", ticks=20); f = pitch(left(g.hear(20, s)))
        want = 480 * 2 ** (k / 12) * (1.05 if a.control else 1)
        if abs(1200 * math.log2(max(f, 1) / want)) > 12: bad.append("%d half tones up: %.0f Hz, not %.0f" % (k, f, want))
    g.close()


def check_rate(a, d, bad):
    pack(d)
    wav(os.path.join(d, "packs", "t", "own.wav"), sine(0.1, 480))
    p = pack(d, songs={"s": song({"sound": "own.wav", "key": 36, "loop": 0, "adsr": [15, 7, 7, 0]}, [[48, 36, 15, 3], [48, -1]])})
    s, seen = os.path.join(d, "s.wav"), {}
    for r in (32000, 16000, 44100, 96000):
        g = Guarded(a.exe, p, "audio_internal_rate = %d" % r)
        g.quiet(); g("load", packs=p); g("play", song="s", pack="t"); x = left(g.hear(240, s)); g.close()
        loud = [max(abs(v) for v in x[i:i + 240]) > 600 for i in range(0, len(x) - 240, 240)]          # 5 ms each
        on = [i for i in range(1, len(loud)) if loud[i] and not any(loud[max(0, i - 8):i])]
        seen[r] = (pitch(x[240 * on[0] + 2400:240 * on[0] + 7200]) if on else 0, on)
    f0, n0 = seen[32000]
    if len(n0) < 2: bad.append("the song is not heard"); return
    for r, (f, n) in seen.items():
        if a.control and r == 16000: f *= 2
        if abs(f - f0) > 0.01 * f0: bad.append("%d: %.0f Hz, not %.0f" % (r, f, f0))
        if len(n) != len(n0) or any(abs(i - k) > 2 for i, k in zip(n, n0)): bad.append("%d: the notes come at %s, not at %s (in 5 ms)" % (r, n[:6], n0[:6]))


def check_state(a, d, bad):
    p = obey_pack(d)
    wav(os.path.join(d, "packs", "t", "tune.wav"), sine(3, 350))
    parts = json.load(open(os.path.join(p, "t", "pack.json")))
    p = pack(d, sounds=parts["sounds"], songs={"rec": {"file": "tune.wav", "loop": [0.5, 2.5]}, "own": song({"sound": "low.wav", "key": 36, "loop": 0}, [[48, 50, 13, 6], [24, 43, 13, 6]])})
    rng, s, n = random.Random(7), os.path.join(d, "s.wav"), 0
    g, new = Guarded(a.exe, p), Guarded(a.exe, p)
    for e in (g, new): e("load", packs=p); e("run", ticks=30)
    try:
        for k in range(a.times):
            if k % 10 == 0: g("play", **({} if k % 30 == 20 else {"song": ("rec", "own")[k // 10 % 2], "pack": "t"}))
            for _ in range(rng.randrange(3)): g("sound", value="@%d" % rng.choice((0, 5, 5, 6, 6, 7, 0x71, 0x73, 9, 20)))
            g("run", ticks=rng.randrange(1, 40))
            f = os.path.join(d, "state"); g("save", file=f)
            was = hashlib.sha256(g.hear(45, s).tobytes()).hexdigest()
            if a.control: g("sound", value="@0")
            for who, e in (("the same run", g), ("another run", new)):
                if not a.control:
                    if not e("restore", file=f)["ok"]: bad.append("state %d is refused in %s" % (k, who)); continue
                got = hashlib.sha256(e.hear(45, s).tobytes()).hexdigest(); n += 1
                if got != was: bad.append("state %d sounds otherwise in %s" % (k, who))
            if not a.control: g("restore", file=f)
    except RuntimeError as e: bad.append("states: " + str(e))
    g.close(); new.close()
    print("  state: %d times what was heard after a state was the same to the bit" % (n - len(bad)))


def check_says(a, d, bad):
    pack(d)
    p = pack(d, songs={"never": {"order": ["a", ["loop", 0, 0]], "from": "@3", "patterns": {"a": [[*([["vol", 100]] * 6000), [48, 40]]]}}})
    g = subprocess.Popen([a.exe, "--rom", ROM, "--serve", "--packs", p], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8")
    c = [dict(cmd="load", packs=p), dict(cmd="run", ticks=30)]
    if not a.control: c += [dict(cmd="sound", value="@%d" % (1 + k % 2)) for k in range(40)] + [dict(cmd="run", ticks=10), dict(cmd="play", song="never", pack="t"), dict(cmd="run", ticks=60)]
    try: err = g.communicate("".join(json.dumps(x) + "\n" for x in c), timeout=60)[1]
    except subprocess.TimeoutExpired: g.kill(); bad.append("it hangs"); return
    for w in ("commands waited", "never comes to a note"):
        if w not in err: bad.append("nothing is said: \"...%s...\"" % w)


def check_odd(a, d, bad):
    p, s, n, taken = obey_pack(d), os.path.join(d, "s.wav"), 0, 0
    f, h = os.path.join(d, "state"), os.path.join(d, "bad")
    def start():
        g = Guarded(a.exe, p); g("load", packs=p); g("run", ticks=1000); g("sound", value="@5"); g("run", ticks=5); return g
    g = start(); g("save", file=f); b = open(f, "rb").read()
    at, end, names = (b.index(b"SND ") + 16 if b"SND " in b else 0), len(b), []
    if not at: bad.append("the state has no part of its own for the sound"); g.close(); return
    size = struct.unpack_from("<Q", b, at - 8)[0]; end = at + size
    fixed = struct.unpack_from("<I", b, at + 4)[0]
    was = g.hear(20, s).tobytes()
    tail = at + 8 + fixed + 4                                   # the clip: where, how fast, from, to, loudness, level, fall
    cases = [("the clip's %s = %r" % (w, v), tail + o, t, v) for w, o, t in (("place", 0, "<d"), ("speed", 8, "<d"), ("loop", 16, "<d"), ("gain", 32, "<f"), ("level", 36, "<f"))
             for v in (float("nan"), float("inf"), -1e300 if t == "<d" else -1e30)]
    cases += [("the clip's channel", tail + 44, "<i", 77), ("the clip's name", tail + 48, "<I", 1 << 31), ("the number of clips", tail - 4, "<I", 1 << 30), ("the size", at + 4, "<I", fixed + 4)]
    rng = random.Random(11)
    for what, o, t, v in cases:
        c = bytearray(b)
        if not a.control: struct.pack_into(t, c, o, v)
        open(h, "wb").write(c); n += 1
        try:
            g("restore", file=f)
            if g("restore", file=h)["ok"]: bad.append("%s: accepted" % what)
            elif g.hear(20, s).tobytes() != was: bad.append("%s: refused, but the sound was changed" % what)
        except RuntimeError as e: bad.append("%s: %s" % (what, e)); g.close(); g = start()
    for k in range(0 if a.control else a.times * 4):             # random damage to the sound's part: refused or taken, but it plays on
        c = bytearray(b)
        for _ in range(rng.choice((1, 8, 60))):
            o = rng.randrange(at, end) if k % 2 else rng.choice((at, at + fixed - 600)) + rng.randrange(600)
            c[o] = rng.choice((0, 127, 128, 255, rng.randrange(256)))
        open(h, "wb").write(c)
        try: taken += bool(g("restore", file=h)["ok"]); g("run", ticks=40)
        except RuntimeError as e: bad.append("random damage %d: %s" % (k, e)); g.close(); g = start()
    print("  odd: %d states refused, %d with random damage survived (%d of them taken)" % (n, a.times * 4, taken))
    g.close()


CHECKS = [k[6:] for k in list(globals()) if k.startswith("check_")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True, type=os.path.abspath)
    ap.add_argument("--only", default=",".join(CHECKS))
    ap.add_argument("--times", type=int, default=60)
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    for p in (a.exe, ROM):
        if not os.path.exists(p): print("missing:", p); return 77
    if a.control: a.times = 2
    rc = 0
    for k in a.only.split(","):
        bad = []
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
            try: globals()["check_" + k](a, d, bad)
            except RuntimeError as e: bad.append(str(e))
        for b in bad[:8]: print(("  found: " if a.control else "  FAIL ") + b)
        print("%-6s %s" % (k, ("found, as it must be" if bad else "NOT FOUND") if a.control else "held" if not bad else "%d failures" % len(bad)), flush=True)
        rc |= (not bad) if a.control else bool(bad)
    return int(rc)


if __name__ == "__main__": sys.exit(main())
