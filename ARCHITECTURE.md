# Architecture

This page explains how the program is put together: the generator that turns the player's cartridge into C, the engine that
runs that C, the studio, the pack format, and how the two modes (Classic and Enhanced) are kept apart.

## The big picture

```
 your cartridge file ──► tools/lift816 (+ tools/dis816.py) ──► the game's logic as plain C  (made on your computer, never shared)
                                                                         │
                                                                         ▼
                      engine/  (C11, SDL3)  ◄──── calls by meaning: memory, "wait for the frame", picture, sound, input, content
                        ├─ game     the game's memory, the logic's own thread, the frame, the clock
                        ├─ video    the picture state, decoded from the game's own formats
                        ├─ render   the compositor: layers, sprites, effects, finer-than-original drawings
                        ├─ audio    the sound engine: sequencer, mixer, clips
                        ├─ content  packs: fighters, moves, scenes, stages, battles, chapters, songs, sounds, rules
                        ├─ host     SDL3: window, keyboard, gamepads, sound device
                        ├─ rt       options registry, the cartridge file, file and hash helpers
                        └─ app      the program: player launcher, studio server, tool protocol, reports
                                                                         ▲
                      studio/  (plain JavaScript pages) ── HTTP on 127.0.0.1 ──┘
```

Two rules hold everywhere:

- **Nothing of the game is in the repository or in a release.** Every source file here holds code and documentation only.
  The game's logic and data come from the player's file, on the player's computer.
- **Nothing of the console is emulated at play time.** There is no 65816 interpreter, no emulated picture unit, no emulated sound
  CPU or sound chip. The game's logic is C; everything it asks of the hardware is answered by the engine's own systems.

## The generator: tools/lift816 and tools/dis816.py

The generator is **static recompilation**: it reads the 65816 machine code of the cartridge once, before the game runs, and writes C.

- `tools/dis816.py` decodes 65816 instructions (addresses and mnemonics only).
- `tools/lift816/lift.py` explores the program from its entry points: routines, the jump tables the game uses, the register widths
  each instruction runs with (the 65816's `M` and `X` flags are tracked statically; every instruction is lifted for the widths it
  runs with). Registers, flags and the stack become local variables of each C function. Work memory is a 128 KiB byte array of
  the engine. Data in the cartridge is read from the player's file at run time, never copied into the C.
- `tools/lift816/native_ir.py` and `native.py` turn that into readable C: what nothing reads is removed, and control flow becomes
  `if` / `else` / `do` / `switch` where its shape allows. Accesses to the console's hardware become calls of the engine **by
  meaning** (for example "the frame is ready", "upload these tiles", "send this to the sound side"), not register writes.
- `tools/lift816/overrides/*.json` name the places where the engine takes over: where the game asks for content (so packs can
  answer), and where it talks to the hardware.
- Each step of the recompiled code also carries **its cost in the original's clock cycles**. The engine uses that only in
  Classic (below); in Enhanced the cost is one addition and one comparison.
- The generator and the engine share a **contract number** (`GAME_CONTRACT` in `engine/game/game_rt.h` and in
  `native.py`). Logic made by an older generator is refused at build time and at load time, so it is never run against an
  engine whose meaning has changed.

`python tools/lift816/native.py build --out-dir DIR` writes the logic. A development build does this once into its build tree;
the released program does it at its first start, using a small Python and a clang compiler that come with it, and then loads
the compiled objects itself (`engine/app/logic_load.c` is a linker for exactly what that compiler writes). The C is written by the
generator, never edited by hand, and never committed.

## The engine

### engine/game: memory, the logic's thread, the frame

- `game_mem.h`: the game's memory as its logic sees it: 128 KiB of work memory, and the player's file as read-only data. Content
  added by packs lives in the engine's own structures, not in the game's memory.
- `game_rt.c`: the logic runs on **its own thread of execution** (a Windows fiber). It runs until it waits for the next frame, as
  the original's main loop does; the engine then makes the picture and the sound for that frame and resumes it. Routines that the
  game's data names by address are found through the routine table the generator writes.
- `game_state.c`: saved states, as one container with a header, a checksum over the file, and versioned sections (memory,
  frame, picture, packs, sound, clock). The whole file is checked before anything changes. States from release 1.2 still load.

### engine/game/clock.c: the two paces

The option `pace` decides how the original's time is kept.

- **`pace = fast`** (Enhanced): every step of the game's logic takes one picture. The original's slowdown, where the console needed
  more than one frame for a step, is gone. The clock is not consulted: its next event is "never".
- **`pace = original`** (Classic): the clock is in master-clock cycles of the console. It knows when each frame begins, when the
  lines of the picture are drawn, when per-line effects and uploads are due, and it calls them at the exact step of the logic
  where the original would have reached them. Frames the logic needs more than one of are shown again (the picture holds, the
  sound goes on), so slowdown looks and sounds as it did. Pack content has no original cost and counts as nothing.

The clock's state is part of a saved state, and a state saved in one pace loads in the other.

### engine/video and engine/render: the picture

- `engine/video` keeps the picture's state **by meaning**: tile stores, maps, the palette, the sprite list, and the values that
  change line by line. The game's own packed formats are decoded into engine data here.
- `engine/render/er.c` is the compositor: layers, sprites, priorities, colour blending. It is not tied to the console's numbers
  (how many layers, how large the tile store, how wide the picture).
- `engine/render/fine.c`: when a pack's fighter is drawn at a higher resolution than the original, the frame becomes K times
  256 x 224 (option `detail`): the game's own parts are repeated pixels, the finer ones are drawn at K.
- The console's **sprite limit** (no more than 32 sprites and 34 sprite pieces on one line) is an option, `sprite_limit`, on in
  Classic and off in Enhanced.

### engine/audio: the sound

- `aud_seq.c` is the game's song and sound-effect sequencer **written in C**: it reads the game's own song and effect data, which
  the game uploads as it always did, and does what the original sound program does with it. The sound program of the cartridge
  is not run.
- `aud_mix.c` is the mixer (derived from blargg's `snes_spc`, under LGPL 2.1 or later; see the README's licence section): it follows the original sound chip's voice pipeline (sample decoding, interpolation, envelopes, noise,
  echo with its filter) so that the result sounds as the original does, and it reads each value at the moment the chip read it.
- `aud_time.c` is used at `pace = original`: the game's accesses to the sound side carry their time, and the sequencer answers
  them at the cycle the original's would.
- `aud_front.c`: the sound engine's life, pack sounds and songs (WAV clips at any length and rate), the output clock and the
  resampler. A `limiter` holds back peaks when pack sounds play over the game's music.

### engine/content: packs

`content.c` loads every pack folder and answers the places in the game's logic that ask for content. Without packs nothing
here acts and the original game runs unchanged. Pack fighters, moves and battles are **real entries** in the game's own
systems: new fighters stand in the cells of the original select screens and are switched with L and R, as the game itself does;
new moves play scenes built of the game's own shots or of new pictures; battles, stages, story chapters, songs, sounds, rules and
computer play can be added or changed while the pack is loaded.

`orig.c` can play an original scene with the game's own code and read what it shows, so the studio can show and reuse it.
Lists grow as content needs; numbers a pack gives are defined for every value; a file that cannot be used is refused with its
name, line and reason, and nothing is dropped silently.

The format is described in [docs/CONTENT_FORMAT.md](docs/CONTENT_FORMAT.md); how to make a move that looks like the game's own
is in [docs/MAKING_MOVES.md](docs/MAKING_MOVES.md). How to add an AI-agent definition is in `studio/agents/README.md`.

### engine/host, engine/rt and engine/app

- `engine/host`: SDL3. The window (scale, fit, square or television pixels, display, full screen), keyboard and gamepads for two
  players (gamepads that come and go while the game runs), and the sound device.
- `engine/rt/options.def`: **the options registry**. Every option is one line: its type, its range, its value in Classic and
  in Enhanced, and what it touches (`HOST`: window, keys, devices, files; `SHOW`: how the game looks or sounds; `LOGIC`: what the
  game computes). The `yyh.cfg` reader, the command line, `--help`, `--options` and docs/OPTIONS.md are all made from it. Only
  `LOGIC` options may change a byte of the game's memory; this is checked.
- `engine/rt/eng_rom.c`: the player's file, opened read-only, checked against the expected digests, kept in memory.
- `engine/app`:
  - `yyh_app.c`: the program;
  - `yyh_open.c`: the released program, which asks for the cartridge and has the logic made at the first start;
  - `logic_load.c`: loads that logic;
  - `yyh_studio.c`: the studio's server on 127.0.0.1;
  - `yyh_serve.c`: a line-by-line JSON protocol for tools (`--serve`);
  - `agents.c`: runs the optional command-line AI agents the studio is told about;
  - `report.c`: logs and fault reports.

## The studio

`studio/` is plain JavaScript and CSS, with no build step. `yyh --studio` (or the released `Studio.exe`) serves it on
127.0.0.1 and opens the browser. The pages talk to the running engine through `/api` (the same commands as `--serve`) and
`/live` (plays ticks with given pads and returns picture and sound), so a preview is the real engine playing the real game with
the pack loaded. Pack files are served as data only; writes cannot leave the packs folder. `studio/extensions` lets anyone add
pages of their own. `studio/agents` holds the definitions of the optional command-line AI agents. Each is one you install and sign in to
yourself, and the definitions carry no settings or accounts. More can be added (see their README).

## Classic and Enhanced

The two aims are kept apart on purpose:

- **Classic** keeps the original's behaviour: `pace = original`, `sprite_limit = yes`. It is held against recordings of a
  reference run of the original game, step by step and picture by picture. Its requirements never limit Enhanced.
- **Enhanced** frees the game from the console's limits that are not part of the game's design: no slowdown, no sprite limit,
  finer pictures for packs, a limiter for pack sounds. Combat, damage, balance and the computer's play are the same game.
- **Custom** is any mix: setting a single `LOGIC` or `SHOW` option away from its mode's column makes the session Custom, and so does
  loading a pack in Classic. Options that only touch the window, keys, devices or files never change the mode.

What has been proven for Classic, against what reference, and what has not, is in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).
