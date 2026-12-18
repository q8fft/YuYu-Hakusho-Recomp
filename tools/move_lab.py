#!/usr/bin/env python3
"""move_lab.py - the moves of a battle, looked at and measured: what an original does tick by tick, whether the tools that copy one
give back the very same pictures, and whether a new one is built the way the game's are. The rules it holds a new move against are
those of docs/MAKING_MOVES.md; they were measured on all 20 fighters.

    move_lab.py score  @0/down.x                    an original's scenes as a pack writes them: what stands where and when
    move_lab.py parts  @0                           what a fighter's body is put together from: every picture of him in his moves, how long it
                                                    stands alone, what stands beside it and where (in a pack's places) + a sheet
    move_lab.py places @0                           every shot of his special moves in three pictures, with the name a scene's "background",
                                                    "then" or "scene_arrive" gives it: where a new move can be set
    move_lab.py film   MOVE [--packs DIR]           plays it in a real battle -> MOVE.png, a sheet of its pictures with their
                                                    clock, and MOVE.txt, the shots with their times. MOVE: @0/down.x or pack:id
    move_lab.py rebuild [--who 0,1,...] [--moves forward.a,...] [--control]
                                                    every original is copied by the studio's own reader (studio/js/scene.js),
                                                    played as a pack's move and compared with the game: every picture, every tick
    move_lab.py check  MOVE ... --packs DIR         a new move against the rules; exit 1 when one is broken
    move_lab.py check  --control                    moves with each fault built in: every one must be found

Reads the player's cartridge through the program (--exe, else YYH_EXE, else build/release/yyh.exe). What it writes shows the game's pictures:
it goes to --out (else YYH_MOVES_OUT, else build/moves; ignored by git), never into the repository. Exit 77: an instrument is missing.
"""
import argparse, json, os, re, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
OUT = os.environ.get("YYH_MOVES_OUT") or os.path.join(ROOT, "build", "moves")
EXE = os.environ.get("YYH_EXE") or os.path.join(ROOT, "build", "release", "yyh.exe")
PAGES = os.path.join(ROOT, "studio")
DIRS, BUTTONS = ("forward", "back", "up", "down", "down2"), "abxylr"
CODES = [d + "." + b for d in ("forward", "back", "up", "down") for b in "abxy" if d + "." + b != "up.x"]   # up.x is the leap
LAST = 1500                                       # ticks a move may take


def missing(what):
    print("MISSING", what); raise SystemExit(77)


try:
    import release_check as RC
except Exception as e:
    missing("tools/release_check.py (%s)" % e)
BIT = dict(a=RC.A, b=RC.B, x=RC.X, y=RC.Y, l=RC.L, r=RC.R)


def engine(a, packs=None):
    if not os.path.exists(a.exe): missing(a.exe)
    if not os.path.exists(RC.ROM): missing(RC.ROM)
    g = RC.Engine(a.exe, packs)
    g.packs = packs and os.path.abspath(packs).replace("\\", "/")
    g("run", ticks=120)
    return g


def battle(g, fighter, opponent, pack=None):
    """a battle of two players, both with full gauges, at its first moment"""
    now = {"name": "P", "fighter": fighter, "opponent": opponent, "players": 2, "stage": 0, "power": {"fighter": 20, "opponent": 20}, "spirit": {"fighter": 20, "opponent": 20}}
    doc = dict(pack or {}, yyh_pack=2, id="preview", name="preview", order=9999)
    doc["battles"] = {"now": now}
    m = g("load", **{"with": json.dumps(doc)}, **({"packs": g.packs} if g.packs else {}))
    if m["errors"]: raise SystemExit("FAIL the pack has errors:\n" + m["messages"])
    g("start", what="preview:now")
    g("run", ticks=1500, stop={"main": 8, "sub": 2})
    g("run", ticks=12)


def play(g, command, pictures=None, tick=None, side=0, answered=False):
    """the first player (side 1: the second) gives the command in the battle that stands there -> one entry a tick, from its acceptance to its end;
    answered: the other one answers it, as a player would, with his gauge full"""
    d, b = command.split(".")
    back, me, other = d == "back", 0x1000 + 0x180 * side, 0x1180 - 0x180 * side
    turned = lambda k: k & ~(RC.LEFT | RC.RIGHT) | (RC.RIGHT if k & RC.LEFT else 0) | (RC.LEFT if k & RC.RIGHT else 0)
    two = lambda t, mine, his: [t, turned(his), turned(mine)] if side else [t, mine, his]
    if d == "down2": g.put(me + RC.DOWN2, 1)
    g("run", ticks=20, pads=[two(0, RC.HOLD[d], RC.LEFT if back else 0)])
    if back: g.put(other + 0x20, 0x6000); g("run", ticks=4, pads=[two(0, RC.LEFT, RC.LEFT | RC.A)])    # it answers an attack
    log, begun = [], False
    for t in range(LAST):
        if not begun:
            if t > 200: return log
            g.put(me + 0x20, 0x6000)
            if d == "down2": g.put(me + RC.DOWN2, 1)
        if begun and answered and len(log) < 400: g.put(other + 0x20, 0x6000)
        pads = [two(0, 0, RC.LEFT | (RC.B if t % 8 < 4 else 0) if answered else 0)] if begun else [two(0, RC.HOLD[d] | (BIT[b] if t % 8 < 4 else 0), RC.LEFT if back else 0)]
        g("run", ticks=1, pads=pads, **({"every": 1, "out": pictures} if pictures else {}))
        s = g("state")
        begun = begun or s["sub"] != 2 or s["records"][side]["move"] or s["records"][side]["state"] >= 6
        if not begun: continue
        e = dict(scene=s["scene"], part=s["part"], clock=s["clock"], sub=s["sub"], ticks=s["records"][side]["scene_tick"], hp=s["records"][1 - side]["hp"], pieces=g.word(0xC6),
                 sprites=[(o["id"], o["rec"], o["x"], o["y"], o["flip"]) for o in g("where")["sprites"]])
        if pictures: e["picture"] = open(pictures + "_00000.png", "rb").read()
        if tick: tick(e)
        log.append(e)
        if len(log) > 10 and s["main"] == 8 and s["sub"] == 2: break
    return log


# ---- the studio's reader of an original scene ---------------------------------------------------------------------------------
COPIED = {}                                       # which of the game's scenes each one is


def copied(g, work, who, move, part, target):
    """an original scene as the studio opens it, or None when the move has none of that name"""
    r = g("scene", who=2 * who, target=2 * target, move=move, part=part, out=os.path.join(work, "pic").replace("\\", "/"))
    if not r["ok"]: return None
    COPIED[who, move, part] = int(r["id"][1:], 16)
    return opened([dict(r=r, name="@%d" % who, code=move, part=part)])[0]


def opened(asked):
    """the program's answers about scenes, each as the studio's reader writes it into a pack"""
    node = shutil.which("node") or missing("node")
    js = ("import {fromOriginal} from %s; let s = ''; for await (const c of process.stdin) s += c;"
          "process.stdout.write(JSON.stringify(JSON.parse(s).map(q => fromOriginal(q.r, q.name, q.code, q.part))));" % json.dumps("file:///" + os.path.join(PAGES, "js", "scene.js").replace("\\", "/")))
    p = subprocess.run([node, "--input-type=module", "-e", js], input=json.dumps(asked), capture_output=True, text=True, encoding="utf-8")
    if p.returncode: raise SystemExit("FAIL the studio's reader: " + p.stderr[-600:])
    return json.loads(p.stdout)


PARTS = {"scene": ("strike", "strike2", "strike3"), "scene_arrive": ("arrive", "arrive2", "arrive3")}     # after them the game goes on by itself


def copied_move(g, work, who, move, target):
    """the whole move as a pack writes it, every scene of it opened"""
    m = {}
    for key, parts in PARTS.items():
        if move.startswith("back") and key != "scene": continue
        chain = [copied(g, work, who, move, p, target) for p in parts]
        chain = [s for s in chain if s]
        for s, n in zip(chain, chain[1:]): s["then"] = n
        if chain: m[key] = chain[0]
    return m


TURN = {"": 0, "h": 1, "v": 2, "hv": 3, "vh": 3}


def rel(v, b):
    """a value of a key: 12, "+3" and "-3" from the one before, "x2" """
    if not isinstance(v, str): return v
    return b + float(v) if v[0] in "+-" else b * float(v[1:]) if v[0] in "x*" else float(v.replace("=", ""))


def figures(scene, t):
    """what a scene's actors are at its tick t, as the engine reads it (engine/content/scene.c), the user on the left:
    [(picture, who, x, y, turned as on the screen, actor, wide, high, angle)]"""
    out = []
    for n, a in enumerate(scene.get("actors") or []):
        s = dict(x=128, y=64, flip="", hide=False, ease="linear", tremble=0, frame=None, t=0, scale=1, rotate=0)
        s.update({k: v for k, v in a.items() if k in s})
        moves, shots = [], []
        for k in a.get("keys") or []:
            s = dict(s, **{q: rel(v, s[q]) if q in ("x", "y", "rotate") else v for q, v in k.items() if q in s and q != "frame"})
            if not moves or any(q not in ("t", "frame", "every", "times") for q in k): moves.append(dict(s))
            f = k.get("frame")
            if f is None: continue
            while shots and shots[-1][0] >= s["t"]: shots.pop()
            at = s["t"]
            for _ in range(k.get("times", 1) if isinstance(f, list) else 1):
                for q in f if isinstance(f, list) else [f]: shots.append((at, q)); at += k.get("every", 6)
        i = max((i for i, k in enumerate(moves) if k["t"] <= t), default=-1)
        f = [q for at, q in shots if at <= t]
        if i < 0 or not f or moves[i]["hide"]: continue
        k, n2 = moves[i], moves[i + 1] if i + 1 < len(moves) and not moves[i + 1]["hide"] else None
        q = (t - k["t"]) / (n2["t"] - k["t"]) if n2 and n2["t"] > k["t"] else 0
        q = {"hold": 0, "in": q * q, "out": q * (2 - q), "inout": q * q * (3 - 2 * q)}.get(k["ease"], q)
        x, y = k["x"] + ((n2["x"] - k["x"]) * q if n2 else 0), k["y"] + ((n2["y"] - k["y"]) * q if n2 else 0)
        m = k["tremble"] if isinstance(k["tremble"], list) else [k["tremble"], 0]
        if t & 1: x += m[0]; y += m[1]
        v = (scene.get("images") or {}).get(f[-1], f[-1])
        z = [c if isinstance(c, list) else [c, c] for c in (k["scale"], n2["scale"] if n2 else k["scale"])]
        out.append((v, a.get("who", "self"), int((256 - x) // 1), int(y // 1), TURN[k["flip"]] ^ 1, n,
                    z[0][0] + (z[1][0] - z[0][0]) * q, z[0][1] + (z[1][1] - z[0][1]) * q, k["rotate"] + ((n2["rotate"] - k["rotate"]) * q if n2 else 0)))
    return out


def link(m, part):
    """the scene the engine names by `part`: which of the move's four, and how many it has gone over into"""
    s = m.get(("scene", "scene_arrive", "scene_hit", "scene_miss")[part & 15]) if part >= 0 else None
    for _ in range(part >> 4 if part >= 0 else 0): s = s.get("then") if isinstance(s, dict) else None
    return s if isinstance(s, dict) else None


def carried(m, p, q):
    """the copy stands where the original does but for the pixel or two that one kept from the scene before it, which a battle plays
    a tick or two shorter or longer than the studio does"""
    s = link(m, q["part"])
    if not s: return False
    A = sorted((i, x, y, f) for i, rec, x, y, f in p["sprites"] if rec >= 0)
    B = sorted((v.split("/")[1], x, y, f) for v, _, x, y, f, *_ in figures(s, q["clock"]))
    return len(A) == len(B) and all(a[0] == b[0] and a[3] == b[3] and abs(a[1] - b[1]) <= 2 and abs(a[2] - b[2]) <= 2 for a, b in zip(A, B))


def rebuild(a):
    from PIL import Image, ImageChops
    import io
    work = tempfile.mkdtemp(prefix="yyh_move_lab-")
    worst, seen, bad, scenes, near = 0, 0, [], 0, 0
    try:
        for who in a.who:
            target = 2 if who != 2 else 3
            for move in a.moves:
                g = engine(a)
                battle(g, "@%d" % who, "@%d" % target)
                A = play(g, move, work.replace("\\", "/") + "/a")
                m = copied_move(g, work, who, move, target)
                g.close()
                if not A or not m: print("%-12s no such move here" % ("@%d/%s" % (who, move))); continue
                if a.control:                                  # what the reader did before: the left one's places for the one on the right
                    def flip(s):
                        while isinstance(s, dict):
                            for q in s["actors"]:
                                for k in q["keys"]:
                                    if "x" in k: k["x"] = 256 - k["x"]
                            s = s.get("then")
                    for s in m.values(): flip(s)
                g = engine(a)
                battle(g, "@%d" % who, "@%d" % target, {"fighters": {"@%d" % who: {"moves": {move: "copy"}}}, "moves": {"copy": dict(m, base="@%d/%s" % (who, move))}})
                B = play(g, move, work.replace("\\", "/") + "/b")
                g.close()
                own = sum(e["part"] >= 0 for e in B)
                off, kept, full, last = [], 0, 0, False
                # a move that draws lots (13/down.b) goes on in one of several scenes: then only what came before can be compared
                other = [t for t, e in enumerate(A) if e["scene"] and e["scene"] != COPIED.get((who, move, "strike"))] if "scene_arrive" in m and COPIED[who, move, "arrive"] not in {e["scene"] for e in A} else []
                if other: A, B = A[:other[0]], B[:other[0]]
                for t, (p, q) in enumerate(zip(A, B)):
                    if p["picture"] == q["picture"]: last = False; continue
                    beside = carried(m, p, q)                  # the picture a tick after shows what was made in it
                    if p["pieces"] >= 128: full += 1; continue    # the original had no pieces left and leaves bodies out
                    if beside or last: last = beside; kept += 1; continue
                    z = ImageChops.difference(Image.open(io.BytesIO(p["picture"])).convert("RGB"), Image.open(io.BytesIO(q["picture"])).convert("RGB")).convert("L").point(lambda v: 255 if v else 0)
                    n = z.histogram()[255]
                    if n: off.append((t, n, "%06X" % p["scene"], q["part"], q["clock"], z.getbbox()))
                scenes += len(m); seen += own; near += kept
                ok = len(A) == len(B) and not off
                if not ok: bad.append(move)
                worst = max([worst] + [n for _, n, *_ in off])
                print("%-12s %4d ticks, %4d of own scenes: %s" % ("@%d/%s" % (who, move), len(A), own, "the same" + (" up to the end of the blow; then this battle drew another scene than the one copied" if other else "") + (" (%d of them a pixel or two beside: kept from the scene before)" % kept if kept else "") + (" (%d where the original had no sprite pieces left and the copy shows all)" % full if full else "") if ok else "DIFFERENT %d ticks (against %d), worst %d pixels, first %s" % (len(off), len(B), max([0] + [n for _, n, *_ in off]), off[:2])), flush=True)
                if a.keep and off:
                    t = max(off, key=lambda o: o[1])[0]
                    for n, L in (("a", A), ("b", B)): open(os.path.join(a.out, "diff_%d_%s_%s.png" % (who, move, n)), "wb").write(L[t]["picture"])
    finally: shutil.rmtree(work, ignore_errors=True)
    if not seen: print("FAIL no own scene was played"); return 1
    print("%s: %d moves of %d fighters, %d scenes copied, %d ticks of them, %d a pixel or two beside; %d moves differ, at most by %d pixels" % ("control" if a.control else "rebuild", len(a.who) * len(a.moves), len(a.who), scenes, seen, near, len(bad), worst))
    return 1 if bad else 0


# ---- how the game builds its moves: read out of the player's own cartridge, kept beside the other outputs ------------------------
def manner(a, g):
    """{"sprites": {fighter: {name: id}}, "poses": {fighter: [id]}, "scenes": [{f, move, part, id, length, next, messages, sounds,
    ticks: [[[id, w, h, ox, oy, x, y, turned as on the screen, whose], ...], ...]}]}: the bodies of every scene of every move of the 20"""
    import hashlib
    path = os.path.join(a.out, "manner_%s.json" % hashlib.sha1(open(a.exe, "rb").read()).hexdigest()[:10])
    if os.path.exists(path): return json.load(open(path))
    print("reading all moves of the 20 fighters, once (about a minute)", flush=True)
    d, work = {"sprites": {}, "poses": {}, "scenes": []}, tempfile.mkdtemp(prefix="manner_")
    try:
        for f in range(20):
            L = g("sprites", who=2 * f, out=work.replace("\\", "/") + "/s")["sprites"]
            d["sprites"][str(f)] = dict([(k, q["id"]) for q in L for k in q["keys"]] + [(q["id"], q["id"]) for q in L])
            d["poses"][str(f)] = [q["id"] for q in L if any(k.startswith("stance/") for k in q["keys"])]
            for move in CODES:
                for base in ("strike", "arrive"):
                    if base == "arrive" and move.startswith("back"): continue
                    for n in range(1, 8):
                        part = base + (str(n) if n > 1 else "")
                        r = g("scene", who=2 * f, target=4 if f != 2 else 6, move=move, part=part, out=os.path.join(work, "p").replace("\\", "/"))
                        if not r["ok"]: break
                        at = {(o["object"], q["frame"]): [q["id"], q["w"], q["h"], q["ox"], q["oy"]] for o in r["objects"] for q in o["frames"]}
                        d["scenes"].append(dict(f=f, move=move, part=part, id=r["id"], length=r["length"], next=r["next"], messages=r["messages"], sounds=r["sounds"],
                                                ticks=[[at[o[0], o[1]] + [o[2], o[3], o[4] ^ 1, o[7]] for o in t if o[7] >= 0 and (o[0], o[1]) in at] for t in r["ticks"]]))
                        if not r["next"]: break
    finally: shutil.rmtree(work, ignore_errors=True)
    json.dump(d, open(path, "w"))
    return d


ID, W, H, OX, OY, X, Y, TURNED, WHOSE = range(9)


def beside(p, q):
    """how body q stands to body p, whichever way p looks: (dx, dy, turned against it)"""
    dx, dy = q[X] - p[X], q[Y] - p[Y]
    return (-dx if p[TURNED] & 1 else dx, -dy if p[TURNED] & 2 else dy, p[TURNED] ^ q[TURNED])


class Manner:
    """what the scenes of the game say of each sprite"""
    def __init__(self, d):
        self.d, self.together, self.alone, self.part, self.follows, self.peopled = d, {}, {}, {}, set(), set()        # part: {id: {"strike": ticks at most, ...}}
        whole = {}
        for s in d["scenes"]: k = s["f"], s["move"]; whole[k] = whole.get(k, 0) + max(1, s["length"]) + LOADING
        self.lasts = {b: (min(l), max(l)) for b in ("forward", "back", "up", "down") for l in [[t for (_, m), t in whole.items() if m.startswith(b)]]}
        for s in d["scenes"]:
            run, before, n = {}, None, {}
            if any(s["ticks"]): self.peopled.add("@%d/%s%s" % (s["f"], s["move"], "" if s["part"] == "strike" else "/" + s["part"]))
            for t in s["ticks"]:
                for k in {p[ID] for p in t}: n[k] = n.get(k, 0) + 1
                for i, p in enumerate(t):
                    for j, q in enumerate(t):
                        if i != j: self.together.setdefault((p[ID], q[ID]), set()).add(beside(p, q))
                if len(t) == 1: k = t[0][ID]; run[k] = run.get(k, 0) + 1; self.alone[k] = max(self.alone.get(k, 0), run[k])
                now = {p[ID] for p in t}
                if before and now != before: self.follows |= {(x, y) for x in before for y in now}
                before = now or before
            for k, c in n.items():
                z = self.part.setdefault(k, {}); b = s["part"].rstrip("234567"); z[b] = max(z.get(b, 0), c)

    def stands(self, p, q):
        """None: the game never shows the two together; else how far the place is from the nearest it has them in"""
        k = self.together.get((p[ID], q[ID]))
        if not k: return None
        x, y, t = beside(p, q)
        return min([max(abs(x - u), abs(y - v)) for u, v, w in k if w == t] or [999])


# ---- a pack's move ------------------------------------------------------------------------------------------------------------
def packs_of(a):
    out = dict(getattr(a, "docs", None) or {})
    if a.packs:
        for n in sorted(os.listdir(a.packs)):
            f = os.path.join(a.packs, n, "pack.json")
            if os.path.exists(f): d = json.loads(re.sub(r'("(?:[^"\\]|\\.)*")|//[^\n]*|/\*.*?\*/', lambda q: q[1] or "", open(f, encoding="utf-8-sig").read(), flags=re.S)); out[d.get("id", n)] = d
    return out


class Mine:
    """a move by its name: "@0/down.x", or "pack:id" with --packs"""
    def __init__(self, a, name):
        self.name, self.packs, self.pack = name, packs_of(a), None
        self.v, self.doc, at = {}, {}, name
        chain = []
        while not at.startswith("@"):
            pack, _, i = at.rpartition(":")
            pack = pack or self.pack
            doc = self.packs.get(pack) or {}
            if i not in (doc.get("moves") or {}): raise SystemExit("FAIL there is no move %s (--packs %s)" % (at, a.packs))
            if not chain: self.doc, self.pack, self.id = doc, pack, i
            chain.append(doc["moves"][i]); pack0 = pack
            at = doc["moves"][i].get("base") or "@0/down.b"
            if not at.startswith("@") and ":" not in at: at = pack0 + ":" + at
        self.origin = at
        self.kind, self.code = int(at[1:].split("/")[0]), at.split("/")[1]
        for v in reversed(chain): self.v.update(v)
        self.user = None                                  # the fighter of the pack who has it, or its origin
        for i, f in (self.doc.get("fighters") or {}).items():
            for m in (f.get("moves") or {}).values():
                if (m == getattr(self, "id", None) or isinstance(m, list) and any(x.get("use") == self.id for x in m)) and not self.user: self.user = i
        self.body = self.kind
        if self.user:
            b = self.user
            while not b.startswith("@"): b = (self.doc["fighters"].get(b) or {}).get("base") or "@0"
            self.body = int(b[1:])

    def shots(self):
        """[(where, scene)]: its scenes in their order; a scene of the game's stands as its name"""
        out = []
        for k in ("scene", "scene_arrive", "scene_hit", "scene_miss"):
            v, n = self.v.get(k), 0
            while v is not None and n < 8:
                at = k + ("" if not n else " > %d" % (n + 1))
                if isinstance(v, str) and not v.startswith("@"): v = (self.doc.get("scenes") or {}).get(v)
                if v is None: break
                out.append((at, v))
                if isinstance(v, str): break
                v, n = v.get("then"), n + 1
        return out

    def start(self, g, opponent, side=0):
        """the battle it is tried in -> the command that gives it"""
        if self.name.startswith("@"): battle(g, *(("@%d" % self.kind, opponent)[::-1] if side else ("@%d" % self.kind, opponent))); return self.code
        d = self.code.split(".")[0]
        battle(g, *(("preview:me", opponent)[::-1] if side else ("preview:me", opponent)), {"fighters": {"me": {"base": "%s:%s" % (self.pack, self.user) if self.user and not self.user.startswith("@") else "@%d" % self.body, "name": "Me", "moves": {d + ".r": self.name}}}})
        return d + ".r"


def film(a, g=None, quiet=False):
    """plays it in a battle: a sheet of its pictures and the list of its shots"""
    import io
    from PIL import Image, ImageDraw
    out = []
    for name in a.names:
        m, own = Mine(a, name), g is None
        e = engine(a, a.packs) if own else g
        work = tempfile.mkdtemp(prefix="film_")
        try:
            command = m.start(e, "@%d" % a.opponent, a.side - 1)
            L = play(e, command, work.replace("\\", "/") + "/f", side=a.side - 1, answered=getattr(a, "answered", False))
        finally:
            shutil.rmtree(work, ignore_errors=True)
            if own: e.close()
        if not any(x["scene"] for x in L): raise SystemExit("FAIL %s was not carried out" % name)
        shots = []
        for t, x in enumerate(L):
            k = (x["scene"], x["part"]) if x["scene"] and x["sub"] == 6 else None
            if not shots or shots[-1]["k"] != k: shots.append(dict(k=k, t=t, n=0, still=0, run=0, last=None, ids=[]))
            z = shots[-1]
            z["n"] += 1
            p = Image.open(io.BytesIO(x["picture"])).convert("RGB")
            k = p.width // 256                        # finer pictures make a finer screen
            p = p.crop((0, 17 * k, 256 * k, 110 * k))
            b = p.tobytes()
            dark = max(hi for _, hi in p.getextrema()) < 24
            z["run"] = z["run"] + 1 if b == z["last"] and not dark else 0
            z["last"], z["still"] = b, max(z["still"], z["run"])
            for q in x["sprites"]:
                if q[1] >= 0 and q[0] not in z["ids"]: z["ids"].append(q[0])
        rows = ["%s: %d ticks" % (name, len(L)), "  from  ticks  longest still  scene"]
        for z in shots:
            part = z["k"] and z["k"][1]
            what = "-" if not z["k"] else ("own %s%s" % (("scene", "arrive", "hit", "miss")[part & 15], " > %d" % ((part >> 4) + 1) if part >> 4 else "") if part >= 0 else "#%06X" % z["k"][0])
            rows.append("  %4d  %5d  %13d  %-14s %s" % (z["t"], z["n"], z["still"], what, " ".join(z["ids"][:10])))
        if not quiet:
            w, h, cols, every = 256, 152, 6, max(4, len(L) // (a.cells or 48) or 1)
            at = sorted(set(list(range(0, len(L), every)) + [z["t"] for z in shots if z["k"]] + [z["t"] + z["n"] - 1 for z in shots if z["k"]]))
            sheet = Image.new("RGB", (cols * (w + 4), (len(at) + cols - 1) // cols * (h + 14)), (40, 40, 48))
            draw = ImageDraw.Draw(sheet)
            for i, t in enumerate(at):
                x, y = i % cols * (w + 4), i // cols * (h + 14)
                sheet.paste(Image.open(io.BytesIO(L[t]["picture"])).convert("RGB").resize((256, 224)).crop((0, 0, 256, h)), (x, y + 12))
                z = [q for q in shots if q["t"] <= t][-1]
                draw.text((x + 2, y), "%d  shot %s  +%d" % (t, "-" if not z["k"] else "%06X" % z["k"][0] if z["k"][1] < 0 else "own %d%s" % (z["k"][1] & 15, ">%d" % ((z["k"][1] >> 4) + 1) if z["k"][1] >> 4 else ""), t - z["t"]), fill=(255, 255, 160))
            f = os.path.join(a.out, name.replace("@", "").replace("/", "_").replace(":", "_") + ("_side2" if a.side == 2 else "") + ("_answered" if getattr(a, "answered", False) else ""))
            sheet.save(f + ".png"); open(f + ".txt", "w", encoding="utf-8").write("\n".join(rows) + "\n")
            print("\n".join(rows)); print("  -> %s.png" % f.replace("\\", "/"))
        out.append((name, shots))
    return 0 if not quiet else out


def parts(a):
    """the pictures a fighter's moves are put together from, and how"""
    from PIL import Image, ImageDraw
    g = engine(a)
    try:
        d = manner(a, g)
        for name in a.names:
            who = int(name[1:].split("/")[0])
            base = os.path.join(a.out, "parts_%d" % who).replace("\\", "/")
            L = {q["id"]: q for q in g("sprites", who=2 * who, out=base)["sprites"]}
            uses, alone, pairs, levels = {}, {}, {}, {}
            for s in d["scenes"]:
                if s["f"] != who: continue
                solo = {}
                for t in s["ticks"]:
                    his = [q for q in t if q[WHOSE] == 0 and q[ID] in L]
                    for p in his:
                        u = uses.setdefault(p[ID], {}); k = s["move"] + ("" if s["part"] == "strike" else "/" + s["part"]); u[k] = u.get(k, 0) + 1
                        for q in his:
                            if q is not p: k = beside(p, q); z = pairs.setdefault((p[ID], q[ID]), {}); z[k] = z.get(k, 0) + 1
                    if len(t) == 1 and his: solo[his[0][ID]] = solo.get(his[0][ID], 0) + 1
                for k, n in solo.items(): alone[k] = max(alone.get(k, 0), n)
            poses = d["poses"][str(who)]
            ids = [i for i in L if i in uses or i in poses]
            print("@%d: %d pictures. Places are a pack's: the user on the right, looking left" % (who, len(ids)))
            for i in ids:
                q = L[i]
                print("  self/%s  %d x %d, origin (%d, %d)%s" % (i, q["w"], q["h"], q["ox"], q["oy"], ", the arena's pose " + next(k[7:] for k in q["keys"] if k.startswith("stance/")) if i in poses else ""))
                if i in uses: print("      in %s; alone for %d ticks at most" % (", ".join("%s (%d)" % x for x in sorted(uses[i].items(), key=lambda x: -x[1])[:8]), alone.get(i, 0)))
                for (p, k), z in sorted(pairs.items()):
                    if p == i: print("      with %s %s" % (k, ", ".join("(%+d, %+d)%s for %d" % (x, y, " turned " + {1: "h", 2: "v", 3: "hv"}[t] if t else "", n) for (x, y, t), n in sorted(z.items(), key=lambda v: -v[1])[:4])))
            sheet = Image.new("RGB", (8 * 170, (len(ids) + 7) // 8 * 150), (70, 70, 90)); draw = ImageDraw.Draw(sheet)
            for n, i in enumerate(ids):
                x, y = n % 8 * 170, n // 8 * 150
                p = Image.open("%s_%s.png" % (base, i[1:])).convert("RGBA"); p.thumbnail((166, 120)); sheet.paste(p, (x + 2, y + 26), p)
                draw.text((x + 2, y + 2), "%s  %d ticks alone" % (i, alone.get(i, 0)), fill=(255, 255, 160))
                draw.text((x + 2, y + 13), " ".join(sorted(uses.get(i, {}), key=lambda k: -uses[i][k])[:2]) or "pose", fill=(200, 255, 255))
            sheet.save(base + ".png"); print("  -> %s.png" % base)
            for i in L:
                if os.path.exists("%s_%s.png" % (base, i[1:])): os.remove("%s_%s.png" % (base, i[1:]))
    finally: g.close()
    return 0


def places(a):
    """the shots of a fighter's special moves as places for new ones"""
    import io
    from PIL import Image, ImageDraw
    for name in a.names:
        who, cells, lines = int(name[1:].split("/")[0]), [], []
        for move in [c for c in CODES if c[:2] in ("do", "up")]:
            g, work = engine(a), tempfile.mkdtemp(prefix="places_")
            try:
                named = {}
                for part in [p for l in PARTS.values() for p in l] + ["arrive4", "arrive5"]:
                    r = g("scene", who=2 * who, target=2 * (a.opponent if a.opponent != who else 3), move=move, part=part, out=work.replace("\\", "/") + "/p")
                    if r["ok"]: named[int(r["id"][1:], 16)] = "@%d/%s%s" % (who, move, "" if part == "strike" else "/" + part)
                battle(g, "@%d" % who, "@%d" % (a.opponent if a.opponent != who else 3))
                L, runs = play(g, move, work.replace("\\", "/") + "/f"), []
                for t, e in enumerate(L):
                    if not e["scene"] or e["sub"] != 6: continue
                    if not runs or runs[-1][0] != e["scene"]: runs.append([e["scene"], []])
                    runs[-1][1].append(e)
                for scene, l in runs:
                    if scene not in named and not cells: continue
                    label = named.get(scene) or "#%06X" % scene
                    bodies = sorted({q[0] for e in l for q in e["sprites"] if q[1] >= 0})
                    lines.append("%-22s %3d ticks  %s" % (label, len(l), " ".join(bodies) or "no body"))
                    for f in (.2, .55, .9): cells.append((label, int(f * len(l)), l[int(f * len(l))]["picture"]))
            finally: g.close(); shutil.rmtree(work, ignore_errors=True)
        sheet = Image.new("RGB", (6 * 260, (len(cells) + 5) // 6 * 112), (40, 40, 48)); draw = ImageDraw.Draw(sheet)
        for i, (label, t, p) in enumerate(cells):
            x, y = i % 6 * 260, i // 6 * 112
            sheet.paste(Image.open(io.BytesIO(p)).convert("RGB").resize((256, 224)).crop((0, 14, 256, 112)), (x, y + 12)); draw.text((x + 2, y), "%s +%d" % (label, t), fill=(255, 255, 160))
        f = os.path.join(a.out, "places_%d" % who); sheet.save(f + ".png"); open(f + ".txt", "w").write("\n".join(lines) + "\n")
        print("\n".join(lines)); print("  -> %s.png" % f.replace("\\", "/"), flush=True)
    return 0


def score(a):
    """an original as a pack writes it, and in words"""
    g, work = engine(a), tempfile.mkdtemp(prefix="score_")
    try:
        for name in a.names:
            if not name.startswith("@"): raise SystemExit("FAIL score reads the game's own moves: @0/down.x")
            who, move = int(name[1:].split("/")[0]), name.split("/")[1]
            m = copied_move(g, work, who, move, a.opponent if a.opponent != who else 3)
            f = os.path.join(a.out, "score_%d_%s" % (who, move))
            json.dump({"moves": {"copy": dict(m, base=name)}}, open(f + ".json", "w", encoding="utf-8"), ensure_ascii=False, indent=1)
            print("%s -> %s.json" % (name, f.replace("\\", "/")))
            for k in ("scene", "scene_arrive"):
                s, n = m.get(k), 1
                while isinstance(s, dict):
                    print("  %s%s: length %d, %s" % (k, " > %d" % n if n > 1 else "", s["length"], s["background"]))
                    for x in [s.get("message")] if s.get("message") and not isinstance(s["message"], list) else s.get("message") or []: print("    text %s from %d for %s" % (x.get("message", x.get("text")), x["t"], x.get("ticks")))
                    for q in s["actors"]:
                        print("    %s%s" % (q["who"], " (in front of the effects)" if q.get("front") else ""))
                        for i in q["keys"]:
                            print("      %4d %s%s%s%s" % (i["t"], (" ".join(s["images"].get(x, x).split("/")[1] for x in (i["frame"] if isinstance(i["frame"], list) else [i["frame"]])) + (" every %d" % i["every"] if "every" in i else "")).ljust(10) if "frame" in i else " " * 10,
                                  " (%g, %g)" % (i["x"], i["y"]) if "x" in i else "", " " + i["ease"] if "ease" in i else "", "".join(" %s=%s" % (z, i[z]) for z in ("flip", "row", "level", "tremble", "hide") if z in i)))
                    s, n = s.get("then"), n + 1
    finally: g.close(); shutil.rmtree(work, ignore_errors=True)
    return 0


# ---- a new move against the rules ---------------------------------------------------------------------------------------------------
LOADING = 45                                      # a shot goes on after its "length" while the game makes the next one ready: 35-48 ticks
# how long a picture stands with nothing in it changing, in 209 shots of 60 moves: a punch's never more than 2 ticks, half of all others' not
# at all or 4; 28 is passed by 7 of 69 shots of special moves (five of them fighter 14's), the longest of all is 89
STILL, STANDS = {"forward": 12}, 28
NEVER = 90
NAMES = {"subject": "one fighter in a shot", "parts": "the parts of a body stand as the game puts them together", "alone": "no loose part",
         "seen": "what a shot shows can be seen", "size": "sprites of the game keep their size and are never turned by an angle", "swap": "pictures follow one another as in the game",
         "still": "something always moves", "stands": "seldom stands a picture of the game so long", "shots": "the blow has its shot of arrival", "empty": "every shot shows a body", "pose": "a standing figure is not mixed with a near one",
         "role": "a picture is used for what the game uses it", "length": "a move lasts as long as the game's", "text": "a text can be read", "sound": "it can be heard"}
WARNS = {"stands", "pose", "role", "length", "text", "sound"}


def judge(m, know, shots):
    """[(rule, where, what is wrong)] of a pack's move; shots: what film() saw of it, or None"""
    bad, kinds = [], {"self": str(m.body), "target": None}
    poses = {x for l in know.d["poses"].values() for x in l}
    total, heard = 0, False

    def ident(v, who):                            # the number of a sprite of the game; None: the pack's own drawing
        if not isinstance(v, str) or "/" not in v: return None
        w, _, rest = v.partition("/")
        f = w[1:] if w.startswith("@") else kinds.get(w)
        if f is None: return rest if rest.startswith("#") else None
        return know.d["sprites"].get(f, {}).get(rest)

    sizes = {}
    for s in know.d["scenes"]:
        for t in s["ticks"]:
            for q in t: sizes.setdefault(q[ID], q[W:X])
    mine = m.shots()
    for at, s in mine:
        if isinstance(s, str): heard = True; continue          # one of the game's as it is
        end = int(s.get("length") or 60) + LOADING
        bodies, whose, alone, off, unseen, time, swaps, before = 0, set(), {}, {}, {}, {}, {}, {}
        fx = s.get("effects")
        heard |= fx == "all" or isinstance(fx, list) and "sounds" in fx or any(e.get("sound") is not None for e in s.get("events") or [])
        grown = set()
        for t in range(1, end):
            F, L = figures(s, t), []
            for v, who, x, y, turned, n, sx, sy, angle in F:
                k = ident(v, who)
                name = k or (v if isinstance(v, str) else json.dumps(v))
                if k and (abs(sx - 1) > .01 or abs(sy - 1) > .01 or abs(angle) > .5): grown.add(k)
                body = k in know.part or k in poses if k else True                     # a sprite the game shows as a body, or the pack's own
                if not body: continue
                w, h, ox, oy = sizes.get(k, (0, 0, 0, 0))
                whose.add(who)
                L.append([k, w, h, ox, oy, x, y, turned, 0])
                time[n, name] = time.get((n, name), 0) + 1
                if k:
                    x0, y0 = x - (w - ox if turned & 1 else ox), y - (h - oy if turned & 2 else oy)
                    part = max(0, min(256, x0 + w) - max(0, x0)) * max(0, min(111, y0 + h) - max(16, y0)) / max(1, w * h)
                    if part < .05: unseen[n, name] = unseen.get((n, name), 0) + 1
                if n in before and before[n] != name and k: swaps.setdefault(n, []).append((before[n], name))
                before[n] = name
            bodies = max(bodies, len(L))
            game = [q for q in L if q[ID]]
            if len(L) == 1 and game: alone[game[0][ID]] = alone.get(game[0][ID], 0) + 1
            for i, p in enumerate(game):
                for q in game[i + 1:]:
                    if p[ID] == q[ID]: continue
                    off.setdefault((p[ID], q[ID]), []).append(know.stands(p, q))
            if len({q[ID] in poses for q in game}) == 2: off.setdefault("pose", []).append(1)
        total += end
        if len(whose) > 1: bad.append(("subject", at, "it shows the one who strikes and the other one together"))
        if not bodies and (not fx or s.get("background") in know.peopled): bad.append(("empty", at, "no body stands in it" + (": the game has one before this background" if fx else " and nothing of its background plays")))
        for k, l in off.items():
            if k == "pose": bad.append(("pose", at, "a pose of the arena stands beside a near picture for %d ticks" % len(l))); continue
            none, near = sum(v is None for v in l), sum(v is not None and v <= 4 for v in l)
            if none: bad.append(("parts", at, "%s and %s are never together in the game (here %d ticks)" % (*k, none)))
            elif near < len(l) / 2: bad.append(("parts", at, "%s and %s are %s pixels from where the game has them, %d of %d ticks" % (*k, min(l), len(l) - near, len(l))))
        for k, n in alone.items():
            if n > max(12, know.alone.get(k, 0) + LOADING) and know.alone.get(k, 0) < 12: bad.append(("alone", at, "%s stands alone for %d ticks; in the game it is a part of a body" % (k, n)))
        for (n, k), c in unseen.items():
            if c > 16 and c == time[n, k]: bad.append(("seen", at, "%s (figure %d) lies outside the window all of its %d ticks" % (k, n + 1, c)))
        for k in sorted(grown): bad.append(("size", at, "%s is made larger, smaller or turned" % k))
        for n, l in swaps.items():
            strange = [x for x in l if x not in know.follows]
            if len(strange) > 2: bad.append(("swap", at, "figure %d changes %d times between pictures the game never shows in turn (%s, %s)" % (n + 1, len(strange), *strange[0])))
        if at.startswith("scene_arrive"):
            for (n, k), c in time.items():
                z = know.part.get(k) or {}
                if "strike" in z and z.get("arrive", 0) < 30 and c > z.get("arrive", 0) + LOADING: bad.append(("role", at, "the game shows %s before the blow; in it for %d ticks at most, here %d" % (k, z.get("arrive", 0), c)))
        text = s.get("message")
        for x in text if isinstance(text, list) else [text] if text else []:
            if isinstance(x, dict) and (x.get("text") or x.get("message")) and x.get("ticks", s.get("length", 60)) < 25: bad.append(("text", at, "a text stands for %d ticks only; the game's shortest for 30" % x["ticks"]))
    own = [at for at, s in mine if not isinstance(s, str)]
    if own and m.code.split(".")[0] in ("forward", "down", "down2") and not any(at.startswith("scene_arrive") for at, _ in mine):
        bad.append(("shots", "scene_arrive", "there is none: the last picture of the blow stands still until the other one is hit"))
    if own and not heard: bad.append(("sound", "the whole move", "no sound of the background and none of its own"))
    kind = m.code.split(".")[0].rstrip("2")
    least, most = know.lasts[kind]
    if own and not any(isinstance(s, str) for _, s in mine) and not least <= total <= most: bad.append(("length", "the whole move", "its own shots last %d ticks; the game's %s %d to %d" % (total, kind, least, most)))
    for z in shots or []:
        if z["k"] and z["k"][1] >= 0 and z["still"] > STILL.get(kind, STANDS):
            part = z["k"][1]
            bad.append(("still" if z["still"] >= (NEVER if kind not in STILL else 0) else "stands", ("scene", "scene_arrive", "scene_hit", "scene_miss")[part & 15] + (" > %d" % ((part >> 4) + 1) if part >> 4 else ""), "nothing in the picture changes for %d of its %d ticks" % (z["still"], z["n"])))
    return bad


def check(a):
    g = engine(a, a.packs)
    try: know = Manner(manner(a, g))
    finally: g.close()
    if a.control: return control(a, know)
    wrong = 0
    for name in a.names:
        m = Mine(a, name)
        b = argparse.Namespace(**dict(vars(a), names=[name]))
        bad = judge(m, know, film(b, quiet=True)[0][1])
        for k, at, what in bad: print("%s %s: %s: %s [%s]" % ("warn" if k in WARNS else "FAIL", name, at, what, NAMES[k]))
        n = sum(k not in WARNS for k, *_ in bad)
        wrong += n > 0
        print("%s %s: %d rules broken, %d to look at" % ("FAIL" if n else "ok  ", name, n, len(bad) - n))
    return 1 if wrong else 0


def control(a, know):
    """the game's own moves, written as a pack writes them, break no rule; a sound move with one fault built in breaks that rule"""
    import copy
    g, work, wrong, warned = engine(a), tempfile.mkdtemp(prefix="check_"), [], {}
    try:
        moves = 0
        for f in range(20):
            asked, at = [], []
            for move in CODES:
                for key, parts in PARTS.items():
                    if move.startswith("back") and key != "scene": continue
                    for part in parts:
                        r = g("scene", who=2 * f, target=4 if f != 2 else 6, move=move, part=part, out=os.path.join(work, "p").replace("\\", "/"))
                        if not r["ok"]: break
                        asked.append(dict(r=r, name="@%d" % f, code=move, part=part)); at.append((move, key))
                        if not r["next"]: break
            doc, last = {"id": "lab", "moves": {}}, {}
            for (move, key), s in zip(at, opened(asked)):
                m = doc["moves"].setdefault(move.replace(".", "_"), {"base": "@%d/%s" % (f, move)})
                if (move, key) in last: last[move, key]["then"] = s
                else: m[key] = s
                last[move, key] = s
            for i in doc["moves"]:
                moves += 1
                for k, where, what in judge(Mine(argparse.Namespace(packs=None, docs={"lab": doc}), "lab:" + i), know, None):
                    if k in WARNS: warned[k] = warned.get(k, 0) + 1
                    else: wrong.append(k); print("  @%d/%s %s: %s [%s]" % (f, i.replace("_", "."), where, what, NAMES[k]))
        print("%s the game's own %d moves: %d break a rule; to look at: %s" % ("FAIL" if wrong else "ok  ", moves, len(wrong), ", ".join("%s %d" % x for x in sorted(warned.items())) or "none"), flush=True)
        good = dict(copied_move(g, work, 0, "down.b", 2), base="@0/down.b")
    finally: g.close(); shutil.rmtree(work, ignore_errors=True)

    def who(s, sprite): return [q for q in s["actors"] if any(s["images"].get(k.get("frame"), "").endswith(sprite) for k in q["keys"] if isinstance(k.get("frame"), str))]
    def each(q, f):
        for k in q["keys"]: f(k)
    BODY, FIST = "#879920", "#87971A"
    def subject(m): m["scene"]["actors"].append({"who": "target", "keys": [{"t": 1, "frame": "target/stance/0", "x": 60, "y": 112}]})
    def apart(m):
        for q in who(m["scene_arrive"], FIST): each(q, lambda k: "x" in k and k.update(x=k["x"] + 40))
    def stranger(m): m["scene_arrive"]["actors"].append({"who": "self", "keys": [{"t": 1, "frame": "@0/#838E55", "x": 150, "y": 100}]})
    def alone(m): m["scene_arrive"]["actors"] = who(m["scene_arrive"], FIST)
    def seen(m):
        for q in who(m["scene_arrive"], FIST): each(q, lambda k: "y" in k and k.update(y=k["y"] + 110))
    def size(m):
        for q in who(m["scene_arrive"], FIST): q["keys"][0]["scale"] = 1.5
    def swap(m): m["scene"]["actors"] = [{"who": "self", "keys": [{"t": 1, "frame": ["@0/#87998D", "@0/#838E9E"], "every": 5, "times": 12, "x": 128, "y": 112}]}]
    def shots(m): m.pop("scene_arrive")
    def empty(m): m["scene_arrive"]["actors"] = []
    def pose(m): m["scene"]["actors"].append({"who": "self", "keys": [{"t": 1, "frame": "self/stance/0", "x": 180, "y": 112}]})
    def role(m): m["scene_arrive"]["actors"] = copy.deepcopy(m["scene"]["actors"])
    def length(m): m["scene"]["length"] = 800
    def text(m): m["scene_arrive"]["message"] = {"t": 5, "ticks": 8, "text": "now"}
    def sound(m):
        for s in (m["scene"], m["scene_arrive"]): s["effects"] = ["layers", "sprites"]
    def still(m):
        for s in (m["scene"], m["scene_arrive"]):
            s.pop("effects"); s["background"] = "@0/forward.a"
            for q in s["actors"]: q["keys"] = q["keys"][:1]
    doc, faults = {"id": "lab", "yyh_pack": 2, "name": "lab", "moves": {"good": good}}, dict(subject=subject, parts=apart, alone=alone, seen=seen, size=size, swap=swap, shots=shots, empty=empty, pose=pose, role=role, length=length, text=text, sound=sound, still=still)
    faults["parts "] = stranger
    for i, f in faults.items(): m = copy.deepcopy(good); f(m); doc["moves"][i.replace(" ", "2")] = m
    folder = tempfile.mkdtemp(prefix="lab_")
    try:
        os.mkdir(os.path.join(folder, "lab")); json.dump(doc, open(os.path.join(folder, "lab", "pack.json"), "w", encoding="utf-8"))
        b = argparse.Namespace(**dict(vars(a), packs=folder))
        for i in ["good"] + list(faults):
            name = "lab:" + i.replace(" ", "2")
            bad = judge(Mine(b, name), know, film(argparse.Namespace(**dict(vars(b), names=[name])), quiet=True)[0][1] if i in ("good", "still") else None)
            found = {k for k, *_ in bad}
            ok = not found if i == "good" else i.strip() in found
            if not ok: wrong.append(i)
            print("%s %-8s %s" % ("ok  " if ok else "FAIL", i, "breaks nothing" if not found else "; ".join("%s: %s" % (k, what) for k, _, what in bad if i == "good" or k == i.strip()) or "not found, but %s" % ", ".join(sorted(found))), flush=True)
    finally: shutil.rmtree(folder, ignore_errors=True)
    print("control: %s" % ("FAIL" if wrong else "the game's moves pass and each of the %d faults is found" % len(faults)))
    return 1 if wrong else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=("parts", "places", "score", "film", "rebuild", "check"))
    p.add_argument("names", nargs="*", metavar="MOVE", help="@0/down.x or pack:id")
    p.add_argument("--packs", help="a folder of packs")
    p.add_argument("--opponent", type=int, default=2)
    p.add_argument("--side", type=int, default=1, choices=(1, 2), help="film: the player who strikes")
    p.add_argument("--answered", action="store_true", help="film: the other one answers the blow")
    p.add_argument("--cells", type=int, help="about so many pictures in a sheet")
    p.add_argument("--exe", default=EXE, type=os.path.abspath)
    p.add_argument("--out", default=OUT)
    p.add_argument("--pages", default=PAGES, help="the studio whose reader copies the originals")
    p.add_argument("--who", default="0", type=lambda s: [int(x) for x in s.split(",")])
    p.add_argument("--moves", default=CODES, type=lambda s: s.split(","))
    p.add_argument("--keep", action="store_true", help="the worst pictures of each difference")
    p.add_argument("--control", action="store_true")
    a = p.parse_args()
    globals()["PAGES"] = os.path.abspath(a.pages)
    out, mine = os.path.abspath(a.out).lower(), os.path.join(ROOT, "build").lower() + os.sep    # build/ is what git ignores
    if out.startswith(ROOT.lower() + os.sep) and not out.startswith(mine): p.error("--out must not lie in the repository, unless under build/")
    os.makedirs(a.out, exist_ok=True)
    if a.what != "rebuild" and not a.names and not a.control: p.error("which move?")
    return dict(parts=parts, places=places, score=score, film=film, rebuild=rebuild, check=check)[a.what](a)


if __name__ == "__main__":
    sys.exit(main())
