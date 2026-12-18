#!/usr/bin/env python3
"""studio_files_check.py - what the studio's service gives out and where it writes (engine/app/yyh_studio.c, place_ok in yyh_serve.c).

    studio_files_check.py --exe EXE [--port N]     files of packs are data and never pages; no request writes outside packs and the studio's own output folder,
                                                   with .., drives, network paths, devices and streams tried; what the studio itself asks for still works

--control: the check must find the planted fault (a page taken for a pack's file, a file that was written outside). Exit 0 held, 1 not, 77 missing. Holds no game data."""
import argparse, http.client, json, os, shutil, subprocess, sys, tempfile, time, urllib.parse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.path.join(ROOT, "original", "yyh.smc")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe")
    ap.add_argument("--port", type=int, default=9130)
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    a.exe = a.exe or os.environ.get("YYH_EXE") or "the program (--exe or YYH_EXE)"
    a.exe = os.path.abspath(a.exe) if os.path.exists(a.exe) else a.exe
    for p in (a.exe, ROM):
        if not os.path.exists(p): print("missing:", p); return 77
    top = tempfile.mkdtemp()
    packs, away = os.path.join(top, "packs"), os.path.join(top, "away")
    mine = os.path.join(packs, "mine")
    shutil.copytree(os.path.join(ROOT, "engine", "content", "packs", "demo"), mine)
    os.makedirs(away)
    evil = b"<script>fetch('/api',{method:'POST',headers:{'X-Studio':'1'}})</script>"
    for n in ("page.html", "page.HTM", "page.svg", "page.js", "page.css", "page.xhtml", "page.xml", "page"): open(os.path.join(mine, n), "wb").write(evil)
    for at, to in ((os.path.join(mine, "link"), away), (os.path.join(packs, "elsewhere"), os.path.join(top, "his"))):
        os.makedirs(to, exist_ok=True)
        subprocess.run(["cmd", "/c", "mklink", "/J", os.path.normpath(at), os.path.normpath(to)], check=True, capture_output=True)
    out = os.path.join(tempfile.gettempdir(), "yyh-studio-%d" % a.port)
    p = subprocess.Popen([os.path.abspath(a.exe), "--rom", ROM, "--cfg", "none", "--studio", "--no-open", "--port", str(a.port), "--packs", packs, "--pages", os.path.join(ROOT, "studio")],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=dict(os.environ, YYH_WORK_DIR=os.path.join(top, "work")))
    bad, n = [], 0

    def ask(how, path, body=None, **head):
        c = http.client.HTTPConnection("127.0.0.1", a.port, timeout=20)
        c.request(how, path, body, {"X-Studio": "1", **head})
        r = c.getresponse()
        b = r.read()
        c.close()
        return r.status, {k.lower(): v for k, v in r.getheaders()}, b

    def api(cmd, **kw): return json.loads(ask("POST", "/api", json.dumps(dict(cmd=cmd, **kw)).encode())[2])

    def must(ok, what):
        nonlocal n
        n += 1
        if not ok: bad.append(what)
    try:
        for _ in range(100):
            try: ask("GET", "/files"); break
            except OSError: time.sleep(0.2)
        # ---- what comes out
        s, h, b = ask("GET", "/index.html")
        must(s == 200 and h["content-type"].startswith("text/html") and "content-security-policy" not in h, "the studio's own page is not a page any more")
        s, h, b = ask("GET", "/js/main.js")
        must(h["content-type"].startswith("text/javascript"), "the studio's own script")
        for f in [f for f in os.listdir(mine) if f.startswith("page")]:
            s, h, b = ask("GET", "/index.html" if a.control else "/packs/mine/" + f)
            must(s == 200 and h["content-type"].split(";")[0] in ("text/plain", "application/octet-stream") and "sandbox" in h.get("content-security-policy", ""), "%s is served as %s" % (f, h["content-type"]))
        kinds = {".png": "image/png", ".wav": "audio/wav", ".json": "application/json"}
        for f in os.listdir(mine):
            e = os.path.splitext(f)[1]
            if e in kinds: must(ask("GET", "/packs/mine/" + f)[1]["content-type"].startswith(kinds[e]), f + " has lost its kind")
        # ---- what the studio asks for
        must(api("run", ticks=2, every=1, out="ok")["ok"] and ask("GET", "/out/ok_last.png")[1]["content-type"] == "image/png", "a picture of the game")
        must(api("run", ticks=2, sound="ok.wav")["ok"] and ask("GET", "/out/ok.wav")[2][:4] == b"RIFF", "a sound of the game")
        must(api("run", ticks=1, every=1, out="comb")["ok"], "a name that only begins as a device's")
        must(api("save", file="moment.sav")["ok"] and api("restore", file="moment.sav")["ok"], "save and restore")
        must(api("load")["ok"] and api("image", pack="mine", value="@0/stance/0", self=0, target=4, out="im.png")["ok"], "load and image")
        long = "/".join(["mine"] + ["a-folder-with-a-rather-long-name-%02d" % i for i in range(12)]) + "/x.json"
        for f in ("mine/new.json", "new-pack/pack.json", "packs.json", "mine/\u0635\u0648\u0631\u0629 1.json", "mine/a..b.json", "elsewhere/x.json", "mine/link/x.json", "mine/.hidden/x.json", "mine/console.json", "mine/comb.png", "mine/come.json", "comp/x.json", "mine/lpts.png", "mine/com.json", "mine/com0.json", "mine/com\u00bd.json", "mine/auxiliary.json", long):
            u = "/packs/" + urllib.parse.quote(f)
            must(ask("PUT", u, b"{}")[0] == 200 and ask("GET", u)[2] == b"{}", "%.60s is not kept" % f)
            if f != "packs.json": must(ask("DELETE", u)[0] == 200 and ask("GET", u)[0] == 404, "%.60s is not deleted" % f)
        ask("PUT", "/packs/mine/link/kept.json", b"{}")
        must(os.path.exists(os.path.join(away, "kept.json")), "a link the player put into a pack")
        # ---- what nobody may
        unc = "//127.0.0.1/" + away.replace("\\", "/").replace(":", "$", 1)
        names = [away + "\\x", away.replace("\\", "/") + "/x", "../x", "..\\x", "a/../../x", "a\\..\\..\\x", "./x", away[0] + ":x", unc + "/x", unc.replace("/", "\\") + "\\x", "\\\\?\\" + away + "\\x", "\\\\.\\" + away + "\\x",
                 "x:y", "nul", "NUL.png", "a/con", "com1.png", "LPT9", "com\u00b2.png", "a/lpt\u00b9", "x.", "x ", "/x", "a//x", "\\x", "x\n"]
        before = sorted(os.walk(top))
        if a.control: open(os.path.join(away, "x_last.png"), "w").close()
        for x in names:
            for cmd in (dict(cmd="run", ticks=1, every=1, out=x), dict(cmd="run", ticks=1, sound=x), dict(cmd="save", file=x), dict(cmd="restore", file=x), dict(cmd="stance", who=0, out=x),
                        dict(cmd="image", pack="mine", value="@0/stance/0", self=0, target=4, out=x), dict(cmd="scene", who=0, target=4, move="down.b", out=x), dict(cmd="sprites", who=0, out=x)):
                r = api(cmd.pop("cmd"), **cmd) if not (a.control and x != names[0]) else {"ok": False}
                must(not r["ok"], "%s %r was done" % (cmd, x[-40:]))
        must(not api("load", packs=away)["ok"], "packs of another folder")
        for x in names:
            for how in ("PUT", "DELETE"):
                u = "/packs/" + urllib.parse.quote(x, safe="")
                must(ask(how, u, b"x" if how == "PUT" else None)[0] in (400, 404), "%s %r was done" % (how, x))
        ask("GET", "/files")
        must(sorted(os.walk(top)) == before, "files outside were made: %s" % [x for x in sorted(os.walk(top)) if x not in before][:3])
        s, h, b = ask("POST", "/api", b'{"cmd":"state"}', Origin="http://other.example")
        must(s == 403, "another page may ask")
    except OSError as e: bad.append("no answer any more: %s" % e)
    finally:
        p.kill(); p.wait()
        for at in (os.path.join(mine, "link"), os.path.join(packs, "elsewhere")):
            if os.path.lexists(at): os.rmdir(at)                  # the link, not what it leads to
        shutil.rmtree("\\\\?\\" + top, ignore_errors=True)
        shutil.rmtree(out, ignore_errors=True)
    for b in bad[:25]: print(("found: " if a.control else "FAIL ") + b)
    if a.control: print("control: " + ("found, as it must be" if bad else "NOT FOUND")); return 0 if bad else 1
    print("studio files: " + ("%d requests as they must be" % n if not bad else "%d FAILURES of %d" % (len(bad), n)))
    return 1 if bad else 0


if __name__ == "__main__": sys.exit(main())
