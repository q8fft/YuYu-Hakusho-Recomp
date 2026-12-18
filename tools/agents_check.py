#!/usr/bin/env python3
"""agents_check.py - the studio's programs that work for it (engine/app/agents.c), asked over its own address, with a stand-in agent
(studio/test/agent). No real agent is started, nothing leaves this computer.

  agents_check.py --exe YYH.EXE --rom ROM              every check (about a minute)
  agents_check.py --exe ... --rom ... --control        the same checks, each with one thing made wrong: every one of them must fail

The work happens in a folder whose name has spaces and Arabic letters. Exit 0: all held; 1: something did not (the control: always 1
when it found every fault, 0 when one went unnoticed); 77: no program or ROM. Holds no game data."""
import argparse, ctypes, http.client, json, os, shutil, subprocess, sys, tempfile, threading, time
from pathlib import Path
from urllib.parse import quote

ROOT = Path(__file__).resolve().parent.parent
PNG = b"\x89PNG\r\n\x1a\n" + bytes(range(256)) * 40
NAME = "رسمة الوقوف ١.png"


class Studio:
    def __init__(self, o, home, port):
        self.o, self.home, self.port, self.p = o, home, port, None
        self.packs, self.work = home / "packs", home / "عمل"

    def open(self):
        self.p = subprocess.Popen([self.o.exe, "--rom", self.o.rom, "--cfg", "none", "--studio", "--no-open", "--port", str(self.port), "--packs", str(self.packs), "--pages", str(ROOT / "studio")],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env={**os.environ, "YYH_WORK_DIR": str(self.work)})
        for _ in range(100):
            try:
                if self.ask("GET", "/agents/list")[0] == 200: return
            except OSError: time.sleep(0.1)
        raise RuntimeError("the studio did not start")

    def close(self):
        if self.p and self.p.poll() is None: self.p.kill(); self.p.wait()

    def ask(self, how, path, body=None, studio=True, headers=None, limit=40):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=limit)
        try:
            if isinstance(body, (dict, list)): body = json.dumps(body, ensure_ascii=False).encode()
            c.request(how, path, body, {**({"X-Studio": "1"} if studio else {}), **(headers or {})})
            r = c.getresponse()
            return r.status, r.read()
        finally: c.close()

    def json(self, how, path, body=None):
        code, b = self.ask(how, path, body)
        if code != 200: raise AssertionError(f"{how} {path}: {code} {b[:200].decode('utf-8', 'replace')}")
        return json.loads(b)

    def job(self, model, start=True, files=None, agent="standin", **more):
        j = self.json("POST", "/jobs", {"agent": agent, "title": "مهمة " + model, "task": {"of": "check"}, "start": False, **more})
        for n, b in (files or {}).items():
            code, t = self.ask("PUT", f"/jobs/{j['id']}/files/{quote(n)}", b)
            assert code == 200, t
        if start: self.start(j, model)
        return j

    def start(self, j, model, *extra): return self.json("POST", f"/jobs/{j['id']}/start", {"args": ["run", "--model", model, "--folder", j["folder"], *extra], "stdin": "ارسم \"هذا\"\nمن فضلك"})

    def wait(self, j, limit=30):
        log, at, end, seen = "", 0, time.time() + limit, 0
        while time.time() < end:
            r = self.json("GET", f"/jobs/{j['id']}?from={at}")
            log, at, seen = log + r["log"], r["at"], seen + bool(r["log"])
            if r["state"] not in ("ready", "running"): return {**r, "log": log, "seen": seen}
            time.sleep(0.1)
        raise AssertionError(f"still {r['state']} after {limit} s")


def alive(pid):
    h = ctypes.windll.kernel32.OpenProcess(0x1000, False, pid)
    if not h: return False
    code = ctypes.c_ulong()
    ctypes.windll.kernel32.GetExitCodeProcess(h, ctypes.byref(code))
    ctypes.windll.kernel32.CloseHandle(h)
    return code.value == 259


def eq(a, b, what=""): assert a == b, f"{what}: {str(a)[:200]!r} is not {str(b)[:200]!r}"
def said(r): return [json.loads(l) for l in r["log"].split("\n") if l.startswith("{")]


# Every check gets the studio and `bad`: with it one thing is wrong, and the check must notice
def lists(s, bad):
    """the definitions: the studio's own, the user's own first, a program that is missing, a file that is broken"""
    d = {a["id"]: a for a in s.json("GET", "/agents/list")}
    assert d["standin"]["path"].lower().endswith("python.exe") and d["standin"]["mine"], d["standin"]
    eq(d["nobody"]["path"], "" if not bad else "x", "a program that is not there")
    assert "line" in d["broken.json"]["error"], d["broken.json"]
    eq(d["standin"]["url"], "/agents/mine/standin.js", "its module")
    code, b = s.ask("GET", d["standin"]["url"], studio=False)
    eq((code, b), (200, (ROOT / "studio/test/agent/standin.js").read_bytes()), "its module's text")
    for f in (ROOT / "studio/agents").glob("*.json"): assert json.loads(f.read_text(encoding="utf-8"))["id"] in d, f.name
    eq(s.ask("GET", "/agents/mine/standin.json", studio=False)[0], 404, "only scripts are given out")


def asks(s, bad):
    """questions: only those of the definition, with their input and patience; the studio answers others meanwhile"""
    r = s.json("POST", "/agents/ask", {"agent": "standin", "ask": "version"})
    eq((r["code"], r["out"].strip()), (0, "standin 1.0" if not bad else "2.0"), "its version")
    r = s.json("POST", "/agents/ask", {"agent": "standin", "ask": "talk"})
    l = [json.loads(x) for x in r["out"].strip().split("\n")]
    eq([(x["id"], x["says"], x["without"]) for x in l], [(i, "مرحبا " + os.environ["USERNAME"], True) for i in (1, 2)], "input, output and surroundings")
    got = []
    t = threading.Thread(target=lambda: got.append(s.json("POST", "/agents/ask", {"agent": "standin", "ask": "slow"})))
    t.start()
    time.sleep(0.3)
    t0 = time.time()
    s.json("GET", "/jobs")
    assert time.time() - t0 < 0.5 and t.is_alive(), "the studio stood still"
    t.join()
    eq(got[0]["code"], -1, "a question without an answer")
    eq(s.ask("POST", "/agents/ask", {"agent": "standin", "ask": "run"})[0], 404, "a question it does not have")
    eq(s.ask("POST", "/agents/ask", {"agent": "nobody", "ask": "version"})[0], 409, "a question to one that is not there")


def works(s, bad):
    """a whole run: arguments, input, files with Arabic names in and out, what stays of it"""
    j = s.job("good", start=False, files={"input/" + NAME: PNG, "brief.md": "نص".encode()})
    words = ['a b', 'quo"te', 'back\\', 'both\\"', '', 'ع', '%PATH%', '&|<>^!', "a\\ b\\\\"]
    s.start(j, "good" if not bad else "fail", *words)
    r = s.wait(j)
    first = said(r)[0]
    eq((r["state"], r["code"]), ("done", 0), "its end")
    eq(first["args"][5:], words, "its arguments")
    eq(first["prompt"], 'ارسم "هذا"\nمن فضلك', "its input")
    eq(os.path.normcase(first["cwd"]), os.path.normcase(os.path.normpath(j["folder"])), "its folder")
    files = {f[0]: f[1] for f in r["files"]}
    eq(files.get("output/" + NAME), len(PNG), "what came")
    eq(s.ask("GET", f"/jobs/{j['id']}/files/output/{quote(NAME)}"), (200, PNG), "the picture")
    assert not [f for f in files if "log" in f or "job.json" in f], files
    k = {x["id"]: x for x in s.json("GET", "/jobs")}[j["id"]]
    eq((k["state"], k["title"], k["task"]), ("done", "مهمة good", {"of": "check"}), "its record")
    eq(s.ask("POST", f"/jobs/{j['id']}/start", {})[0], 409, "a second start")


def fails(s, bad):
    """a run that fails says so, with the program's own words"""
    r = s.wait(s.job("fail" if not bad else "good"))
    eq((r["state"], r["code"]), ("failed", 3), "its end")
    assert "gave up" in r["log"] and "no wish" in r["log"], r["log"]


def progress(s, bad):
    """what it says comes while it works, from where the last look ended"""
    j = s.job("slow" if not bad else "good")
    r = s.wait(j)
    assert r["seen"] >= 5, f"its words came in {r['seen']} pieces"
    eq([m["say"] for m in said(r) if "step" in m.get("say", "")], [f"step {n}" for n in range(20)], "its words")


def much(s, bad):
    """nine million letters in a line, twenty thousand lines, both outputs at once, bytes that are no text"""
    r = s.wait(s.job("long" if not bad else "good"), 60)
    m = [x["say"] for x in said(r) if "say" in x]
    eq((max(map(len, m)), sum(t.startswith("سطر ") for t in m)), (9_000_000, 20000), "a long log")
    r = s.wait(s.job("loud"))
    l = r["log"].split("\n")
    eq((sum(x.startswith('{"say": "out') for x in l), sum(x.startswith("err ") for x in l)), (300, 300), "whole lines of both")
    assert all(len(x) > 900 for x in l if x.startswith(("err ", '{"say": "out'))), "a line was torn"
    assert "\ufffd" in r["log"] and " broken " in r["log"], "strange bytes"


def late(s, bad):
    """one that never ends is ended by its limit, with what it started"""
    j = s.job("tree", start=False, limit=2 if not bad else 0)
    s.start(j, "tree")
    try: r = s.wait(j, 8)
    finally: s.ask("POST", f"/jobs/{j['id']}/stop")
    eq(r["state"], "late", "its end")
    assert 1.8 < r["seconds"] < 5, r["seconds"]
    child = next(m["pid"] for m in said(r) if "pid" in m)
    time.sleep(0.3)
    assert not alive(child), "a child of it lives on"


def stopped(s, bad):
    """the user ends it, with what it started"""
    j = s.job("tree")
    while "pid" not in s.json("GET", f"/jobs/{j['id']}")["log"]: time.sleep(0.1)
    if not bad: s.ask("POST", f"/jobs/{j['id']}/stop")
    try: r = s.wait(j, 4)
    finally: s.ask("POST", f"/jobs/{j['id']}/stop")
    eq(r["state"], "stopped", "its end")
    time.sleep(0.3)
    assert not alive(next(m["pid"] for m in said(r) if "pid" in m)), "a child of it lives on"


def together(s, bad):
    """several at once, each in its own folder; one ends without waiting for another's"""
    a, b = s.job("hang", files={"input/a.txt": b"A"}), s.job("good" if not bad else "hang", files={"input/b.txt": b"B"})
    try:
        r = s.wait(b, 5)
        eq([f[0] for f in r["files"]], ["input/b.txt", "output/b.txt"], "the files of one")
        ra = s.json("GET", f"/jobs/{a['id']}")
        eq((ra["state"], [f[0] for f in ra["files"]]), ("running", ["input/a.txt"]), "the other")
        assert a["folder"] != b["folder"], "the same folder"
    finally:
        for j in (a, b): s.ask("POST", f"/jobs/{j['id']}/stop")


def refused(s, bad):
    """nothing for pages from elsewhere, no places outside a job's folder, no switch the definition never allows"""
    j = s.job("good", start=False)
    me = f"/jobs/{j['id']}"
    for how, path, body in (("GET", "/agents/list", None), ("GET", "/jobs", None), ("GET", me, None), ("GET", "/backups", None), ("POST", "/jobs", {"agent": "standin"}),
                            ("POST", me + "/start", {}), ("DELETE", me, None), ("POST", "/agents/ask", {"agent": "standin", "ask": "version"}), ("POST", "/restore?id=x", None), ("PUT", me + "/files/a", b"x")):
        eq(s.ask(how, path, body, studio=bad)[0], 403, f"{how} {path} without the header")
        eq(s.ask(how, path, body, headers={"Origin": "http://elsewhere.example"})[0], 403, f"{how} {path} from elsewhere")
        eq(s.ask(how, path, body, headers={"Host": "elsewhere.example"})[0], 403, f"{how} {path} under another name")
    eq(len(s.json("GET", me)["files"]), 0, "a refused file")
    for n in ("../x", "a/../../x", "c:/x", "a//x", "/x", "a\\x"): eq(s.ask("PUT", f"{me}/files/{quote(n, safe='')}", b"x")[0], 400, n)
    out = s.home / "elsewhere"
    out.mkdir()
    subprocess.run(["cmd", "/c", "mklink", "/J", str(Path(j["folder"]) / "link"), str(out)], check=True, stdout=subprocess.DEVNULL)
    (out / "secret.txt").write_text("x")
    eq((s.ask("PUT", me + "/files/link/y", b"x")[0], s.ask("GET", me + "/files/link/secret.txt")[0], [p.name for p in out.iterdir()]), (400, 404, ["secret.txt"]), "a link that leads out")
    code, b = s.ask("POST", me + "/start", {"args": ["run", "--Dangerously-do-it"]})
    eq((code, b"never allows" in b, s.json("GET", me)["state"]), (409, True, "failed"), "a switch that is never allowed")
    eq(s.ask("POST", "/jobs", {"agent": "cmd.exe", "args": ["/c", "echo"]})[0], 404, "a program without a definition")
    s.ask("DELETE", me)
    assert (out / "secret.txt").exists(), "what a link led to was removed"


def missing(s, bad):
    """an agent that is not installed, and a shell file that cannot be seen through"""
    j = s.json("POST", "/jobs", {"agent": "nobody", "title": "", "start": False})
    code, b = s.ask("POST", f"/jobs/{j['id']}/start", {"args": []})
    eq((code, "not installed" in b.decode()), (409, True), "its start")
    eq(s.json("GET", f"/jobs/{j['id']}")["state"], "failed", "its state")
    r = s.wait(s.json("POST", "/jobs", {"agent": "shim", "args": ["run", "--model", "good", "a&b", "%PATH%"]}))          # a .cmd that only starts python: seen through
    eq((r["state"], said(r)[0]["args"][3:]), ("done", ["a&b", "%PATH%"]), "a .cmd with a clear meaning")
    r = s.wait(s.json("POST", "/jobs", {"agent": "batch", "args": ["hello there" if not bad else "bye"]}))
    eq((r["state"], "said hello there" in r["log"]), ("done", True), "a .cmd of its own kind")
    code, b = s.ask("POST", "/jobs", {"agent": "batch", "args": ["a&calc"]})
    eq((code, b"shell file" in b), (409, True), "signs of the shell in its arguments")


def earlier(s, bad):
    """after the studio was closed: the jobs are still listed, what was at work is ended and says so, a job can be removed"""
    a, b = s.job("good", files={"input/" + NAME: PNG}), s.job("tree")
    s.wait(a)
    while "pid" not in s.json("GET", f"/jobs/{b['id']}")["log"]: time.sleep(0.1)
    child = next(m["pid"] for m in said(s.json("GET", f"/jobs/{b['id']}")) if "pid" in m)
    s2 = Studio(s.o, s.home, s.port + 1)                      # a second studio at the same time
    s2.open()
    try:
        eq(s2.json("GET", f"/jobs/{b['id']}")["state"], "running", "seen from another studio")
        eq(s2.ask("DELETE", f"/jobs/{b['id']}")[0], 409, "removed from another studio")
        if not bad: s.close()
        time.sleep(0.5)
        assert not alive(child), "its work goes on without the studio"
        r = s2.json("GET", f"/jobs/{b['id']}")
        eq((r["state"], "closed" in r["why"]), ("stopped", True), "its state")
        eq(s2.ask("GET", f"/jobs/{a['id']}/files/output/{quote(NAME)}"), (200, PNG), "a picture of before")
        eq(s2.ask("PUT", f"/jobs/{a['id']}/files/studio.json", b"{}")[0], 200, "a note to it")
        for j in (a, b): eq(s2.ask("DELETE", f"/jobs/{j['id']}")[0], 200, "removed")
        assert not any(j["id"] in (a["id"], b["id"]) for j in s2.json("GET", "/jobs")) and not (s.work / "jobs" / a["id"]).exists(), "it is still there"
    finally:
        s2.close()
        s.close()
        s.open()
    j = s.job("hang")                                         # removed while it works
    eq(s.ask("DELETE", f"/jobs/{j['id']}")[0], 200, "removed at work")
    end = time.time() + 8
    while (s.work / "jobs" / j["id"]).exists() and time.time() < end: time.sleep(0.1)
    assert not (s.work / "jobs" / j["id"]).exists() and s.ask("GET", f"/jobs/{j['id']}")[0] == 404, "its folder stays"


def copies(s, bad):
    """a pack is copied, changed, put back; what stood there is kept too"""
    p = s.packs / "حزمتي"
    (p / "art").mkdir(parents=True)
    (p / "pack.json").write_text('{"yyh_pack": 2, "id": "mine"}', encoding="utf-8")
    (p / "art" / NAME).write_bytes(PNG)
    tree = lambda d: {str(f.relative_to(d)): f.read_bytes() for f in d.rglob("*") if f.is_file()}
    was = tree(p)
    b = s.json("POST", f"/backup?pack={quote('حزمتي')}&label={quote('قبل الرسم & بعده')}")
    eq((b["pack"], b["label"], b["files"], b["auto"]), ("حزمتي", "قبل الرسم & بعده", 2, False), "a copy")
    (p / "pack.json").write_text("{}")
    (p / "art" / NAME).unlink()
    (p / "more.txt").write_text("x")
    now = tree(p)
    r = s.json("POST", f"/restore?id={quote(b['id'])}") if not bad else {"kept": b["id"]}
    eq(tree(p), was, "put back")
    s.json("POST", f"/restore?id={quote(r['kept'])}")
    eq(tree(p), now, "and back again")
    eq(sorted((x["auto"], x["files"]) for x in s.json("GET", "/backups")), [(False, 2), (True, 2), (True, 2)], "the list")
    eq(s.ask("DELETE", f"/backups/{quote(b['id'])}")[0], 200, "a copy removed")
    eq(len(s.json("GET", "/backups")), 2, "the list after it")
    for q in ("/backup?pack=nothing", "/backup?pack=..", "/restore?id=nothing", "/restore?id=.."): eq(s.ask("POST", q)[0], 404, q)
    eq([x.name for x in s.packs.iterdir()], ["حزمتي"], "nothing left over")


CHECKS = [lists, asks, works, fails, progress, much, late, stopped, together, refused, missing, earlier, copies]


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--exe", required=True, type=os.path.abspath)
    a.add_argument("--rom", required=True)
    a.add_argument("--port", type=int, default=9148)
    a.add_argument("--control", action="store_true")
    a.add_argument("--only", default="")
    o = a.parse_args()
    if os.name != "nt" or not os.path.exists(o.exe) or not os.path.exists(o.rom): print("agents_check: no program or ROM"); return 77
    home = Path(tempfile.mkdtemp(prefix="yyh وكلاء "))
    (home / "packs").mkdir()
    shutil.copytree(ROOT / "studio/test/agent", home / "agents", ignore=shutil.ignore_patterns("__pycache__", "sprites.py"))
    d = home / "agents"
    (d / "nobody.json").write_text(json.dumps({"id": "nobody", "name": "Nobody", "programs": ["no-such-program-anywhere"], "asks": {"version": ["--version"]}}))
    (d / "broken.json").write_text('{"id": "broken", }}')
    (d / "shim.cmd").write_text('@ECHO off\r\nSETLOCAL\r\nSET "_prog=%s"\r\nendLocal & goto #_undefined_# 2>NUL || title %%COMSPEC%% & "%%_prog%%"  "%%~dp0\\standin.py" %%*\r\n' % sys.executable)
    (d / "shim.json").write_text(json.dumps({"id": "shim", "programs": ["{dir}/shim.cmd"]}))
    (d / "batch.cmd").write_text("@echo off\r\nif 1==1 echo said %~1\r\n")
    (d / "batch.json").write_text(json.dumps({"id": "batch", "programs": ["{dir}/batch.cmd"]}))
    s, wrong, n = Studio(o, home, o.port), 0, 0
    try:
        s.open()
        for f in CHECKS:
            if o.only and f.__name__ not in o.only.split(","): continue
            n += 1
            t0, why = time.time(), ""
            try: f(s, o.control)
            except (AssertionError, OSError, KeyError, StopIteration, IndexError, ValueError, http.client.HTTPException) as e: why = f"{type(e).__name__}: {e}"
            wrong += bool(why)
            print(("FAIL" if why else "ok  "), f"{f.__name__:9}", f"{time.time() - t0:5.1f} s ", f.__doc__ if not why else why[:400], flush=True)
            if s.p.poll() is not None: print("     the studio ended:", s.p.returncode); s.open()
    finally:
        s.close()
        for _ in range(20):
            shutil.rmtree(home, ignore_errors=True)
            if not home.exists(): break
            time.sleep(0.3)
    if o.control: print(f"control: {wrong} of {n} faults noticed"); return 1 if wrong == n else 0
    print("agents:", "PASS" if not wrong else "FAIL", f"({n - wrong} of {n})")
    return 1 if wrong else 0


if __name__ == "__main__": sys.exit(main())
