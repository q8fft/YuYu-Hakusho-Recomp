#!/usr/bin/env python3
"""studio_check.py - the studio's pages driven in a real browser (Edge or Chrome, hidden) against the playing program.

  studio_check.py proofs  --exe YYH.EXE --rom ROM      a fighter, a move and a battle made from an empty pack with the pages'
                                                      own buttons, played by the engine, undone and done again
  studio_check.py faults  --exe ... --rom ...          the self-test finds each of the five planted faults, and nothing in the
                                                      example pack; --control: the same pack without its faults, that run must fail

  studio_check.py helper  --exe ... --rom ...          drawings between two frames; the optional helper against a stand-in program
  studio_check.py moves   --exe ... --rom ...          every move of the game comes up in the preview (about six minutes); --control:
                                                      a wrong moment in one preview and a button never pressed, that run must fail
  studio_check.py sprites --exe ... --rom ...          one sprite, a move's, a whole fighter's replaced, shared or for one move, sent out and
                                                      brought in again, undone; --control spoils an anchor and a pixel: that run must fail
  studio_check.py agents  --exe ... --rom ...          sprites given to an agent and taken back, with a stand-in for it (no real one is asked): good
                                                      results, shifted, missing, empty and too small ones; --control: only good ones, must fail

Exit 0: all held; 1: something did not; 77: no browser, program or ROM. Holds no game data."""
import argparse, http.server, json, os, shutil, struct, subprocess, sys, tempfile, threading, time, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BROWSERS = [os.environ.get("BROWSER_EXE", ""), r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe", r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Google\Chrome\Application\chrome.exe"]


def png(path, w, h, pixel):
    raw = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(w)) for y in range(h))
    part = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress(raw)) + part(b"IEND", b""))


def plant(packs, control=False):
    """a pack with one fault of each kind; control: the same pack with none of them, in which the five must not be found"""
    d = packs / "faulty"
    d.mkdir()
    one = lambda image: {"length": 60, "images": {"a": image}, "actors": [{"keys": [{"t": 1, "image": "a", "x": 100, "y": 60}]}]}
    pack = {"yyh_pack": 2, "id": "faulty", "name": "Faulty",
            "fighters": {"f": {"base": "@0", "moves": {"down.r": "hang", "up.r": "nopic", "forward.r": "big", "down2.r": "colour", "back.r": "ghost"}}},
            "moves": {k: {"base": "@0/down.b", "name": k, "scene": k} for k in ("hang", "nopic", "big", "colour")},
            "scenes": {"hang": {"length": 60000, "images": {}, "actors": []}, "nopic": one("nothere.png"), "big": one({"file": "big.png", "rect": [0, 0, 5001, 8]}), "colour": one({"file": "colour.png", "colors": "fighter"})}}
    if control:
        pack["fighters"]["f"]["moves"]["back.r"] = "hang"
        pack["scenes"] = {k: {"length": 60, "images": {}, "actors": []} for k in pack["scenes"]}
    (d / "pack.json").write_text(json.dumps(pack), encoding="utf-8")
    png(d / "big.png", 5000, 8, lambda x, y: (3, 200, 40))
    png(d / "colour.png", 32, 32, lambda x, y: (x * 8, y * 8, 99))


class StandIn(http.server.BaseHTTPRequestHandler):
    """what a program with a model would answer: the picture it was given; a small move"""
    def do_POST(self):
        q = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        time.sleep(1)
        if self.path == "/sdapi/v1/img2img": a = {"images": [q["init_images"][0]]}
        else: a = {"choices": [{"message": {"content": "Here it is:\n```json\n" + json.dumps({"base": "@0/down.b", "name": "Thief", "cost": 2, "damage": "-10"}) + "\n```"}}]}
        b = json.dumps(a).encode()
        self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)

    def log_message(self, *a): pass


def main():
    a = argparse.ArgumentParser()
    a.add_argument("what", choices=["proofs", "faults", "helper", "moves", "sprites", "agents"])
    a.add_argument("--exe", required=True, type=os.path.abspath)
    a.add_argument("--rom", required=True)
    a.add_argument("--pages", default=str(ROOT / "studio"))
    a.add_argument("--example", default=str(ROOT / "engine/content/packs/demo"))
    a.add_argument("--port", type=int, default=9077)
    a.add_argument("--limit", type=int, default=300)
    a.add_argument("--control", action="store_true")
    o = a.parse_args()
    browser = next((b for b in BROWSERS if b and os.path.exists(b)), None)
    if not browser or not os.path.exists(o.exe) or not os.path.exists(o.rom):
        print("studio_check: no browser, program or ROM")
        return 77
    tmp = Path(tempfile.mkdtemp(prefix="yyh_studio_"))
    packs = tmp / "packs"
    packs.mkdir()
    if o.what == "faults":
        plant(packs, o.control)
        shutil.copytree(o.example, packs / "demo")
    more = "&control=1" if o.control else ""
    if o.what == "helper":
        h = http.server.ThreadingHTTPServer(("127.0.0.1", 0), StandIn)
        threading.Thread(target=h.serve_forever, daemon=True).start()
        more = "&at=%d" % h.server_address[1]
    if o.what == "agents":                           # the pages without the real agents, the stand-in where a user's own would be
        shutil.copytree(o.pages, tmp / "pages")
        o.pages = str(tmp / "pages")
        for f in (tmp / "pages/agents").glob("*.json"): f.unlink()
        shutil.copytree(ROOT / "studio/test/agent", tmp / "agents", ignore=shutil.ignore_patterns("__pycache__"))
        d = json.loads((tmp / "agents/standin.json").read_text(encoding="utf-8"))
        (tmp / "agents/standin.json").write_text(json.dumps({**d, "programs": [sys.executable]}), encoding="utf-8")
        # a second one, without a picture generator, whose own settings name a model it does not offer
        (tmp / "agents/plain.json").write_text(json.dumps({**d, "programs": [sys.executable], "id": "plain", "name": "Plain", "module": "plain.js"}), encoding="utf-8")
        (tmp / "agents/plain.js").write_text((tmp / "agents/standin.js").read_text(encoding="utf-8").replace("model: 'good'", "model: 'gone'").replace("makePictures: true", "makePictures: false"), encoding="utf-8")
    out = packs / (o.what + ".json")
    runs = [subprocess.Popen([o.exe, "--rom", o.rom, "--cfg", "none", "--studio", "--no-open", "--port", str(o.port), "--packs", str(packs), "--pages", o.pages], env={**os.environ, "YYH_WORK_DIR": str(tmp / "work")}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)]
    try:
        time.sleep(1.5)
        runs.append(subprocess.Popen([browser, "--headless=new", "--no-first-run", "--mute-audio", "--autoplay-policy=no-user-gesture-required", "--lang=en", "--window-size=1500,1000", f"--user-data-dir={tmp / 'browser'}",
                                      f"http://127.0.0.1:{o.port}/?test={o.what}{more}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        end = time.time() + o.limit
        while not out.exists() and time.time() < end and runs[0].poll() is None:
            time.sleep(0.5)
        if not out.exists():
            print("studio_check: no result", "(the program ended)" if runs[0].poll() is not None else f"within {o.limit} s")
            return 1
        time.sleep(0.3)
        r = json.loads(out.read_text(encoding="utf-8"))
    finally:
        for p in reversed(runs):
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(p.pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        # the browser goes on in processes of its own: those that use this run's folder, and no others
        subprocess.run(["powershell", "-NoProfile", "-Command", "Get-CimInstance Win32_Process -Filter \"Name='%s'\" | Where-Object { $_.CommandLine -like '*%s*' } | "
                        "ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }" % (os.path.basename(browser), tmp.name)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(30):                          # the browser lets go of its files a little after its end
            shutil.rmtree(tmp, ignore_errors=True)
            if not tmp.exists(): break
            time.sleep(0.5)
    for ok, what, more in r["found"]:
        print("ok  " if ok else "FAIL", what, f"({more})" if more else "")
    if r["error"]:
        print("FAIL", r["error"], "| last:", "; ".join(r["log"][-3:]))
    if not r["found"] and not r["error"]: print("FAIL it looked at nothing")
    good = not r["error"] and bool(r["found"]) and all(f[0] for f in r["found"])     # a check that tried nothing holds nothing
    print("studio", o.what + ":", "PASS" if good else "FAIL", f"({len(r['found'])} things looked at" + (f", {r['clicks']} clicks and fields)" if "clicks" in r else ")"))
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
