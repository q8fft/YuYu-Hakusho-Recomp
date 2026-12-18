#!/usr/bin/env python3
"""package.py - the program as it is given away: a folder and its zip, without anything of the game.

    package.py build [--no-zip] [--draft]  -> build/package/YuYu-Hakusho and YuYu-Hakusho-VERSION.zip beside it; the zip only once
                                     the package README names the source's address (--draft: a zip anyway, for tests)
    package.py source                -> the source beside it, what BUILDING.md needs and no more
    package.py scan                  searches what was made (leaks, builder's names); its control: scan --control

    YuYu-Hakusho.exe, Studio.exe     one program under two names (engine/app/yyh_open.c)
    studio/  docs/  licenses/
    defaults/                        yyh.cfg and the example pack: the program puts them in their places when nothing is there, so that a
                                     newer zip unpacked over the folder never replaces what is the player's
    make/                            makes the game's logic from the player's cartridge on his computer: the lifter,
                                     a small Python to run it and clang, with one header that holds all the C needs

The folder "game" appears at the first start and is the player's own. Nothing is published by this script.
Needs: the source tree as published (LICENSE at its top), Python 3.13 (its own runtime is what is packed), Pillow for the icon,
MinGW with its cmake and ninja (YYH_MINGW), a clang for Windows: an official LLVM release (YYH_LLVM: the folder that holds bin/clang.exe;
else the LLVM folder under %ProgramFiles%), or for test packages only (--draft, --no-zip) the newest LLVM of an Android NDK under %LOCALAPPDATA%;
the player's cartridge for the scan.
Environment: YYH_NATIVE_ROOT (the build tree of tools/build_native.sh, default build/), YYH_OPEN_BUILD, YYH_PACKAGE_HOME (default
<tree>/package), YYH_MINGW, YYH_CMAKE, YYH_NINJA (default: those in YYH_MINGW), YYH_LLVM, YYH_SDL3_SRC (default <tree>/sdl3-src),
YYH_SCAN_NAMES (more words the scan must not find, ";" between).
"""
import argparse, glob, hashlib, io, json, os, re, shutil, subprocess, sys, time, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TREE = os.environ.get("YYH_NATIVE_TREE") or os.environ.get("YYH_NATIVE_ROOT") or os.path.join(ROOT, "build")   # the same tree as tools/build_native.sh
BUILD, HOME, NAME, VERSION = os.environ.get("YYH_OPEN_BUILD") or os.path.join(TREE, "open"), os.environ.get("YYH_PACKAGE_HOME") or os.path.join(TREE, "package"), "YuYu-Hakusho", "1.3"
OUT = os.path.join(HOME, NAME)
MINGW = os.environ.get("YYH_MINGW", r"C:\msys64\mingw64\bin")
CMAKE = os.environ.get("YYH_CMAKE") or os.path.join(MINGW, "cmake.exe")     # never a cmake that happens to be first on PATH
NINJA = os.environ.get("YYH_NINJA") or os.path.join(MINGW, "ninja.exe")
LLVM_RELEASE = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "LLVM")
LLVM = os.environ.get("YYH_LLVM") or (LLVM_RELEASE if os.path.exists(os.path.join(LLVM_RELEASE, "bin", "clang.exe")) else
       (sorted(glob.glob(os.path.expandvars(r"%LOCALAPPDATA%\Android\Sdk\ndk\*\toolchains\llvm\prebuilt\windows-x86_64"))) or [""])[-1])
ROM = os.path.join(ROOT, "original", "yyh.smc")
SCAN = os.path.join(ROOT, "tools", "release", "leak_check.py")
SDL3_SRC = os.environ.get("YYH_SDL3_SRC") or os.path.join(TREE, "sdl3-src")
PLACEHOLDER = b"<repository address, filled in when published>"
FLAGS = ("--target=x86_64-pc-windows-msvc -std=c11 -O2 -ffreestanding -fwrapv -fno-strict-aliasing -fno-stack-protector "
         "-mno-stack-arg-probe -w")
MAKER = ["tools/dis816.py", "tools/lift816/lift.py", "tools/lift816/native.py", "tools/lift816/native_ir.py",
         "tools/lift816/overrides/yyh.json", "tools/lift816/overrides/content.json", "tools/lift816/overrides/engine.json",
         "engine/video/vid_codes.h", "engine/content/tables.def"]


def put(to, data):
    path = os.path.join(OUT, to)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "wb").write(data)


def copy(source, to):
    path = os.path.join(OUT, to)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    shutil.copyfile(source, path)


KEPT, CHANGED = {}, set()
OUTSIDE = ("port/src/gen/program_manifest.json",            # made from the cartridge where it was analysed: entries() keeps only addresses
           "original/yyh.smc")                              # read only by scan --control, which plants a piece and takes it out again


def git(*args): return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, check=True).stdout


def read(p):
    """A file of the tree as git keeps it: a checkout may have changed its line ends (core.autocrlf), git's own copy is the same
    everywhere. A file really changed and not yet given to git is taken as it is on the disk; one not in git is refused, but for OUTSIDE."""
    p = p.replace("\\", "/")
    if not KEPT:
        ls = git("ls-files", "-s", "-z").decode().split("\0")
        CHANGED.update(f for f in git("diff", "--name-only", "-z").decode().split("\0") if f)
        KEPT.update((e.split("\t", 1)[1], e.split()[1]) for e in ls if "\t" in e and e.split("\t", 1)[1] not in CHANGED)
        KEPT[None] = None
    if p in KEPT: return git("cat-file", "blob", KEPT[p])
    if p in CHANGED or p in OUTSIDE: return open(os.path.join(ROOT, p), "rb").read()
    raise SystemExit("package: %s is not in git, and nothing outside git goes into a package" % p)


def differs(say=True):
    """(the commit, how many files of the tree differ from it, staged ones too); line ends a checkout changed do not count."""
    head = git("rev-parse", "HEAD").decode().strip()
    n = len([f for f in git("diff", "HEAD", "--name-only", "-z").decode().split("\0") if f])
    if n and say: print("tree differs from %s: %d files" % (head[:12], n))
    return head, n


def version(*cmd):
    try: return (subprocess.run(cmd, capture_output=True, text=True).stdout.strip().splitlines() or ["?"])[0]
    except OSError: return "not found"


def sdl_version():
    """SDL3's version from its source (its folder is the builder's own and is not written down)"""
    try: h = open(os.path.join(SDL3_SRC, "include", "SDL3", "SDL_version.h"), encoding="utf-8", errors="replace").read()
    except OSError: return "?"
    v = [re.search(r"#define SDL_%s_VERSION\s+(\d+)" % k, h) for k in ("MAJOR", "MINOR", "MICRO")]
    return ".".join(m.group(1) for m in v) if all(v) else "?"


def addresses():
    """what the package README's "Source:" line and its Arabic "المصدر:" line say"""
    lines = [l.strip() for l in read("tools/release/package/README.txt").decode("utf-8-sig").splitlines()]
    return [l.split(":", 1)[1].strip() for l in lines if l.startswith(("Source:", "المصدر:"))]


def source_named():
    """the package README names the source's address in both halves, neither empty nor still the placeholder"""
    named = addresses()
    return len(named) == 2 and all(n and PLACEHOLDER.decode() not in n for n in named)


def published():
    """package.py works on the source tree as it is published: LICENSE at its top"""
    if tracked("LICENSE"): return True
    print("package: run it in the source tree as published (LICENSE at its top, kept by git)"); return False


def record(zp, tools):
    """Beside the zip: what it was made from and with. The same zip comes again from the same commit, as committed, with the same of these."""
    import zlib
    head, n = differs(say=False)
    lines = ["%s" % os.path.basename(zp), "sha256 %s" % hashlib.sha256(open(zp, "rb").read()).hexdigest(),
             "commit %s" % head, "tree: as committed" if not n else "tree differs from the commit: %d files (this zip cannot be made again from the commit)" % n,
             "python %s" % sys.version.split()[0], "zlib %s (runtime %s), deflate level 9" % (zlib.ZLIB_VERSION, zlib.ZLIB_RUNTIME_VERSION)] + tools
    open(zp + ".record.txt", "w", newline="\r\n").write("\n".join(lines) + "\n")


def stamp():
    """The time every file of a zip carries: the tree's last commit (UTC), so that the same tree gives the same zip in any folder, at any hour."""
    r = subprocess.run(["git", "log", "-1", "--format=%ct"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()
    return max(time.gmtime(int(r))[:6], (1980, 1, 1, 0, 0, 0))


def zipped(zp, files):
    """files: (path on disk, name in the zip), in the order given; nothing of the disk but the bytes (no times, no modes)."""
    when = stamp()
    with zipfile.ZipFile(zp, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for path, name in files:
            zi = zipfile.ZipInfo(name, when)
            zi.create_system, zi.external_attr = 3, (0o100755 if name.lower().endswith(".exe") else 0o100644) << 16
            z.writestr(zi, open(path, "rb").read(), zipfile.ZIP_DEFLATED, 9)


def tracked(*folders):
    r = subprocess.run(["git", "ls-files", "-z", *folders], cwd=ROOT, capture_output=True, check=True).stdout.decode()
    return [f for f in r.split("\0") if f]


def entries():
    """Where the game's routines begin and which addresses its jump tables hold: addresses only. Without the whole analysis
    (port/src/gen), its addresses-only form that comes with the source (port/program_entries.json) is already this."""
    if not os.path.exists(os.path.join(ROOT, "port", "src", "gen", "program_manifest.json")): return read("port/program_entries.json")
    m = json.loads(read("port/src/gen/program_manifest.json"))
    nodes = {k: {"key": {q: n["key"][q] for q in ("pc24", "m", "x")},
                 "demands": [{"kind": d["kind"], "site_pc24": d["site_pc24"], "target": {"pc24": d["target"]["pc24"]}}
                             for d in n["demands"] if d["kind"] == "static_dispatch"]} for k, n in m["nodes"].items()}
    return json.dumps({"nodes": nodes}, separators=(",", ":")).encode()


def header():
    """Everything a piece of the logic includes, as one file."""
    stubs = os.path.join(BUILD, "stubs")
    os.makedirs(stubs, exist_ok=True)
    for h, text in (("stdio.h", "typedef struct FILE FILE;\n"), ("stdlib.h", ""),
                    ("string.h", "void *memcpy(void *, const void *, __SIZE_TYPE__);\nvoid *memset(void *, int, __SIZE_TYPE__);\n")):
        open(os.path.join(stubs, h), "w").write("#pragma once\n#include <stddef.h>\n" + text)
    inc = [os.path.join(ROOT, "engine", d) for d in ("game", "video", "render", "content", "rt")]
    r = subprocess.run([os.path.join(LLVM, "bin", "clang.exe"), *FLAGS.split(), "-I" + stubs, *("-I" + d for d in inc), "-E", "-P", "-dD",
                        os.path.join(ROOT, "engine", "game", "game_rt.h")], capture_output=True, check=True)
    return b"#pragma once\n" + r.stdout.replace(b"\r\n", b"\n").replace(b"#pragma once\n", b"")


def icon(path):
    """Drawn here: a spirit shot."""
    from PIL import Image, ImageDraw, ImageFilter
    n = 256
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((8, 8, n - 9, n - 9), 52, fill=(16, 22, 44, 255))
    glow = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    g.ellipse((86, 46, 214, 174), fill=(80, 190, 255, 255))
    g.polygon([(104, 92), (168, 156), (40, 216)], fill=(60, 130, 255, 230))
    im = Image.alpha_composite(im, glow.filter(ImageFilter.GaussianBlur(12)))
    d = ImageDraw.Draw(im)
    d.ellipse((106, 66, 194, 154), fill=(150, 225, 255, 255))
    d.ellipse((124, 80, 178, 134), fill=(255, 255, 255, 255))
    im.save(path, sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])


def program(flags, build_id):
    """The program without the game's code. Same sources as the development build."""
    os.makedirs(BUILD, exist_ok=True)
    text = '#define YYH_VERSION "%s"\n#define YYH_BUILD "%s"\n#define YYH_FLAGS "%s"\n' % (VERSION, build_id, flags)
    p = os.path.join(BUILD, "build.h")
    if not os.path.exists(p) or open(p).read() != text: open(p, "w").write(text)
    if not os.path.exists(os.path.join(BUILD, "app.ico")): icon(os.path.join(BUILD, "app.ico"))
    env = dict(os.environ, PATH=MINGW + os.pathsep + os.environ["PATH"])
    tree = TREE.replace("\\", "/")
    subprocess.run([CMAKE, "-S", os.path.join(ROOT, "engine"), "-B", BUILD, "-G", "Ninja", "-DCMAKE_C_COMPILER=" + MINGW.replace("\\", "/") + "/gcc.exe",
                    "-DCMAKE_MAKE_PROGRAM=" + NINJA.replace("\\", "/"),
                    "-DCMAKE_BUILD_TYPE=Release", "-DSDL3_DIR=%s/_sdl3/prefix/lib/cmake/SDL3" % tree, "-DYYH_OUT_DIR=%s/out" % tree,
                    "-DYYH_GAME_DIR=%s/game" % tree, "-DYYH_OPEN_DIR=" + BUILD.replace("\\", "/")], env=env, check=True, stdout=subprocess.DEVNULL)
    subprocess.run([CMAKE, "--build", BUILD, "--parallel", "3", "--target", "yyh_open"], env=env, check=True, stdout=subprocess.DEVNULL)
    exe = os.path.join(BUILD, "yyh_open.exe")
    shutil.copyfile(exe, exe + ".full")
    subprocess.run([os.path.join(MINGW, "strip.exe"), exe + ".full"], check=True, env=dict(env, SOURCE_DATE_EPOCH="0"))   # else strip writes its own time
    return exe + ".full"


def python_runtime():
    """The interpreter with only what the lifter imports, compiled."""
    home = sys.base_prefix
    v = "python%d%d" % sys.version_info[:2]
    for f in ("python.exe", v + ".dll", "vcruntime140.dll"): copy(os.path.join(home, f), "make/python/" + f)
    put("make/python/%s._pth" % v, (v + ".zip\n.\n").encode())
    code = ("import sys; sys.argv=['native.py','--help']; sys.path.insert(0, r'%s')\ntry:\n import native; native.main()\nexcept SystemExit: pass\n"
            "import encodings.utf_8, encodings.cp1252, encodings.ascii, encodings.latin_1, encodings.idna, encodings.utf_16_le, encodings.mbcs, encodings.oem, traceback, site\n"
            "print('|'.join(m + '=' + s.__file__ for m, s in list(sys.modules.items()) if getattr(s, '__file__', None)))" % os.path.join(ROOT, "tools", "lift816"))
    r = subprocess.run([sys.executable, "-I", "-c", code], capture_output=True, text=True, check=True).stdout.splitlines()[-1]
    import importlib._bootstrap_external as be
    with zipfile.ZipFile(os.path.join(OUT, "make", "python", v + ".zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted({i.split("=", 1)[1] for i in r.split("|") if not i.startswith("__")}):
            if not path.lower().startswith(os.path.join(home, "Lib").lower()) or not path.endswith(".py"): continue
            rel = os.path.relpath(path, os.path.join(home, "Lib")).replace("\\", "/")
            code_ = compile(open(path, "rb").read(), rel, "exec", dont_inherit=True, optimize=2)
            z.writestr(zipfile.ZipInfo(rel + "c", (2026, 1, 1, 0, 0, 0)), bytes(be._code_to_timestamp_pyc(code_)))


def licenses():
    for f in tracked("tools/release/package/licenses"): put("licenses/" + os.path.basename(f), read(f))
    put("licenses/LICENSE.txt", read("LICENSE"))   # the project's own
    copy(os.path.join(sys.base_prefix, "LICENSE.txt"), "licenses/python.txt")
    if os.path.exists(os.path.join(LLVM, "NOTICE")): copy(os.path.join(LLVM, "NOTICE"), "licenses/clang-notice.txt")   # the build's own notice (Android's NDK has one)
    copy(os.path.join(SDL3_SRC, "LICENSE.txt"), "licenses/sdl3.txt")


def build(a):
    if not a.no_zip and not a.draft and not source_named():    # the zip must say where its source is (LGPL 2.1, 6)
        print("package: tools/release/package/README.txt must name the source's address on its \"Source:\" line and on its Arabic "
              "\"المصدر:\" line, in place of %r (or --draft, --no-zip)" % PLACEHOLDER.decode()); return 1
    if not published(): return 1
    for need, what in ((LLVM and os.path.join(LLVM, "bin", "clang.exe"), "clang (YYH_LLVM: an LLVM release for Windows)"), (os.path.join(MINGW, "gcc.exe"), "gcc (YYH_MINGW)"),
                       (CMAKE, "cmake (in YYH_MINGW, or YYH_CMAKE)"), (NINJA, "ninja (in YYH_MINGW, or YYH_NINJA)"), (ROM, "the cartridge"),
                       (os.path.join(SDL3_SRC, "LICENSE.txt"), "SDL3's source (YYH_SDL3_SRC)")):
        if not need or not os.path.exists(need): print("missing: %s%s" % (what, ": " + need if need else "")); return 77
    clang = version(os.path.join(LLVM, "bin", "clang.exe"), "--version")
    if clang.startswith("Android") and not a.no_zip and not a.draft:   # the NDK's terms on giving its clang away have not been checked
        print("package: the clang found is Android's build (%s); a zip to publish is made with an official LLVM release (YYH_LLVM), "
              "a test zip with --draft" % clang); return 1
    differs()
    if os.path.isdir(OUT): shutil.rmtree(OUT)
    hdr, ent = header(), entries()
    h = hashlib.sha256(FLAGS.encode() + hdr + ent)
    for f in MAKER: h.update(read(f).replace(b"\r\n", b"\n"))
    exe = program(FLAGS, h.hexdigest()[:12])
    copy(exe, NAME + ".exe")
    copy(exe, "Studio.exe")
    put("make/game_rt.h", hdr)
    for f in MAKER: put("make/" + f, read(f))
    put("make/port/src/gen/program_manifest.json", ent)
    for f in ("clang.exe", "libwinpthread-1.dll"):                        # an LLVM release's clang needs no libwinpthread
        if f == "clang.exe" or os.path.exists(os.path.join(LLVM, "bin", f)): copy(os.path.join(LLVM, "bin", f), "make/" + f)
    python_runtime()
    for f in tracked("studio"):
        if not f.startswith("studio/test/"): put(f, read(f))
    for f in tracked("engine/content/packs/demo"): put("defaults/packs/demo/" + os.path.basename(f), read(f))
    put("README.txt", read("tools/release/package/README.txt"))
    for f in ("CONTENT_FORMAT.md", "MAKING_MOVES.md", "OPTIONS.md"): put("docs/" + f, read("docs/" + f))
    put("defaults/yyh.cfg", b"# every option: docs/OPTIONS.md\r\n# scale: the window's size (1 to 6); F11 or Alt+Enter: the whole screen\r\nscale = 3\r\n# detail: pixels for one of the game's while finer drawings are in view; auto: as fine as they are and the window shows\r\ndetail = auto\r\npacks = packs\r\n")
    licenses()
    rc = scan(a)
    if rc: return rc
    listing = []
    for d, _, fs in os.walk(OUT):
        for f in fs: listing.append(os.path.relpath(os.path.join(d, f), OUT).replace("\\", "/"))
    total = sum(os.path.getsize(os.path.join(OUT, f)) for f in listing)
    print("package: %d files, %.1f MB, build %s" % (len(listing), total / 1e6, h.hexdigest()[:12]))
    if not a.no_zip:
        zp = os.path.join(HOME, "%s-%s.zip" % (NAME, VERSION))
        zipped(zp, [(os.path.join(OUT, f), NAME + "/" + f) for f in sorted(listing)])
        record(zp, ["gcc %s" % version(os.path.join(MINGW, "gcc.exe"), "--version"), "ld %s" % version(os.path.join(MINGW, "ld.exe"), "--version"),
                    "strip %s" % version(os.path.join(MINGW, "strip.exe"), "--version"), "cmake %s" % version(CMAKE, "--version"),
                    "ninja %s" % version(NINJA, "--version"), "clang (packed) %s" % clang, "sdl3 %s" % sdl_version()])
        print("zip: %.1f MB, sha256 %s" % (os.path.getsize(zp) / 1e6, hashlib.sha256(open(zp, "rb").read()).hexdigest()))
    return 0


def source(a):
    """The source as the published tree holds it: every file git keeps there."""
    if not published(): return 1
    pairs = [(f, f) for f in tracked()]
    differs()
    tmp, zp = os.path.join(HOME, "source"), os.path.join(HOME, "%s-%s-source.zip" % (NAME, VERSION))
    shutil.rmtree(tmp, ignore_errors=True)
    global OUT
    OUT = os.path.join(tmp, NAME + "-" + VERSION)
    for f, to in pairs: put(to, read(f))
    rc = scan(a)
    if rc: return rc
    inside = sorted(os.path.relpath(os.path.join(d, f), tmp).replace("\\", "/") for d, _, fs in os.walk(OUT) for f in fs)
    zipped(zp, [(os.path.join(tmp, f), f) for f in inside])
    record(zp, [])
    print("source: %d files, %.1f MB, sha256 %s" % (len(pairs), os.path.getsize(zp) / 1e6, hashlib.sha256(open(zp, "rb").read()).hexdigest()))
    return 0


def scan(a):
    """Nothing of the cartridge (bytes, pictures packed in PNGs and zips), nothing that names who built it (tools/release/leak_check.py)."""
    if not os.path.exists(ROM): print("missing: the cartridge", ROM); return 77
    who = [w for w in {os.environ.get("USERNAME", ""), *subprocess.run(["git", "config", "user.email"], cwd=ROOT, capture_output=True, text=True).stdout.split(),
                       *os.environ.get("YYH_SCAN_NAMES", "").split(";")} if len(w.strip()) > 3]
    cmd = [sys.executable, SCAN, OUT, "--rom", ROM]
    for w in who: cmd += ["--name", w]
    for t in set(addresses()) if source_named() else (): cmd += ["--allow", t]   # the source's address is public, though it may name the builder's account
    for s in ("clang.exe", "clang-notice.txt", "llvm.txt", "libwinpthread-1.dll", "python.exe", "python313.dll", "vcruntime140.dll", "python313.zip"): cmd += ["--skip", s]   # made by others, long before
    r = subprocess.run(cmd + (["--control"] if getattr(a, "control", False) else []), capture_output=True, text=True)
    print(r.stdout.strip()[-1500:])
    if getattr(a, "control", False): return 0 if r.returncode == 1 else 1     # the plant was found: the scan works
    return r.returncode


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=("build", "source", "scan"))
    ap.add_argument("--no-zip", action="store_true")
    ap.add_argument("--draft", action="store_true", help="build: a zip although the README does not name the source's address yet")
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    sys.exit({"build": build, "source": source, "scan": scan}[a.cmd](a))
