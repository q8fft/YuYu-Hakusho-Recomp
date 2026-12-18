# Roadmap: remaining work and opportunities

> [!NOTE]
> **Nothing on this page is committed.** AthbiStudio has ended development. The items below are a map for anyone who
> wants to carry the project on. They are not promises, there are no dates, and nobody is working on them. Sizes are rough
> guesses (S, M, L, XL), not estimates.

The work was planned in ten phases, 0 to 9. Phases 0 to 2 were built and are in this release. Phases 3 to 9 were planned and
never started.

## Done: phases 0 to 2

- **Phase 0, the tools of proof.** The comparison of each single step with the reference; the free-running comparison at the
  original's pace, with its pictures; sound base lines and comparators; every check given a control that must fail.
- **Phase 1, safety and honesty.**
  - Damaged or unusual pack files are refused with a message, or played with a warning, instead of stopping the program.
  - Saved states are one checked container.
  - Silent drops became messages.
  - A newer release no longer overwrites your settings or packs.
  - Fault reports.
- **Phase 2, the three modes.**
  - The options registry.
  - Classic with the original's clock and slowdown, the sprite limit as an option, and sound at the chip's own times.
  - Enhanced as the default, and Custom.
  - Buttons and gamepads for two players, window, pixel shape, volume and sound device.

## First: finish what was left open

These come before anything new, because everything after them changes the picture, the sound or the game's state, and needs
good checks first. Each is described in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

- **Prove the sprite limit** on the routes where it acts, against an independent emulator, with its controls (section 3). (S)
- **Raise the planted-fault score** from 27/40 to the aim of 90%. Add a check that sees faults in the clock's costs, and prove or
  refute equivalence for each survivor (section 4). (M)
- **Record the three found routes** (later chapters, two-player team battle, the ending) after repairing the converter, then
  judge them, then measure coverage again (section 4). (M)
- **Reach the unrecorded parts** (section 5), above all the tournament and a second random start. (M-L)
- **Measure the sound on a real device** and decide the echo-timing question at `pace = fast` (section 6). (S)

## Phase 3: a foundation for modern drawing (L)

- A draw list recorded with each object's identity and full position, so later phases can move, widen or smooth what is drawn.
- Drawing on several processor cores; arrays that grow; reading the pads as late as possible.
- A picture store that frees what is no longer used, decoding in the background, fast lookup tables.
- Done when Classic stays byte for byte the same, and a battle with high-resolution fighters starts without a stall.

## Phase 4: enhanced presentation (L-XL)

- **Widescreen**, in this order: the move scenes, then the arena, then the story, then the menus. Each scene needs a rule of what
  lies beyond the original 256 pixels, reviewed by eye.
- Frame pacing and variable refresh rate, then smooth motion above 60 pictures a second.
- High-resolution stages, and picture filters.

## Phase 5: scenes, the format and the studio (L)

- Packs with declared capabilities, versions and merging.
- Scenes with two versions (a simple one that plays on older releases and an enhanced one): camera, layers, particles,
  branching, sharp text.
- A live link between the studio and a running game, a pack checker, translation of a pack's texts, campaigns.
- Done when a whole enhanced move can be made in the studio alone.

## Phase 6: modern sound (M-L)

Independent of phases 3 to 5:

- separate tracks and streaming;
- FLAC;
- dialogue;
- layered music;
- stereo instruments.

## Phase 7: player features (L)

Builds on phase 1:

- replays, rewind and autosave;
- a training mode;
- a settings page inside the game;
- a filter against flashing.

## Phase 8: network play and a balance lab (L-XL)

- First step: one replay played on two computers with different processors gives the same game.
- Then a duel started by a text invitation, without a server of the project's own.
- Then watching others' games.

## Phase 9: the long range (XL)

- **Linux and Steam Deck.** The logic's thread (a Windows fiber today) and the loader of the compiled logic need portable
  versions.
- Readable names in the recompiled logic, and a cleaner generator.
- Scripting (for example Lua) for packs.
- A full GPU renderer, if measurements show it is needed.
- A browser version.

## Other ideas noted during development

None of these was planned in detail:

- A second independent emulator as a further reference, and regular comparison with the first.
- An editor for the game's songs in their own format, a tracker, and MIDI import with the game's instruments.
- The whole battle loop as engine code, independent of the recompiled logic.
- The original story scenes retold by the engine, pixel for pixel.
- A deeper look at unused content and debug modes; a password generator for new stories.
- Leagues and tournaments beyond the story, new game modes, more than two players.
- Computer-play profiles per difficulty.
- High-resolution art packs and streamed music packs.
