#!/usr/bin/env python3
"""hd_check.py - fighters' pictures of any resolution, in the playing game: pictures made here (no drawing of the game) stand in for one
fighter's sprites, the same pads go to several programs at once, and their frames are compared tick by tick.

    hd_check.py same  --exe EXE [--before EXE]   a battle with both fighters in their own colours, several moves:
                        the pictures as `art` the old way, by --before too (the program before high resolution: equal)
                        = with "size" at their own resolution
                        = enlarged 2, 3 and 4 times, numbered or true colours, smooth or not: the same picture, K x K pixels for one
    hd_check.py same --part stance ...           his poses as "stance" = the same pictures as `art`
    hd_check.py same --part scene ...            the actors of a scene of his own: turned, doubled, half clear, added, tinted, with flash and shake
    hd_check.py same --control ...               one picture has another pixel: must be found
    hd_check.py select --exe EXE [--control]     faces and name plates where the fighters are chosen, larger than their places
    hd_check.py screens --exe EXE [--pads FILE]  the sprites of the versus screen, every fighter's: at their own resolution = 4 times as fine;
                        with FILE (presses in the --input format, e.g. of the story's first battle) those of the story, along that route
    hd_check.py speed --exe EXE [--control]      what a tick costs with two fighters drawn four times as fine (K = 4), and without

Programs run as the studio does, on ports from --port (9110) on; packs stand in a folder of their own. Exit 0 held, 1 not, 77 no program, ROM
or numpy. Prints no game data."""
import argparse, http.client, json, os, shutil, struct, subprocess, sys, tempfile, time, zlib
from pathlib import Path
try: import numpy as np
except ImportError: print("numpy is missing"); sys.exit(77)

ROOT = Path(__file__).resolve().parent.parent
B, Y, SELECT, START, UP, DOWN, LEFT, RIGHT, A, X, L, R = (0x8000 >> k for k in range(12))
MOVES = [d + "." + b for d in ("forward", "back", "up", "down", "down2") for b in "abxy"]
HOLD = {"forward": RIGHT, "up": UP, "down": DOWN}


class Game:
    running, main = [], 0

    def __init__(self, exe, rom, packs, port):
        self.port = port
        packs.mkdir(parents=True, exist_ok=True)
        self.p = subprocess.Popen([str(exe), "--rom", str(rom), "--cfg", "none", "--studio", "--no-open", "--port", str(port), "--packs", str(packs), "--pages", str(ROOT / "studio")],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        Game.running.append(self)
        for _ in range(100):
            try: self.c = http.client.HTTPConnection("127.0.0.1", port, timeout=60); self.c.connect(); break
            except OSError: time.sleep(.1)
        else: raise SystemExit("FAIL no answer on port %d" % port)

    def ask(self, path, body=b""):
        self.c.request("POST", path, body, {"X-Studio": "1", "Connection": "keep-alive"})
        r = self.c.getresponse()
        b = r.read()
        if r.status != 200: raise SystemExit("FAIL %s: %d" % (path, r.status))
        return b

    def api(g, cmd, **kw): return json.loads(g.ask("/api", json.dumps(dict(cmd=cmd, **kw)).encode()))

    def live(self, n=1, a=0, b=0, k=0):
        r = self.ask("/live?n=%d&a=%x&b=%x&k=%d" % (n, a, b, k))
        h = struct.unpack_from("<9I", r)
        if h[7]: raise SystemExit("FAIL the game stopped")
        return np.frombuffer(r, np.uint8, h[1] * h[2] * 4, 36).reshape(h[2], h[1], 4), h

    def close(self): self.p.kill(); self.p.wait(20)


def png(path, a, colors=None):
    """numbers (h, w) with colors, or true colours (h, w, 4)"""
    h, w = a.shape[:2]
    part = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    raw = np.zeros((h, 1 + w * (1 if colors is not None else 4)), np.uint8)
    raw[:, 1:] = a.reshape(h, -1)
    b = b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3 if colors is not None else 6, 0, 0, 0))
    if colors is not None: b += part(b"PLTE", bytes(colors)) + part(b"tRNS", b"\0")
    Path(path).write_bytes(b + part(b"IDAT", zlib.compress(raw.tobytes(), 1)) + part(b"IEND", b""))


def drawing(rng, w, h):
    """a figure of 15 colours with holes, like nothing in the game"""
    y, x = np.mgrid[0:h, 0:w]
    a = 1 + ((x // (2 + rng.integers(5)) + y // (2 + rng.integers(5)) * (1 + rng.integers(3))) % 15)
    a[rng.random((h, w)) < .15] = 0
    a[(((x - w / 2) / (w / 2)) ** 2 + ((y - h / 2) / (h / 2)) ** 2) > 1] = 0
    return a.astype(np.uint8)


def colors_of(r, row=0):
    """the 16 colours of one row of an answer with "pixels" """
    c = np.zeros((16, 4), np.uint8)
    for i in range(1, 16): c[i] = [int(r["colors"][16 * row + i][j:j + 2], 16) for j in (1, 3, 5)] + [255]
    return c


def sprites(g, who):
    """every sprite of his the pack may name: key, size, origin, the 16 colours of its own (an effect's) or None: his (asked of the engine)"""
    out, effects = {}, {k for s in g.api("sprites", who=2 * who, out="none/x")["sprites"] if s["part"] == "effect" for k in s["keys"]}
    for key in ["stance/%d" % f for f in range(10)] + ["%s/%d/%d" % (m, o, f) for m in MOVES for o in range(8) for f in range(24)]:
        if key.endswith("/0") is False and key.count("/") == 2 and "/".join(key.split("/")[:2]) + "/%d" % (int(key.split("/")[2]) - 1) not in out: continue
        r = g.api("image", pack="none", value="@%d/%s" % (who, key), self=2 * who, target=4 if who != 2 else 0, pixels=True)
        if not r["ok"]: continue
        px = np.frombuffer(bytes.fromhex(r["pixels"]), np.uint8)
        out[key] = (r["w"], r["h"], r["ox"], r["oy"], colors_of(r, int(np.bincount(px[px > 0] >> 4).argmax())) if key in effects else None)
    return out


SCENE = {"length": 120, "background": "@0/forward.a", "actors": [
    {"who": "self", "keys": [{"t": 0, "frame": "A", "x": 180, "y": 90, "ease": "hold"}, {"t": 20, "x": 150}, {"t": 30, "flip": "h"}, {"t": 40, "flip": "v"}, {"t": 50, "flip": "", "frame": "B"}, {"t": 60, "scale": 2},
                             {"t": 70, "scale": 1, "rotate": 180}, {"t": 80, "rotate": 0, "alpha": .5}, {"t": 100, "hide": True}]},
    {"who": "target", "keys": [{"t": 0, "frame": "B", "x": 60, "y": 100, "flip": "h", "ease": "hold"}, {"t": 30, "x": 110, "tint": "#FF2040", "tint_by": .5}, {"t": 60, "tint_by": 0}]},
    {"who": "self", "blend": "add", "keys": [{"t": 10, "frame": "A", "x": 110, "y": 80, "ease": "hold"}, {"t": 60, "alpha": .4}]},
    {"who": "target", "blend": "multiply", "keys": [{"t": 10, "frame": "B", "x": 170, "y": 110, "ease": "hold"}]}],
    "events": [{"t": 15, "shake": 3, "ticks": 14}, {"t": 35, "flash": "#C080FF", "ticks": 20}]}


def pack(d, who, keys, colors, way, k, spoil=False, seed=3, part="art", second=None, drawn=False):
    """way: old, sized, true; a battle of the fighter against himself. part: where the pictures stand: "art", "stance" (his own poses),
    "scene" (the actors of a move of his own)"""
    shutil.rmtree(d, ignore_errors=True)
    d = d / "hd"
    d.mkdir(parents=True)
    rng, art = np.random.default_rng(seed), {}
    for n, (key, (w, h, ox, oy, own)) in enumerate(keys.items()):
        a = drawing(rng, w, h)
        for few in (own, second):                                         # a colour a set has twice cannot be told from its double
            for c in range(2, 16):
                same = [i for i in range(1, c) if few is not None and (few[i] == few[c]).all()]
                if same: a[a == c] = same[0]
        if spoil: a[h // 2, w // 2] = a[h // 2, w // 2] % 15 + 1
        v = {"file": "%d.png" % n, "origin": [ox, oy]}
        if way != "old": v["size"] = [w, h]
        if k > 1: a = a.repeat(k, 0).repeat(k, 1)
        if way == "true" or way == "soft":
            png(d / v["file"], (colors if own is None else own)[a]); v["smooth"] = way == "soft"
            if drawn and own is None: v["second"] = "second%d.png" % n; png(d / v["second"], second[a])
        else: png(d / v["file"], a, [c for i in range(256) for c in (i, 255 - i, i // 2)]); v["colors"] = "fighter"
        if way == "sized": v["smooth"] = False
        art[key] = v
    man, more = {"art": art}, {}
    if part == "stance": man = {"art": {i: v for i, v in art.items() if i[:6] != "stance"}, "stance": {i[7:]: v for i, v in art.items() if i[:6] == "stance"}}
    if part == "scene":
        man["moves"] = {m: "m" for m in MOVES if m[-1] in "ab"}
        more = {"moves": {"m": {"base": "@0/forward.a", "name": "m", "scene": "s"}}, "scenes": {"s": dict(SCENE, images={"A": art["stance/0"], "B": art["stance/5"]})}}
    doc = {**more, "yyh_pack": 2, "id": "hd", "name": "hd", "fighters": {"@%d" % who: man}, "battles": {"b": {"name": "b", "menu": False, "fighter": "@%d" % who, "opponent": "@%d" % who, "players": 2, "stage": 0}}}
    (d / "pack.json").write_text(json.dumps(doc))


def begin(games):
    """the pack's battle in every program, up to where the fighters wait for the pads"""
    for _, g, _ in games: g.live(120)
    if not all([g.api("start", what="hd:b")["ok"] for _, g, _ in games]): return 0
    for _, g, _ in games: g.api("freeze", list=[[0x7E1192, 1, 2]])                 # player 2 in the second colours, as if picked so
    for _ in range(400):
        h = [g.live(4)[1] for _, g, _ in games]
        if h[0][5] == 8 and h[0][6] == 2: return 1
    return 0


def same(a, tmp):
    probe = Game(a.exe, a.rom, tmp / "none", a.port)
    keys = sprites(probe, a.who)
    v = probe.api("image", pack="none", value="@%d/stance/0" % a.who, self=2 * a.who, target=4, pixels=True)
    colors = colors_of(v)
    pack(tmp / "none", a.who, keys, colors, "old", 1)
    if not probe.api("load")["ok"] or not begin([("", probe, 1)]): print("FAIL the battle did not start"); return 1
    row = probe.api("read", at=0x7E0920, n=32)["bytes"]                    # the second player's colours, as the battle has them
    row = bytes.fromhex(row) if isinstance(row, str) else bytes(row)
    second = colors.copy()
    for i in range(1, 16):
        c = row[2 * i] | row[2 * i + 1] << 8
        second[i, :3] = [(c >> s & 31) << 3 | (c >> s & 31) >> 2 for s in (0, 5, 10)]
    probe.close()
    if (second == colors).all(): print("FAIL the second player has the first one's colours"); return 1
    print("fighter %d: %d sprites" % (a.who, len(keys)), flush=True)
    ways = [("old way", "old", 1, 1), ("size, its own resolution", "sized", 1, 1), ("2 x, numbered", "sized", 2, 2), ("3 x, numbered", "sized", 3, 3), ("4 x, true colours", "true", 4, 4), ("4 x, true colours, smooth", "soft", 4, 4),
            ("1 x, true colours", "true", 1, 1), ("2 x, second colours drawn", "true", 2, 2)]
    if a.part == "stance": ways[0] = ("as art", "sized", 1, 1)
    if a.part == "scene": ways = [w for w in ways if w[1] != "soft"]                 # (what is enlarged is read between its pixels then)
    games, port = [], a.port
    if a.before:
        pack(tmp / "before", a.who, keys, colors, "old", 1, part=a.part, second=second)
        games.append(("before, old way", Game(a.before, a.rom, tmp / "before", port), 1))
    for name, way, file_k, k in ways:
        port += 1
        d = tmp / ("w%d" % port)
        pack(d, a.who, keys, colors, way, file_k, a.control and name[:4] == "size", part="art" if name == "as art" else a.part, second=second, drawn="second" in name)
        games.append((name, Game(a.exe, a.rom, d, port), k))
    bad, frames, big = {}, 0, {}

    def step(n=1, p1=0, p2=0, look=True):
        nonlocal frames
        shot = None
        for name, g, k in games:
            f, h = g.live(n, p1, p2)
            if shot is None: shot = f, h; continue
            if not look or (a.part == "stance" and h[6] != 2): continue    # (in a move's scene the same sprite is no pose of his)
            q = f.shape[0] // 224
            big[name] = max(big.get(name, 1), q)
            if q > k: bad.setdefault(name, []).append("a frame %d times as fine" % q)
            base = shot[0] if shot[0].shape[1] == f.shape[1] // q else shot[0].repeat(2, 1)
            if not (np.array_equal(f, base.repeat(q, 0).repeat(q, 1)) and h[4:] == shot[1][4:]):
                if len(bad.setdefault(name, [])) < 3 and a.shots:
                    e = f[::q, ::q][:, :, :3]
                    for t, img in (("is", e), ("should", shot[0][:, :, :3])): png(Path(a.shots) / ("%s_%d_%s.png" % (name.replace(" ", "_").replace(",", ""), h[8], t)), np.dstack([img, np.full(img.shape[:2], 255, np.uint8)]))
                bad.setdefault(name, []).append("tick %d" % h[8])
        frames += look
        return shot[1]

    def all_api(cmd, **kw): return [g.api(cmd, **kw) for _, g, _ in games][0]
    if not begin(games): print("FAIL the battle did not start"); return 1
    t0 = time.time()
    for _ in range(60): step()
    full = lambda who, at, v: all_api("write", at=0x7E0000 + 0x1000 + who * 0x180 + at, bytes=[v & 255, v >> 8])
    for side in (0, 1):
        for move in a.moves.split(","):
            d, b = move.split(".")
            hold = HOLD[d]
            if side and hold == RIGHT: hold = LEFT
            for r in (0, 1): full(r, 0x1E, 0x6000); full(r, 0x22, 20); full(r, 0x24, 20)
            p = lambda v: (0, v) if side else (v, 0)
            step(20, *p(hold), look=False)
            for _ in range(40):
                full(side, 0x20, 0x6000)
                step(4, *p(hold | {"a": A, "b": B, "x": X, "y": Y}[b]), look=False)
                h = step(4, *p(hold), look=False)
                if all_api("state")["records"][side]["state"] >= 0xA: break
            n = played = 0
            while n < 700:                                        # the move itself, and how it ends
                h = step(); n += 1
                played |= h[6] != 2
                if n > 100 and h[6] == 2: break
            for _ in range(20): step()
            if not played: bad.setdefault(games[-1][0], []).append("%s was not played" % move)
            print("%s by %d: %d ticks, %.0f s; differing: %s" % (move, side + 1, n, time.time() - t0, {k: len(v) for k, v in bad.items()} or "none"), flush=True)
    fine = all(big.get(name, 0) == k for name, _, k in games[1:])
    for name, _, k in games[1:]: print("%-28s frames up to %d x: %s" % (name, big.get(name, 0), "equal" if name not in bad else "DIFFERENT in %d: %s" % (len(bad[name]), ", ".join(bad[name][:4]))))
    print("%d frames in every program; %s" % (frames, "all equal" if not bad and fine else "FAIL"))
    return 1 if bad or not fine else 0


# pads up to the versus screen of a two-player battle: tick, pad 1, pad 2; R shows the fighter a pack adds to the cell
TO_VERSUS = [(732, START, 0), (1018, START, 0), (1200, RIGHT, 0), (1280, A, 0), (1476, DOWN, 0), (1516, A, 0), (1776, A, 0), (1960, RIGHT, 0), (2000, A, 0), (2130, R, 0), (2340, A, 0), (2440, 0, A)]


def select(a, tmp):
    """faces and name plates on the screens where the fighters are chosen: as large as their place, and 2 and 4 times as fine"""
    rng = np.random.default_rng(5)
    colors = np.zeros((16, 4), np.uint8)
    colors[1:, :3] = rng.integers(0, 32, (15, 3)) * 33 // 4                # 5 bits a channel, as the old way keeps them
    colors[1:, 3] = 255
    games = []
    for n, (name, size, k) in enumerate((("old way", 0, 1), ("size", 1, 1), ("2 x", 0, 2), ("4 x, with size", 1, 4))):
        d, rng = tmp / ("c%d" % n) / "hd", np.random.default_rng(6)
        d.mkdir(parents=True)
        man = {}
        for who in range(3):
            v = {}
            for what, w, h in (("portrait", 32, 32), ("plate", 64, 16)):
                p = drawing(rng, w, h)
                if a.control and n == 1 and not who: p[h // 2, w // 2] = p[h // 2, w // 2] % 15 + 1
                v[what] = {"file": "%s%d.png" % (what, who), "smooth": False}
                if size: v[what]["size"] = [w, h]
                png(d / v[what]["file"], colors[p.repeat(k, 0).repeat(k, 1)])
            man["f%d" % who] = {"base": "@%d" % who, "name": "f%d" % who, **v}
        (d / "pack.json").write_text(json.dumps({"yyh_pack": 2, "id": "hd", "name": "hd", "fighters": man}))
        games.append((name, Game(a.exe, a.rom, tmp / ("c%d" % n), a.port + n), k))
    bad, big, seen, frames = {}, {}, set(), 0
    for t in range(1, 2640):
        p = [(x, y) for at, x, y in TO_VERSUS if at <= t < at + 4] or [(0, 0)]
        if t < 1050 and t % 50 and p == [(0, 0)]: look = 0
        else: look = 1
        shots = [g.live(1, *p[0]) for _, g, _ in games]
        base, h = shots[0]
        seen.add((h[5], h[6]))
        frames += look
        for (name, _, k), (f, _) in list(zip(games, shots))[1:] if look else []:
            q = f.shape[0] // 224
            big[name] = max(big.get(name, 1), q)
            b = base if base.shape[1] == f.shape[1] // q else base.repeat(2, 1)
            if not np.array_equal(f, b.repeat(q, 0).repeat(q, 1)):
                bad.setdefault(name, []).append(t)
                if a.shots and len(bad[name]) < 3: png(Path(a.shots) / ("sel_%s_%d.png" % (name.replace(" ", "_").replace(",", ""), t)), f)
        if a.shots and t in (1700, 2300): png(Path(a.shots) / ("sel_base_%d.png" % t), base)
    for name, _, k in games[1:]: print("%-28s frames up to %d x: %s" % (name, big.get(name, 0), "equal" if name not in bad else "DIFFERENT in %d: ticks %s" % (len(bad[name]), bad[name][:4])))
    fine = all(big.get(name, 0) == k for name, _, k in games[1:])
    print("%d frames, screens %s; %s" % (frames, sorted(seen), "all equal" if not bad and fine else "FAIL"))
    return 1 if bad or not fine else 0


def screens(a, tmp):
    """where no battle is: the picture of every sprite the story and the versus screen have, for all the fighters"""
    if a.pads and not os.path.isfile(a.pads): print("missing: the route %s" % a.pads); return 77
    if a.pads: route = [(int(l[0]), int(l[1], 16), int(l[2], 16)) for l in (x.split() for x in open(a.pads)) if len(l) == 3]
    else: route = sorted({t: (t, x, y) for at, x, y in TO_VERSUS for t, x, y in ((at + 4, 0, 0), (at, x, y))}.values()) + [(2640, 0, 0)]
    probe, men = Game(a.exe, a.rom, tmp / "none", a.port), []
    for who in range(14):
        ids = [s["id"] for s in probe.api("sprites", who=2 * who, out="none/x")["sprites"] if "screen" in s["uses"] and s["part"] == "body"]
        men.append([(i, r) for i in ids for r in [probe.api("image", pack="none", value="@%d/%s" % (who, i), self=2 * who, target=4 if who != 2 else 0, pixels=True)] if r["ok"]])
    probe.close()
    games = []
    for n, (name, k, true) in enumerate((("none", 0, 0), ("size", 1, 0), ("4 x, numbered", 4, 0), ("4 x, true colours", 4, 1))):
        d, rng, man, m = tmp / ("w%d" % n) / "hd", np.random.default_rng(7), {}, 0
        d.mkdir(parents=True)
        for who, sprs in enumerate(men if k else []):
            art = {}
            for key, r in sprs:
                p, colors, m = drawing(rng, r["w"], r["h"]), colors_of(r), m + 1
                for c in range(2, 16):                                        # a colour twice in a set cannot be told from its double
                    double = [i for i in range(1, c) if (colors[i] == colors[c]).all()]
                    if double: p[p == c] = double[0]
                if a.control and k == 4 and not true: p[r["h"] // 2, r["w"] // 2] = p[r["h"] // 2, r["w"] // 2] % 15 + 1
                p = p.repeat(k, 0).repeat(k, 1)
                art[key] = {"file": "%d.png" % m, "size": [r["w"], r["h"]], "origin": [r["ox"], r["oy"]], "smooth": False, **({} if true else {"colors": "fighter"})}
                if true: png(d / art[key]["file"], colors[p])
                else: png(d / art[key]["file"], p, [c for i in range(256) for c in (i, 255 - i, i // 2)])
            man["@%d" % who] = {"art_in": {"screen": art}}
        (d / "pack.json").write_text(json.dumps({"yyh_pack": 2, "id": "hd", "name": "hd", "fighters": man}))
        games.append((name, Game(a.exe, a.rom, tmp / ("w%d" % n), a.port + 1 + n), k))
        said = games[-1][1].api("load")
        if said["errors"]: print("FAIL the pack: %s" % said["messages"][:300]); return 1
    bad, big, t, pads, shown, frames = {}, {}, 0, (0, 0), {}, 0
    end = min(a.ticks, route[-1][0])
    while t < end:
        while route and route[0][0] <= t + 1: pads = route.pop(0)[1:]
        here = games[0][1].main in (4, 6, 12) if t else 0
        n = max(1, min([3 if here else 8] + [r[0] - 1 - t for r in route[:1]]))
        shots = [g.live(n, *pads, k=4) for _, g, _ in games]
        t += n
        (none, h), (base, _) = shots[:2]
        games[0][1].main = h[5]
        if h[5] not in (4, 6, 12): continue
        frames += 1
        if none.shape != base.shape or not np.array_equal(none, base): shown[h[5]] = shown.get(h[5], 0) + 1
        for (name, _, k), (f, _) in list(zip(games, shots))[2:]:
            q = f.shape[0] // 224
            big[name] = max(big.get(name, 1), q)
            b = base if base.shape[1] == f.shape[1] // q else base.repeat(2, 1)
            if not np.array_equal(f, b.repeat(q, 0).repeat(q, 1)):
                bad.setdefault(name, []).append(t)
                if a.shots and len(bad[name]) < 3: png(Path(a.shots) / ("scr_%d_%d_is.png" % (k, t)), f); png(Path(a.shots) / ("scr_%d_%d_should.png" % (k, t)), base)
        if a.shots and frames % 60 == 0: png(Path(a.shots) / ("scr_%d.png" % t), shots[-1][0])
    for name, _, k in games[2:]: print("%-28s frames up to %d x: %s" % (name, big.get(name, 0), "equal" if name not in bad else "DIFFERENT in %d: ticks %s" % (len(bad[name]), bad[name][:4])))
    held = not bad and all(big.get(name, 0) == k for name, _, k in games[2:]) and bool(shown)
    print("%d sprites of 14 fighters, %d ticks, %d frames compared; pictures in view: %s; %s" % (
        sum(map(len, men)), t, frames, ", ".join("%d on main %d" % (v, k) for k, v in sorted(shown.items())) or "never", "all equal" if held else "FAIL"))
    return 0 if held else 1


def speed(a, tmp):
    """milliseconds a tick, with nothing else running: standing (600 ticks at once), and the longest single tick of a move; 60 a second leave 16.6.
    The game plays the same every time, so the move is played three times and each tick has its shortest time: what a tick really costs comes
    back, a pause of this tool or of the way here does not."""
    probe = Game(a.exe, a.rom, tmp / "none", a.port)
    keys = sprites(probe, a.who)
    v = probe.api("image", pack="none", value="@%d/stance/0" % a.who, self=2 * a.who, target=4, pixels=True)
    probe.close()
    colors = colors_of(v)
    bad = 0
    for n, (name, exe, way, file_k, k) in enumerate([x for x in (("before, old way", a.before, "old", 1, 0), ("old way", a.exe, "old", 1, 0), ("4 x, true colours, K = 1", a.exe, "soft", 4, 1),
                                                                 ("4 x, true colours, K = 4", a.exe, "soft", 4, 4), ("6 x, true colours, K = 4", a.exe, "soft", 6, 4), ("4 x, numbered, K = 4", a.exe, "sized", 4, 4)) if x[1]]):
        pack(tmp / ("s%d" % n), a.who, keys, colors, way, file_k)
        times = []
        for again in range(3):
            g = Game(exe, a.rom, tmp / ("s%d" % n), a.port + 1 + n)
            t = time.perf_counter()
            if not begin([(name, g, k)]): print("FAIL the battle did not start"); return 1
            ready = time.perf_counter() - t
            g.live(60, k=k)
            t = time.perf_counter()
            for _ in range(3): f, h = g.live(600, k=k)
            stand = (time.perf_counter() - t) / 1.8
            for r in (0, 1): g.api("write", at=0x7E101E + r * 0x180, bytes=[0, 0x60]); g.api("write", at=0x7E1022 + r * 0x180, bytes=[20, 0, 20, 0])
            g.live(20, DOWN, k=k)
            for _ in range(40):
                g.api("write", at=0x7E1020, bytes=[0, 0x60])
                g.live(4, DOWN | B, k=k); g.live(4, DOWN, k=k)
                if g.api("state")["records"][0]["state"] >= 0xA: break
            each = []
            for tick in range(400):
                t = time.perf_counter()
                g.live(1, k=k)
                if a.control and tick % 50 == 0: time.sleep(.02)                  # a tick that really costs too much
                each.append((time.perf_counter() - t) * 1000)
            times.append(each)
            g.close()
        each = [min(x) for x in zip(*times)]
        each.sort()
        print("%-26s frame %4d x %-4d up to the battle %.1f s; standing %.2f ms a tick; the move: middle %.2f, 99 of 100 %.2f, longest %.2f (the way here included)" % (name, f.shape[1], f.shape[0], ready, stand, each[200], each[395], each[-1]), flush=True)
        bad += k == 4 and (stand > 1000 / 60.0988 or each[395] > 1000 / 60.0988)
    return 1 if bad else 0


def main():
    p = argparse.ArgumentParser()
    p.add_argument("what", choices=["same", "select", "screens", "speed"])
    p.add_argument("--exe", required=True, type=os.path.abspath)
    p.add_argument("--before")
    p.add_argument("--rom", default=str(ROOT / "original" / "yyh.smc"))
    p.add_argument("--port", type=int, default=9110)
    p.add_argument("--who", type=int, default=0)
    p.add_argument("--moves", default="forward.a,down.b,up.a")
    p.add_argument("--part", default="art", choices=["art", "stance", "scene"], help="which pictures of his: the game's sprites, his own poses, the actors of his own scenes")
    p.add_argument("--pads", default="", help="screens: another route, lines of TICK PAD1 PAD2")
    p.add_argument("--ticks", type=int, default=100000, help="screens: no more of the route than that")
    p.add_argument("--shots", help="a folder for the first frames that differ (the game's pictures: not for git)")
    p.add_argument("--control", action="store_true")
    a = p.parse_args()
    for f in (a.exe, a.rom) + ((a.before,) if a.before else ()):
        if not os.path.isfile(f): print("missing:", f); return 77
    if a.shots: os.makedirs(a.shots, exist_ok=True)
    tmp = Path(tempfile.mkdtemp(prefix="yyh-hd-"))
    try: return {"same": same, "select": select, "screens": screens, "speed": speed}[a.what](a, tmp)
    finally:
        for g in Game.running: g.close()
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__": sys.exit(main())
