# Contributing

Thank you for wanting to carry this project on. AthbiStudio has ended development, so the community decides what
comes next. [KNOWN_ISSUES.md](KNOWN_ISSUES.md) and [ROADMAP.md](ROADMAP.md) are good places to start.

## The rule that comes before every other

**Never commit any part of the cartridge, or anything made from it.** That includes:

- the cartridge file itself, in any format, whole or in part, compressed or encoded;
- the C that `tools/lift816` generates from it, and anything compiled from that;
- pictures, tiles, palettes, sounds, samples, songs or text taken from the game;
- recordings of the game's memory, picture or sound (route recordings, tick logs, memory dumps, saved states, screenshots,
  videos);
- tables copied out of the game's data.

The source may hold **addresses, sizes, names and checksums** that describe the game, and code that reads the player's own file at
run time. Nothing more. If you are unsure whether something counts, it does: leave it out and ask in an issue.

The same goes for issues and pull requests. Attach `game/last.log` and a `game/report-....txt` when they help, but never the
folder `game`, a saved state, or a picture or sound file of the game.

Before you commit, run the leak check on what you are about to add, and its control (which must report the plant):

```sh
python tools/release/leak_check.py PATH --rom original/yyh.smc --name YOUR_USER_NAME
python tools/release/leak_check.py PATH --rom original/yyh.smc --control
```

`PATH` is a folder or a single file. It searches it for pieces of your cartridge and for the words you name: your user name, for example, which tools
like to write into paths. Exit 0 means clean, 1 means something was found, and 77 means something it needs is missing.

Packs follow the same rule: a pack names the originals it builds on (`"@0/down.b"`, `"@13"`) and never contains them. Its own
pictures, sounds and music must be yours to share.

## Licence of contributions

The project's own code is under the [PolyForm Noncommercial License 1.0.0](LICENSE)
(`Required Notice: Copyright (c) 2026 AthbiStudio`). By sending a contribution you agree that it is licensed under the same terms,
and you confirm that you have the right to do so.

The exception is `engine/audio/aud_mix.c`. It is derived from blargg's `snes_spc` (`SPC_DSP.cpp`) and is under the
**GNU Lesser General Public License 2.1 or later**. Contributions to that file are made under the LGPL 2.1 or later; keep its
credit and licence header as they are. Do not move code from it into PolyForm-licensed files, or the other way round, without
taking the licences into account. Tables that came from LakeSnes (MIT) keep their credit too. Code taken from elsewhere keeps its own licence. Name it, add its licence to
the third-party notices, and make sure it allows use under these terms before you send it.

## How the checks work

The checks in this project follow four rules:

1. **Every check has a `--control`, and the control must find its plant.** The control plants the fault the check is meant to
   find, or removes what it needs, and the check has to report it. A check whose control sees nothing proves nothing. The exit
   code of a control differs by tool: some exit 1 (the check fails, as it must), others exit 0 and print that every planted fault
   was found. The control's last line says which, and so does the tool's usage. A new check should say it just as plainly. CTest
   has the same pairs: a test `name` and a test `name_control` that is expected to fail.
2. **A missing tool or input exits with code 77, never 0.** If a check cannot run (no compiler, no cartridge file, no Python
   module, no reference recording), it says what is missing and exits 77. Count 77 as "not run", never as "passed".
3. **A timeout is an unknown result.** It is not a pass, and not the check finding a fault. Keep "failed", "timed out" and "not
   run" apart when you report.
4. **Reference outputs ("goldens") change only with a reason.** If a change makes a golden file differ, the commit message must
   say why the new output is right and where the difference comes from. A golden is never updated just to make a check pass.

Also:

- **Proven and assumed are kept apart.** In code comments, commit messages and documents, say which results come from a check
  that ran and which come from reading code or from an estimate.
- **A test that fails and then passes on a rerun is flaky, not fixed.** Report it.
- **Classic stays faithful, Enhanced stays free.** A change to what the game computes (a `LOGIC` option, the generator, the
  clock) must keep Classic equal to the reference wherever it was equal before. Improvements to Enhanced must not be held back
  by Classic's needs, and should be switchable one at a time (in Custom) where that is technically possible.
- **Root causes, not switches.** Repair the cause of a fault. Do not turn off the function that shows it, and do not add a limit
  that hides it.

How to build and run the tests: [BUILDING.md](BUILDING.md#running-the-tests).

## Where things are

| Folder | What |
|---|---|
| `engine/game` | the game's memory, the logic's thread, the frame, the original's clock, saved states |
| `engine/video`, `engine/render` | the picture: state by meaning, the compositor, finer-than-original drawing, the sprite limit |
| `engine/audio` | the sound engine: sequencer, mixer, timed sound side, pack sounds; its own tests in `engine/audio/tests` |
| `engine/content` | packs: loading, fighters, moves, scenes, stages, battles, story, songs, rules, computer play |
| `engine/host` | SDL3: window, keyboard, gamepads, sound device |
| `engine/rt` | the options registry (`options.def`), the cartridge file, small helpers |
| `engine/app` | the program, the released launcher and its logic loader, the studio's server, the tool protocol, reports |
| `engine/tests` | the engine's own tests |
| `studio` | the studio's pages (plain JavaScript, no build step), its guide, agent definitions, extensions |
| `tools/lift816`, `tools/dis816.py` | the generator: the game's logic as C from the player's cartridge |
| `tools/release` | the package script and the checks of the released program |
| `tools/*.py`, `tests/` | developer checks and tools; `tests/golden` holds hashes only |


[ARCHITECTURE.md](ARCHITECTURE.md) explains how these fit together.

## Common changes

- **A new option.** Add one line to `engine/rt/options.def`: name, type, range, the Classic and Enhanced values, and what it
  touches (`HOST`, `SHOW` or `LOGIC`). Then make [docs/OPTIONS.md](docs/OPTIONS.md) again with
  `python tools/options_check.py docs`. Never edit that file by hand. Only `LOGIC` options may change the game's memory, and the
  options check runs every other option to prove it does not.
- **The generator or the engine's meaning.** If you change what the recompiled logic means to the engine, raise `GAME_CONTRACT` in
  both `engine/game/game_rt.h` and `tools/lift816/native.py`, so that logic made before is refused rather than misread.
- **The pack format.** Keys, triggers and actions are listed once, in `engine/content/words.def`. The studio's lists come from
  the same table. Update [docs/CONTENT_FORMAT.md](docs/CONTENT_FORMAT.md) in the same change. A pack written for an older
  release must keep giving the same pictures, sounds and numbers.
- **Studio pages.** Every text a user sees is given in both languages: `t('العربية', 'English')`. Pages register themselves with
  `page({...})`; see `studio/js/core.js`. Your own pages can live in `studio/extensions` (see its README).
- **A new AI-agent definition.** A JSON file and a small module in `studio/agents`; see `studio/agents/README.md`. The program
  must never need it.

## Contributing packs and content

- A pack is a folder with a `pack.json` and the files it names: [docs/CONTENT_FORMAT.md](docs/CONTENT_FORMAT.md). The studio
  writes packs for you.
- New moves should look like the game's own. [docs/MAKING_MOVES.md](docs/MAKING_MOVES.md) gives the rules measured on all 300
  original moves, and the steps to follow.
- The example pack in `engine/content/packs/demo` is part of the product and is used by the checks. Change it only together
  with the checks that use it.
- A pack shared with others should load without errors. The studio's message panel lists the engine's errors and warnings for
  each pack.

## Pull requests

- One topic per pull request, with a short description: what changed, why, how it was checked (commands and results), and what
  was not checked.
- Keep build outputs, build folders and anything from your cartridge out of the diff.
- If your change touches Classic, say which comparisons you ran and on which routes. If you could not run them (they need
  reference recordings), say so plainly.
