"""sprites.py - what the stand-in agent makes of a sprites job (studio/tasks/sprites.js): sheets or single files, good ones and ones with
one fault each, so that the review can be checked without a real agent. Figure 2 is the one that is off. Holds no game data."""
import json, struct, zlib
from pathlib import Path


def read_png(path):                                  # as the studio writes them: 8 bits, r g b a, no filters
    b, at, w, h, data = Path(path).read_bytes(), 8, 0, 0, b""
    while at < len(b):
        n, name = struct.unpack(">I4s", b[at:at + 8])
        c = b[at + 8:at + 8 + n]
        if name == b"IHDR": w, h = struct.unpack(">II", c[:8])
        if name == b"IDAT": data += c
        at += 12 + n
    raw, line = zlib.decompress(data), w * 4 + 1
    rows = [raw[y * line + 1:(y + 1) * line] for y in range(h)]
    return w, h, [[r[x:x + 4] for x in range(0, w * 4, 4)] for r in rows]


def write_png(path, rows):
    w, h = len(rows[0]), len(rows)
    part = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + part(b"IDAT", zlib.compress(b"".join(b"\0" + b"".join(r) for r in rows), 1)) + part(b"IEND", b""))


def resize(rows, w, h):
    W, H = len(rows[0]), len(rows)
    xs = [x * W // w for x in range(w)]
    return [[r[x] for x in xs] for r in (rows[y * H // h] for y in range(h))]


def drawn(rows, ground):                             # finer than the original: every second pixel of a figure a little off
    light = {}
    return [[c if (x + y) % 2 or c == ground or not c[3] else light.setdefault(c, bytes([v + 9 if v < 128 else v - 9 for v in c[:3]]) + c[3:]) for x, c in enumerate(r)] for y, r in enumerate(rows)]


def cell_of(rows, c): return [r[c[0]:c[0] + c[2]] for r in rows[c[1]:c[1] + c[3]]]


def put(rows, c, cell):
    for y, r in enumerate(cell): rows[c[1] + y][c[0]:c[0] + c[2]] = r


def moved(cell, dx, dy, ground, scale=1.0, foot=(0, 0)):       # shifted, and grown about its standing point
    h, w = len(cell), len(cell[0])
    out = []
    for y in range(h):
        v = int((y - dy - foot[1]) / scale + foot[1])
        row = cell[v] if 0 <= v < h else None
        out.append([row[u] if row and 0 <= (u := int((x - dx - foot[0]) / scale + foot[0])) < w else ground for x in range(w)])
    return out


def work(folder, model, say):
    folder = Path(folder)
    job = json.loads((folder / "job.json").read_text(encoding="utf-8"))
    g = job["ground"]
    ground = bytes([int(g[i:i + 2], 16) for i in (1, 3, 5)]) + b"\xff"
    mine = [f for f in job["figures"] if not f["only_to_look_at"]]
    if model == "missing":                           # one file for each, and the last one forgotten
        for f in mine[:-1]:
            say("drawing " + f["name"])
            _, _, rows = read_png(folder / (f["in"] or job["figures"][0]["in"]))
            write_png(folder / f["out"], drawn(resize(rows, *f["out_canvas"]), ground))
        return
    for i, s in enumerate(job["sheets"]):
        say("drawing sheet %d of %d" % (i + 1, len(job["sheets"])))
        w, h, rows = read_png(folder / s["in"])
        k, foot = s["pixels_per_game_pixel"], s["anchor"]
        here = [f for f in job["figures"] if f["sheet"] == int(s["in"].split("-")[-1].split(".")[0])]
        first = cell_of(rows, here[0]["cell"])
        for f in here:
            if f["new"]: put(rows, f["cell"], moved(first, 3 * k, 0, ground))
        off = next((f for f in here if f["n"] == 2 and not f["only_to_look_at"]), None)
        if off and model == "empty": put(rows, off["cell"], [[ground] * off["cell"][2] for _ in range(off["cell"][3])])
        if off and model == "size": put(rows, off["cell"], moved(cell_of(rows, off["cell"]), 0, 0, ground, .7, foot))
        if off and model == "shifted": put(rows, off["cell"], moved(cell_of(rows, off["cell"]), 4 * k, -3 * k, ground))
        if model == "shifted": rows = moved(rows, 2 * k, k, ground)       # and the whole sheet a little
        write_png(folder / s["out"], drawn(resize(rows, w * 5 // 4, h * 5 // 4), ground))
