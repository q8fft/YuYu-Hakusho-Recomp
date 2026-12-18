# Known issues and open questions

AthbiStudio has ended development. This page lists every open problem known to AthbiStudio, as plainly as possible, so
that anyone can take one up. **Proven** means a repeatable check showed it. Anything that was only read in the code, estimated
or assumed is marked as such.

Contents:

1. [What Classic mode is compared with](#1-what-classic-mode-is-compared-with)
2. [What has been shown for Classic, and on which build](#2-what-has-been-shown-for-classic-and-on-which-build)
3. [The sprite limit in Classic](#3-the-sprite-limit-in-classic)
4. [How good the checks are: planted faults and coverage](#4-how-good-the-checks-are-planted-faults-and-coverage)
5. [Parts of the game never compared with the reference](#5-parts-of-the-game-never-compared-with-the-reference)
6. [Sound](#6-sound)
7. [Timing and performance](#7-timing-and-performance)
8. [Packs, the studio and the engine](#8-packs-the-studio-and-the-engine)
9. [Platform and devices](#9-platform-and-devices)
10. [Differences of the reference from an independent emulator](#10-differences-of-the-reference-from-an-independent-emulator)

---

## 1. What Classic mode is compared with

Classic mode (`mode = classic`: `pace = original`, `sprite_limit = yes`) is checked against **recordings of a reference run** of
the original game, called *routes*. A route is the game started from power-on with a fixed sequence of pad inputs. For every game
tick a route records the game's work memory, which frame the tick fell in, the pads read, the picture and the sound side.

- The reference is an **earlier build of this project** made with
  [SNESRecomp](https://github.com/RetroPortingToolKit/snesrecomp). It ran the cartridge's code over an emulated console: static
  recompilation with an interpreter fallback, and emulated picture and sound units. That build was itself compared with Mesen 2,
  an independent emulator, before this engine was written; section 10 lists the known differences.
- The reference is **not the console**. "Equal to the reference" means equal to that emulated model. No comparison with real
  hardware has been made.
- The recordings and the reference build are made from the cartridge, so they are **not in this repository**. Neither are the
  tools that compare with them: the single-step comparison, the free-running comparison at the original's pace, the sound
  comparisons, the sprite-limit comparison, random play beside release 1.2, and the planted-fault test. To check Classic again, a
  contributor has to record a reference from their own copy (for example with SNESRecomp or an accurate emulator) and write
  the comparison anew. This is the largest gap between what was proven and what the public repository can prove by itself.
- The reference starts the game's random numbers from one fixed value at every power-on. A route with another random start
  cannot be recorded from it, so every route shares that one value.

## 2. What has been shown for Classic, and on which build

On the **final build** (this release), with its game logic made from its own source tree, Classic is **proven equal to the
reference on the recorded routes, apart from the sprite limit** (section 3). Every check below has a control, a planted fault,
and each control's fault was found.

- **Single steps.** On 13 routes (206,934 ticks), each tick was run alone from the reference's own state at its start, and the
  memory after it compared. No difference is left unexplained. The explained ones are a short, keyed list (address, tick,
  value), each written down with its cause. Most are places where the console's interrupt lands in the middle of a step's logic.
- **Free running at the original's pace.** On the same 13 routes and on 14 further routes chosen by code coverage (206,934 +
  80,600 ticks), the game runs freely in Classic with the sprite limit off. Its memory at every tick, its pictures and its
  commands to the sound side equal the reference, with no unexplained difference.
- **Resuming.** Starting again from saved states, on 2 routes (32,543 ticks), shows no unexplained difference.
- **Drawing changes nothing.** Running without picture and sound gives the same game memory and picture state (3,819 ticks).
- **Sound at the original's pace.** On all 13 routes, every access of the game to the sound side and every write to the sound
  chip (order, value, cycle) equal the reference, and so does a hash of every ten seconds of samples.
- **The clock's memory-refresh accounting.** It agrees with the reference recompiler's own functions at 1,000,060 of 1,000,060
  points of randomly made step sequences.
- **The reference recordings** themselves were verified intact before use: 564 files, none missing or changed.

**With the sprite limit on** (`sprite_limit = yes`, as Classic sets it), the same comparison leaves 171 ticks of 3 routes
unexplained. These are the open sprite-limit question of section 3. On the one route where independent pictures exist, the
limit's 52 pictures equal the console emulator's in every pixel.

**Also re-run on the final build:**

- **Enhanced against 1.2.** At `pace = fast` the game plays as release 1.2 did on the 13 routes.
- **Options.** Every option is well formed and documented, and 400 option files written for 1.2 are read as 1.2 read them. Bad
  lines are reported (22 cases). Every option that is not `LOGIC` leaves the game's memory equal at every tick, in 43 runs of
  3,600 pictures.
- **Saved states** go on exactly as the game that wrote them, and damaged ones are refused, at both paces.
- **Input files** with a bad line are refused: 9 of 9 planted faults found.
- **The studio's file server** gave the right answer to 325 requests.
- **Random play**, with and without packs: no stop.
- **The studio's move previews:** 380 of 380 in one run, and 379 of 380 in another (see section 8).
- **Damaged packs.** An hour of randomly damaged packs on a build that checks every allocation (950 runs) found an overflow in
  a layer's scroll, which is now repaired. After the repair, 92 further runs (seeds 900 to 991) were clean.
- **Every move against 1.2.** Every command of every fighter (880) with the example pack equals release 1.2, sound included.
- **The fighters' sprite catalogue** over 743,034 ticks of play: no sprite missing.
- **The package** and its first start, in a fresh folder with a long non-Latin path.
- **Freed memory.** On a build that stops at any read of freed memory, random play with two pack sets (one of them the example
  pack) stopped in 0 of 4 runs with each set. Rebuilding every original move as a pack move gave no difference. Its control,
  the program before the late-freeing repair, is stopped at tick 515, as it must be.
- **Pack faults:** every case holds, and the format's words agree everywhere (with its control).

In all, 67 of the 68 release checks pass on the final build. The one that fails is the sprite-limit comparison (section 3).

The comparisons with the reference are not in this repository: they need the reference recordings (section 1).

## 3. The sprite limit in Classic

The console draws at most 32 sprites and 34 sprite pieces on one line and drops the rest. Classic applies this
(`sprite_limit = yes`).

- **Proven on one route.** On `menus_options`, the engine's limited pictures equal 52 of 52 pictures taken from an independent
  emulator, including the lines where pieces are dropped.
- **Not proven elsewhere.** Only the 34-pieces rule ever acts: after start-up the game never has more than 30 sprites on a line.
  The 32-sprites rule follows the documented hardware rule and is untested. On `story_win` (264 pictures with lines over the
  limit) the expected picture depends on a timing question. Does the console use the sprite list of the frame being shown, or the
  one written during it? The program follows one rule, and the comparison with the other rule fails on 162 pictures. Without
  independent pictures of that route, neither rule can be confirmed. On the final build, the free-running comparison with the
  limit on leaves 171 ticks of 3 routes unexplained for this reason.
- **What would settle it.** Pictures from an independent emulator of `story_win` around ticks 6,590-6,670 and of `team_battle`
  around ticks 10,720-10,755 and 11,895-11,925. The rule must also be checked against them with a control: the other rule, and a
  build that applies the limit one frame late, must both fail.

## 4. How good the checks are: planted faults and coverage

### Planted faults (mutation testing)

Small faults were planted in the recompiled game logic, one at a time, on lines the routes run (an operator changed, a constant
moved by one). Then the checks were run on each.

- **27 of 40 found (68%).** 12 were not found and 1 did not finish in time (counted as not found). The aim is 90%.
- **One** of the 12 was shown by reading the code to be *equivalent* (no input can tell it from the original). The others are
  not proven equivalent, so each is either a gap in the checks or an unproven equivalence.
- **Faults in the clock's costs go unseen.** A planted change to what a memory access costs in the original's cycles is not
  found by any route. The routes never make that access with the addresses and banks where the cost would differ.
- A third judge, a free run at the original's pace, was being added for the survivors (about 20 minutes per fault). That work
  stopped unfinished.

### Code coverage of the routes

Coverage was measured with gcov on the recompiled logic, over the recorded routes run one tick at a time:

| | All recompiled code | Code that can run at all |
|---|---|---|
| Lines | 55.8% | 72.5% |
| Branch arms | 40.2% | 52.9% |

The aim was 85% of lines and 70% of branch arms; it is **missed**. Reasons:

- about a quarter of the recompiled C cannot run (code the game never reaches);
- the automatic route search levelled off at about 14,400 of 27,815 blocks;
- several parts of the game were never recorded (section 5).

**Routes found but not recorded.** Three more routes were found by search and written as input plans: later story chapters
won, a two-player team battle to its end, and the game's ending. Their recording was **stopped before it finished and was never
judged**. The converter from a search result to a route cuts two of them at places whose cause is not yet known. Find that cause
first, then record, then check.

## 5. Parts of the game never compared with the reference

None of these has been compared tick by tick with the reference or judged by any other independent check. Some were played
through by other checks (the story to its last screen, for example) and the program did not stop.

- the story's end and the credits;
- story chapters from the second on;
- entering a correct password;
- the tournament;
- the sound test;
- the attract (demo) mode beyond 11,200 ticks;
- most fighters in battle;
- a second random start (see section 1).

## 6. Sound

### What the sound checks prove

- At `pace = original`: see section 2.
- At `pace = fast` (Enhanced): the sound differs from release 1.2 only in five registers of voices 0 and 1. Those registers
  are now heard one sample later, at the moment the sound chip itself reads them. This was a deliberate fidelity change. One
  listener compared one song and heard no difference; that is not a measurement.

### Open

- **Echo settings one sample late at `pace = fast`.** The chip reads the echo delay and the bit that stops echo writes a sample
  *earlier* than other registers. At `pace = original` the engine does this. At `pace = fast` these two take effect one sample
  (1/32,000 s) later than on the chip, as in release 1.2. It matters only when a song changes its echo delay or turns echo writes
  on or off, and then for one sample. Found by reading the code; never measured or listened to.
- **Not covered by the sound comparisons:**
  - packs' own voices at `pace = fast`;
  - packs' sounds and songs while the real game runs at `pace = original` (tested in the sound engine alone);
  - a state saved in one pace and loaded in the other with the real game (tested in the sound engine alone).
- **No real sound device was measured.** Output delay and device handling are tested with a simulated device.
- The `pace = fast` comparison does not see a write of a value the register already holds.
- The random-play tests with packs never play a pack instrument note high enough to need more than a 14-bit pitch step. Such
  notes are covered by a separate sound check, not by random play.
- In a pack, `"sounds": {"@5": {"file": ..., "volume": ...}}` ignores `"volume"`; `volume` is read only for named sounds.

## 7. Timing and performance

- At `pace = original`, a few single frames take up to 16.28 ms of work on an older quad-core desktop, against a frame budget of
  16.64 ms. Not analysed: is the cost the program's or the machine's?
- A few constants of the Classic clock are assumed, not measured: an upload case costing +6/+12 cycles, and an effect switched
  on in the middle of a picture. How often the routes meet them has not been counted.
- In memory banks that packs add, an access below address $2000 is charged the cartridge's 8-cycle cost while the value comes
  from the pack. This mismatch is harmless today because pack content counts as costing nothing. Read in the code, not tested.
- Reads from cartridge banks $40 and above follow the reference, which shows the upper half of a bank again in the lower half.
  This is **not proven** on the console.
- Over one hour at real pace with random input, 3 of 216,000 frames were late. This was **measured on 1.0**, on one older
  desktop, and not repeated on 1.3.

## 8. Packs, the studio and the engine

- **The engine-rules check fails (42 findings).** `tools/native_rules.py` checks that the engine's own systems name no hardware
  register and no cartridge address. Since the content layer was added it reports 42 findings, and it ships unchanged, with no
  exceptions added:
  - **Rule R3, a real coupling.** The content layer (`engine/content`) uses the game's addresses directly: it calls routines
    by address (for example `game_run(0x818500 ...)`), and it reads the story and fighter tables at fixed places. Whoever takes
    this up should move these addresses behind tables, so the content layer speaks to the game only through named entries.
  - **Rule R2, false positives.** Some rows of the built-in font's glyphs (for example `0x4200`) look to the scan like register
    numbers. They are pixel data. The scan, not the font, needs the fix.
- **The studio check failed on a loaded test machine, and passed in a later run.** `tools/studio_check.py proofs`
  drives the studio's pages in a real browser.
  - It was run on a clean checkout, on an older desktop under load. The first run failed one timing criterion, "the engine has
    an edit within two seconds" (median 300 ms, worst 9.3 s).
  - Two more runs failed at other steps: "an empty pack" after 12 s, and "a picture drawn by hand" after 14 s. Each step waits at
    most 15 s for its element.
  - The development copy, whose page code differs from this one only in two comments, failed the same way when run just before
    the third run ("an empty pack", after 18 s); earlier, it had passed 8 runs out of 8.
  - A later run on another clean checkout passed: 19 things, 71 clicks, an edit within two seconds (median 185 ms, worst
    462 ms), 47 s in all. The machine's load was not controlled in that run.
  - The failures therefore follow the machine's state at the time (its load, the browser), not this source. The check can
    pass; how often it fails under load is **not known**.
- **A flaky studio check: one move once did not start its battle.** `tools/studio_check.py moves` plays every original move
  in the studio's preview. On the final program it failed once: 379 of 380, because for original fighter 14's move `up.y` "the
  battle did not begin" within 1,500 game ticks. The next run passed 380 of 380. The limit counts game ticks, not seconds, so the
  machine's load alone does not explain it. **Cause open.** Next step: play that move many times, and record the game's state
  whenever the battle does not begin.
- **Precision limit of scaled pictures.** A scene's scale is exact to one part in 131,072 / scale; above 131,072 the step
  becomes 0 and the whole picture shows the pixel at its origin. Documented in [docs/CONTENT_FORMAT.md](docs/CONTENT_FORMAT.md),
  not repaired.
- **Pictures freed late.** A picture a pack stops using is freed three screen clears later; at most two have been needed. That
  figure comes from one random-play run, so more routes (story, team battles) would make it firmer. At the original's pace, no
  given-up picture was ever still in use after a clear in that run.
- **Untested combinations:**
  - a pack picture in both fighters' colours changing colour in the middle of a frame at `detail` above 1;
  - changing a select-screen face while it is shown, by pressing L/R in a cell with several new fighters.
- **A false warning.** A text that ends in ".png" gets a warning as if it were a missing picture.
- **The fighters' sprite catalogue.** Five story sprites were never seen in play, so the catalogue cannot show them, and one is
  filed under a wrong chapter.
- **Studio pages.** The versus screen cannot be started from the Fighter's sprites page. A pack with 124 fighter pictures at
  4x resolution costs one frame of about 175 ms when it first loads.
- **Move guide.** The placement tables in [docs/MAKING_MOVES.md](docs/MAKING_MOVES.md) were tried behind one fighter (Yusuke)
  only.
- **AI-agent page.** Stopping a running job was tried with one agent definition only. A definition lists the choices its
  command-line agent offered when the definition was written; a newer version of that agent may offer others.

## 9. Platform and devices

- **Windows only.** The logic runs on a Windows fiber, and the released program loads its compiled logic with its own loader for
  Windows object files. Linux and other systems need a portable thread of execution and loader (see
  [ROADMAP.md](ROADMAP.md)).
- **Not tested:**
  - a crash inside the released program's compiled logic (tried only with the development build);
  - plugging a gamepad in or out while the game runs, on real devices;
  - any real gamepad (only the input layer's own tests).
- Some developer tools read a child program's output in a way that could block if the program wrote a great deal to its error
  stream. Not seen to happen.

## 10. Differences of the reference from an independent emulator

> [!WARNING]
> **Not verified for this program.** These differences were found when the *reference* build was compared with Mesen 2,
> before the native engine existed. Classic mode matches the reference, so it **may** share them. Whether it does has not
> been checked for the native engine.

- **The sound CPU's phase.** At some points the game waits for the sound CPU, and how long it waits depends on that CPU's phase.
  A one-frame difference there sends a fixed-input recording down a different but equally valid path. The emulator against
  itself from another power-on phase splits at the same places. As a result, parts of four routes past such a split are not
  compared with the emulator: `duel_com_loss` past tick 8,872; `story_password_loss` past 14,020; `team_battle` past 7,516; and
  `story_win` past 6,443. On `story_win`, eleven emulator runs never took the reference's branch. That one is therefore counted
  as a real timing difference of the reference's sound clock, not as a test artefact.
- **Battle music tempo.** In the first story battle, the reference's battle music ran about 0.31% fast against the emulator
  (about 0.19 s per minute). Cause unknown.
- **Other sound differences.** In the attract mode, some frequency bands differ by 3 dB or more beyond what the emulator differs
  from itself; whether this is audible is not known. Only two stretches of sound were ever judged against the emulator.
- **Video memory written during display.** In some menu transitions the reference kept writes to video memory made while the
  screen was being drawn; the console drops them. Up to 0.7% of the screen differed for one or two frames per animation step,
  about half a second in all on `menus_options`. Game logic was not affected.
