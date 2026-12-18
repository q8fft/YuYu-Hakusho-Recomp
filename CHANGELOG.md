# Changelog

All dates are 2026. Versions 1.0 to 1.2 were built and tested but never published. 1.3, this repository, is the first public
release.

## 1.3: the public source release (December 18)

The last development round, phases 0 to 2 of the plan in [ROADMAP.md](ROADMAP.md). Everything 1.2 could do is kept, and with
`mode = enhanced` (the default) the game plays as 1.2 did, apart from the sound change below.

### Modes and options

- **One registry of options** (`engine/rt/options.def`). It makes the `yyh.cfg` reader, the command line, `--help`, `--options` and
  [docs/OPTIONS.md](docs/OPTIONS.md). Unknown names and bad values are reported with their line and the nearest valid name, and
  `yyh.cfg` files written for 1.2 are read as 1.2 read them.
- **Classic, Enhanced and Custom.** `mode = classic` sets the original's pace and the sprite limit; `mode = enhanced` is the
  default. Any other change makes the session Custom, and the log says which mode runs and what differs.
- **The original's clock** (`pace = original`). The recompiled logic now carries the cost of every step in the original's cycles,
  and the engine places the frame, per-line effects and uploads where the original did. Slowdown frames are shown again, as on
  the console.
- **The console's sprite limit** as the option `sprite_limit` (on in Classic).
- **New host options:**
  - every button of both players, by key or gamepad (`p1_a`, `p2_start`, ...), and which gamepad is whose;
  - how far a stick must move;
  - what opposite directions held together do;
  - pause when the window loses focus or a gamepad goes;
  - picture fit and pixel shape (square or television);
  - the display to open on, remembering the window's place, hiding the pointer;
  - volume and sound device.
- A gamepad that leaves can be replaced by another, and the sound starts when a device appears later.

### Sound

- The mixer reads every value at the moment the original sound chip did, in every mode. At `pace = fast` the music is
  therefore not bit-identical to 1.2: five registers of two voices are heard one sample later. One listener compared and heard no
  difference.
- At `pace = original` the sound side answers the game at the original's cycles.
- **Repairs to pack sounds:**
  - a pack song with instruments of its own was silent when packs were loaded from the start;
  - a pack instrument's pitch step was cut to 14 bits;
  - and others, each with its own check.
- Samples and ring positions are counted in 64 bits. In 1.2 the sound could be garbled once after about 25 hours in one
  session; during development, Classic also stopped after about 37 hours. Both are repaired.
- A `limiter` (on in Enhanced) holds back peaks while pack sounds play.

### Packs and pictures

- Packs grow as they need: no fixed limits on records, counters, hits, shakes, flashes or name lengths. What must be refused is
  refused with file, line and reason.
- **Files that stopped the program are now handled:**
  - a late scene text;
  - an endless `times`;
  - a huge PNG;
  - a damaged saved state;
  - a state loaded without its pack.
- A WAV that claims more samples than its file holds plays what is there, with a warning. Unusual sample rates are named at
  load.
- **Warnings at load** for missing or damaged pictures, device-like file names, scenes shorter than one tick and keys out of
  order.
- The renderer is defined for every number a pack can give.
- A layer's scroll wraps around for any speed and duration; before, a very large speed left it undefined. Several shakes added
  together can no longer overflow. Every value a pack could use before gives the same result as before.
- `"@N"` names an original fighter only for N from 0 to 27. Any other number, or `"@"` alone, now means no fighter. Before,
  `"@"` alone gave fighter 0, and a number past the originals read beyond the game's tables. Whether a pack is told about such a
  name depends on where it is used.
- A picture is freed only once the screen no longer shows it. Before, one frame could show freed memory: a picture that differed
  from run to run.

### Saved states and reports

- **Saved states** are one container: header, checksum, versioned sections. It is checked as a whole before anything changes,
  and it names its packs. States from 1.2 still load.
- A state passes between the two paces.
- **Fault reports:** a step longer than two seconds is reported while it lasts, and a fault writes its place and the last pads to
  `game/report-....txt`. A report can no longer hang the program.

### Studio

- Pack files are served as data only. Writes refuse `..`, drives, streams, devices and links that lead out of the packs folder.
- A newer release unpacked over the folder no longer replaces `yyh.cfg` or the example pack: defaults are copied only when
  nothing is there.

### Building and checks

- The same source tree gives the same program and the same zip in any folder.
- The package writes a record of the tools it was made with.
- The generator and the engine share a contract number; logic made for another engine is refused.
- New checks, each with a control that must fail:
  - options;
  - saved states in both paces;
  - the sound against the reference at the original's pace and against 1.2 at the fast pace;
  - damaged packs;
  - a build that stops on any read of freed memory;
  - random play with packs.

## 1.2 (December 17)

- **New moves made the way the game makes its own.** All 300 moves of the 20 fighters (663 scenes) were measured tick by tick.
  The rules found are in [docs/MAKING_MOVES.md](docs/MAKING_MOVES.md), with a tool that checks a new move against them.
- **What scenes can do:**
  - `effects` lets the stage's own layers, sprites and sounds go on behind a pack's figures;
  - `then` makes one scene go over into another, an original one included;
  - places, levels, colour rows and shaking follow the game's.
- **Proof that a pack can do what the game does.** Every original move was copied by the studio's reader and played as a pack's
  move. In every picture of 63,471 ticks it was the same, apart from figures a pixel or two aside in 5,932.
- The three moves of the example pack were made again by those rules.
- Scenes without `effects` stay exactly as before, so packs made for 1.0 and 1.1 look the same.
- **Repairs:**
  - blows of fighters other than Yusuke named by a pack showed scrambled parts;
  - a new fighter based on some originals lacked the colours their special attacks leave on the opponent;
  - a pack's text could stay on screen after its scene;
  - quick edits in the studio started several previews that played into each other.

## 1.1 (December 17)

- **Fighters at any resolution.** While something finer than the original is in view, the frame is drawn at K times 256 x 224
  (option `detail`, `auto` by default). The game's own parts stay as they were.
- **The catalogue of a fighter's sprites** (`art`, `art_in`) and the studio page **Fighter's sprites**.
- **The studio page AI agents.** It runs command-line AI agents on pictures of the user's own pack, from definitions in
  `studio/agents`. This is optional: the user installs and signs in to an agent themselves, and nothing is configured for them.
  The program itself knows no agent by name.
- Repaired: after `"fighter": "select"`, the versus screen showed the picked fighter on both sides.

## 1.0 (December 16)

The first complete version.

- **The native port.**
  - The game's logic is written as plain C from the player's cartridge by the project's own generator.
  - The engine (memory, the logic's thread, frame, picture, sound, input, window) is written in C over SDL3.
  - No part of the console is emulated at play time.
- **Bring your own cartridge.** The released program holds nothing of the game. At its first start it checks the player's
  file and makes the game's logic from it on that computer, with a bundled Python and clang.
- **Content packs (format 2).** New fighters, moves, scenes, stages, battles, story chapters, songs and sounds are real entries
  in the game's own tables, screens and scenes. New fighters stand in the cells of the original select screens and are switched
  with L and R.
- **The studio**, served by the program to the browser:
  - fighters, moves and scenes;
  - art (editor, PNG and Aseprite, style check, in-betweens);
  - battles, stages, story, music and sounds;
  - inspector, self-test and sharing;
  - pages of one's own;
  - an optional helper that talks to a model on the user's own computer.
  - The guide is in Arabic and English.
- **Checks:**
  - the released program equal to the development build on 13 recorded routes at every tick. The free-running game was not
    yet held against the reference at the original's pace; that came with the original's clock in the public release;
  - the story played to its last screen (19 battles);
  - 400 of 400 moves;
  - the studio's own tests;
  - random play without a stop;
  - an hour at the real pace with 3 late frames in 216,000.

## Before 1.0 (December 7 to 15)

- **The first port.** The cartridge was recompiled with [SNESRecomp](https://github.com/RetroPortingToolKit/snesrecomp), running over its
  emulated console. That build was checked against an independent emulator and its known differences written down. It is the
  reference that Classic mode is still compared with. It was never released, and SNESRecomp is not part of this project's
  program.
- **A study of the game.**
  - Its memory map, battle and move formats, compression, story and sound formats, and its hardware limits were worked out and
    checked.
  - The engine's systems were designed from that study.
- **The native engine.**
  - The first playable build without emulation, then the renderer, sound engine, content system and studio.
  - Each was held against the reference.
