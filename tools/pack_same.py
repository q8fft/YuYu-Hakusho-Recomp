#!/usr/bin/env python3
"""pack_same.py - did a change to a pack touch anything else? Every command of every fighter, given by the first and by the second
player with the pack loaded, before the change and after it: the pictures (every fourth), the sound, the health and the way it ends.

    pack_same.py record PACKS OUT.json [--jobs 3]      plays them: about 20 minutes with three at a time
    pack_same.py compare BEFORE.json AFTER.json --changed "demo:dark_yusuke down.r,@0 down.l"
                                                       exit 0 when the named commands differ, on both sides, and no other does
    pack_same.py record PACKS OUT.json --who @0,demo:dark_yusuke       only these

PACKS is the folder the program is given (the player's own packs folder); it is only read. The pack's fighters take all six
buttons, the game's own the four the game has (and all six where the pack gives them one). BEFORE is made from a backup of the folder. `compare` is its own
control: a command named in --changed that plays as before fails, as an unnamed one that does not. The same program plays a command
the same way twice. Nothing it writes holds game data: hashes and numbers. Exit 77: an instrument is missing."""
import argparse, glob, hashlib, json, os, shutil, sys, tempfile, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import move_lab as M
RC = M.RC


def ours(packs):
    """the fighters the packs bring, and the game's own ones they give moves to"""
    new, given = [], set()
    for doc in M.packs_of(argparse.Namespace(packs=packs)).values():
        for i, f in (doc.get("fighters") or {}).items():
            if i.startswith("@"): given |= {i} if f.get("moves") else set()
            else: new.append("%s:%s" % (doc["id"], i))
    return new, given


def one(a, fighter, side, them, buttons, work):
    """all commands of a fighter from one side -> {name: what came of it}. Each in a program of its own: what still sounds of one
    command goes on after a state is restored, and would be heard in the next"""
    R = {}
    for d in RC.HOLD:
        for b in buttons:
            if a.only and "%s.%s" % (d, b) not in a.only: continue
            g = M.engine(a, a.packs)
            try: R["%s side %d %s.%s" % (fighter, side + 1, d, b)] = command(g, fighter, side, them, d, b, work)
            finally: g.close()
    return R


def command(g, fighter, side, them, d, b, work):
    M.battle(g, them if side else fighter, fighter if side else them)
    me, other = 0x1000 + 0x180 * side, 0x1180 - 0x180 * side
    turned = lambda q: q & ~(RC.LEFT | RC.RIGHT) | (RC.RIGHT if q & RC.LEFT else 0) | (RC.LEFT if q & RC.RIGHT else 0)
    two = lambda t, mine, his: [t, turned(his), turned(mine)] if side else [t, mine, his]
    back, called = d == "back", False
    if d == "down2": g.put(me + RC.DOWN2, 1)
    g("run", ticks=20, pads=[two(0, RC.HOLD[d], RC.LEFT if back else 0)])
    if back: g.put(other + 0x20, 0x6000); g("run", ticks=4, pads=[two(0, RC.LEFT, RC.LEFT | RC.A)])
    for _ in range(12):
        g.put(me + 0x20, 0x6000)
        if d == "down2": g.put(me + RC.DOWN2, 1)
        g("run", ticks=8, pads=[two(0, RC.HOLD[d] | M.BIT[b], RC.LEFT if back else 0), two(4, RC.HOLD[d], RC.LEFT if back else 0)])
        s = g("state")
        called = bool(s["records"][side]["move"] or s["records"][side]["state"] >= 6 or s["sub"] != 2)
        if called: break
    r = g("run", ticks=3000, stop={"main": 8, "sub": 2}, every=4, out=work + "/p", sound=work + "/w.wav")
    h, P = hashlib.sha256(), sorted(glob.glob(work + "/p_*.png"))
    for p in P:
        h.update(open(p, "rb").read()); os.remove(p)
    heard = hashlib.sha256(open(work + "/w.wav", "rb").read()).hexdigest()[:16]
    g("run", ticks=40)
    s = g("state")
    return dict(called=called, ticks=r["ticks"], pictures=len(P), pic=h.hexdigest()[:16], snd=heard, main=s["main"], sub=s["sub"], hp=[z["hp"] for z in s["records"][:2]], fault=r.get("fault"))


def record(a):
    if not os.path.isdir(a.packs): M.missing(a.packs)
    new, given = ours(a.packs)
    first = new[0] if new else "@3"
    jobs = [(f, s) for f in (a.who.split(",") if a.who else new + ["@%d" % i for i in range(20)]) for s in (0, 1)]
    R, wrong, lock, t0, n = {}, [], threading.Lock(), time.time(), len(jobs)

    def worker():
        while True:
            with lock:
                if not jobs or wrong: return
                f, side = jobs.pop(0)
            work = tempfile.mkdtemp(prefix="pack_same_").replace("\\", "/")
            try:                                          # the game's own meet the pack's fighter, and the one it gives moves to
                them = "@2" if f in new or f == "@0" else (first, "@0")[side]
                r = one(a, f, side, them, "abxylr" if f in new or f in given else "abxy", work)
            except BaseException as e:
                with lock: wrong.append("%s side %d: %s" % (f, side + 1, e))
                return
            finally: shutil.rmtree(work, ignore_errors=True)
            with lock:
                R.update(r)
                print("%s side %d: %d commands; %d of %d, %.0f s" % (f, side + 1, len(r), n - len(jobs), n, time.time() - t0), flush=True)
    T = [threading.Thread(target=worker) for _ in range(a.jobs)]
    for t in T: t.start()
    for t in T: t.join()
    if wrong: print("FAIL", "; ".join(wrong)); return 1
    json.dump(R, open(a.out, "w"), indent=0, sort_keys=True)
    bad = [k for k, v in R.items() if v["fault"] or v["main"] != 8 and min(v["hp"])]
    print("%d commands played, %.0f s%s" % (len(R), time.time() - t0, "; FAIL " + ", ".join(bad) if bad else ""))
    return 1 if bad else 0


def compare(a):
    A, B = (json.load(open(p)) for p in (a.packs, a.out))
    said = {"%s side %d %s" % (f, s, c) for f, c in (x.split() for x in a.changed.split(",") if x.strip()) for s in (1, 2)}
    differ = {k for k in A if k in B and A[k] != B[k]}
    health = [k for k in sorted(differ & said) if A[k]["hp"] != B[k]["hp"]]
    wrong = [("another command differs", sorted(differ - said)), ("named but the same as before", sorted((said & set(A)) - differ)),
             ("named but never played", sorted(said - set(A))), ("only in one of the two", sorted(set(A) ^ set(B)))]
    print("%d commands: %d the same in every picture taken (one of four), sound and number, %d differ" % (len(set(A) & set(B)), len((set(A) & set(B)) - differ), len(differ)))
    print("the changed ones leave %s" % ("the same health as before" if not health else "another health: " + "; ".join("%s %s -> %s" % (k, A[k]["hp"], B[k]["hp"]) for k in health)))
    for what, l in wrong:
        if l: print("FAIL %s: %s" % (what, ", ".join(l[:30])))
    return 1 if any(l for _, l in wrong) else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=("record", "compare"))
    p.add_argument("packs", metavar="PACKS|BEFORE"); p.add_argument("out", metavar="OUT|AFTER")
    p.add_argument("--exe", default=M.EXE, type=os.path.abspath)
    p.add_argument("--jobs", type=int, default=3); p.add_argument("--who", default=""); p.add_argument("--changed", default=""); p.add_argument("--only", default="", help="these commands only: down.r,back.b")
    a = p.parse_args()
    return dict(record=record, compare=compare)[a.what](a)


if __name__ == "__main__":
    sys.exit(main())
