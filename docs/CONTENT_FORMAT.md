# Content packs: the format

A pack is a folder under `packs/` with a `pack.json` and the files it names (PNG, WAV). The game loads every pack when it
starts; the studio (`yyh --studio`) writes them for you. Nothing in a pack replaces a byte of the game: entries are new
fighters, moves, battles and so on beside the original ones, or changes to an original one that hold as long as the pack is
loaded. Nothing of the game belongs in a pack: name the original instead (`"@0/down.b"`, `"@13"`).

## The basics

```json
{ "yyh_pack": 2, "id": "my_pack", "name": {"en": "My pack", "ar": "حزمتي"}, "requires": [], "order": 0,
  "fighters": {}, "moves": {}, "scenes": {}, "stages": {}, "battles": {}, "chapters": {}, "songs": {}, "sounds": {}, "rules": {}, "fonts": [] }
```

- JSON with comments allowed. `yyh_pack` is the version of the format: 2. The studio converts older packs; the game refuses a
  version it does not know and says so.
- A name twice in one object is an error, as in 1.2: that pack is not loaded and the message names the line. A `pack.json` that is there but
  cannot be read (another program holds it open) is named so, and each pack that requires it says that it was refused.
- What a pack names is looked at when it is loaded, and the answer to `load` (what the studio shows) names each with its pack and line: a picture
  that is not there, not a PNG, damaged (a part's sum is another one, or it is cut off) or named as a device of Windows (`CON.png`,
  `aux.png`, `lpt1.png`) is a warning (the battle says it again when it starts, as before); so is a sound with an unusual number of samples a
  second (below 1,000 or above 768,000; it is played as it says), a scene of `length` below 1 (it is one tick) and an actor's key whose tick
  comes before the one above it (keys are played in the order they are written). So is a WAV that says it has more samples than its file
  holds, as a recording still being written or a stream leaves it: the samples there are are played, as in 1.2.
- Ids: letters, digits, `_`, `-`. `"spirit"` is an entry of the same pack, `"other:spirit"` of another one, `"@N"` the
  original with that number. A key `"@N"` or `"other:id"` changes that entry for everybody.
- `"base"` names the entry a new one comes from. Every value it does not give is the base's; a chain ends at an original.
- A number may be relative to the base: `12` is 12, `"+5"`, `"-5"`, `"x1.5"`, `"+10%"`, `"=12"`.
- A chain of bases, and one of packs that require each other, has any length; a circle is an error that names where it is.
- Packs are put on top of each other by `requires`, then `order`, then id. Two that set the same value: the last counts,
  and a warning names both. `packs/packs.json`: `{"off": ["id"], "order": ["first", "second"]}`.
- A word the format does not know does nothing, and a warning names it with its file, its line and the nearest word there is. It is never an
  error: the pack loads as it always did. All words stand in one table, `engine/content/words.def`; `{"cmd": "words"}` of `yyh --serve` prints it.
- A value the game keeps in one byte (0-255: a move's `cost power damage stun class effect`, `stats`, `com`) is cut to that, with a warning that names it; a rule
  that takes a move's value past it is named the first time.
- `author` and `license` of a pack are for people who read it.
- Names shown in the game are one text or one per language (`{"en": ..., "ar": ...}`).

## Saved states

A saved state knows the packs it was made with, and everything of them by name. It goes on wherever what was on in it is still there and still the same: other
packs beside them, another order, an edit of something that was not on change nothing. Without the pack, or when the fighter, the move, the scene, the
chapter's step or the song that was on is gone or another one, it is refused, the message says which, and the game goes on as it was. States of version 1.2
are taken as long as the packs have the same entries; they do not hold what the packs had just drawn, so the first picture after one lacks it.

## Pictures

| Written | Is |
|---|---|
| `"self/stance/F"` | picture F (0-9) of a fighter standing; `self`, `target` or `@N` |
| `"self/MOVE/O/F"` | picture F of object O in an original move's scene (`"self/down.b/2/0"`) |
| `"self/#BBAAAA"` | any sprite of his body or his moves, by its address in the cartridge (`"self/#879A73"`), as the sprites page shows it |
| `"stage/N"` | an original stage (256 x 512) |
| `"file.png"` or `{"file": "file.png"}` | a PNG of the pack; clear pixels are clear |
| `{"file": ..., "rect": [x, y, w, h]}` | a part of it |
| `{"file": ..., "colors": "fighter"}` | a PNG with numbered colours whose colours 1-15 are the fighter's own |
| `{"file": ..., "size": [w, h]}` | a PNG with any number of pixels that stands w x h of the game's pixels large (below) |
| `{"ref": "self/down.b/2/0", "paint": "over.png", "paint_x": 0, "paint_y": 0}` | an original picture with pixels painted over it: colours 1-15 the fighter's, 16 clears |

`"origin": [x, y]` is the point that stands at the given position (default: the middle of a file; the original's own point
of an original picture). Pictures that use a fighter's colours follow him: his second colours, darkening, a transformation.

**Any resolution.** Without `size` one pixel of the file is one pixel of the game. With it the file may have any number of pixels
and colours, and half clear ones; nothing but memory limits it (a picture that needs more than is free is left out, and the message says how much it needs):

```json
"art": {"stance/0": {"file": "stand_4x.png", "size": [48, 88], "origin": [24, 80], "second": "stand_4x_blue.png"}}
```

| Key | Is |
|---|---|
| `size` | `[w, h]` in the game's pixels, parts of one too. The scale comes from it and the file, also an uneven one: a file of another resolution in its place changes nothing else |
| `origin` | with `size`: in the game's pixels too, whatever the file's are |
| `smooth` | `true`: what lies between two pixels of the file is a mixture of them; `false`: each pixel is a square. Not said: `true` for true colours finer than the game's, else `false` |
| `second` | a picture for the second player's colours, where they should be drawn and not worked out. What it does not say of `size`, `origin` and `smooth` is as in the first one |
| `"colors": "own"` | its colours never move with the fighter's |

- It works for `art`, `stance`, the actors of scenes, `portrait` and `plate`. In `art` and `stance` such a picture is an entry of the game's own sprite
  list, with the order, depth, turn, windows, blending and brightness of the sprite it stands in for; soft edges mix with what is behind them.
- True colours follow the fighter: each pixel belongs to the nearest of his 15 colours and keeps its distance from it when the game
  changes that one (second player, flashes, fades). Two of the 15 that are alike cannot be told apart. A sprite that the game draws in colours of
  an effect's own follows those instead: draw it in them. In a scene's actors only the second colours are followed, and only with `size`.
- A `portrait` or `plate` larger than its place (32 x 32, 64 x 16), or with a `size`, covers the place: all of it when the shapes are alike, else its middle.
- The frame stays 256 x 224 until something finer is in view; then it is K times that, the game's own pixels repeated. K is as fine as
  the drawings are, up to what the window can show; `detail = 4` in `yyh.cfg` (or `--detail 4`) says it, `detail = auto` is the default.

Three keys of `pack.json` are the studio's notes about files, the engine does not use them: `pictures`
(`{"a.png": {"colors": "fighter", "origin": [x, y], "for": "@0", "made": {...}}}`; `made`: the optional helper drew it) and `art_from` (`{"a.png": "@0/stance/0"}`: what it was copied from) and `sequences` (named runs of pictures, put into scenes by the art page).

## fighters

```json
"dark_yusuke": {
  "base": "@0", "name": "Dark Yusuke", "cell": "@0",
  "palette": {"swap": "brg", "3": "#F0E0C0", "second": {"swap": "gbr"}},
  "stats": {"damage_taken": "+4"}, "com": {"weight.down.3": "+40"}, "ai": [], "rules": [],
  "moves": {"down.r": "spirit_drain", "forward.a": [{"use": "weak", "if": {"hp_above": 50}}, {"use": "strong"}]},
  "stance": {"0": "stand.png", "every": 8}, "art": {"forward.a/0/1": "fist.png"},
  "portrait": "face.png", "plate": "name.png", "voice": {"3": "shout.wav"}
}
```

- A new fighter stands on the select screens, a duel's and a team's, in the cell named by `cell` (default: that of his base); L and R change the fighter of
  a cell, the game's own way. He has his own number, values and memory: up to 16,352 of them, which is as far as the
  game's numbers go; those past it are left out, with an error at the first one.
- `palette`: `swap` gives each channel a new source; `"1"`-`"15"` single colours; `second` the same for the second colours.
- `stats` (0-255): `damage_taken`, `charge_time`, `fixed_power`, `alt_power`, `stagger`, `knockdown`, `getup`.
- `moves`: `DIRECTION.BUTTON`, directions `forward back up down down2`, buttons `a b x y l r` (`l` and `r` are free: the
  game has no commands there). A value is a move, or a list of `{"use", "if", "weight"}`: the first whose `if` holds, or a draw
  by weight. `""` takes a command away. `back` commands answer an attack.
- `stance`: his own standing pictures, one or several per pose (`every` ticks each). `art` replaces single pictures of his original
  moves (`"MOVE/O/F"`, `"stance/F"`). They stand in the game's own sprite list: its animation, colours and order hold.
  `"#BBAAAA"` names a sprite by its address: every one he has, also those no move of his own shows (hit, guarding, winning, in the
  story). Keys that name the same sprite are one sprite: a drawing for it stands wherever the game shows it.
- `art_in`: the same, but only while something plays: `"art_in": {"down.b": {"#87998D": "fist.png"}, "hurt": {...}}`. What plays:
  `stance`; a command of his (`down.b`, also `down.l`: with every scene of it, and whatever move he has there); `hurt`, anybody's
  command against him; `hurt:@4/down.b`, that one; `outcome`, what comes after a command (he wins, loses, guards, falls); `screen`,
  the versus screen and the story. The most exact one wins: `hurt:@4/down.b`, `hurt`, then `art`, then the game's own. Both work for
  the original fighters (`"@0"`) and for new ones, on both sides. In the story the originals appear, so only theirs count there.
- `portrait`, `plate`: pictures for the places the select and versus screens have.
- `voice`: his 16 own sounds by number.
- `com`: the values (0-255) of the game's own computer player, by name; one that has several is a list, or `"NAME.N"` for one of them:
  `direction` (3), `adapt` (18), `wait`, `pool`, `down_retry`, `weight.forward weight.down weight.up weight.back_vs_strike weight.back` (4 each),
  `target.forward`, `target.up` (4), `target.down`, `commit_a` (6), `target.back`, `commit_b` (7), `press`, `meter`, `charge` (2), `charge2` (2),
  `bias_other` (3), `bias_down` (3), `counter_low` (2), `counter` (2), `charge_try`, `tactic` (4), `low_hp`, `low_hp_move` (2), `choose3` (2),
  `target.forward2`, `choose5` (2), `charge5`, `choose2` (2), `choose1` (6), `down_count`, `choose1b` (2), `charge1`, `plan_start`, `spend_delay`. `ai`: rules on top, see below.

## moves

```json
"spirit_drain": {
  "base": "@0/down.b", "name": "Spirit Drain",
  "cost": 3, "power": "+10", "damage": "+24", "stun": "-8", "class": 2, "effect": 6,
  "hits": {"count": 5, "every": 7}, "rules": [],
  "scene": "drain", "scene_arrive": null, "scene_hit": null, "scene_miss": null
}
```

A move is an entity of its own: how it is done and what it answers comes from its base and `class`/`effect`; its price, strength,
damage, stun, number of hits, rules, pictures, sound and timing are its own. Without `scene` it plays its base's scene. `scene`
is the strike; `scene_arrive` (the blow on its way), `scene_hit` and `scene_miss` follow it where the game shows them. Each is a scene's name, a scene
written in place, or one of the game's: `"@0/down.x"` the strike of that move, `"@0/down.x/arrive"` what follows it (`arrive`, `hit`, `miss`), with
a number the one it goes over into (`arrive2`). With an own `scene` and no `scene_arrive` the last picture of the strike stands still until
the other one is hit: every attack of the game has an arrival, so give it one. `hits` deals the damage in parts. `"@N/MOVE"` as a key changes an original move.

## scenes

A scene of a move on its own clock (60 ticks a second). The user stands on the right and faces left; for the other side
the game turns everything around (a place x becomes 256 - x). How the game builds its scenes, and a new one that looks like them, step by
step: `docs/MAKING_MOVES.md`.

```json
"drain": {
  "length": 96, "background": "@0/down.b",
  "message": {"t": 14, "ticks": 80, "text": "Dark Yusuke: Spirit Drain!"},
  "images": {"ready": "self/up.a/7/0", "spark": {"file": "spark.png", "origin": [16, 16]}},
  "actors": [{"who": "self", "blend": "mix", "keys": [
    {"t": 0, "frame": "ready", "x": 250, "y": 112, "ease": "out"},
    {"t": 14, "frame": ["a", "b"], "every": 6, "times": 2, "x": 168, "scale": 1.2, "rotate": 10, "alpha": 1, "flip": "h", "tint": "#A040FF", "tint_by": 0.5},
    {"t": 90, "hide": true}]}],
  "events": [{"t": 14, "sound": "drain.wav"}, {"t": 50, "flash": "#FFFFFF", "ticks": 10}, {"t": 50, "shake": 3, "ticks": 14},
             {"t": 0, "to": 40, "scroll": 1, "x": 0.5, "y": 0}]
}
```

- `length` (1-65,535 ticks, 18 minutes: the game counts no further; more is an error and cut to that): when it ends and the hit lands; it stays on the screen about 35 to 45 ticks longer, while the next one is made ready: let the keys go on
  until then. `background`: the place and colours of that original scene, `"@N/MOVE"` or `"@N/MOVE/PART"`.
- `effects`: what of the background's own play goes on. `"all"`, or a list of `"layers"` (its light, rays, fire, speed lines, scrolling), `"sprites"`
  (its sprites that are nobody's body: sparks, balls) and `"sounds"`. Left out, the background stands still and silent. With `effects` the actors are sprites of the
  scene itself, among its layers, and follow what it does to their colours. The two bodies of the original never appear.
- `then`: the scene it goes over into: a name, a scene, or one of the game's (`"@5/down.x/arrive2"`); at most eight. Without it the scene ends as the
  game ends one, whatever its background goes over into.
- An actor is one figure; `who` (`self` or `target`) says whose colours and place it has. `blend`: `mix add subtract multiply`. Values of a key hold
  until a later key changes them; between two keys they move as `ease` says: `linear hold in out inout`. `scale` is a number or `[x, y]`. Places are held in 1/256 of a pixel and the step through a picture in 1/65,536 of its pixel for each pixel of the screen: a place beyond
  8,388,607 pixels counts as there, and a scale above 131,072 makes that step 0, so the whole picture shows the pixel at its origin (a known limit of the format; below
  that a scale is exact to one part in 131,072 / scale). A scale nearer 0 than 0.004 is 0.004, as in 1.2. Any step and place is worked out without
  going round, so a picture made far thinner than a pixel by its `size`, or one far beyond the screen, draws what its numbers say.
  A run of pictures (`"frame": [...]`, `every`, `times`) may go on for any number of `times`.
  `tremble` (n or `[x, y]`): so far off in every other tick. `level` 0-3: its depth among the layers (2 as a rule, 3 in front of nearly all). `row` 0-7: the
  row of the scene's colours it wears; left out, the one's own. `front: 1` on the actor: before the background's own sprites. A later actor stands before an earlier one.
  Pictures and movement are two tracks: a key with only `frame` changes the picture while the movement goes on, and a later key with a `frame` ends a run.
- Events: `sound` (a WAV, `"@N"` an original effect, `"voice/N"` one of the 16 voices of the one whose move it is, or `{"file", "volume"}`), `flash`, `shake`, `scroll` (a background layer, 0 or 1, by x, y a tick).
- `message`: in the strip where the game writes its own; a text, a number of one of the game's, or a list of `{"t", "ticks", "text"}` (or `"message": N`
  for one of the game's) of any length, each for any number of ticks. Number 0 empties the strip. A text that nothing follows is
  taken away at the latest 16 ticks after `length`.

## rules

`{"on": TRIGGER, "if": {...}, "do": {...} or [...]}` in the `rules` of a fighter, a move or a battle, or of an entry of `rules`
(`{"battle": "id", "rules": [...]}`, without `battle`: every battle). New states, resources and kinds of behaviour need no code.

- Several flashes, shakes, split hits and changes that last may be on at once, as many as there are; counters (`var`) have names of any length, any number
  of them, and start at 0 in every battle.
- Triggers: `enter` (he enters the battle), `exchange` (both are free again), `use` (a move begins), `hit` (damage lands; the one who dealt
  it), `hurt` (the one who took it), `win`, `down` (his health is gone).
- Conditions (all must hold): `hp_below hp_above target_hp_below target_hp_above` (percent), `power_above power_below spirit_above
  spirit_below` (0-20), `charge_above` (percent), `exchange_above`, `every` (N exchanges), `chance` (percent), `computer`, `side` (1, 2), `fighter`,
  `target_fighter`, `move`, `target_move`, `attacked`, `stage`, `battle`, `var` (`{"rage": 1}` at least; `{"rage": [1, 3]}` between), `not`, `any`, `all`.
- Actions (`"who": "target"` for the other one): `heal`, `hurt` (percent of full health), `drain` (percent of this hit), `power`, `spirit` (added, or `"=5"`), `dealt`,
  `taken` (`"x1.25"`), `stat` + `by`, `value` (`cost power damage stun`) + `by`, each with `exchanges` or `seconds` if it ends, `var` (`{"rage": "+1"}`),
  `transform` (a fighter), `sound`, `flash` and `shake` with `ticks`. A hit or a `hurt` takes 133 % of full health at most, however strong.

## ai

`[{"if": {...}, "use": "down.b", "weight": 2, "act": 70, "charge": 60}]` of a fighter or a battle: what the computer does when it is about to
press. The first rule that holds counts (with `weight`: a draw); `use` is a command, `"original"` or `"none"`; `act` (percent a
second) lets it press where the game would wait; `charge` is how full the gauge must be. The game's own player does the rest.

## stages, battles, chapters

```json
"stages": {"city": {"base": "@1", "view": "city.png", "ground": "street.png", "sky": "sky.png", "random": true}},
"battles": {"rooftop": {"name": "Rooftop", "menu": true, "fighter": "select", "opponent": "dark_yusuke", "players": 1, "stage": "city", "song": "theme",
  "hp": {"opponent": 120}, "power": {"fighter": 10}, "spirit": {}, "com": {}, "ai": [], "rules": []}},
"chapters": {"story": {"name": "Two Yusukes", "fighter": "@0", "steps": [
  {"say": ["First page.", {"text": "Second\npage", "ticks": 120, "speed": 3, "before": 30, "sound": "@5", "song": "theme"}], "scene": 1, "song": "@2"},
  {"label": "first", "battle": "rooftop", "win": "next", "lose": "again"},
  {"original": 4}, {"goto": "first"}, {"end": true}]}}
```

- A stage comes from an original one; `view` is what stands behind the fighters (any size), `ground` and `sky` the parts a
  fall or a jump shows; `image` the whole layer (256 x 512). `random`: it also comes up in free battles.
- New battles and chapters stand behind a button of their own in the game's top menu (`"menu": false`: only where a step names
  them). `fighter: "select"` opens the game's select screen. `stage` 0-2 or a stage; `song` a song or `"@N"`.
  `mode`: the number of the game's own kind of battle; left out 4, as in its story.
- A chapter's steps: `say` (text in the game's window over the picture of the story scene `scene`, 0-47), `original` (that scene as it is),
  `battle`, `label`, `goto`, `end`. `win`/`lose`: a label, `"next"`, `"again"` or `"end"` (left out: a win goes on, a loss ends the chapter).
- Changes to the original story: `"chapters": {"@N": {"say": [...]}}` and `"battles": {"@N": {...}}`, N the chapter (0-47).
- Text breaks into lines of 224 pixels, four to a window. Latin, Arabic and figures are there; `fonts` adds letters:
  `[{"file": "font.png", "cell": [8, 16], "chars": "абв", "up": 0, "fixed": false}]`. The game's own letters have the codes U+E010 to U+E4FF (the studio
  shows them as letters).

## songs and sounds

```json
"songs": {"theme": {"name": "Theme", "order": ["a", "b", ["loop", 0, 0]], "from": "@3",
  "instruments": {"lead": {"sound": "lead.wav", "key": 35, "loop": 0, "adsr": [13, 4, 5, 10], "tune": 1.0}},
  "patterns": {"a": [[["instr", "lead"], ["vol", 190], [48, 40, 13, 6], [48, -1]], "@3/0/1"]}}, "recorded": {"file": "theme.wav", "loop": [2.5, 60], "volume": 1}},
"sounds": {"@5": {"file": "blow.wav"}}
```

- Notes: `[ticks, key, loudness 0-15, length 0-7]`, 48 ticks a beat; key 0-71 (0 is C1), -1 a rest, -2 goes on, 100-121 a drum. Commands by
  name: `instr vol volfade pan panfade tempo tempofade mvol mvolfade vib viboff trem tremoff trans gtrans tune slide penvto penvfrom penvoff echo
  echooff echoset echofade percbase keyoff`. A track may be `"@SONG/PATTERN/TRACK"` of the game. Up to 32 tracks, 64 instruments of its own, 64,000 bytes.
- `order`: pattern names, `["loop", entry, times]` (0: for ever), `["end"]`. `from`: whose instruments 0-63 it has.
- `beats` (beats a bar) and `edited_from` (the game's tracks an edited one comes from) are notes of the studio; the engine does not use them.
- A recording has any length and one loop. `"@N"` as a key changes a song or an effect of the game wherever it is heard.
- A WAV in place of an effect or a voice of the game obeys the game: its stop ends it, its fade fades it, the next one there replaces it. `"loop": true`, the second it
  goes back to, or `[from, to]` makes such a one go round until then: `"sounds": {"@5": {"file": "wind.wav", "loop": [0.5, 2]}}`, `"voice": {"3": {"file": "hum.wav", "loop": true}}`.
  A sound played by a scene, a rule or the story is heard once.

## The engine for tools

`yyh --serve` reads one JSON command per line and answers with one line; `yyh --studio` takes the same at `POST /api`. They are
listed at the top of `engine/app/yyh_serve.c` and `engine/app/yyh_studio.c`. A studio page of your own: `studio/extensions/README.md`.

### The sprites of a fighter

`{"cmd": "sprites", "who": N, "out": PREFIX}` writes every sprite of his body and of his moves' effects as `PREFIX_BBAAAA.png` and answers
with two lists (2-4 seconds the first time, then at once). N is twice the number in `@N`, and what `list` says for a new fighter.

- `sprites`: `id` (`"#88C1FC"`), `keys` (all names a pack can write for it; `key`: the first one), `file`, `w h ox oy` (its size and
  anchor in the game's pixels, always the original's), `body` (0: in his colours, -1: in others), `part` (`body` or `effect`), `colors`
  and `clear` (colours used, clear pixels), `uses` (the groups that show it: more than one means shared), `art` (what the packs put there:
  `{"": "pack:id", "down.b": "pack:id"}`).
- `groups`: `id` as in `art_in`, `kind`, `ids`. A command also has `move` (whose original move plays, `"@2/down.b"`), `entry` and `name`
  of a pack's move, `own` (the scene written in the pack), `length`, `lead` (ticks until it counts; its first picture opens a few ticks before) and
  `ticks`: for every tick `[[id, x, y, turned], ...]`, the front one first, `turned` 1 left-right, 2 upside down, 3 both; `parts` has the same for what follows
  (`air`, `scene_arrive`, `arrive_air`, `scene_hit`, `scene_miss`, `answered`). `hurt` has `of`: the ids by each command, and `after`.
  The `frames` of `stance` are ten poses, not an animation: the game picks one by what he does, and moves it up and down by one pixel.
  A sprite no group shows would stand in `other`; today there is none.

`{"cmd": "sprite", "who": N, "id": ID, "group": G, "out": FILE}` writes what stands there now, as the pack's file has it: `w h ox oy` of the
file, `size` and `origin` in the game's pixels.

To see a sprite in the running game:

1. `{"cmd": "where", "who": N, "id": ID, "group": G}` → `attacker`, `target`, `move` and `by` (who presses it: `attacker` or `target`), `scene`,
   `rec` (0 or 1: which of the two he is), `tick`. For `stance`: `pose`. For `screen`: `part` `versus`, or `story` with the chapter: a pack's
   chapter with the step `{"original": N}` plays that one. `shown` 0: a scene there has it among its pictures, but was not seen to
   show it: it may never come.
2. A battle of the two, then `{"cmd": "show", "scene": SCENE}`: the next command plays this scene in place of its own, so nothing has to be won
   or lost for it. `art_in` holds for it as for the group `where` was asked about. Play the move as it is first: a `scene_arrive` brought
   up alone lacks the places the scene before it left. `{"cmd": "show", "pose": [F, -1]}`: the first one stands in pose F until the next
   `show`.
3. The press, then `{"cmd": "run", "ticks": 2600, "stop": {"sprite": ID, "rec": REC, "view": 1}}`: it stands there when `ticks` in the answer is
   smaller. `view`: only when a quarter of it is within the picture. Leave `rec` out for effects.

`{"cmd": "where"}` alone lists what stands there now; `run` with `"seen": 1` lists everything seen on the way. During development a check played the game
and looked whether every sprite seen is in the list of its fighter.
