#!/usr/bin/env python3
"""leak_check.py - nothing of the player's cartridge and none of the given words in a folder that is to be given away.

    leak_check.py FOLDER... --rom CARTRIDGE [--name WORD]... [--allow TEXT]... [--skip FILENAME]... [--min N] [--control]

Every file under each FOLDER (and what is packed inside it: the pictures of a PNG, the members of a zip, a gzip) is searched
  - for a run of at least N bytes (default 39) that stands somewhere in the cartridge: the cartridge is indexed in 32-byte pieces
    at every 8th place, so every common run of 39 bytes or more is found; pieces with fewer than 8 different byte values (fills,
    blank space) are not indexed, as they stand in any file;
  - for each WORD (case does not count), as UTF-8 and as UTF-16. --allow TEXT: a text meant to be public (the source's
    address, which names its owner's account) is left out of that search wherever it stands whole; the word is found elsewhere.
--skip leaves out files of that name (others' programs, made long before). Nothing found is printed but where: file, place, length,
the cartridge's offset. --control: a piece of the cartridge and each word are planted in a file of their own beside the folders;
they must be found, so the check fails (exit 1); if they are not, exit 2.
Exit 0 nothing found, 1 found, 77 the cartridge or a folder is missing. Holds no game data."""
import argparse, gzip, io, os, sys, tempfile, zipfile, zlib

K, STEP, VARIED = 32, 8, 8


def index(rom):
    pieces = {}
    for i in range(0, len(rom) - K + 1, STEP):
        w = rom[i:i + K]
        if len(set(w)) >= VARIED: pieces.setdefault(w, i)
    return pieces


def inner(name, data):
    """(label, bytes) of what a file holds packed inside it, one level deep"""
    low = name.lower()
    try:
        if low.endswith(".png") and data[:8] == b"\x89PNG\r\n\x1a\n":
            at, idat = 8, b""
            while at + 8 <= len(data):
                n, kind = int.from_bytes(data[at:at + 4], "big"), data[at + 4:at + 8]
                if kind == b"IDAT": idat += data[at + 8:at + 8 + n]
                at += 12 + n
            if idat: yield "pixels", zlib.decompress(idat)
        elif low.endswith(".zip") or data[:4] == b"PK\x03\x04":
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                for m in z.infolist():
                    if not m.is_dir(): yield m.filename, z.read(m)
        elif low.endswith(".gz"):
            yield "gzip", gzip.decompress(data)
    except (zlib.error, zipfile.BadZipFile, OSError, EOFError, ValueError) as e:
        yield "unreadable (%s)" % e, b""


def runs(data, rom, pieces, least):
    """(place, length, cartridge offset) of each common run of `least` bytes or more"""
    found, j, end = [], 0, len(data) - K + 1
    while j < end:
        at = pieces.get(data[j:j + K])
        if at is None: j += 1; continue
        a, b = j, at                                   # grow the run both ways
        while a > 0 and b > 0 and data[a - 1] == rom[b - 1]: a, b = a - 1, b - 1
        n = 0
        while a + n < len(data) and b + n < len(rom) and data[a + n] == rom[b + n]: n += 1
        if n >= least: found.append((a, n, b))
        j = a + n if n else j + 1
    return found


def words(data, names, allow=()):
    low, out = data.lower(), []
    for t in allow:
        for code in ("utf-8", "utf-16-le"):
            e = t.lower().encode(code)
            low = low.replace(e, b"\0" * len(e))
    for w in names:
        for code in ("utf-8", "utf-16-le"):
            at = low.find(w.lower().encode(code))
            if at >= 0: out.append((w, code, at))
    return out


def scan(folders, rom, names, skip, least, allow=()):
    pieces, hits, files = index(rom), [], 0
    for top in folders:
        walk = os.walk(top) if os.path.isdir(top) else [(os.path.dirname(top), [], [os.path.basename(top)])]   # a file is scanned as itself
        for d, dirs, fs in walk:
            dirs[:] = [x for x in dirs if x != ".git"]
            for f in sorted(fs):
                p = os.path.join(d, f)
                if f in skip: continue
                if os.path.islink(p): hits.append("%s: a link (not followed)" % p); continue
                data, files = open(p, "rb").read(), files + 1
                for label, b in [("", data)] + list(inner(f, data)):
                    where = p + (" [%s]" % label if label else "")
                    if label.startswith("unreadable"): hits.append(where); continue
                    for a, n, at in runs(b, rom, pieces, least):
                        hits.append("%s: %d bytes of the cartridge at %#x (its offset %#x)" % (where, n, a, at))
                    for w, code, at in words(b, names, allow):
                        hits.append("%s: the word %r (%s) at %#x" % (where, w, code, at))
    return hits, files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folders", nargs="+")
    ap.add_argument("--rom", required=True)
    ap.add_argument("--name", action="append", default=[])
    ap.add_argument("--skip", action="append", default=[])
    ap.add_argument("--allow", action="append", default=[])
    ap.add_argument("--min", type=int, default=K + STEP - 1)
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    if a.min < K + STEP - 1: print("leak_check: --min below %d is not searched completely" % (K + STEP - 1)); return 2
    for p in [a.rom] + a.folders:
        if not os.path.exists(p): print("leak_check: missing:", p); return 77
    rom = open(a.rom, "rb").read()
    names = [w for w in a.name if w.strip()]
    folders = list(a.folders)
    with tempfile.TemporaryDirectory() as plant:
        if a.control:                                   # the most varied piece of the cartridge's second half, and the words
            pieces = sorted(range(len(rom) // 2, len(rom) - 64, 4096), key=lambda i: -len(set(rom[i:i + 64])))
            open(os.path.join(plant, "planted.bin"), "wb").write(b"\0" * 7 + rom[pieces[0]:pieces[0] + 64] + b"\0" * 7 +
                                                              "\n".join(names or ["planted-word"]).encode("utf-16-le"))
            names = names or ["planted-word"]
            folders.append(plant)
        hits, files = scan(folders, rom, names, set(a.skip), a.min, [t for t in a.allow if t.strip()])
        for h in hits[:200]: print("FOUND", h)
        if len(hits) > 200: print("... %d more" % (len(hits) - 200))
        print("leak_check: %d files, %d found" % (files, len(hits)))
        if a.control:
            planted = [h for h in hits if h.startswith(os.path.join(plant, "planted.bin"))]
            ok = any("bytes of the cartridge" in h for h in planted) and all(any("%r" % w in h for h in planted) for w in names)
            print("control: " + ("the plant was found, as it must be" if ok else "THE PLANT WAS NOT FOUND"))
            return 1 if ok else 2
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main())
