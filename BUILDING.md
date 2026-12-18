# Building from source

This page builds the program on Windows from public tools and your own cartridge file. Run every command from the root of the
checkout, in **Git Bash** or the **MSYS2 shell**, unless it says otherwise.

## What you need

| Tool | Version | Where from | What for |
|---|---|---|---|
| Windows | 10 (1903) or later, 64-bit | | the program runs only on Windows |
| MSYS2 with MinGW-w64 | gcc, binutils, CMake 3.20 or later, Ninja | <https://www.msys2.org> | compiling the engine and the game's logic |
| Python | 3.13 (tested with 3.13.2), the Windows build from python.org | <https://www.python.org> | the generator, the package script, the checks |
| Pillow | any recent | `pip install Pillow` | the package (its icon) |
| numpy | any recent | `pip install numpy` | only `tools/hd_check.py` |
| SDL | 3.4 source (3.4.10 is the version tested) | <https://github.com/libsdl-org/SDL/releases> | window, input, sound |
| LLVM clang for Windows | an official LLVM release for Windows (23.1.7 is the version tested and packed in the 1.3 release), for a package to publish; earlier test packages were made with LLVM 21 as built for Android NDK r29 | <https://github.com/llvm/llvm-project/releases> | only the release package: it is copied into the package and compiles the game's logic on the player's computer |
| Node.js | 22 (tested with 22.17.1) | <https://nodejs.org> | only `tools/move_lab.py` |
| Your cartridge file | see below | your own copy | the game's logic is made from it |

Install the MSYS2 packages from an MSYS2 shell:

```sh
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja
```

The build script takes gcc, CMake and Ninja from `C:/msys64/mingw64/bin`, and puts that folder on the `PATH` for itself only.
Set `MINGW` if MSYS2 lives elsewhere. The package script takes them from the same folder, named by `YYH_MINGW` (Windows form,
`C:\msys64\mingw64\bin` by default), never from whatever `cmake` comes first on the `PATH`.

Python must be the Windows Python, not MSYS2's: the package copies its runtime into the release. The scripts call it as `python`,
so make sure that name finds Python 3.13 in the shell you build from.

## Your cartridge file

Put your own, unmodified copy at **`original/yyh.smc`** (`original/README.txt` says the same). Git ignores this file; never add it.

| | |
|---|---|
| Game | Yu Yu Hakusho, Super Famicom, 1993, Japan (not *Tokubetsu-hen*) |
| Size | 2,097,152 bytes (2,097,664 with a 512-byte copier header, which is accepted and ignored) |
| CRC32 | `EC96D517` |
| MD5 | `7C1B4A78DCA0A2CD3ACD23B419213601` |
| SHA-1 | `629090E5F085848548DD085DE79952249E1FCAEC` |
| SHA-256 | `3DD2B90F12CBDC57C8AD82F075A2AFDE9F5C98AB0DC212D7E2101B605968F311` |

The digests are of the game data without a copier header. The expected size and SHA-256 are in `port/rom_identity.txt`. The
build and the program check them and refuse any other file.

The generator starts from **`port/program_entries.json`**, which is part of the source. It holds the addresses where the
game's routines begin and the targets of its jump tables, found by analysing the cartridge. It has addresses only, no bytes of
the cartridge, and the leak check finds none in it.

Nothing made from your file may be passed on: not the recompiled C, and not the `game` folder of a built program.

## Get SDL

Download the source of SDL 3.4 (for example `SDL3-3.4.10.zip`) and unpack it so that its `CMakeLists.txt` is at
**`build/sdl3-src/CMakeLists.txt`**. Or put it anywhere and name that folder in `YYH_SDL3_SRC`. SDL is built once, as a static
library, and installed into `build/_sdl3`. Without the source, the build stops with exit code 77 and says where it looked.

## Build

```sh
sh tools/build_native.sh release yyh
```

From nothing (SDL, the logic and the engine), this took about 10 minutes (591 s) on two low-priority cores of an older
quad-core desktop without ccache; a later rebuild took 329 s.

The first build of SDL comes first. Then the game's logic is written as C from `original/yyh.smc`
(`python tools/lift816/native.py build --out-dir build/game`), and the engine and the program are compiled. The program is
**`build/release/yyh.exe`**.

- **Profiles:** `quick` (the default: optimised, with debug information), `debug`, `release`.
- **Targets:** words after the profile are build targets (`yyh` above). Leave them out to build everything, the tests included.
- **SDL alone:** `sh tools/build_native.sh sdl` builds only SDL.
- **Tests:** `sh tools/build_native.sh test release` builds, then runs CTest (see [Running the tests](#running-the-tests)).

The logic is written only when its folder holds no logic yet (no `game_tab.c`). To make it again after changing the generator,
delete `build/game` or point `YYH_GAME_DIR` at an empty folder. Logic made by an older generator is refused at build time.

### Environment variables

`tools/build_native.sh`:

| Variable | Default | Meaning |
|---|---|---|
| `YYH_NATIVE_ROOT` | `build` (in the checkout) | the root of everything built |
| `YYH_BUILD_DIR` | `<root>/<profile>` | this exact build folder instead |
| `YYH_GAME_DIR` | `<root>/game` | the recompiled logic; written from `original/yyh.smc` when it holds no `game_tab.c` |
| `YYH_SDL3_SRC` | `<root>/sdl3-src` | the SDL 3.4 source; built once, static, installed into `<root>/_sdl3` |
| `YYH_CMAKE_ARGS` | empty | more CMake options, split on spaces (for example `-DYYH_GUARD=ON`) |
| `MINGW` | `/c/msys64/mingw64/bin` | the MinGW-w64 `bin` folder; gcc, CMake and Ninja are taken from it |
| `JOBS` | `2` | parallel compile jobs |
| `CCACHE` | none | a `ccache.exe` to use as compiler launcher; its own `CCACHE_*` variables set it up |
| `YYH_CCACHE_LAUNCHER` | none | a whole launcher line instead |
| `YYH_NO_CCACHE` | unset | `1`: no launcher at all |

CMake options of `engine/CMakeLists.txt`:

| Option | Default | Meaning |
|---|---|---|
| `YYH_GAME_DIR` | set by the script | the recompiled logic |
| `YYH_OUT_DIR` | `<build dir>/out` | where tests write outputs made from the game (never in git) |
| `YYH_TEST_ROM` | `original/yyh.smc` | the cartridge, for tests that need one |
| `YYH_GUARD` | off | `ON`: a test build that checks every allocation and stops on any read of freed memory |
| `YYH_OPEN_DIR` | empty | set by the package script: builds the released launcher `yyh_open` |

## Run

```sh
build/release/yyh.exe --rom original/yyh.smc                                # play (Enhanced)
build/release/yyh.exe --rom original/yyh.smc --mode classic                 # play as the original
build/release/yyh.exe --rom original/yyh.smc --packs engine/content/packs   # with the example pack
build/release/yyh.exe --rom original/yyh.smc --studio --pages studio        # the studio, in your browser
build/release/yyh.exe --help                                                # every option and switch
```

Options can also be lines of a `yyh.cfg` in the current folder or beside the program: see [docs/OPTIONS.md](docs/OPTIONS.md).

## The release package

The package is the program as players get it. It holds nothing of the game: at its first start it asks for the player's
cartridge and makes the logic on their computer.

```sh
python tools/release/package.py build      # build/package/YuYu-Hakusho and build/package/YuYu-Hakusho-<version>.zip
python tools/release/package.py scan       # searches what was made for anything of the cartridge or of the builder's machine
python tools/release/package.py source     # a source archive: what this page needs and no more
```

`build` uses the same build folder as the program: build it first ([Build](#build)), so that SDL and the game's logic are there.
It needs:

- the MinGW tools (gcc, CMake and Ninja from `YYH_MINGW`) and Pillow;
- an LLVM clang for Windows. It is found through `YYH_LLVM` (the folder of an official LLVM release, whose `bin` holds
  `clang.exe`), or else in `%ProgramFiles%\LLVM`, or else as the newest Android NDK under `%LOCALAPPDATA%\Android\Sdk`;
- your cartridge. It is used to test that nothing of it ended up in the package.

**A zip for publication must be built with an official LLVM release** (Apache 2.0 with LLVM exceptions). The Android NDK's
clang works for test packages, but the NDK's own terms on giving its files away have not been checked, so `build` refuses to
make a zip with it unless `--draft` is given. The 1.3 release zip was built and tested with LLVM's official clang 23.1.7 for
Windows (`clang+llvm-23.1.7-x86_64-pc-windows-msvc`; only its `bin/clang.exe` and `lib/clang/23/include` are needed); earlier
test packages used the NDK's clang (LLVM 21, NDK r29).

`build` runs the scan by itself and stops if the scan finds anything. `scan --control` plants a piece of the cartridge and exits
0 when the scan finds it.

The package's `README.txt` names the source's address on its `Source:` line and on its Arabic `المصدر:` line. `build` refuses to
make a zip while either line is empty or still holds the placeholder `<repository address, filled in when published>`; a fork
that publishes its own zip writes its own address there. `--draft` (a zip for testing) and `--no-zip` (the folder only) skip
this. The scan leaves that address out of its search for names, and finds the same names anywhere else.

From a fresh clone of this repository:

| Step | Result |
|---|---|
| `build` without `--draft`, the placeholder still in `README.txt` | refused at once (exit 1), with the placeholder message |
| `build --draft` (NDK clang) | exit 0 in 115 s: 99 files, 146.1 MB, zip 54.4 MB |
| `scan` and `scan --control` | 0 and 0 (the control found its plant) |
| `build` with the placeholder filled in and the NDK's clang | refused (exit 1): a zip to publish needs an official LLVM release |
| `release/logic_check.py program --zip ZIP` | 0 in 364 s |
| `release/start_check.py --zip ZIP` | 0 in 221 s |
| `build` with LLVM's official clang 23.1.7 and the address filled in (1.3's release zip), after the program's build (281 s) | exit 0 in 71 s: 98 files, 132.3 MB, zip 51.4 MB |
| `scan` and `scan --control` on that package | 0 and 0 |
| that zip, extracted with Windows' own `Expand-Archive`: the first start's preparation, then a headless start | 0 in 119 s, then 0 in 25 s |
| `release/logic_check.py program --zip ZIP` and `release/start_check.py --zip ZIP` on that zip | 0 in 257 s (4 of 4 held), 0 in 148 s (53 held) |

The package contains:

- `YuYu-Hakusho.exe` and `Studio.exe`, one program under two names;
- the studio's pages and the three player documents;
- the default settings and the example pack, copied into place only when nothing is there yet;
- the licences;
- the folder `make`, which holds the generator, a minimal Python runtime and clang.

The same source tree gives the same program and the same zip with the same tool versions. Beside the zip, a `.record.txt` lists
the tools and versions it was made with.

| Variable | Default | Meaning |
|---|---|---|
| `YYH_NATIVE_TREE` or `YYH_NATIVE_ROOT` | `build` | the build root that holds `_sdl3/` and `game/` |
| `YYH_OPEN_BUILD` | `<tree>/open` | the build folder of the released launcher |
| `YYH_PACKAGE_HOME` | `<tree>/package` | where the package folder and the zip are written |
| `YYH_MINGW` | `C:\msys64\mingw64\bin` | the MinGW-w64 `bin` folder |
| `YYH_CMAKE`, `YYH_NINJA` | `cmake.exe`, `ninja.exe` in `YYH_MINGW` | another CMake or Ninja |
| `YYH_LLVM` | `%ProgramFiles%\LLVM`, else the newest NDK under `%LOCALAPPDATA%\Android\Sdk` | the folder whose `bin` holds `clang.exe` (and `lib/clang/<version>/include`): an official LLVM release for a zip to publish |
| `YYH_SDL3_SRC` | as above | the SDL source (for its licence file) |
| `YYH_SCAN_NAMES` | empty | more words the scan must not find, separated by `;` (your user name, for example) |

The scan also looks for your Windows user name (`USERNAME`). If that is a common word, the scan may find it in ordinary text;
build under another user name, or read what it found.

To try the package as a player would, unpack the zip into an empty folder and run `YuYu-Hakusho.exe`. Or run
`YuYu-Hakusho.exe --prepare path\to\your.smc`, which makes everything ready without a window. Its exit code is 0 when ready, 3
when the file is not the game's, and 4 when the logic was not made.

## Running the tests

Exit codes everywhere:

- **0**: the check held.
- **1**: it failed.
- **77**: a tool or input is missing, so the check was not run. This is never a pass.

Nearly every check has a `--control` that plants a fault or takes away what the check needs; run it too. The exceptions:
`pack_same.py` has none, and `release_check.py` has one for `story` and `moves` only. **The control's exit code is
not the same for every tool.** Some exit 1 when the plant is found (the check "fails", as it must). Others exit 0 and say
"control: N of N faults found" or "found, as it must be". Read the control's last line, and the tool's usage, to know which.
Only 77 means "not run". See [CONTRIBUTING.md](CONTRIBUTING.md#how-the-checks-work).

### Engine tests (CTest)

```sh
sh tools/build_native.sh test release
```

This builds, then runs CTest one test at a time, with 120 s for each. The tests are `audio_ring`, `fine_frame`, `aud_test_pcm`
and `aud_test_voices`. Each has a twin `..._control` that is expected to fail, and CTest counts the twin as passed when it
fails.

### Checks of the program

These drive a built program, given with `--exe`; without it, they take the program named by the variable `YYH_EXE`. Most also need your cartridge, with `--rom` or at
`original/yyh.smc`. Each prints its own usage with `--help` or when it is started without arguments.

| Check | What it shows | Command | Clean-tree result |
|---|---|---|---|
| options | options are well formed and documented; files and the command line are read; bad lines are reported | `python tools/options_check.py table --exe EXE`, then `said` | `table` 0 (12 s), `said` 0 (1 s) |
| saved states | a state goes on exactly as the game that wrote it; damaged states are refused | `python tools/state_check.py same --exe EXE`, `... bad --exe EXE` | `same` 0 (30 s), `bad` 0 (88 s) |
| pack faults | every pack or state that once stopped the game, as a small made-up case | `python tools/pack_faults.py run --exe EXE` | 0 (131 s); control 0, every case found (it judges what version 1.2 showed, `tests/pack_faults_1_2.json`) |
| pack words | the format's words agree in the engine, the studio and docs/CONTENT_FORMAT.md | `python tools/pack_faults.py words --exe EXE` | 0 |
| random damage | packs, pictures, sounds and states damaged at random | `python tools/pack_faults.py damage --minutes 60 --exe GUARDED`, on a `-DYYH_GUARD=ON` build | not run |
| late frees | pictures are freed only after the screen stops showing them | `python tools/late_free_check.py --exe GUARDED`, on a `-DYYH_GUARD=ON` build | not run |
| sound | pack sounds and songs: damaged WAV files, the game's stops and fades, clicks, peaks with the limiter | `python tools/sound_check.py --exe EXE` | 0 (51 s); control 0, all found (23 s) |
| the whole game | the story from its first scene to its last; every move of every fighter; new content beside the original | `python tools/release_check.py story --exe EXE` (also `moves`, `content`) | `content` 0 (72 s); `story`, `moves` not run |
| studio | the studio's pages in a real browser (Edge or Chrome): a fighter, a move and a battle made from an empty pack; the self-test; every move in the preview | `python tools/studio_check.py proofs --exe EXE --rom original/yyh.smc` (also `faults`, `helper`, `moves`) | `proofs` 1 in three runs on a loaded machine, in the private tree as well; not known on an idle one: see [KNOWN_ISSUES](KNOWN_ISSUES.md#8-packs-the-studio-and-the-engine) |
| studio files | the studio's server gives pack files only as data and writes nowhere else | `python tools/studio_files_check.py --exe EXE` | 0 (2 s) |
| AI-agent page | the studio's agent runner, against a stand-in that needs no account | `python tools/agents_check.py --exe EXE --rom original/yyh.smc` | 0 (24 s); control 1 |
| high resolution | fighters drawn finer than the original | `python tools/hd_check.py same --exe EXE` (needs numpy) | 0 (257 s); control 1 |
| a pack is the same | a change to a pack touched only the commands it meant to | `python tools/pack_same.py record PACKS BEFORE.json`, then after the change `record ... AFTER.json` and `compare BEFORE.json AFTER.json --changed ...` | not run |
| moves | an original move measured tick by tick; a new move against the rules measured on the originals | `python tools/move_lab.py score @0/down.x` (see its usage for `check` and the rest; it writes into `build/moves`) | 0 (2 s) |
| engine rules | the engine's systems name no hardware register and no cartridge address | `python tools/native_rules.py` | **fails** (42 findings): see [KNOWN_ISSUES](KNOWN_ISSUES.md#8-packs-the-studio-and-the-engine) |
| no emulator parts | the program links nothing of the reference recompiler | `python engine/tests/native_absence.py --tree build/release --exe yyh.exe`. Without `--ref` (a build of SNESRecomp) it checks only the link inputs and exits 77; with one it also compares symbols. | 77 without `--ref`; control 1 |
| input | the input layer | `python tests/input_check.py --exe EXE` | 0; control 0, all found |
| logic contract | logic made for another engine is never used | `python tools/release/logic_check.py source`, `... program --zip ZIP` | `source` 0; `program` 0 (364 s) |
| first start | the released zip as a player meets it: first start, logs, reports, a newer zip over an older folder | `python tools/release/start_check.py --zip ZIP` | 0 (221 s) |
| leaks | a folder or file holds nothing of the cartridge and none of the given words | `python tools/release/leak_check.py PATH --rom original/yyh.smc [--name WORD]...` | 0 on every file of the repository; control 1 |

`release_check.py` compares hashes of the game's memory with `tests/golden/play-1.2.json`, the hashes recorded from release 1.2.
`options_check.py run` compares the game's memory with recordings of the original, looked for in `YYH_ORACLE` (default
`build/oracle`). It exits 77 with that hint when they are not there; they are not part of this source.

The last column is what each check gave on a clean checkout of this repository: the exit code and the time, on two
low-priority cores of an older quad-core desktop. "Not run" means it was not tried there, not that it fails. Random damage runs
as long as `--minutes` says. Long checks print what they are doing as they go. Give a long run a deadline (for example with `timeout`), and count a timeout as
"not known", never as a pass.

### What does not ship

The comparisons of Classic mode with the original need **recordings of a reference run** made from the cartridge, and the
reference build that made them. Neither is in this repository (see
[KNOWN_ISSUES.md](KNOWN_ISSUES.md#1-what-classic-mode-is-compared-with)), so these tools are left out:

- the comparison of each single step;
- the free-running comparison at the original's pace;
- the sound comparisons at the original's pace;
- the sprite-limit comparison with an emulator's pictures;
- random play beside release 1.2;
- the planted-fault test.
