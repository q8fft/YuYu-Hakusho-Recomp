#!/usr/bin/env python3
"""logic_check.py - logic that was made for another engine is never used (game_rt.h GAME_CONTRACT, native.py CONTRACT).

    logic_check.py source [--logic DIR]   the development build: generated files without the number, with another one, with the right one;
                                      with DIR (what native.py wrote): every name its pieces need is one the delivered program gives (logic_syms.def)
    logic_check.py program --zip Z    the delivered program (package.py build), in a copy of its own (--work DIR, removed at the end unless --keep)

  old files       whole, but another version's, under the name the program looks for: made anew from its own tools, then it plays
  old tools       the program beside another version's folder "make" (a zip unpacked in part): it does not start, and says why
--control: the old files are there again at the end; that must be found. Exit 0 held, 1 not, 77 the zip, the cartridge or a compiler is missing.
Holds no game data."""
import argparse, glob, os, re, shutil, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import start_check as s  # noqa: E402
MARK = "made_by_an_old_one"


def source(a):
    cc = shutil.which("gcc") or "C:/msys64/mingw64/bin/gcc.exe"
    if not os.path.exists(cc): print("no C compiler"); return 77
    number = {p: int(re.search(r"^(?:#define GAME_)?CONTRACT (?:= )?(\d+)", open(os.path.join(s.ROOT, p), encoding="utf-8").read(), re.M).group(1))
              for p in ("engine/game/game_rt.h", "tools/lift816/native.py")}
    s.must(len(set(number.values())) == 1, "the engine and the generator have one number: %s" % number)
    n = number["engine/game/game_rt.h"] + (1 if a.control else 0)
    inc = sum((["-I", os.path.join(s.ROOT, "engine", d)] for d in ("game", "video", "render", "content", "rt")), [])
    for what, line, want in (("no number", "", False), ("the number before", "#define GAME_CODE_FOR %d\n" % (n - 1), False), ("its number", "#define GAME_CODE_FOR %d\n" % n, True)):
        r = subprocess.run([cc, "-fsyntax-only", "-xc", "-", *inc], input="#define GAME_CODE_H\n" + line + '#include "game_rt.h"\n', text=True, capture_output=True,
                           env=dict(os.environ, PATH=os.path.dirname(cc) + os.pathsep + os.environ["PATH"]))
        s.must((r.returncode == 0) == want and (want or "was made for another engine" in r.stderr), "logic with %s is %s" % (what, "compiled" if want else "a compile error"))
    if not a.logic: print("  (without --logic the names the logic needs are not looked at)"); return
    given = set(re.findall(r"SYM\((\w+)\)", open(os.path.join(s.ROOT, "engine", "app", "logic_syms.def")).read())) | {"memcpy", "memset"}
    need, made = set(), set()
    with tempfile.TemporaryDirectory() as d:
        for f in sorted(glob.glob(os.path.join(a.logic, "game_*.c"))):
            o = os.path.join(d, os.path.basename(f) + ".o")
            subprocess.run([cc, "-O0", "-std=c11", "-ffreestanding", "-fwrapv", "-fno-strict-aliasing", "-fno-stack-protector", "-mno-stack-arg-probe", "-w", "-I", a.logic, *inc,
                            "-c", f, "-o", o], check=True, env=dict(os.environ, PATH=os.path.dirname(cc) + os.pathsep + os.environ["PATH"]))
            for ln in subprocess.run([os.path.join(os.path.dirname(cc), "nm"), o], capture_output=True, text=True, check=True).stdout.splitlines():
                k = ln.split()
                (need if k[-2] == "U" else made).add(k[-1])
    if a.control: given.discard("clock_walk")
    missing = sorted(need - made - given)
    s.must(len(made) > 100 and not missing, "the delivered program gives the logic all it needs: %d names, missing %s" % (len(need - made), missing or "none"))


def program(a):
    for p in (a.zip, s.ROM):
        if not p or not os.path.exists(p): print("missing:", p or "--zip"); return 77
    work = tempfile.mkdtemp(prefix="logic-", dir=a.work)
    try:
        s.unzip(a.zip, work)
        home = os.path.join(work, s.NAME)
        make, kept = os.path.join(home, "make"), os.path.join(work, "make.kept")
        shutil.copytree(make, kept)
        for p, pat, to in ((os.path.join(make, "tools", "lift816", "native.py"), r"^CONTRACT = \d+", "CONTRACT = 0"), (os.path.join(make, "game_rt.h"), r"^#define GAME_CONTRACT \d+", "#define GAME_CONTRACT 0")):
            t = open(p, encoding="utf-8", newline="").read()
            with open(p, "w", encoding="utf-8", newline="") as f: f.write(re.sub(pat, to, t, flags=re.M) + ("" if p.endswith(".py") else "\nstatic const int %s __attribute__((used)) = 1;\n" % MARK))
        rc, said = s.start(home, "--prepare", s.ROM, quiet=False, wait=600)
        logic = glob.glob(glob.escape(os.path.join(home, "game")) + "/logic-*")
        s.must(rc == 0 and len(logic) == 1, "another version's tools make their logic (%d %s)" % (rc, said[-200:]))
        if s.bad: return
        old = os.path.join(work, "old")
        shutil.copytree(logic[0], old)
        marked = lambda: sum(MARK.encode() in open(f, "rb").read() for f in glob.glob(glob.escape(logic[0]) + "/*.o"))
        s.must(marked() > 1, "they can be told apart (%d files)" % marked())
        rc, said = s.start(home, "--headless", "--frames", "60", "--hz", "1000", quiet=False, wait=600)
        s.must(rc == 4 and "another version" in said, "with the old tools beside it the program does not start, and says why (%d %s)" % (rc, said.strip()[-160:]))
        shutil.rmtree(make)
        shutil.move(kept, make)
        shutil.rmtree(logic[0])
        shutil.copytree(old, logic[0])
        rc, said = s.start(home, "--headless", "--frames", "60", "--hz", "1000", quiet=False, wait=600)
        if a.control:
            shutil.rmtree(logic[0])
            shutil.copytree(old, logic[0])
        n = len(glob.glob(glob.escape(logic[0]) + "/*.o"))
        s.must(rc == 0 and n > 1 and not marked() and os.path.exists(os.path.join(logic[0], "done")), "with its own tools it makes the old files anew and plays (%d; %d files, %d of them old)" % (rc, n, marked()))
    finally:
        if not a.keep: shutil.rmtree(s.long(work), ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("part", choices=("source", "program"))
    ap.add_argument("--zip")
    ap.add_argument("--logic")
    ap.add_argument("--work", default=tempfile.gettempdir())
    ap.add_argument("--keep", action="store_true")
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    rc = {"source": source, "program": program}[a.part](a)
    if rc: return rc
    if a.control: print("control: " + ("found, as it must be" if s.bad else "NOT FOUND")); return 0 if s.bad else 1
    print("logic: " + ("%d things as they must be" % s.done if not s.bad else "%d WRONG of %d" % (len(s.bad), s.done)))
    return 1 if s.bad else 0


if __name__ == "__main__": sys.exit(main())
