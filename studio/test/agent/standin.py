"""standin.py - a program that behaves like an agent, for tools/agents_check.py and the studio's own checks: its "model" says how.
   run --model good|shifted|missing|empty|size|fail|slow|hang|tree|loud|long --folder DIR ... : works in the folder it stands in.
What it draws is in sprites.py beside it (def work(folder, model, say)); without that file it copies input/ to output/. Holds no game data."""
import json, os, shutil, subprocess, sys, time
from pathlib import Path

MODELS = ["good", "shifted", "missing", "empty", "size", "fail", "slow", "hang", "tree", "loud", "long"]


def line(**m): print(json.dumps(m, ensure_ascii=False), flush=True)


def work(folder, model, say):
    try: from sprites import work as draw
    except ImportError:
        for p in sorted((folder / "input").rglob("*")) if (folder / "input").is_dir() else []:
            if p.is_file():
                to = folder / "output" / p.relative_to(folder / "input")
                to.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(p, to)
                say(f"صورة: {p.name}")
        return
    draw(folder, model, say)


def main():
    a = sys.argv[1:]
    if a[:1] == ["--version"]: print("standin 1.0"); return 0
    if a[:1] == ["models"]: print("\n".join(f"{m}\t{m.title()}" for m in MODELS)); return 0
    if a[:1] == ["talk"]:                                     # answers each line, and stays till its input ends
        for l in sys.stdin: line(id=json.loads(l)["id"], says=os.environ.get("STANDIN_SAYS"), without=os.environ.get("YYH_WORK_DIR") is None)
        return 0
    if a[:1] != ["run"]: print("standin: no such command", file=sys.stderr); return 2
    get = lambda k, d="": a[a.index(k) + 1] if k in a else d
    model, prompt = get("--model", "good"), sys.stdin.read()
    line(say="started", model=model, args=a, cwd=os.getcwd(), prompt=prompt[:2000])
    if model == "fail": line(error="the model has no wish to draw"); print("standin: gave up", file=sys.stderr); return 3
    if model == "tree":                                       # leaves a child of its own behind, which must not outlive the job
        c = subprocess.Popen([sys.executable, "-c", "import time\ntime.sleep(600)"])
        line(say="child", pid=c.pid)
    if model in ("hang", "tree"):
        n = 0
        while True: n += 1; line(say=f"still at it {n}"); time.sleep(0.2)
    if model == "long":                                       # much text: one line longer than any piece, then many short ones
        line(say="x" * 9_000_000)
        for n in range(20000): line(say=f"سطر {n}")
    if model == "loud":                                       # both outputs at once, and bytes that are no UTF-8
        for n in range(300):
            line(say=f"out {n}", more="." * 900)
            print(f"err {n} " + "!" * 900, file=sys.stderr, flush=True)
        sys.stdout.buffer.write(b"\xe3\xff broken \xc7\n"); sys.stdout.flush()
    for n in range(20 if model == "slow" else 1): line(say=f"step {n}"); time.sleep(0.4 if model == "slow" else 0)
    work(Path(os.getcwd()), model, lambda t: line(say=t))
    line(done=True, usage={"pictures": 1})
    return 0


if __name__ == "__main__": sys.exit(main())
