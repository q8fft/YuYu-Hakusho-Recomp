#!/usr/bin/env python3
"""pack_faults.py - packs and saved states that once stopped the game, were cut short without a word or came back wrong: each as a small
made-up pack, played by the program. Every case says what it saw; `judge` says what is wrong with that.

    pack_faults.py run     [--exe EXE] [--only C1,X4,...]  exit 0: every case holds
    pack_faults.py words   [--exe EXE]                     the words of the format are the same in the engine's table, in its sources, in
                                                           the studio's lists and in docs/CONTENT_FORMAT.md
    pack_faults.py state12 --old EXE [--exe EXE]           a state that version 1.2 (EXE) wrote goes on as it does there
    pack_faults.py damage --minutes 60 --exe GUARDED [--seed N]   packs, pictures, sounds and states damaged at random, for a program built with
                                                           cmake -DYYH_GUARD=ON (it ends at the first access beside a block of memory or a
                                                           list). Nothing may end it, hold it up or stop the game. One process. What did is
                                                           written to --keep DIR with the seed. --control: the planted access is found
    pack_faults.py run|words --control                     run: what version 1.2 showed (tests/pack_faults_1_2.json, written by `run --exe
                                                           <1.2> --write FILE`) is judged; words: a word is taken out of each place. Every
                                                           case must be found faulty

Nothing here holds game data. Exit 0 held, 1 not, 77 an instrument is missing. About 6 minutes."""
import argparse, array, ctypes, glob, json, math, os, random, re, shutil, struct, subprocess, sys, tempfile, threading, time, wave, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.environ.get("YYH_ROM") or os.path.join(ROOT, "original", "yyh.smc")
OLD = os.path.join(ROOT, "tests", "pack_faults_1_2.json")
B, Y, SELECT, START, UP, DOWN, LEFT, RIGHT, A, X, L, R = (0x8000 >> k for k in range(12))
HP = (0x101E, 0x119E)
SCROLL = 0xA2


def missing(what): print("MISSING", what); raise SystemExit(77)
class Died(Exception): pass


class Engine:
    def __init__(self, exe, work, packs=None, limit=180, env=None, more=()):
        self.err = open(os.path.join(work, "stderr.txt"), "w+b")
        self.p = subprocess.Popen([exe, "--rom", ROM, "--serve"] + (["--packs", packs] if packs else []) + list(more), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err, cwd=work, env={**os.environ, **(env or {})})
        self.killed = False
        self.late = threading.Timer(limit, self.stop)
        self.late.daemon = True
        self.late.start()

    def stop(self): self.killed = True; self.p.kill()

    def __call__(self, cmd, **kw):
        try:
            self.p.stdin.write((json.dumps(dict(cmd=cmd, **kw), ensure_ascii=False) + "\n").encode())
            self.p.stdin.flush()
            line = self.p.stdout.readline()
        except OSError: line = b""
        if not line:
            self.p.wait(30)
            self.err.seek(0)
            raise Died("no end after its time" if self.killed else "the program ended: %#x %s" % (self.p.returncode & 0xFFFFFFFF, self.err.read()[-300:].decode("utf-8", "replace").strip()))
        return json.loads(line.decode("utf-8", "replace"))

    def word(self, at): b = self("read", at=0x7E0000 + at, n=2)["bytes"]; return b[0] | b[1] << 8
    def put(self, at, v): self("write", at=0x7E0000 + at, bytes=[v & 255, v >> 8])
    def memory(self):                                      # the most it ever had, in MB
        c = (ctypes.c_size_t * 10)()
        ctypes.windll.psapi.GetProcessMemoryInfo(int(self.p._handle), ctypes.byref(c), ctypes.sizeof(c))
        return max(c[1], c[8]) >> 20

    def close(self):
        self.late.cancel()
        try: self.p.stdin.close(); self.p.wait(20)
        except Exception: self.p.kill(); self.p.wait(20)
        self.err.close()


def lines(answer): return [json.loads(x) for x in answer["messages"].split("\n") if x]
def say(answer, n=4): return ["%s %s %d: %s" % (m["level"], m["pack"], m["line"], m["text"][:300]) for m in lines(answer)[:n]]
def pack(doc, **more): return json.dumps({"yyh_pack": 2, "id": "t", "name": "t", **doc, **more}, ensure_ascii=False, indent=0)
FULL = {"fighter": 20, "opponent": 20}
def now(who="n"): return {"name": "P", "fighter": who, "opponent": "@3", "players": 2, "power": FULL, "spirit": FULL}


def fighter(scene=None, rules=None, move=None, **more):
    """a pack with the fighter "n", whose command down + R is the move "m" """
    doc = {"fighters": {"n": {"base": "@0", "moves": {"down.r": "m"}, **({"rules": rules} if rules else {})}}, "moves": {"m": {"base": "@0/down.b", **(move or {})}}, **more}
    if scene is not None: doc["moves"]["m"]["scene"] = "s"; doc.setdefault("scenes", {})["s"] = scene
    return doc


class Table:
    """one case: programs, folders and battles of its own"""
    def __init__(self, a, exe): self.exe, self.work, self.open = exe, tempfile.mkdtemp(prefix="case_", dir=a.work), []
    def engine(self, packs=None, limit=180, exe=None, more=()):
        g = Engine(exe or self.exe, self.work, packs, limit, more=more)
        self.open.append(g)
        g("run", ticks=120)
        return g
    def file(self, name): return os.path.join(self.work, name).replace("\\", "/")
    def folder(self, docs, name="packs"):                  # {folder's name: what its pack.json holds}
        d = self.file(name)
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        for n, doc in docs.items():
            os.makedirs(d + "/" + n)
            with open(d + "/" + n + "/pack.json", "w", encoding="utf-8") as f: f.write(pack({**doc, "id": n, "name": n}))
        return d
    def battle(self, g, doc=None, who="n"):                # doc None: the folder's own pack has the battle t:now
        m = g("load", **{"with": pack({**doc, "battles": {"now": now(who if doc else "@0")}})}) if doc is not None else None
        g("start", what="t:now")
        g("run", ticks=1500, stop={"main": 8, "sub": 2})
        g("run", ticks=12)
        if g("state")["main"] != 8: raise Died("there is no battle: " + " | ".join(say(m) if m else []))
        return m
    def press(self, g, hold=DOWN, but=R):                  # the first player gives the command -> what stands there when it is accepted
        g("run", ticks=20, pads=[[0, hold, 0]])
        for k in range(60):
            g.put(HP[0], 0x6000)
            g("run", ticks=2, pads=[[0, hold | (but if k % 4 < 2 else 0), 0]])
            s = g("state")
            if s["records"][0]["move"] or s["sub"] != 2: break
        g("run", ticks=1, pads=[[0, 0, 0]])
        return s
    def scene(self, g): self.press(g); g("run", ticks=600, stop={"part": 0})
    def end(self):
        for g in self.open: g.close()
        shutil.rmtree(self.work, ignore_errors=True)


def strip(g): b = bytes(g("read", at=0x7E2A00, n=448)["bytes"]); return zlib.crc32(b) if any(b) else 0
def scrolls(g, n):
    out = []
    for _ in range(n): g("run", ticks=1); out.append(g.word(SCROLL))
    return out


# ---- the cases ------------------------------------------------------------------------------------------------------------------------------
CASES = []
def case(row, name):
    def put(c): CASES.append((row, name, c)); return c
    return put


@case("C1", "a text that comes late in a long scene")
class C1:
    def play(t):
        g = t.engine()
        t.battle(g, fighter({"length": 5400, "actors": [], "message": [{"t": 5200, "ticks": 100, "text": "late"}]}))
        t.scene(g)
        seen = {}
        g("run", ticks=5100)
        for _ in range(60): g("run", ticks=5); seen.setdefault(strip(g), g("state")["clock"])
        m = g("load", **{"with": pack(fighter({"length": 65000, "actors": [], "message": [{"t": 64000, "text": "late"}]}))})
        return {"shown at": sorted(v for k, v in seen.items() if k), "at 64000": m["errors"]}
    def judge(e): return None if e["shown at"] and abs(e["shown at"][0] - 5200) <= 8 and not e["at 64000"] else "the text did not come at its time: %s" % e


@case("C2", "sixty texts one after another, and one of 600 ticks")
class C2:
    def play(t):
        e = {}
        g = t.engine()
        t.battle(g, fighter({"length": 700, "actors": [], "message": [{"t": 10 * i + 5, "ticks": 8, "text": "n%d" % i} for i in range(60)]}))
        t.scene(g)
        seen = set()
        for _ in range(660): g("run", ticks=1); seen.add(strip(g))
        e["different texts"] = len(seen - {0})
        for long_ in (200, 600):
            g = t.engine()
            t.battle(g, fighter({"length": 900, "actors": [], "message": [{"t": 0, "ticks": long_, "text": "AAAA"}, {"t": long_, "ticks": 100, "text": "MMMMMMMM"}]}))
            t.scene(g)
            log = []
            for _ in range(long_ + 60):
                g("run", ticks=1)
                z = strip(g)
                if not log or log[-1][0] != z: log.append((z, g("state")["clock"]))
            if not log[0][0]: log = log[1:]
            e["after %d" % long_] = [log[1][1] if len(log) > 1 else None, sum(1 for z, _ in log[1:-1] if not z)]
        return e
    def judge(e):
        if e["different texts"] != 60: return "%s of 60 texts came" % e["different texts"]
        for n in (200, 600):
            at, gaps = e["after %d" % n]
            if at is None or abs(at - n) > 4 or gaps: return "the text after one of %d ticks came at %s, %d times nothing in between" % (n, at, gaps)


@case("C3", "forty counters, and names of 200 letters")
class C3:
    def play(t):
        e = {}
        for name, names in (("forty", ["c%d" % i for i in range(40)]), ("long names", ["a", "L" * 200, "L" * 200 + "2", "b"])):
            put = {"on": "enter", "do": [{"var": {n: "=%d" % (i + 1)}} for i, n in enumerate(names)]}
            right = {"on": "use", "if": {"var": {n: [i + 1, i + 1] for i, n in enumerate(names)}}, "do": {"hurt": 50}}
            g = t.engine()
            t.battle(g, fighter(rules=[put, right]))
            t.press(g)
            g("run", ticks=250)
            e[name] = g.word(HP[0])
        return e
    def judge(e): return next(("%s: a counter lost its value" % k for k in ("forty", "long names") if e[k] > 0x3100), None)


@case("C4", "counters come back with a saved state in another run of the program")
class C4:
    def play(t):
        rules = [{"on": "enter", "do": {"var": {"one": "=5"}}}, {"on": "use", "if": {"var": {"other": 1}}, "do": {"hurt": 25}}, {"on": "use", "if": {"var": {"one": [5, 5]}}, "do": {"hurt": 50}}]
        d = t.folder({"t": {**fighter(rules=rules), "battles": {"now": now()}}})
        e = {}
        for name in ("played on", "in another run"):
            g = t.engine(d)
            if name == "played on": t.battle(g); g("save", file=t.file("a.state"))
            else: e["restored"] = g("restore", file=t.file("a.state"))["ok"]
            t.press(g)
            g("run", ticks=250)
            e[name] = g.word(HP[0])
        return e
    def judge(e): return None if e["restored"] and e["played on"] == e["in another run"] < 0x3100 else "the state gives other counters in another run: %s" % e


@case("C5", "a hundred changes at once, a split hit into another, two shakes")
class C5:
    def play(t):
        e = {}
        def loss(doc, strikes=1, after=0):
            g = t.engine()
            t.battle(g, doc)
            g.put(HP[1], 0x6000)
            for _ in range(strikes): t.press(g); g("run", ticks=2000, stop={"main": 8, "sub": 2}); g("run", ticks=5)
            if after: g("run", ticks=after)
            return 0x6000 - g.word(HP[1])
        e["no change"] = loss(fighter(rules=[{"on": "enter", "do": {"dealt": "+0"}}]))
        e["one"] = loss(fighter(rules=[{"on": "enter", "do": {"dealt": "+2000"}}]))
        e["a hundred"] = loss(fighter(rules=[{"on": "enter", "do": [{"dealt": "+20"}] * 100}]))
        e["two hits"] = loss(fighter(), 2)                 # the second one lands while the parts of the first one still do
        e["two hits in parts"] = loss(fighter(move={"hits": {"count": 4, "every": 500}}), 2, 1600)
        shake = lambda *x: [{"t": 20, "shake": n, "ticks": 9} for n in x]
        s = {}
        for name, ev in (("no", []), ("8", shake(8)), ("3 and 5", shake(3, 5))):
            g = t.engine()
            t.battle(g, fighter({"length": 60, "actors": [], "events": ev}))
            t.scene(g)
            s[name] = scrolls(g, 35)
        e["shake 3 and 5 is 8"] = s["3 and 5"] == s["8"] != s["no"]
        return e
    def judge(e):
        if e["one"] != e["a hundred"] or e["one"] == e["no change"]: return "a hundred changes of 20 take %d, one of 2,000 takes %d" % (e["a hundred"], e["one"])
        if abs(e["two hits"] - e["two hits in parts"]) > 4: return "parts of a split hit are lost: %d of %d" % (e["two hits in parts"], e["two hits"])
        if not e["shake 3 and 5 is 8"]: return "one of two shakes is lost"


WRONG = {"fihgters": "fighters", "damge": "damage", "scane": "scene", "entre": "enter", "heel": "heal", "hp_bellow": "hp_below", "rotat": "rotate", "outt": "out", "down.q": None, "weight.bak": "weight.back",
         "charge_tiem": "charge_time"}                     # None: any word after the direction may be the nearest


@case("C6", "words nobody knows")
class C6:
    def play(t):
        doc = fighter({"length": 60, "actors": [{"keys": [{"t": 0, "rotat": 4, "ease": "outt"}]}]}, rules=[{"on": "entre", "do": {"heel": 5}}, {"on": "use", "if": {"hp_bellow": 5}, "do": {"hurt": 1}}], move={"damge": 5})
        doc["moves"]["m"]["scane"] = "s"
        doc["fighters"]["n"]["moves"]["down.q"] = "m"
        doc["fighters"]["n"].update(com={"weight.bak": [1, 2]}, stats={"charge_tiem": 1})
        doc["fihgters"] = {}
        text = pack(doc)
        m = t.engine()("load", **{"with": text})
        rows, found = text.split("\n"), {}
        for x in lines(m):
            for w, right in WRONG.items():
                if '"%s"' % w in x["text"]: found[w] = [x["level"], '"%s"' % w in rows[x["line"] - 1], "nearest one is" in x["text"] if right is None else '"%s"' % right in x["text"]]
        return {"errors": m["errors"], "found": found, "messages": len(lines(m))}
    def judge(e):
        for w in WRONG:
            if e["found"].get(w) != ["warning", True, True]: return "\"%s\" passes without a word, or without its line or the nearest word: %s" % (w, e["found"].get(w))
        if e["errors"] or e["messages"] != len(WRONG): return "%d errors, %d messages for %d words" % (e["errors"], e["messages"], len(WRONG))


@case("C8", "a scene longer than the game can count")
class C8:
    def play(t):
        g, e = t.engine(), {}
        for n in (65535, 65600):
            m = g("load", **{"with": pack(fighter({"length": n, "actors": []}))})
            e[str(n)] = [m["errors"], say(m), next(x["length"] for x in g("list")["moves"] if x["id"] == "t:m")]
        return e
    def judge(e):
        if e["65535"][0] or e["65535"][2] != 65535: return "65,535 ticks are refused"
        if not e["65600"][0] or "65600" not in e["65600"][1][0] or " 0:" in e["65600"][1][0]: return "65,600 ticks pass without a word"


@case("C10", "more fighters than the game can number")
class C10:
    def play(t):
        g = t.engine()
        m = g("load", **{"with": pack({"fighters": {"f%d" % i: {"base": "@0"} for i in range(16400)}})})
        return {"errors": m["errors"], "said": say(m, 2), "there": len(g("list")["fighters"])}
    def judge(e): return None if e["there"] == 16352 and e["errors"] and "f16352" in e["said"][0] and " 0:" not in e["said"][0] else "%s of 16,400 fighters are there: %s" % (e["there"], e["said"])


@case("C20", "long chains of packs and of bases, and circles")
class C20:
    def play(t):
        e = {}
        m = t.engine()("load", packs=t.folder({"p%02d" % i: {"requires": ["p%02d" % (i + 1)] if i < 99 else []} for i in range(100)}))
        e["100 packs"] = [m["errors"], say(m, 2)]
        g = t.engine()
        m = g("load", **{"with": pack({"moves": {"m0": {"base": "@0/down.b", "damage": 77}, **{"m%d" % i: {"base": "m%d" % (i - 1), "cost": "+0"} for i in range(1, 201)}}, "fighters": {"n": {"base": "@0", "moves": {"down.r": "m200"}}}})})
        e["200 bases"] = [m["errors"], [x["damage"] for x in g("list")["moves"] if x["id"] == "t:m200"]]
        m = g("load", **{"with": pack({"moves": {"a": {"base": "c"}, "b": {"base": "a"}, "c": {"base": "b"}, "fine": {"base": "@0/down.b", "damage": 66}}, "fighters": {"n": {"base": "@0", "moves": {"down.r": "fine"}}}})})
        e["circle of bases"] = [m["errors"], say(m, 2), [x["damage"] for x in g("list")["moves"] if x["id"] == "t:fine"]]
        d = t.folder({"a": {"requires": ["b"]}, "b": {"requires": ["c"]}, "c": {"requires": ["a"]}, "d": {"requires": ["a"]}, "fine": {"fighters": {"n": {"base": "@0"}}}}, "circle")
        g = t.engine()
        m = g("load", packs=d)
        e["circle of packs"] = [m["errors"], say(m, 9), [x["id"] for x in g("list")["fighters"]]]
        return e
    def judge(e):
        if e["100 packs"][0]: return "a chain of 100 packs: %s" % e["100 packs"][1][:1]
        if e["200 bases"] != [0, [77]]: return "a value is lost after 200 bases: %s" % e["200 bases"]
        c = e["circle of bases"]
        if c[0] != 1 or "from itself" not in c[1][0] or c[2] != [66]: return "a circle of bases: %s" % c
        c = e["circle of packs"]
        if not c[0] or not any("circle" in x for x in c[1]) or c[2] != ["fine:n"]: return "a circle of packs: %s" % c


@case("L12", "values that do not fit the game's byte")
class L12:
    def play(t):
        doc = fighter(move={"damage": 300, "cost": -4})
        doc["fighters"]["n"].update(stats={"stagger": 999}, com={"wait": 256})
        m = t.engine()("load", **{"with": pack(doc)})
        e = {"errors": m["errors"], "at load": say(m, 9)}
        g = t.engine()
        t.battle(g, fighter(rules=[{"on": "enter", "do": {"value": "damage", "by": "x20"}}]))
        t.press(g)
        g("run", ticks=100)
        e["by a rule"] = say(g("verify", pack="t"), 9)
        return e
    def judge(e):
        for w, n in (("damage", 300), ("cost", -4), ("stagger", 999), ("wait", 256)):
            if not any(w in x and str(n) in x and "warning" in x and " 0:" not in x for x in e["at load"]): return "%s %d is cut without a word" % (w, n)
        if e["errors"]: return "it is an error, not a warning"
        if len([x for x in e["by a rule"] if "damage" in x]) != 1: return "a rule's value is cut without a word, or it is said more than once: %s" % e["by a rule"]


@case("L13", "more damage than 16 bits hold")
class L13:
    def play(t):
        e = {}
        target = lambda n: {"hurt": n, "who": "target"}
        for name, rules, move in (("hurt 60", [{"on": "use", "do": target(60)}], None), ("hurt 140", [{"on": "use", "do": target(140)}], None), ("hurt 90 twice", [{"on": "use", "do": [target(90), target(90)]}], None),
                                  ("dealt x4", [{"on": "enter", "do": {"dealt": "x4"}}], None), ("dealt x60", [{"on": "enter", "do": {"dealt": "x60"}}], None), ("dealt x1000", [{"on": "enter", "do": {"dealt": "x1000"}}], None),
                                  ("stat 255, damage 255", [{"on": "enter", "do": [{"stat": "damage_taken", "who": "target", "by": "=255"}]}], {"damage": 255})):
            g = t.engine()
            t.battle(g, fighter(rules=rules, move=move))
            g.put(HP[1], 0x3000)
            t.press(g)
            low = high = 0x3000
            for _ in range(80):
                g("run", ticks=15)
                if g.word(0) != 8: break
                h = g.word(HP[1])
                low, high = min(low, h), max(high, h)
            e[name] = [low, high, g.word(0) != 8]
        return e
    def judge(e):
        for k, (low, high, over) in e.items():
            if high > 0x3000: return "%s: the hit healed" % k
            if k != "dealt x4" and (low or not over): return "%s: %#x health is left, the battle is %s" % (k, low, "over" if over else "not over")


@case("X4", "a row of pictures shown four million times over")
class X4:
    def play(t):
        e, pics = {}, {}
        two = ["self/forward.a/0/0", "self/down.b/0/0"]
        key = lambda n: [{"t": 0, "frame": two, "every": 6, "times": n, "x": 100, "y": 60}]
        for name, keys in (("written out", [{"t": 6 * i, "frame": two[i % 2], "x": 100, "y": 60} for i in range(20)]), ("10 times", key(10)), ("4 million", key(4000000))):
            g = t.engine(limit=60)
            t0 = time.time()
            t.battle(g, fighter({"length": 110, "background": "@0/down.b", "actors": [{"keys": keys}]}))
            e[name + " s"] = round(time.time() - t0, 1)
            t.scene(g)
            g("run", ticks=100, every=3, out=t.file("x"))
            pics[name] = [zlib.crc32(open(f, "rb").read()) for f in sorted(glob.glob(t.file("x_0*.png")))]
        e["same pictures"] = pics["written out"] == pics["10 times"] == pics["4 million"] and len(set(pics["10 times"])) > 5
        return e
    def judge(e):
        if e["4 million s"] > e["10 times s"] + 2: return "%.1f seconds" % e["4 million s"]
        if not e["same pictures"]: return "the repeated pictures are other ones"


@case("X8", "the packs are taken away, changed or emptied under a running battle")
class X8:
    def play(t):
        e = {}
        game = {"fighters": {"@0": {"moves": {"down.b": "m"}}, "n": {"base": "@0", "moves": {"down.b": "m"}}}, "moves": {"m": {"base": "@0/down.b", "damage": 99, "scene": "s"}}, "scenes": {"s": {"length": 90, "actors": []}}}
        two = {"fighters": {"@3": {"moves": {"down.b": "m"}}}, "moves": {"m": {"base": "@3/down.b", "scene": "s"}}, "scenes": {"s": {"length": 90, "actors": []}}}
        for name, to in (("no packs", None), ("the move taken out", {"fighters": {"@3": {}}})):   # the second player strikes: the game goes on with the scene of his command
            g = t.engine()
            t.battle(g, two, "@0")
            for k in range(60):
                if g("state")["records"][1]["move"]: break
                g.put(HP[1], 0x6000)
                g("run", ticks=2, pads=[[0, 0, DOWN | (B if k % 4 < 2 else 0)]])
            g("run", ticks=600, stop={"part": 0}, pads=[[0, 0, 0]])
            g("run", ticks=20)
            scene = g.word(0x412) & 255
            g("load", **({"with": pack(to)} if to is not None else {}))
            at = g.word(0x412) & 255
            r = g("run", ticks=400)
            e["the second one strikes: %s" % name] = [r["fault"], scene >= 0xF3 and at < 0xC0]
        for who in ("@0", "n"):
            for when in ("before a command", "in its own scene"):
                for name, to in (("no packs", None), ("an empty pack", {}), ("the move taken out", {"fighters": {"n": {"base": "@0"}}}), ("the same", game)):
                    g = t.engine()
                    t.battle(g, game, who)
                    if when != "before a command": t.press(g, DOWN, B); g("run", ticks=600, stop={"part": 0}); g("run", ticks=20)
                    g("load", **({"with": pack(to)} if to is not None else {}))
                    r = g("run", ticks=400)
                    s = t.press(g, DOWN, B)
                    r2 = g("run", ticks=600)
                    e["%s %s: %s" % (who, when, name)] = [r["fault"] or r2["fault"], s["sub"] != 2 or s["records"][0]["state"] > 2]
        return e
    def judge(e): return next(("%s: %s" % (k, v) for k, v in e.items() if v[0] or not v[1]), None)


@case("A28", "the events of a scene after a state is restored")
class A28:
    def play(t):
        d = t.folder({"t": {**fighter({"length": 60, "actors": [], "events": [{"t": 20, "shake": 6, "ticks": 6}]}), "battles": {"now": now()}}})
        g = t.engine(d)
        t.battle(g)
        t.scene(g)
        for _ in range(60):
            if g("state")["clock"] >= 19: break
            g("run", ticks=1)
        e = {"clock": g("state")["clock"]}
        g("save", file=t.file("a.state"))
        g("run", ticks=1)                                  # the event comes; then back to the tick before it
        g("restore", file=t.file("a.state"))
        e["again"] = scrolls(g, 8)
        g = t.engine(d)
        e["restored in another run"] = g("restore", file=t.file("a.state"))["ok"]
        e["another run"] = scrolls(g, 8)
        return e
    def judge(e): return None if e["restored in another run"] and e["again"] == e["another run"] and len(set(e["again"])) > 2 else "the event of the next tick is lost after a restore: %s" % e


@case("SPACE", "what the original does astray in the banks the packs may have")
class SPACE:
    def play(t):
        def shows(g):                                      # which banks show the work memory at $0000-$1FFF? (chapter 33's first tick writes to $E0:0A00; reading and writing ask the same)
            b = bytes(g("read", at=0x7E1000, n=256)["bytes"])
            return [k for k in range(0xC0, 0xFE) if any(b) and bytes(g("read", at=k << 16 | 0x1000, n=256)["bytes"]) == b]
        def cartridge(g): return [zlib.crc32(bytes(g("read", at=k << 16 | 0x8000, n=0x8000)["bytes"])) for k in SOME]
        SOME = (0xC0, 0xD7, 0xF3, 0xF4, 0xFD)              # a stray read above $8000 finds the cartridge there, as without packs
        g, e = t.engine(), {}
        was = cartridge(g)
        t.battle(g, {})                                    # a battle of two originals
        e["no scene of a pack"] = shows(g)
        t.battle(g, fighter({"length": 90, "actors": [], "message": "x"}))
        e["before the move"] = shows(g)
        e["cartridge"] = cartridge(g) == was
        e["his colours"] = len(set(g("read", at=0x7E0900, n=32)["bytes"]))
        t.scene(g)
        g("run", ticks=20)
        e["its own scene"], e["its bank"] = shows(g), g.word(0x412) & 255
        main = g.word(0)
        g.put(0, 0xA)                                      # the story comes after the battle, and the scene's bank is still named
        e["in the story"] = shows(g)
        g.put(0, main)
        return e
    def judge(e):
        for k in ("no scene of a pack", "before the move", "in the story"):
            if e[k]: return "%s: %d banks show the work memory, where the console has nothing" % (k, len(e[k]))
        if e["his colours"] < 8: return "the pack's fighter has no colours"
        if not e["cartridge"]: return "a bank of the packs does not show the cartridge above $8000 any more"
        if e["its own scene"] != [e["its bank"]]: return "a pack's scene has not its own bank: %s" % e


def png(w, h, rows, bits=8, kind=6, more=0):                                       # what it says it is, and what is in it
    c = lambda n, d: struct.pack(">I", len(d)) + n + d + struct.pack(">I", zlib.crc32(n + d))
    return b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w, h, bits, kind, 0, 0, 0)) + c(b"IDAT", zlib.compress(rows) + bytes(more)) + c(b"IEND", b"")
SMALL = png(4, 4, b"".join(b"\0" + bytes([200, 10, 10, 255]) * 4 for _ in range(4)))


@case("S2", "a small file that says it is a picture of 200,000 x 200,000")
class S2:
    def play(t):
        d = t.folder({"t": {"fighters": {"n": {"base": "@0"}}}})
        with open(d + "/t/big.png", "wb") as f: f.write(png(200000, 200000, b"\0" * 100000))
        with open(d + "/t/long.png", "wb") as f: f.write(png(200000, 200000, b"\0" * 100000, 1, 0, 5 << 20))   # 1 bit a pixel and 5 MB of data: that could be true
        with open(d + "/t/small.png", "wb") as f: f.write(SMALL)
        g = t.engine(d, limit=60)
        e = {"small": g("image", pack="t", value={"file": "small.png"}, out=t.file("o.png"))["ok"]}
        t0 = time.time()
        e["big"] = [g("image", pack="t", value={"file": n + ".png"}, out=t.file("o.png"))["ok"] for n in ("big", "long")]
        e["seconds"], e["MB"], e["said"] = round(time.time() - t0, 1), g.memory(), say(g("verify", pack="t"))
        return e
    def judge(e):
        if not e["small"] or any(e["big"]): return "the wrong one is taken"
        if e["MB"] > 1500 or e["seconds"] > 5: return "%d MB, %.1f s" % (e["MB"], e["seconds"])
        if not any("200000 x 200000" in x and "MB" in x and "long.png" in x for x in e["said"]): return "the message does not say why: %s" % e["said"]


@case("FIRST", "the first picture after a state is restored")
class FIRST:
    def play(t):
        e = {}
        def seen(g, n=8):
            for f in glob.glob(t.file("p_*.png")): os.remove(f)
            g("run", ticks=n, every=1, out=t.file("p"))
            out = []
            for f in sorted(glob.glob(t.file("p_*.png"))):
                with open(f, "rb") as h: out.append(zlib.crc32(h.read()))
            return out
        block = {"file": "block.png", "size": [40, 40], "origin": [20, 20]}
        over = {"length": 200, "images": {"a": block, "b": {"file": "block.png", "origin": [2, 2]}}, "events": [{"t": 50, "flash": "#4060ff", "ticks": 90}],
                "actors": [{"keys": [{"t": 0, "frame": "a", "x": 60, "y": 60}, {"t": 150, "x": 200}]}, {"blend": "add", "keys": [{"t": 0, "frame": "b", "x": 100, "y": 70, "scale": 5}, {"t": 150, "x": 20, "rotate": 90}]}]}
        among = {"length": 200, "effects": "all", "background": "@0/down.b", "images": {"a": block}, "actors": [{"keys": [{"t": 0, "frame": "a", "x": 60, "y": 60}, {"t": 150, "x": 200}]}]}
        for name, scene in (("over the scene", over), ("among its sprites", among), ("in the stance", None)):
            doc = {**fighter(scene), "battles": {"now": now()}}
            if not scene: doc["fighters"]["n"]["art"] = {"stance/%d" % i: block for i in range(10)}
            d = t.folder({"t": doc})
            with open(d + "/t/block.png", "wb") as f: f.write(SMALL)
            for pace in ("fast", "original"):
                g = t.engine(d, more=["--pace", pace])
                t.battle(g)
                if scene: t.scene(g); g("run", ticks=60)
                g("save", file=t.file("f.state"))
                was = seen(g)
                r = g("restore", file=t.file("f.state"))["ok"]
                again = seen(g)
                h = t.engine(d, more=["--pace", pace])
                r &= h("restore", file=t.file("f.state"))["ok"]
                e["%s, %s" % (name, pace)] = [r, len(set(was)), [i for i in range(len(was)) if again[i] != was[i]], [i for i, x in enumerate(seen(h)) if x != was[i]]]
        return e
    def judge(e): return next(("%s: pictures %s after it are others, in another run %s" % (k, v[2], v[3]) for k, v in e.items() if not v[0] or v[1] < 2 or v[2] or v[3]), None)


def state_sum(b):                                           # game_state.c sum_of: what a file must say to be read at all
    h, at, M = 0xCBF29CE484222325, 8, (1 << 64) - 1
    while at < len(b):
        if at == 24: w = int.from_bytes(b[24:28], "little"); at += 4
        else: w = int.from_bytes(b[at:at + 8], "little")
        h = ((h ^ w) * 0x100000001B3) & M; h ^= h >> 32; at += 8
    return b[:28] + h.to_bytes(8, "little") + b[36:]
def last_picture(b, put):                                  # the packs' part ends with the pictures on their way: put(ints, m) changes the last one
    at = 36
    while at + 16 <= len(b) and b[at:at + 4] != b"CONT": at += 16 + int.from_bytes(b[at + 8:at + 16], "little")
    if at + 16 > len(b): return None                          # no packs' part (a state of 1.2 holds no pictures)
    end = at + 16 + int.from_bytes(b[at + 8:at + 16], "little")
    ints, m = list(struct.unpack("<15i", b[end - 92:end - 32])), list(struct.unpack("<4q", b[end - 32:end]))
    if not put(ints, m): return None
    return state_sum(b[:end - 92] + struct.pack("<15i", *ints) + struct.pack("<4q", *m) + b[end:])


@case("FAR", "a state file with values of a picture no engine makes")
class FAR:
    def play(t):
        e = {}
        scene = {"length": 200, "actors": [], "events": [{"t": 50, "flash": "#4060ff", "ticks": 90}]}
        d = t.folder({"t": {**fighter(scene), "battles": {"now": now()}}})
        g = t.engine(d, more=["--pace", "fast"])
        t.battle(g)
        t.scene(g)
        g("run", ticks=60)
        g("save", file=t.file("s.state"))
        b = open(t.file("s.state"), "rb").read()
        def flash(ints, m): return ints[0] == 0 and ints[2] == 1 and ints[1] > 0 and m == [0, 0, 0, 0]   # the scene's flash: one pixel over all of it
        def gone(ints, m):
            if not flash(ints, m): return False
            ints[1] = 0; return True                       # not to be seen: what the picture is when it is left out
        def far(ints, m):                                  # m * (x * 256 + 128 - cx) is (x - 1000) * 2^64: in 64 bits it goes round to 0 and covers the screen
            if not flash(ints, m): return False
            ints[7], m[0] = 128 + 256000, 1 << 56; return True
        def wide(ints, m):
            if not flash(ints, m): return False
            ints[7], ints[8], m[0], m[3] = 2 ** 31 - 1, -2 ** 31, 10 ** 18, -10 ** 18; return True
        e["its flash is last"] = last_picture(b, flash) is not None
        for name, put in (("left out", gone), ("goes round", far), ("far off", wide)):
            f = last_picture(b, put)
            if f is None: continue
            open(t.file(name + ".state"), "wb").write(f)
            h = t.engine(d, more=["--pace", "fast"])
            r = h("restore", file=t.file(name + ".state"))
            for x in glob.glob(t.file("p_*.png")): os.remove(x)
            q = h("run", ticks=1, every=1, out=t.file("p"))
            e[name] = [r["ok"], q["fault"], [zlib.crc32(open(x, "rb").read()) for x in sorted(glob.glob(t.file("p_*.png")))]]
        return e
    def judge(e):
        if not e.get("its flash is last"): return "the case did not find its picture in the file: %s" % e
        for k in ("goes round", "far off"):
            if not e[k][0] or e[k][1]: return "%s: not taken, or the game stops: %s" % (k, e[k])
            if e[k][2] != e["left out"][2]: return "%s: the first picture shows what no engine drew" % k


@case("EXTREME", "a pack's scene with numbers far beyond the screen")
class EXTREME:
    def play(t):
        e = {}
        # a 4-pixel picture of "size" 2^-38 game pixels has 2^40 of its pixels to one: the step is 2^56, and a column n pixels beside its place
        # (x + 0.5, the middle of column x) is n * 2^64 away, which goes round to 0 in 64 bits: every column of the screen would take its
        # middle. Drawn as written it is far thinner than a pixel and only column x meets it, as with "size" 2^-18, whose sums fit. The
        # others stand far beyond the screen: nothing of them is seen
        thin = lambda f: [{"keys": [{"t": 0, "frame": f, "x": x, "y": 60}]} for x in (100.5, 160.5)]
        big = [{"keys": [{"t": 0, "frame": "a", "x": x, "y": y, "scale": s, "rotate": r}]} for x, y, s, r in
               ((1e12, 60, 1, 0), (60, -1e15, 3, 0), (1e300, 1e300, 1e-300, 45), (2.0 ** 31, 2.0 ** 31, 1, 1e9))]
        for name, more in (("over the scene", {}), ("among its sprites", {"effects": "all", "background": "@0/down.b"})):
            got = []
            for n, (actors, hide) in enumerate(((thin("thin") + big, ()), (thin("meant") + big, big), (thin("meant") + big, "all"))):   # the last: nothing
                acts = [{**a, "keys": [{**k, "hide": hide == "all" or a in hide} for k in a["keys"]]} for a in actors]
                images = {"a": {"file": "a.png"}, "thin": {"file": "a.png", "size": [2.0 ** -38, 4]}, "meant": {"file": "a.png", "size": [2.0 ** -18, 4]}}
                d = t.folder({"t": {**fighter({"length": 200, "images": images, "actors": acts, **more}), "battles": {"now": now()}}}, "x%d" % n)
                with open(d + "/t/a.png", "wb") as f: f.write(SMALL)
                g = t.engine(d, more=["--pace", "fast"])
                t.battle(g)
                t.scene(g)
                for x in glob.glob(t.file("p_*.png")): os.remove(x)
                q = g("run", ticks=12, every=1, out=t.file("p"))
                got.append([q["fault"], [zlib.crc32(open(x, "rb").read()) for x in sorted(glob.glob(t.file("p_*.png")))]])
            e[name] = got
        return e
    def judge(e):
        for k, (shown, meant, none) in e.items():
            if shown[0] or meant[0]: return "%s: the game stops: %s" % (k, shown[0] or meant[0])
            if meant[1] == none[1]: return "%s: the case's thin picture is not seen at all" % k
            if not shown[1] or shown[1] != meant[1]: return "%s: what is drawn is not what the numbers say (a thin picture is wide, or one far off is seen)" % k


def wav_bytes(rate=22050, frames=2000, claim=None):        # 16-bit mono; claim: what its data part says it holds, in bytes
    d = b"".join(struct.pack("<h", int(9000 * math.sin(i / 9))) for i in range(frames))
    return b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", claim or len(d)) + d


@case("SAY", "what is wrong or unusual in a pack is said when it is loaded")
class SAY:
    def play(t):
        bad = bytearray(SMALL); bad[45] ^= 0xFF               # a byte of its pixels' part: the part's sum is another one
        scene = {"length": 0, "images": {"gone": {"file": "missing.png"}, "text": {"file": "text.png"}, "device": {"file": "CON.png"}, "hurt": {"file": "bad.png"},
                                         "good": {"file": "good.png"}},
                 "actors": [{"keys": [{"t": 50, "frame": "good", "x": 60, "y": 60}, {"t": 20, "x": 90}]}],
                 "events": [{"t": 1, "sound": "long.wav"}, {"t": 2, "sound": "slow.wav"}]}
        doc = {**fighter(scene, move={"scene_hit": "s2"}), "battles": {"now": now()}}
        doc["scenes"]["s2"] = {"length": -1, "actors": []}
        d = t.folder({"t": doc, "u": {"fighters": {"k": {"base": "@1"}}}, "v": {"requires": ["u"], "fighters": {"j": {"base": "@2"}}}})
        for n, b in (("text.png", b"this is no picture"), ("bad.png", bytes(bad)), ("good.png", SMALL), ("long.wav", wav_bytes(claim=10 ** 6)), ("slow.wav", wav_bytes(rate=7))):
            with open(d + "/t/" + n, "wb") as f: f.write(b)
        k32 = ctypes.windll.kernel32
        k32.CreateFileW.restype = ctypes.c_void_p
        held = k32.CreateFileW(d.replace("/", "\\") + "\\u\\pack.json", 0x80000000, 0, None, 3, 0, None)   # read, shared with nobody: another program has it
        try:
            g = t.engine()
            m = lines(g("load", packs=d))
        finally: k32.CloseHandle(ctypes.c_void_p(held))
        said = lambda *w: sorted({x["level"] for x in m if all(s in x["text"] for s in w)})
        e = {k: said(*w) for k, w in (("missing", ("missing.png", "no such file")), ("not a picture", ("text.png", "not a PNG")), ("a device's name", ("CON.png", "device")),
                                        ("damaged", ("bad.png", "damaged")), ("good", ("good.png",)), ("more samples than the file", ("long.wav", "holds 2000")),
                                        ("a rate of 7", ("slow.wav", "7 samples")), ("length 0", ("length", "is 0 ticks")), ("length -1", ("length", "is -1 ticks")),
                                        ("keys backwards", ("tick 20", "(50)")), ("pack.json held open", ("u/pack.json", "cannot be read")), ("what needs it", ("requires the pack", "u")))}
        e["held"] = held not in (None, 0, ctypes.c_void_p(-1).value)
        e["fighter t:n"] = any(f["id"] == "t:n" for f in g("list")["fighters"])
        g("run", ticks=300); g("play"); g("run", ticks=60)        # the game silent: its song stopped, no effect on
        g("sound", value="long.wav", pack="t")
        g("run", ticks=10, sound=t.file("s.wav"))
        with wave.open(t.file("s.wav")) as w: x = array.array("h", w.readframes(w.getnframes()))
        e["long.wav heard"] = round(math.sqrt(sum(v * v for v in x) / max(len(x), 1)))   # what a stream's header claims is no refusal: what is there is played
        return e
    def judge(e):
        if not e["held"]: return "the case could not hold pack.json open"
        if not e["fighter t:n"]: return "the pack with what is merely unusual was not taken"
        if e["good"]: return "a good picture is named: %s" % e["good"]
        if e.get("long.wav heard", 0) < 100: return "a sound that claims more than its file holds is not played (%s)" % e.get("long.wav heard")
        for k in ("more samples than the file", "missing", "not a picture", "a device's name", "damaged", "a rate of 7", "length 0", "length -1", "keys backwards"):
            if e[k] != ["warning"]: return "%s: not said as a warning at load (%s)" % (k, e[k])
        if e["pack.json held open"] != ["error"] or not e["what needs it"]: return "a pack.json that cannot be read is not named: %s" % e


@case("P38", "packs deep in folders with names of many letters")
class P38:
    def play(t):
        e = {}
        for deep in (3, 11):
            top = t.file("deep%d" % deep)
            d = top + "".join("/" + "مجلد%02d" % i + "x" * 45 for i in range(deep))
            real = "\\\\?\\" + d.replace("/", "\\")
            os.makedirs(real + "\\t\\art")
            with open(real + "\\t\\pack.json", "w", encoding="utf-8") as f: f.write(pack({"fighters": {"n": {"base": "@0"}}}))
            with open(real + "\\t\\art\\a.png", "wb") as f: f.write(SMALL)
            g = t.engine()
            m = g("load", packs=d)
            e["%d folders" % deep] = [m["errors"], [x["id"] for x in g("list")["fighters"]], g("image", pack="t", value={"file": "art/a.png"}, out=t.file("o.png"))["ok"]]
            g.close()
            t.open.remove(g)
            shutil.rmtree("\\\\?\\" + top.replace("/", "\\"), ignore_errors=True)
        return e
    def judge(e): return next(("%s: %s" % (k, v) for k, v in e.items() if v != [0, ["t:n"], True]), None)


@case("NOPACK", "a file asked for in the name of a pack that is not loaded")
class NOPACK:
    def play(t):
        e = {}
        for name, ask in (("sound", {"value": "x.wav"}), ("sound of a list", {"cmd_": "sound", "value": {"file": "x.wav"}}), ("image", {"value": {"file": "x.png"}, "out": t.file("o.png")}), ("text", {"text": "x"}), ("play", {"song": "none:x"})):
            g, ask = t.engine(), dict(ask)
            try: e[name] = g(ask.pop("cmd_", name), pack="none", **ask) is not None and g("run", ticks=1)["fault"] == ""
            except Died as x: e[name] = str(x)
        return e
    def judge(e): return next(("%s: %s" % (k, v) for k, v in e.items() if v is not True), None)


def going(t, g):
    """what the battle does from here on, as a sum; how many texts it shows; the least health of the other one"""
    out = []
    for _ in range(60): g("run", ticks=5); s = g("state"); out.append([s["part"], s["clock"], s["records"][0]["hp"], s["records"][1]["hp"], strip(g)])
    return [zlib.crc32(json.dumps(out).encode()), len({x[4] for x in out}), min(x[3] for x in out)]


@case("C45", "a state without its pack, after an edit of it and beside other packs")
class C45:
    def play(t):
        e = {}
        orig = {"fighters": {"@0": {"moves": {"down.b": "m"}, "stats": {"stagger": 60}}}, "moves": {"m": {"base": "@0/down.b", "power": 3, "damage": 99}}, "battles": {"now": now("@0")}}
        g = t.engine(t.folder({"t": orig}, "orig"))
        t.battle(g)
        g("save", file=t.file("orig.state"))
        for name, d in (("only originals changed, without the pack", {}), ("only originals changed, another pack", {"zz": {"fighters": {"@0": {"moves": {"down.b": "k"}}}, "moves": {"k": {"base": "@0/down.b", "damage": 1}}}})):
            g = t.engine(t.folder(d, "none"))
            r = g("restore", file=t.file("orig.state"))
            if r["ok"]: t.press(g, DOWN, B)
            e[name] = [r["ok"], r.get("error", ""), g("run", ticks=400)["fault"]]
        scene = {"length": 240, "actors": [], "message": [{"t": 10 * i, "ticks": 8, "text": "n%d" % i} for i in range(20)], "events": [{"t": 100, "shake": 5, "ticks": 8}]}
        mine = {**fighter(scene, rules=[{"on": "enter", "do": [{"var": {"k": "=3"}}, {"dealt": "x2", "seconds": 600}]}]), "battles": {"now": now()}}
        g = t.engine(t.folder({"t": mine}, "mine"))
        t.battle(g)
        t.scene(g)
        g("run", ticks=60)
        g("save", file=t.file("mine.state"))
        e["played on"] = going(t, g)
        other = {"order": -5, "fighters": {"x%d" % i: {"base": "@1", "moves": {"down.b": "q%d" % i}} for i in range(5)}, "moves": {"q%d" % i: {"base": "@1/down.b", "scene": "z"} for i in range(5)},
                 "scenes": {"z": {"length": 50, "actors": [], "message": "other"}}, "battles": {"none": {"fighter": "@1", "opponent": "@2"}}, "rules": {"r": {"battle": "none", "rules": [{"on": "use", "do": {"var": {"a": 1}}}]}}}
        edits = {"the same": {"t": mine}, "a new pack before it": {"aa": other, "t": mine}, "a value edited": {"t": {**mine, "moves": {"m": {**mine["moves"]["m"], "stun": 1}}}},
                 "the scene edited": {"t": {**mine, "scenes": {"s": {**scene, "length": 200}}}}, "the move gone": {"t": {"battles": mine["battles"], "fighters": {"n": {"base": "@0"}}}},
                 "the fighter gone": {"t": {"battles": {"now": now("@0")}}}, "from another original": {"t": {**mine, "fighters": {"n": {**mine["fighters"]["n"], "base": "@5"}}}}, "no pack": {}}
        for name, docs in edits.items():
            g = t.engine(t.folder(docs, "edit"))
            r = g("restore", file=t.file("mine.state"))
            e[name] = [r["ok"], r.get("error", ""), going(t, g) if r["ok"] else g("run", ticks=200)["fault"]]
        return e
    def judge(e):
        for k in ("only originals changed, without the pack", "only originals changed, another pack", "the scene edited", "the move gone", "the fighter gone", "from another original", "no pack"):
            if e[k][0]: return "%s: the state is taken" % k
            if not e[k][1] or e[k][2]: return "%s: no reason, or the game stops: %s" % (k, e[k])
        for k in ("the same", "a new pack before it"):
            if not e[k][0] or e[k][2] != e["played on"]: return "%s: it does not go on as it did: %s, %s" % (k, e[k], e["played on"])
        if not e["a value edited"][0]: return "an edit that does not touch what is on has it refused: %s" % e["a value edited"][1]


def run(a):
    rc, ev = 0, {}
    if a.control:
        if not os.path.exists(OLD): missing(OLD)
        with open(OLD, encoding="utf-8") as f: ev = json.load(f)
    for row, name, c in CASES:
        if a.only and row not in a.only: continue
        t0 = time.time()
        if not a.control:
            t = Table(a, a.exe)
            try: ev[row] = c.play(t)
            except Died as x: ev[row] = {"died": str(x)}
            finally: t.end()
        e = ev.get(row)
        try: bad = e["died"] if "died" in e else c.judge(e)
        except (KeyError, IndexError, TypeError) as x: bad = "it did not come to its end: %r" % x
        print("%-4s %-4s %s%s (%.0f s)" % ("FAIL" if bad else "ok", row, name, ": " + bad if bad else "", time.time() - t0), flush=True)
        if a.show: print("     ", json.dumps(e, ensure_ascii=False), flush=True)
        rc |= bool(bad) != a.control
    if a.write:
        with open(a.write, "w", encoding="utf-8", newline="\n") as f: f.write("{\n" + ",\n".join(json.dumps(k) + ": " + json.dumps(v) for k, v in ev.items()) + "\n}\n")
    if a.control: print("control: every case is found faulty" if not rc else "FAIL the control: a case does not see its fault")
    return rc


# ---- the words ------------------------------------------------------------------------------------------------------------------------------
def words(a):
    """the engine's table against: every word its sources look up in a pack; the lists of the studio; the document"""
    g = Engine(a.exe, a.work)
    W = {k: v["words"] for k, v in g("words")["words"].items()}
    g.close()
    every = {w for p in W.values() for w in p} | {"stance.every"}
    if a.control: every -= {"hp_below", "stance", "damage"}
    bad = []
    src = ""
    for f in glob.glob(ROOT + "/engine/content/*.c"):
        if os.path.basename(f) in ("words.c", "json.c", "files.c", "state.c"): continue
        with open(f, encoding="utf-8") as h: src += h.read()
    NOT = {"en", "off", "order"}                           # a name by language; packs.json
    for m in re.finditer(r'(?:j_get|j_num|j_int|j_str|ent_get|ent_str|ent_num|value_of|byte_of)\((?:[^()"]|\([^()]*\))*"([a-z_.0-9]+)"', src):
        if m[1] not in every and m[1] not in NOT: bad.append("the engine looks up \"%s\", which is not in words.def" % m[1])
    parts = open(ROOT + "/studio/js/parts.js", encoding="utf-8").read()
    def listed(name):
        i = parts.find("const %s = [[" % name)
        return parts[i:parts.index("]];", i)] if i >= 0 else ""
    for place, name in (("IF", "COND"), ("DO", "ACT"), ("TRIGGERS", "ON"), ("STATS", "STATS"), ("VALUES", "VALUES")):
        text = listed(name)
        if not text: bad.append("studio/js/parts.js has no list %s" % name); continue
        have = set(re.findall(r"\['([a-z_]+)', '", text)) - ({"hp_below"} if a.control else set())
        for w in have ^ (set(W[place]) - ({"who", "by", "exchanges", "seconds", "ticks"} if place == "DO" else set())): bad.append("\"%s\" is in only one of the studio's list %s and the engine's table" % (w, name))
    doc = open(ROOT + "/docs/CONTENT_FORMAT.md", encoding="utf-8").read()
    if a.control: doc = doc.replace("scene_arrive", "")
    said = set(re.findall(r"[a-z_][a-z_0-9]*", doc))
    for p, ws in W.items():
        for w in ws:
            lost = [x for x in w.split(".") if x != "*" and x not in said and not x.isdigit()]
            if lost: bad.append("docs/CONTENT_FORMAT.md does not name \"%s\" of %s" % (w, p))
    for m in examples(a, doc): bad.append("docs/CONTENT_FORMAT.md, an example: " + m)
    for b in sorted(set(bad)): print("FAIL", b)
    print("%d words in %d places, %s" % (sum(len(v) for v in W.values()), len(W), "%d disagree" % len(set(bad)) if bad else "the same everywhere"))
    if a.control: print("control: found" if len(set(bad)) >= 5 else "FAIL the control: a word taken out is not missed")
    return int(len(set(bad)) < 5 if a.control else bool(bad))


def examples(a, doc):
    """the document's own examples as one pack: the engine must know every word in them"""
    blocks = re.findall(r"```json\n(.*?)```", doc, re.S)
    part = lambda first: next(b.strip() for b in blocks if b.strip().startswith(first))
    got = '{"yyh_pack": 2, "id": "doc", "fighters": {%s, "more": {%s}}, "moves": {%s}, "scenes": {%s}, %s, %s}' % (part('"dark_yusuke"'), part('"art"'), part('"spirit_drain"'), part('"drain"'), part('"stages"'), part('"songs"'))
    if a.control: got = got.replace('"hits"', '"hitz"')
    g = Engine(a.exe, a.work)
    m = g("load", **{"with": got})
    n = [x["id"] for x in g("list")["fighters"]]
    g.close()
    return [x["text"] for x in lines(m) if "no word" in x["text"] or x["text"].startswith("pack.json")] + ([] if "doc:dark_yusuke" in n else ["it does not load"])


def state12(a):
    """1.2 saves in the middle of a pack's battle; it goes on there, and from that file here"""
    if not a.old or not os.path.exists(a.old): missing("--old, the program of version 1.2")
    t = Table(a, a.exe)
    try:
        doc = {**fighter({"length": 240, "actors": [], "message": [{"t": 20, "ticks": 100, "text": "one"}]}, rules=[{"on": "enter", "do": [{"var": {"k": "=3"}}, {"dealt": "x2", "seconds": 600}]}]), "battles": {"now": now()}}
        d = t.folder({"t": doc})
        rc = 0
        for when in ("before a command", "in its own scene"):
            g = t.engine(d, exe=a.old)
            t.battle(g)
            if when != "before a command": t.scene(g); g("run", ticks=60)
            g("save", file=t.file("old.state"))
            def on(g):
                if when == "before a command": t.press(g)
                return going(t, g)
            there = on(g)
            g = t.engine(d)
            r = g("restore", file=t.file("old.state"))
            here = on(g) if r["ok"] else r
            g = t.engine(t.folder({"t": {**doc, "moves": {}, "fighters": {"k": {"base": "@0"}}}}, "other"))
            no = g("restore", file=t.file("old.state"))
            good = here == there and not no["ok"] and no.get("error")
            print("%-4s a state of 1.2, %s: there %s, here %s; with another pack: %s" % ("ok" if good else "FAIL", when, there, here, no))
            rc |= not good
        return int(rc)
    finally: t.end()


# ---- damage ---------------------------------------------------------------------------------------------------------------------------------
ODD = [0, -1, 1, 2, 3, 7, 15, 16, 17, 31, 32, 63, 64, 255, 256, 257, 4095, 32767, 32768, 65535, 65536, 1 << 24, (1 << 31) - 1, 1 << 31, -(1 << 31), 1 << 53, 1e300, -1e300, 1e-300, 0.5, -0.5, "", " ", "@", "@0", "@-1", "@19", "@20", "@99999999999", "@0/down.b", "@0/",
       "@0/down.b/arrive9", "@5/down.x/arrive2", "self", "self/", "self/stance/99", "self/down.b/99/99", "self/down.b/-1/-1", "self/#", "self/#FFFFFF", "self/#000000", "target/stance/0", "stage/9", "stage/-1", "+", "+5", "-5", "x", "x0", "x1e300", "=", "=1e99", "+10%",
       "nan", "inf", "#", "#FFF", "#GGGGGG", "#FFFFFF", "../x.png", "a.png", "a.wav", "font.png", "\u0645\u0631\u062d\u0628\u0627", "\ue010\ue4ff\uffff", "L" * 5000, "\n" * 300, None, True, False, [], {}, [[]], [0], [0] * 300, {"file": "a.png"}, {"file": "a.png", "rect": [-5, 3, 1000, 1000]},
       {"file": "a.png", "size": [1e9, 1e-9]}, {"file": "a.png", "size": [3, 4], "origin": [-1e6, 1e6]}, {"ref": "self/down.b/0/0", "paint": "a.png", "paint_x": -7, "paint_y": 90000}, {"base": "m"}, {"t": -5}]


def spots(v, out):                                         # every place of a document that has a value: (what holds it, its key)
    for k, x in list(v.items() if isinstance(v, dict) else enumerate(v)):
        out.append((v, k))
        if isinstance(x, (dict, list)): spots(x, out)
    return out


def hurt_doc(r, doc, words_):
    for _ in range(r.choice((1, 1, 1, 2, 3, 6))):
        at = spots(doc, [])
        v, k = r.choice(at)
        if k in ("yyh_pack", "id") and v is doc: continue
        how = r.random()
        if how < .45: v[k] = json.loads(json.dumps(r.choice(ODD)))
        elif how < .6 and isinstance(v[k], (int, float)) and not isinstance(v[k], bool): v[k] = r.choice((v[k] * r.choice((-1, 2, 10, 1000)), v[k] + r.choice((-1, 1)), r.randint(-70000, 70000)))
        elif how < .7: del v[k]
        elif how < .8: w, j = r.choice(at); v[k] = json.loads(json.dumps(w[j] if (j in w if isinstance(w, dict) else j < len(w)) else None))
        elif how < .9 and isinstance(v, dict): v[r.choice(words_)] = json.loads(json.dumps(r.choice(ODD)))
        elif isinstance(v, dict): v[r.choice(words_)] = v.pop(k)
        elif v: v.extend(json.loads(json.dumps(v)) * r.choice((1, 3, 40)))
    return doc


def hurt_bytes(r, b, n=None):
    b = bytearray(b)
    for _ in range(n or r.choice((1, 1, 2, 4, 16))):
        if not b: break
        i, how = r.randrange(len(b)), r.random()
        if how < .5: b[i] = r.choice((0, 1, 0x7F, 0x80, 0xFF, r.randrange(256)))
        elif how < .7: b[i:i + 4] = struct.pack(r.choice(("<I", ">I")), r.choice((0, 1, 0xFF, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, r.getrandbits(32))))
        elif how < .8: del b[i:]
        elif how < .9: del b[i:i + r.randint(1, 40)]
        else: b[i:i] = bytes(r.randrange(256) for _ in range(r.randint(1, 40)))
    return bytes(b)


def hurt_png(r, b):                                        # half of them with sums that are right again: what is behind those is reached too
    b = bytearray(hurt_bytes(r, b))
    if r.random() < .7:
        i = 8
        while i + 12 <= len(b):
            n = int.from_bytes(b[i:i + 4], "big")
            if i + 12 + n > len(b): break
            b[i + 8 + n:i + 12 + n] = struct.pack(">I", zlib.crc32(b[i + 4:i + 8 + n]))
            i += 12 + n
    return bytes(b)


def whole():
    """a pack that has something of everything; nothing in it is shared with the next one"""
    key = lambda **k: {"t": 0, "x": 120, "y": 90, **k}
    scene = {"length": 60, "background": "@0/down.b", "effects": ["layers", "sprites"], "message": [{"t": 2, "ticks": 20, "text": "one"}, {"t": 30, "message": 5}], "images": {"p": "self/up.a/7/0", "q": {"file": "a.png", "rect": [1, 1, 9, 9], "origin": [3, 3]}},
             "actors": [{"who": "self", "blend": "mix", "keys": [key(frame="p", ease="out"), {"t": 20, "frame": ["q", "p"], "every": 6, "times": 4, "scale": 1.5, "rotate": 30, "alpha": .5, "flip": "h", "tint": "#A040FF", "tint_by": .5, "tremble": 2, "level": 3, "row": 2}, {"t": 55, "hide": True}]},
                        {"who": "target", "blend": "add", "front": 1, "keys": [key(frame={"file": "a.png", "size": [20, 30]}, scale=[1, 2])]}],
             "events": [{"t": 3, "sound": "a.wav"}, {"t": 5, "flash": "#FFFFFF", "ticks": 10}, {"t": 6, "shake": 3, "ticks": 14}, {"t": 0, "to": 40, "scroll": 1, "x": .5, "y": 0}, {"t": 9, "sound": "voice/3"}], "then": "s2"}
    return json.loads(json.dumps({"yyh_pack": 2, "id": "t", "name": {"en": "t", "ar": "\u062a"},
            "fighters": {"n": {"base": "@0", "name": "N", "cell": "@0", "palette": {"swap": "brg", "3": "#F0E0C0", "second": {"swap": "gbr"}}, "stats": {"damage_taken": "+4"}, "com": {"weight.down.3": "+40", "wait": 3}, "ai": [{"if": {"hp_below": 90}, "use": "down.b", "weight": 2, "act": 70, "charge": 60}],
                               "rules": [{"on": "enter", "do": [{"var": {"k": "=3"}}, {"dealt": "x2", "seconds": 60}]}, {"on": "use", "if": {"var": {"k": [1, 3]}, "not": {"chance": 5}, "any": [{"hp_above": 1}, {"side": 1}]}, "do": [{"heal": 5}, {"spirit": "+1"}, {"stat": "stagger", "by": "x2", "exchanges": 2}, {"value": "damage", "by": "+5"}, {"flash": "#FF0000", "ticks": 5}, {"shake": 2, "ticks": 9}, {"sound": "@5"}]},
                                         {"on": "hit", "do": [{"drain": 20}, {"transform": "k"}]}, {"on": "hurt", "do": {"hurt": 3, "who": "target"}}],
                               "moves": {"down.r": "m", "down.b": "m", "forward.a": [{"use": "m2", "if": {"hp_above": 50}, "weight": 2}, {"use": "m"}], "up.b": ""}, "stance": {"0": ["a.png", {"file": "a.png", "size": [20, 40], "smooth": True}], "every": 8}, "art": {"forward.a/0/1": "a.png", "stance/2": {"ref": "self/stance/2", "paint": "a.png"}},
                               "art_in": {"down.b": {"#87998D": "a.png"}, "hurt": {"stance/1": "a.png"}}, "portrait": "a.png", "plate": "a.png", "voice": {"3": "a.wav"}}, "k": {"base": "n", "palette": {"swap": "gbr"}}, "@3": {"stats": {"stagger": 60}, "moves": {"down.b": "m3"}}},
            "moves": {"m": {"base": "@0/down.b", "name": "M", "cost": 1, "power": "+10", "damage": "+24", "stun": "-8", "class": 2, "effect": 6, "hits": {"count": 5, "every": 7}, "rules": [{"on": "hit", "do": {"power": 2}}], "scene": "s", "scene_arrive": "@0/down.x/arrive", "scene_hit": "s2"}, "m2": {"base": "@0/forward.a", "damage": 30},
                      "m3": {"base": "@3/down.b", "scene": {"length": 30, "actors": [], "message": "x"}}},
            "scenes": {"s": scene, "s2": {"length": 20, "background": "@5/down.x/arrive2", "effects": "all", "actors": []}}, "stages": {"c": {"base": "@1", "view": "a.png", "ground": "a.png", "sky": {"file": "a.png"}, "random": True}},
            "battles": {"now": {**now(), "stage": "c", "song": "th", "com": {"wait": 5}, "ai": [{"use": "down.b", "act": 90}], "rules": [{"on": "exchange", "do": {"power": 5}}], "hp": {"opponent": 120}}}, "rules": {"all": {"battle": "now", "rules": [{"on": "win", "do": {"sound": "a.wav"}}]}},
            "chapters": {"st": {"name": "St", "fighter": "@0", "steps": [{"say": ["One.", {"text": "Two\nlines", "ticks": 20, "speed": 3, "before": 5}], "scene": 1, "song": "@2"}, {"label": "a", "battle": "now", "win": "next", "lose": "again"}, {"goto": "a"}, {"end": True}]}, "@1": {"say": ["Other."]}},
            "songs": {"th": {"name": "Th", "order": ["a", ["loop", 0, 0]], "from": "@3", "instruments": {"lead": {"sound": "a.wav", "key": 35, "loop": 0, "adsr": [13, 4, 5, 10], "tune": 1.0}}, "patterns": {"a": [[["instr", "lead"], ["vol", 190], [48, 40, 13, 6], [48, -1]], "@3/0/1"]}}, "@4": {"file": "a.wav", "loop": [0.01, 0.05], "volume": 1}},
            "sounds": {"@5": {"file": "a.wav", "volume": .5}}, "fonts": [{"file": "font.png", "cell": [8, 16], "chars": "\u0430\u0431", "up": 0, "fixed": False}]}))


def wav(n=2000, rate=22050, channels=1): d = b"".join(struct.pack("<h", int(9000 * math.sin(i / 9))) for i in range(n * channels)); return b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, channels, rate, rate * 2 * channels, 2 * channels, 16) + b"data" + struct.pack("<I", len(d)) + d


def damage(a):
    if a.control:
        try: g = Engine(a.exe, a.work, env={"YYH_GUARD_TEST": "1"}); g("run", ticks=1); g.close()
        except Died as x: print("control: the planted access was found:", x); return 0
        print("FAIL the control: an access beside a block is not found (is it built with -DYYH_GUARD=ON?)")
        return 1
    from state_check import summed
    g = Engine(a.exe, a.work)
    W = g("words")["words"]
    words_ = sorted({w for v in W.values() for w in v["words"]} | {"0", "1", "#87998D", "down.r", "@0", "@99", "m", "n"})
    g.close()
    good = {"a.png": png(12, 14, b"".join(b"\1" + bytes((x * 20 + y) & 255 if c < 3 else 255 * (x > 2) for x in range(12) for c in range(4)) for y in range(14))), "font.png": png(16, 16, bytes(17 * 16), 8, 0), "a.wav": wav()}
    kinds = dict.fromkeys(("pack", "bytes", "file", "state"), 0)
    bad, taken, quick, n, end = 0, 0, 0, a.seed, time.time() + 60 * a.minutes
    while time.time() < end:
        r = random.Random(n)
        kind = r.choice(("pack", "pack", "pack", "pack", "bytes", "file", "file", "state", "state", "state"))
        d, alone, state = (os.path.join(a.work, x) for x in ("packs", "alone", "x.state"))
        for x in (d, alone): shutil.rmtree(x, ignore_errors=True)
        os.makedirs(d + "/t")
        os.makedirs(alone)
        files, doc = dict(good), whole()
        if kind == "pack" or kind == "state" and r.random() < .3: doc = hurt_doc(r, doc, words_)
        text = json.dumps(doc, indent=0).encode()
        if kind == "bytes": text = hurt_bytes(r, text)
        if kind == "file": w = r.choice(sorted(files)); files[w] = (hurt_png if w.endswith("png") else hurt_bytes)(r, files[w])
        for name, b in [("pack.json", text), *files.items()]:
            with open(d + "/t/" + name, "wb") as f: f.write(b)
        kinds[kind] += 1
        g = Engine(a.exe, a.work, None, 90)
        try:
            def play(ticks):
                pads = [[t, r.choice((0, DOWN, DOWN, RIGHT, LEFT, UP)) | r.choice((0, R, B, B, A, X, L, Y)), r.choice((0, DOWN, RIGHT)) | r.choice((0, B, A))] for t in range(0, ticks, 9)]
                x = g("run", ticks=ticks, pads=pads)
                if x["fault"]: raise Died("the game stopped: " + x["fault"])
            g("run", ticks=60)
            for _ in range(a.loads):                       # many that are only loaded, with all their pictures, one over the other
                what, q = r.random(), dict(good)
                text = json.dumps(hurt_doc(r, whole(), words_) if what < .6 else whole(), indent=0).encode()
                if .6 <= what < .7: text = hurt_bytes(r, text)
                if what >= .7: w = r.choice(sorted(q)); q[w] = (hurt_png if w.endswith("png") else hurt_bytes)(r, q[w])
                for name, b in [("quick.json", text), *q.items()]:
                    with open(alone + "/" + name, "wb") as f: f.write(b)
                g("load", packs=alone, **{"with": text.decode("utf-8", "replace")})
                g("verify", pack="t")
                quick += 1
            g("load", packs=d)
            g("verify", pack="t")
            what = r.choice(("t:now", "t:now", "t:now", "t:st")) if kind != "state" else "t:now"
            g("start", what=what)
            x = g("run", ticks=1500, stop={"main": 8, "sub": 2})
            if x["fault"]: raise Died("the game stopped: " + x["fault"])
            play(r.randint(20, 400))
            g("save", file=state)
            if kind == "state":
                with open(state, "rb") as f: b = f.read()
                i = b.rfind(b"CONT")                       # most of it into the packs' part
                b = b[:i + 8] + (lambda c: c if r.random() < .1 else struct.pack("<Q", len(c) - 8 - (len(b) - i - 16 - int.from_bytes(b[i + 8:i + 16], "little"))) + c[8:])(hurt_state(r, b[i + 8:], int.from_bytes(b[i + 8:i + 16], "little")))
                with open(state, "wb") as f: f.write(summed(b) if r.random() < .9 else b)   # with its right sum, or it is refused before anybody reads it
            elif r.random() < .4: g("load", **({"packs": d} if r.random() < .5 else {}))
            taken += g("restore", file=state)["ok"]
            play(r.randint(100, 500))
        except Died as x:
            bad += 1
            notes = str(x)
            print("FAIL seed %d (%s): %s" % (n, kind, notes), flush=True)
            if a.keep:
                k = os.path.join(a.keep, "seed%d" % n)
                shutil.rmtree(k, ignore_errors=True)
                shutil.copytree(d, k + "/packs")
                shutil.copytree(alone, k + "/alone")
                if os.path.exists(state): shutil.copy(state, k)
                with open(k + "/why.txt", "w", encoding="utf-8") as f: f.write(notes)
        g.close()
        if os.path.exists(state): os.remove(state)
        n += 1
        if (n - a.seed) % 100 == 0: print("%d played and %d only loaded, %d bad, %d states taken, %.0f minutes left" % (n - a.seed, quick, bad, taken, (end - time.time()) / 60), flush=True)
        if a.one: break
    print("%s: seeds %d to %d, %s, %d more only loaded; %d of the states were taken, %d ended, held up or stopped the game" % ("FAIL" if bad else "ok", a.seed, n - 1, ", ".join("%d %s" % (v, k) for k, v in kinds.items()), quick, taken, bad))
    return int(bad > 0)


def hurt_state(r, b, n):
    """the packs' part is b[8:8+n]: damaged, most of the time with its length kept; what is behind it stays"""
    part, rest = b[8:8 + n], b[8 + n:]
    part = bytearray(part)
    for _ in range(r.choice((1, 1, 2, 5, 20))):
        i = r.randrange(len(part))
        if r.random() < .5: part[i] = r.randrange(256)
        else: part[i:i + 4] = struct.pack("<I", r.choice((0, 1, 2, 0xFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, r.getrandbits(32))))[:max(0, len(part) - i)]
    if r.random() < .2: del part[r.randrange(len(part)):]
    return b[:8] + bytes(part) + rest


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=["run", "words", "state12", "damage"])
    p.add_argument("--exe", default=os.environ.get("YYH_EXE") or os.path.join(ROOT, "build", "release", "yyh.exe"), type=os.path.abspath)
    p.add_argument("--old")
    p.add_argument("--only", type=lambda s: s.split(","))
    p.add_argument("--control", action="store_true")
    p.add_argument("--show", action="store_true", help="what each case saw")
    p.add_argument("--write", help="... into this file, for the control")
    p.add_argument("--minutes", type=float, default=60)
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--loads", type=int, default=20, help="packs only loaded before each one that is played")
    p.add_argument("--one", action="store_true", help="only this seed")
    p.add_argument("--keep", help="a folder for what did damage")
    a = p.parse_args()
    a.exe = os.path.abspath(a.exe)
    if a.old: a.old = os.path.abspath(a.old)
    if not (a.control and a.what == "run"):
        for f in (a.exe, ROM):
            if not os.path.exists(f): missing(f)
    a.work = tempfile.mkdtemp(prefix="yyh_faults_")
    try: return {"run": run, "words": words, "state12": state12, "damage": damage}[a.what](a)
    finally: shutil.rmtree(a.work, ignore_errors=True)


if __name__ == "__main__": sys.exit(main())
