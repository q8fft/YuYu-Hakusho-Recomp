#!/usr/bin/env python3
"""options_check.py - the options of the program (engine/rt/options.def).

    options_check.py docs                  writes docs/OPTIONS.md from the table
    options_check.py table --exe EXE       every option is well formed, documented, known to the program, read from the file and the command line
    options_check.py old   --exe EXE       files of 1.2 are read as 1.2 read them: its own reader (from git) against this one, on made-up files
    options_check.py said  --exe EXE       what cannot be used is said, with its line and the nearest name
    options_check.py run   --exe EXE       the game played with each option set otherwise alone, then with all pairs of values (a covering array): whatever touches SHOW or HOST
                                           leaves every byte of the game's memory as it is at every tick (--only alone|pairs, --frames N)

--control: a planted fault must be found (exit 0 then says that it was). Exit 0 held, 1 not, 77 an instrument is missing. Holds no game data."""
import argparse, itertools, os, random, re, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEF, DOCS, ROM = (os.path.join(ROOT, p) for p in ("engine/rt/options.def", "docs/OPTIONS.md", "original/yyh.smc"))
TAG = "restore-1.2-before-m0"
KEYS12 = ("rom", "packs", "scale", "detail", "audio_internal_rate")


def split(line):
    """The places of OPT(...): commas and brackets inside quotes do not count."""
    out, cur, q = [], "", False
    for i, c in enumerate(line):
        if c == '"' and line[i - 1] != "\\": q = not q
        if c == "," and not q: out.append(cur.strip()); cur = ""
        else: cur += c
    return out + [cur.strip()]


def text(s): return s[1:-1].replace('\\"', '"') if s[:1] == '"' else s


def table():
    opts, switches = [], []
    for n, l in enumerate(open(DEF, encoding="utf-8"), 1):
        l = l.strip()
        if l.startswith("OPT("):
            f = [text(x) for x in split(l[4:-1])]
            if len(f) != 9: raise SystemExit("FAIL options.def line %d has %d places, not 9" % (n, len(f)))
            opts.append(dict(zip(("id", "key", "type", "low", "high", "classic", "enhanced", "touches", "help"), f)))
        elif l.startswith("SWITCH("):
            switches.append([text(x) for x in split(l[7:-1])])
    return opts, switches


def takes(o):
    if o["type"] == "FLAG": return "yes, no"
    if o["type"] == "WORD": return ", ".join(o["low"].split("|"))
    if o["type"] == "TEXT": return "text"
    k = "whole number" if o["type"] == "INT" else "number"
    r = " %s to %s" % (o["low"], o["high"]) if o["low"] and o["high"] else " from %s" % o["low"] if o["low"] else ""
    return k + r + (", auto" if o["enhanced"] == "auto" else "")


def document():
    opts, switches = table()
    cell = lambda s: s.replace("|", "\\|") or "-"
    head = ["# Options", "",
            "Made from `engine/rt/options.def` by `tools/options_check.py docs`; not edited by hand.", "",
            "In `yyh.cfg`, beside the program: one line each, `key = value`; `#` begins a comment (a value that holds one stands in quotes). On the command line: `--key value`, which counts more than the",
            "file. What cannot be used is said in the log (`game/last.log`), with its line. `YuYu-Hakusho.exe --help` prints this list.", "",
            "`mode = enhanced` is what runs when nothing is said; `mode = classic` sets the column Classic. Any further line changes one option; the game then calls itself `custom`, unless the option only",
            "touches the window, the keys, the devices or files (HOST). Packs loaded in Classic make it custom too. The log's line `yyh: mode ...` says which one runs and what differs.", "",
            "| Option | Takes | Classic | Enhanced | Touches | |", "|---|---|---|---|---|---|"]
    rows = ["| `%s` | %s | %s | %s | %s | %s |" % tuple(cell(x) for x in (o["key"], takes(o), o["classic"], o["enhanced"], o["touches"], o["help"])) for o in opts]
    tail = ["", "SHOW: how the game is shown or heard. HOST: window, keys, devices, files. LOGIC: what the game computes; only these may change a byte of its memory.", "",
            "## Switches", "", "Only on the command line, for this one run and for the checks.", "", "| Switch | |", "|---|---|"]
    return "\n".join(head + rows + tail + ["| `%s` | %s |" % ((n + " " + v).strip(), cell(h)) for n, v, h in switches]) + "\n"


def ask(exe, args, cfg=None, cwd=None):
    """The program's table with this file and these words, and what it said about them."""
    cmd = [exe, *(["--cfg", cfg] if cfg else []), *args, "--options"]
    r = subprocess.run(cmd, capture_output=True, cwd=cwd, timeout=60)
    rows = [l.split("\t") for l in r.stdout.decode("utf-8", "replace").replace("\r\n", "\n").split("\n") if l]
    return {f[0]: f for f in rows}, r.stderr.decode("utf-8", "replace").replace("\r\n", "\n")


def samples(o):
    """Two values it takes, not the one it has."""
    if o["type"] == "FLAG": return ["yes", "no"]
    if o["type"] == "WORD": return o["low"].split("|")
    if o["type"] == "TEXT": return ["one", "two words"]
    lo, hi = float(o["low"] or 0), float(o["high"] or 1e6)
    return ["%d" % (lo + 1), "%d" % (hi - 1)]


def cmd_table(a):
    opts, switches = table()
    bad = []
    names = [o["key"] for o in opts]
    if a.control: opts.append(dict(opts[-1], id="planted", key="planted"))
    for n in {n for n in names if names.count(n) > 1}: bad.append("%s stands there twice" % n)
    for o in opts:
        if o["type"] not in ("FLAG", "INT", "NUM", "WORD", "TEXT") or o["touches"] not in ("SHOW", "HOST", "LOGIC"): bad.append("%s: no such type or place" % o["key"])
        if o["touches"] == "HOST" and o["classic"] != o["enhanced"]: bad.append("%s is HOST and differs between the modes" % o["key"])
        if len(o["help"]) < 10: bad.append("%s is not explained" % o["key"])
    with tempfile.TemporaryDirectory() as d:
        cfg = os.path.join(d, "a.cfg")
        for mode in ("classic", "enhanced"):
            open(cfg, "w").write("mode = %s\n" % mode)
            t, _ = ask(a.exe, [], cfg)
            if list(t) != [o["key"] for o in opts]: bad.append("the program's table is another one: %s" % sorted(set(t) ^ {o["key"] for o in opts}))
            for o in opts:
                if o["key"] in t and o["key"] != "mode" and t[o["key"]][7] != o[mode]: bad.append("%s in %s: %s, not %s" % (o["key"], mode, t[o["key"]][7], o[mode]))
        for o in opts:
            for v in samples(o):
                for how in ("file", "line", "line="):
                    open(cfg, "w").write("%s = %s\n" % (o["key"], v) if how == "file" else "")
                    t, said = ask(a.exe, [] if how == "file" else ["--" + o["key"], v] if how == "line" else ["--%s=%s" % (o["key"], v)], cfg)
                    if o["key"] not in t or t[o["key"]][7] != v or said: bad.append("%s = %s by the %s: %s %s" % (o["key"], v, how, t.get(o["key"], ["?"])[-1], said.strip()))
    try: doc = open(DOCS, encoding="utf-8", newline="").read().replace("\r\n", "\n")
    except OSError: doc = ""
    if not a.control and doc != document(): bad.append("docs/OPTIONS.md is not what the table says: options_check.py docs")
    return bad, "%d options, %d switches: well formed, documented, read from the file and the command line" % (len(opts), len(switches))


OLD_MAIN = r"""
#include <stdio.h>
#include <fcntl.h>
#include <io.h>
#include "eng_rt.h"
int main(int n, char **v) {
  _setmode(1, _O_BINARY);
  for (int f = 1; f < n; f++) {
    if (eng_cfg_load(v[f])) return 1;
    for (const char *const *k = (const char *const[]){"rom", "packs", "scale", "detail", "audio_internal_rate", 0}; *k; k++) { const char *s = eng_cfg_get(*k); printf("%s\t", s ? s : "\x01"); }
    printf("\n");
  }
  return 0;
}
"""


def old_reader(d):
    for f in ("eng_io.c", "eng_rt.h"):
        r = subprocess.run(["git", "show", "%s:engine/rt/%s" % (TAG, f)], cwd=ROOT, capture_output=True)
        if r.returncode: print("no", TAG); sys.exit(77)
        open(os.path.join(d, f), "wb").write(r.stdout)
    open(os.path.join(d, "main.c"), "w").write(OLD_MAIN)
    gcc = os.path.join(os.environ.get("YYH_MINGW", r"C:\msys64\mingw64\bin"), "gcc.exe")
    if not os.path.exists(gcc): print("no gcc"); sys.exit(77)
    exe = os.path.join(d, "old.exe")
    subprocess.run([gcc, "-O1", "-I", d, os.path.join(d, "main.c"), os.path.join(d, "eng_io.c"), "-o", exe], check=True, env=dict(os.environ, PATH=os.path.dirname(gcc) + os.pathsep + os.environ["PATH"]))
    return exe


def atoi(s):
    m = re.match(r"\s*[+-]?\d+", s)
    return int(m.group()) if m else 0


def atof(s):
    m = re.match(r"\s*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?", s)
    return float(m.group()) if m else 0.0


def meant(old):
    """What 1.2 did with the texts it read (yyh_app.c, eng_host.c, aud_front.c of that version)."""
    v = {k: None if x == "\x01" else x for k, x in zip(KEYS12, old)}
    scale, detail, rate = atoi(v["scale"] or ""), atoi(v["detail"] or ""), atof(v["audio_internal_rate"] or "")
    return {"rom": v["rom"] or "", "packs": v["packs"] or "", "scale": scale if scale > 0 else 3, "detail": max(detail, 0), "audio_internal_rate": rate if rate > 0 else 32000.0}


def made_up(rng):
    """A file somebody could have: within what 1.2 could hold, no '#' inside quotes (that is new)."""
    keys = KEYS12 * 3 + ("Scale", "scal", "", "other", "rom2")
    vals = ["3", "4", " 2 ", "0", "-1", "big", "3x", "1.5", "50", "auto", "AUTO", "packs", "my packs", "'q'", '"a b"', '"open', "it's", "a=b", "C:\\games\\yyh.smc", "/x/y", "32000", "44100.5", "1e4", "", '""', "\"it\"s\"", "\u0645\u062c\u0644\u062f"]
    out = []
    for _ in range(rng.randrange(1, 24)):
        k, v = rng.choice(keys), rng.choice(vals)
        l = rng.choice(["%s = %s", "%s=%s", "  %s\t=  %s  ", "%s = %s # why", "%s = %s#x", "# %s = %s", "%s %s", "\"%s\" = %s", "%s = %s = 3"]) % (k, v)
        out.append(l if not re.search(r"""=\s*(["'])[^"']*#[^"']*\1""", l) else "")
    return rng.choice(["\n", "\r\n"]).join(out) + rng.choice(["", "\n"])


def cmd_old(a):
    rng, bad, n = random.Random(12), [], 0
    with tempfile.TemporaryDirectory() as d:
        old, files = old_reader(d), []
        here = [b"# scale: the window's size (1 to 6); F11 or Alt+Enter: the whole screen\r\nscale = 3\r\n# detail: pixels for one of the game's while finer drawings are in view; auto: as fine as they are and the window shows\r\ndetail = auto\r\npacks = packs\r\n"]
        for i in range(a.files):
            p = os.path.join(d, "%04d.cfg" % i)
            open(p, "wb").write(here[0] if not i else made_up(rng).encode())
            files.append(p)
        was = []
        for i in range(0, len(files), 100):
            was += subprocess.run([old, *files[i:i + 100]], capture_output=True, check=True).stdout.decode("utf-8", "replace").split("\n")[:-1]
        for p, w in zip(files, was):
            want = meant(w.split("\t")[:5])
            if a.control: want["scale"] += 1
            t, _ = ask(a.exe, [], p)
            got = {"rom": t["rom"][7], "packs": t["packs"][7], "scale": atoi(t["scale"][7]), "detail": atoi(t["detail"][7]), "audio_internal_rate": atof(t["audio_internal_rate"][7])}
            n += 1
            if got != want: bad.append("%s: %s, 1.2: %s\n%s" % (os.path.basename(p), got, want, open(p, encoding="utf-8").read()))
    return bad, "%d files read as 1.2 read them" % n


def cmd_said(a):
    """(file, words) -> what must be in the log, what the option must be then"""
    many = "".join("# %d\npacks = p%d\n" % (i, i) for i in range(60))
    long = "x" * 900
    CASES = [("scal = 4\n", [], ["line 1", '"scal"', '"scale"'], {"scale": "3"}), ("\n\nscale = big\n", [], ["line 3", "big", "1 or more"], {"scale": "3"}),
             ("detail = fine\n", [], ["line 1", "auto"], {"detail": "auto"}), ("volume = 130\n", [], ["line 1", "from 0 to 100"], {"volume": "100"}),
             ("just words\n", [], ["line 1", "key = value"], {}), ("Scale = 4\n", [], ['"Scale"', '"scale"'], {"scale": "3"}),
             (many + "scale = 5\n", [], [], {"scale": "5", "packs": "p59"}), ("packs = %s\n" % long, [], [], {"packs": long}),
             ('packs = "p#1"  # mine\n', [], [], {"packs": "p#1"}), ("packs = 'a # b'\n", [], [], {"packs": "a # b"}), ("packs = p#1\n", [], [], {"packs": "p"}),
             ("\ufeffscale = 6\n", [], [], {"scale": "6"}), ("", ["--frmes", "3"], ['"--frmes"', '"--frames"'], {}), ("", ["--detial=4"], ['"--detial"', '"--detail"'], {"detail": "auto"}),
             ("", ["--scale"], ["needs a value"], {"scale": "3"}), ("scale = 2\n", ["--scale", "5", "--scale", "6"], [], {"scale": "5"}), ("", ["--pace", "--frames", "3"], [], {"pace": "fast"}),
             ("", ["--pace", "original"], [], {"pace": "original"}), ("", ["--sprite-limit", "--frames", "2"], [], {"sprite_limit": "yes"}), ("mode = clasic\n", [], ["line 1", "classic|enhanced|custom"], {"pace": "fast"}),
             ("volume = 50\nmode = classic\n", [], [], {"pace": "original", "volume": "50"}), ("mode = classic\n", ["--mode", "enhanced"], [], {"pace": "fast"})]
    bad = []
    with tempfile.TemporaryDirectory() as d:
        cfg = os.path.join(d, "yyh.cfg")
        for text_, words, log, want in CASES:
            open(cfg, "w", encoding="utf-8", newline="").write(text_)
            t, said = ask(a.exe, words, cfg)
            if a.control: said = ""
            for s in log:
                if s not in said: bad.append("%r %s: the log does not hold %r: %s" % (text_[:40], words, s, said.strip()[:200]))
            if not log and said: bad.append("%r %s: said for nothing: %s" % (text_[:40], words, said.strip()[:200]))
            for k, v in want.items():
                if t[k][7] != v: bad.append("%r %s: %s is %.60s" % (text_[:40], words, k, t[k][7]))
    return bad, "%d cases said as they must be" % len(CASES)


# ---- the game's memory does not know the options -----------------------------------------------------------------------------
RECORDINGS = os.environ.get("YYH_ORACLE") or os.path.join(ROOT, "build", "oracle")   # recordings of the original: not part of the source, run exits 77 without them
REFERENCE, ROUTE_WORDS = os.path.join(RECORDINGS, "duel_2p_win.port.tick"), ["--fighter", "1=demo:dark_yusuke", "--packs", os.path.join(ROOT, "engine", "content", "packs")]
BESIDE = {"p1_up": ["I, pad:lefttrigger+"], "scale": ["1", "5"], "detail": ["0", "1", "4"], "volume": ["0", "37"], "audio_internal_rate": ["8000", "48000"], "display": ["1"], "p1_pad": ["0"], "p2_pad": ["1"], "stick": ["1"],
          "audio_device": ["nothing is called this"]}


def levels(o):
    """What it stands at by itself, then what else is tried."""
    if o["key"] in BESIDE: other = BESIDE[o["key"]]
    elif o["type"] == "FLAG": other = ["yes", "no"]
    elif o["type"] == "WORD": other = o["low"].split("|")
    elif o["type"] == "TEXT": other = ["F, pad:guide"]
    else: raise SystemExit("FAIL %s: say in BESIDE which values are tried" % o["key"])
    return [None] + [v for v in other if v != o["enhanced"]]


def covering(sizes, seed=1):
    """Few rows in which every two values of every two options meet."""
    rng, n = random.Random(seed), len(sizes)
    left = {(i, x, j, y) for i, j in itertools.combinations(range(n), 2) for x in range(sizes[i]) for y in range(sizes[j])}
    rows = []
    while left:
        best = None
        for _ in range(30):
            i, x, j, y = rng.choice(sorted(left)) if len(left) < 400 else next(iter(left))
            row = {i: x, j: y}
            for k in rng.sample(range(n), n):
                if k in row: continue
                gain = lambda v: sum((min(k, m), v if k < m else w, max(k, m), w if k < m else v) in left for m, w in row.items())
                g = [gain(v) for v in range(sizes[k])]
                row[k] = rng.choice([v for v in range(sizes[k]) if g[v] == max(g)])
            new = {(i, row[i], j, row[j]) for i, j in itertools.combinations(range(n), 2)} & left
            if best is None or len(new) > len(best[1]): best = row, new
        rows.append([best[0][k] for k in range(n)])
        left -= best[1]
    return rows


def route(d):
    """The pads of two players in a duel, tick by tick, from the recorded original (its tick log: "T tick 0 pads 0", then "W ...")."""
    def ticks(path):
        k = None
        for ln in open(path, encoding="ascii", errors="replace"):
            if ln.startswith("T "): f = ln.split(); k, pads = int(f[1]), f[3]
            elif ln.startswith("W") and k is not None: yield k, pads, None; k = None
    out, last = [], None
    for k, pads, _ in ticks(REFERENCE):
        b = bytes.fromhex(pads)
        if pads != last: out.append("%d %02X%02X %02X%02X\n" % (k + 1, b[1], b[0], b[3], b[2])); last = pads
    open(os.path.join(d, "pads"), "w").writelines(out)


def play(a, d, words, mode):
    tick = os.path.join(d, "run.tick")
    if os.path.exists(tick): os.remove(tick)
    r = subprocess.run([a.exe, "--rom", ROM, "--cfg", "none", "--hidden", "--hz", "100000", "--fixed-seed", "--frames", str(a.frames), "--input", os.path.join(d, "pads"), "--content-report", os.path.join(d, "report"), *ROUTE_WORDS, "--mode", mode, "--tick-log", tick, *words],
                       capture_output=True, text=True, errors="replace", timeout=240)
    if r.returncode or not os.path.exists(tick): return "ended with %d: %s" % (r.returncode, r.stderr[-300:])
    return open(tick, "rb").read()


def where(x, y):
    """The first tick two logs part at."""
    for p, q in zip(x.split(b"\n"), y.split(b"\n")):
        if p != q: return "first at: %.60s | %.60s" % (p.decode(), q.decode())
    return "one ends earlier"


def cmd_run(a):
    for p in (ROM, REFERENCE):
        if not os.path.exists(p): print("missing:", p, "(the recordings of the original: name their folder in YYH_ORACLE)" if p == REFERENCE else ""); sys.exit(77)
    free = [(o["key"], levels(o)) for o in table()[0] if o["touches"] != "LOGIC" and o["key"] not in ("rom", "packs")]
    if a.control: free = free[:5] + [("test-fault", [None, "byte@900"])]   # an option that writes one byte of the game's memory
    bad, runs = [], 0
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        route(d)
        base = {m: play(a, d, [], m) for m in ("enhanced", "classic")}
        for m, b in base.items():
            if isinstance(b, str): raise SystemExit("FAIL %s by itself: %s" % (m, b))       # nothing can be said then, and a control has found nothing
            if play(a, d, [], m) != b: raise SystemExit("FAIL %s by itself: two runs differ" % m)
            if b.count(b"\n") < a.frames: raise SystemExit("FAIL %s: the log holds %d lines for %d pictures" % (m, b.count(b"\n"), a.frames))
        said = open(os.path.join(d, "report"), encoding="utf-8").read()
        if "entered 0" in said or "record 0: number 64 active 1" not in said: raise SystemExit("FAIL the battle with the pack's fighter did not begin: " + said[-200:])
        todo, keys = [], [k for k, _ in free if re.match("p[12]_", k) and k[3:] != "pad"]         # the pads come from a file here, so these go together
        if a.only != "pairs" and keys: todo.append(("enhanced", {k: vs[1] for k, vs in free if k in keys}))
        if a.only != "pairs": todo += [(m, {k: v}) for m in ("enhanced",) + (("classic",) if a.control else ()) for k, vs in free if k not in keys for v in vs[1:]]
        if a.only != "alone":
            rows = covering([2] + [len(vs) for _, vs in free])
            todo += [(("enhanced", "classic")[r[0]], {k: vs[x] for (k, vs), x in zip(free, r[1:]) if vs[x] is not None}) for r in rows]
        wrong, right = [], []
        for m, kv in todo:
            got = play(a, d, [w for k, v in kv.items() for w in ("--" + k, v)], m)
            runs += 1
            same = got == base[m]
            (right if same else wrong).append(set(kv.items()))
            if not same: bad.append("%s with %s: %s" % (m, " ".join("%s=%s" % x for x in kv.items())[:300], got if isinstance(got, str) else where(base[m], got)))
            print("  %d of %d %s" % (runs, len(todo), "same" if same else "DIFFERS"), file=sys.stderr, flush=True)
    if wrong:
        guilty = set.intersection(*wrong) - set().union(*right, set())
        bad.insert(0, "in every run that differs and in no other: %s" % (", ".join("%s = %s" % x for x in guilty) or "nothing single"))
        if a.control and guilty != {("test-fault", "byte@900")}: return [], ""
    return bad, "%d options other than LOGIC in %d runs of %d pictures: the game's memory equal at every tick" % (len(free), runs, a.frames)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=("docs", "table", "old", "said", "run"))
    ap.add_argument("--exe")
    ap.add_argument("--files", type=int, default=400)
    ap.add_argument("--frames", type=int, default=3600)
    ap.add_argument("--only", choices=("alone", "pairs"))
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    a.exe = a.exe or os.environ.get("YYH_EXE") or "the program (--exe or YYH_EXE)"
    a.exe = os.path.abspath(a.exe) if os.path.exists(a.exe) else a.exe
    if a.cmd == "docs":
        open(DOCS, "w", encoding="utf-8", newline="\n").write(document())
        return 0
    if not a.exe or not os.path.exists(a.exe): print("no program:", a.exe); return 77
    a.exe = os.path.abspath(a.exe)
    bad, good = globals()["cmd_" + a.cmd](a)
    for b in bad[:12]: print("FAIL " + b if not a.control else "found: " + b[:160])
    if a.control: print("control: %s" % ("found, as it must be" if bad else "NOT FOUND")); return 0 if bad else 1
    print("%s: %s" % (a.cmd, good if not bad else "%d FAILURES" % len(bad)))
    return 1 if bad else 0


if __name__ == "__main__": sys.exit(main())
