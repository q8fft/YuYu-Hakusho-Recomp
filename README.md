# Yu Yu Hakusho Recomp

**Yu Yu Hakusho (Super Famicom, 1993, Japan) as a native Windows program, with its own engine and a modding studio.**

By **AthbiStudio**

The game's logic is turned into plain C from **your own cartridge file**, on your own computer, by static recompilation. The
picture, the sound, the input and the window are the project's own engine, written in C. Nothing of the console is emulated
while you play: there is no CPU interpreter, and no emulation of the console's graphics or sound chips.

> [!IMPORTANT]
> **You need your own, legally obtained copy of the game.** This repository and the program made from it contain no game
> data, no graphics, no music and no game code. Neither works without your copy. Please do not ask for one here.

<img width="1280" height="720" alt="image" src="https://github.com/user-attachments/assets/4c66c5ae-cb5d-408a-bb04-a70846663617" />

## What it is

- **A native port.** At the first start the program reads your cartridge file, checks that it is the right game, writes the
  game's logic as C and compiles it with a compiler that comes with the program. That takes one to three minutes and happens
  once. After that the game starts at once.
- **Two ways to play.**
  - **Enhanced** (the default): the game freed of the console's limits. No slowdown: every step of the game's logic takes one
    picture. No sprite limit: nothing disappears or flickers because too many sprites stand on one line. Fighters may be drawn at a
    higher resolution than the original's.
  - **Classic**: the game as it was. The logic runs at the original's own pace, slowdown included, and the console's sprite limit
    is applied. On the recorded routes this mode is held picture by picture and byte by byte against a reference recording
    ([what is and is not proven](KNOWN_ISSUES.md)).
  - Any option can be changed by itself; the game then calls the session **Custom**.
- **Content packs.** New fighters, moves, scenes, stages, battles, story chapters, songs and sounds stand **beside** the original
  ones, as real entries in the game's own select screens, menus and battles. Nothing in a pack replaces a byte of your cartridge
  file, and a pack never contains anything of the game: it names the originals it builds on.
- **The studio.** A modding studio in your browser, served by the program itself on your own computer. No code to write. Pages
  for fighters, fighters' sprites, moves and their scenes, art (pixel editor, PNG and Aseprite import, a style check,
  in-betweens), battles and stages, the story, music, sounds, an inspector and a self-test. Previews are the real engine playing
  the real game with your pack loaded. Changes can be undone, and the engine's messages about each pack are shown as you work.
  Its pages are in English and Arabic, and so is its guide.
- **Optional AI helpers in the studio.**
  - The page **AI agents** can hand pictures of *your own pack* to a command-line AI agent that you install and sign in to
    yourself, for example to redraw a fighter's sprites. Nothing is configured for you. The agents' definitions are in
    `studio/agents`, and more can be added there (`studio/agents/README.md`). The page asks before it sends anything and says
    where it goes.
  - The page **Optional helper** can talk to a model that you run on your own computer.
  - Both are off until you set them up. Every other page works without them, and the game never uses them.
- **Settings in one file.** Window size, picture fit, pixel shape (square or television), keys and gamepad buttons for two
  players, gamepad choice, pause when the window loses focus, volume, sound device and more. Each is one line in `yyh.cfg` or a
  switch on the command line: [docs/OPTIONS.md](docs/OPTIONS.md).
- **Saved states**, for checks and tools, in one checked container that names the packs it was made with.
- **Reports.** If something goes wrong, the program writes `game/last.log`, and after a fault a `game/report-....txt` that says
  where it happened.

## What it is not

- It is **not made, approved or supported** by the makers or owners of the original game. The game, its name and its characters
  belong to their owners.
- It **holds nothing of the game**: not in this repository, not in the program you build. The logic is made from your copy on your
  computer and stays there. Do not share the folder `game` that the program makes; it holds your cartridge file and the logic made
  from it.
- It is **not an emulator**, and not a translation or a ROM hack. Your cartridge file is read, never changed.
- It is **finished as a project, not as a product**: development by AthbiStudio has ended, and the open problems are listed for anyone
  who wants to carry on. See [KNOWN_ISSUES.md](KNOWN_ISSUES.md) and [ROADMAP.md](ROADMAP.md).

## Supported game

Only this one game works, and only the unmodified Japanese cartridge. The program checks the whole file.

| | |
|---|---|
| Game | **Yu Yu Hakusho** (幽☆遊☆白書), Super Famicom, 1993, Japan |
| Not this one | *Yu Yu Hakusho: Tokubetsu-hen* (1994) and the other later games are different games |
| Format | `.smc` or `.sfc`, LoROM, 2 MiB |
| Size | **2,097,152 bytes** (or 2,097,664 bytes with a 512-byte copier header, which is accepted and ignored) |
| CRC32 | `EC96D517` |
| MD5 | `7C1B4A78DCA0A2CD3ACD23B419213601` |
| SHA-1 | `629090E5F085848548DD085DE79952249E1FCAEC` |
| SHA-256 | `3DD2B90F12CBDC57C8AD82F075A2AFDE9F5C98AB0DC212D7E2101B605968F311` |

All the digests are of the game data without a copier header. They match the No-Intro entry "Yu Yu Hakusho (Japan)".
Translated, patched or otherwise changed files are refused.

## Quick start for players


1. Download **YuYu-Hakusho-1.3.zip** from [Releases](https://github.com/q8fft/YuYu-Hakusho-Recomp/releases/latest) and extract the whole of it, for example to the desktop.
2. Open **YuYu-Hakusho.exe** and choose your own copy of the game, once.
   The game is made ready from it on this computer; this takes one to three minutes.
3. Play. To make content, open **Studio.exe** (the same program under another name): the studio opens in your browser.

**Requirements:** Windows 10 (version 1903) or later, 64-bit. Nothing else has to be installed.

### Controls

| | Keyboard | Gamepad |
|---|---|---|
| Direction | Arrow keys | D-pad or left stick |
| A, B, X, Y | X, Z, S, A | the pad's own buttons |
| L, R | Q, W | shoulder buttons |
| Start | Enter | Start |
| Select | Backspace or right Shift | Back |
| Full screen | F11 | |
| Close | Esc | |

Player 2 uses the second gamepad by default. Every button can be changed in `yyh.cfg` (`p1_a`, `p2_start`, ...); see
[docs/OPTIONS.md](docs/OPTIONS.md).

### Choosing the mode

Add one line to `yyh.cfg` beside the program:

```
mode = classic
```

or start it with `YuYu-Hakusho.exe --mode classic`. Without the line the program runs in Enhanced. A line of `game/last.log`
(`yyh: mode ...`) says which mode runs and what differs from it.

A newer version can be extracted over the old folder: your settings, packs and saved states stay as they are.

## Quick start for developers

You need Windows 10 or later, MSYS2 with the MinGW-w64 gcc, CMake, Ninja, Python, the source of SDL 3.4, and your own cartridge
file. [BUILDING.md](BUILDING.md) has every step, every environment variable and how to run the tests.

In Git Bash or the MSYS2 shell, with the SDL 3.4 source unpacked into `build/sdl3-src`:

```sh
cp /path/to/your/copy.smc original/yyh.smc       # your own copy; git ignores it
sh tools/build_native.sh release yyh             # builds SDL once, writes the game's logic as C from your file, builds yyh.exe
build/release/yyh.exe --rom original/yyh.smc     # play
```

Where to look next:

- [ARCHITECTURE.md](ARCHITECTURE.md): the engine, the generator, the studio and how Classic is kept faithful.
- [docs/CONTENT_FORMAT.md](docs/CONTENT_FORMAT.md): the pack format. [docs/MAKING_MOVES.md](docs/MAKING_MOVES.md): how to make
  a new move that looks like the game's own.
- [CONTRIBUTING.md](CONTRIBUTING.md): how checks work, and the one rule that matters most: nothing of the cartridge ever goes
  into the repository.
- [KNOWN_ISSUES.md](KNOWN_ISSUES.md) and [ROADMAP.md](ROADMAP.md): what is open, and what could come next.

## Questions

**My file is refused.** It has to be exactly the [supported game](#supported-game): the Japanese 1993 Super Famicom cartridge,
unmodified.

**Does my copy of the game leave my computer?** No. It is copied into the folder `game` beside the program and used only there.
Nothing is sent anywhere, except pictures of your own packs that you yourself hand to an AI agent in the studio, which asks first.

**Why is there a compiler inside the release?** The program is given away without any game code. Your computer makes that code
from your own copy.

**Is it the same as the original?** Classic mode matches a reference recording of the original game on every recorded route,
in memory, frame timing, picture and sound. The one open question is which pictures the sprite limit should give on a few
lines of three routes. That reference is a recording made with an emulated console, not the console itself,
and the routes do not cover the whole game. [KNOWN_ISSUES.md](KNOWN_ISSUES.md) says exactly what was compared and what was not.
Enhanced mode changes the game's speed and limits on purpose.

## What is in this repository

Source code and documents only. Some engine files reimplement routines of the original game by hand, in C:
- the sound driver;
- the picture decompressor;
- the formats of the music, the text and the pictures.

They contain none of the game's data and none of its code bytes. Everything they work on is read from the player's own
cartridge file at run time. The game's logic is made from that file on the player's computer, and is never part of this
repository or of a release.

## Acknowledgements

The method of this project and the reference used to check Classic mode came from
**[SNESRecomp](https://github.com/RetroPortingToolKit/snesrecomp)**, a static recompiler for Super Nintendo games. Before the
native engine existed, the game was first recompiled with SNESRecomp. Recordings of that build are the reference that Classic is
compared with. SNESRecomp was used in development only: it is not distributed with this project, and the program does not link
any of it.

## Licence and credits

Free of charge for noncommercial use; it may not be sold.

- **The project's own code** (including the built-in Arabic and Latin glyphs) is under the
  [PolyForm Noncommercial License 1.0.0](LICENSE), with `Required Notice: Copyright (c) 2026 AthbiStudio`.
- **One file is the exception: `engine/audio/aud_mix.c`**, the sound mixer. It is derived from blargg's `snes_spc` library
  (`SPC_DSP.cpp`), so it stays under that code's licence, the **GNU Lesser General Public License 2.1 or later**, with his
  credit ([licenses](licenses)). The whole source of the program is public, and [BUILDING.md](BUILDING.md) says how to build
  it. You can therefore change or replace that file and relink the program yourself, as the LGPL provides.
- **Two tables** come from [LakeSnes](https://github.com/angelo-wf/LakeSnes) (MIT licence): the sound chip's Gaussian
  interpolation table and the sound CPU's instruction cycle counts.

Contributions are accepted under the licence of the file they change ([CONTRIBUTING.md](CONTRIBUTING.md)).

The program is also built with, and contains work of, the SDL, LLVM, Python, mingw-w64 and other projects, each under its own licence:
see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) and the folder [licenses](licenses). The release zip carries the same
licences in its own `licenses` folder.

This is an independent fan project. It is not made, approved or supported by the owners of the original game.
