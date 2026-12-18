# Making a new move the way the game makes its own

Read before writing or changing a move's scenes. The figures were measured on all 300 moves of the 20 fighters (663 scenes, each tick
of them) with `tools/move_lab.py`; the checker holds a new move against them. The keys of a scene are in `docs/CONTENT_FORMAT.md`.

## How the game tells a move

A move is a chain of shots, like a film. Each has its own background, and the cut between two is hard. What follows what:

1. **The arena.** Both stand there, the command is accepted (about 47 ticks, the engine does it).
2. **The strike** (`scene`): the one who strikes, alone and near. He gathers his strength or draws his fist back. He comes in quickly from the
   side or from below (7 to 23 ticks), then holds.
3. **The blow on its way** (`scene_arrive`): he lets it go. In long moves it goes over (`then`) into a shot of the projectile alone.
4. **The other one is hit**: alone in the picture, his life goes down. The game does this by itself (about 118 ticks). Leave `scene_hit` and
   `scene_miss` out unless that is what is to be different.

| Yusuke's | shots of his own | together |
|---|---|---|
| forward.a (a blow) | fist drawn back 55 ticks; the fists 68 | 123 |
| down.a | crouched, light in his hands 185; blows one after the other 159 | 344 |
| down.b | fist drawn back, a spark behind 126; the fist comes forward 99 | 225 |
| down.x (spirit gun) | finger and light 165; the light grows 128; the ball flies 141 | 434 |
| down.y | crouched, his aura grows 171; light 84; the fist 124; many balls fly 141 | 520 |

## The rules

- **One fighter in a picture.** The two are never together in a shot.
- **Nothing is enlarged, shrunk or turned by an angle.** A near picture is drawn near. `flip` is allowed.
- **A near body is put together from parts at fixed places.** Some pictures stand alone (Yusuke's drawn-back fist #87998D, his crouch
  #838E9E). Others belong together: a torso, and a fist or a hand at a known distance. A fist without its torso, or a few pixels off, looks broken
  at once. `move_lab.py parts` gives the pairs and distances.
- **The small poses of the arena** (`stance/N`) do not stand beside near pictures.
- **One picture is held**, not a run of different poses. After the entrance the body stays, drifts slowly (up to about half a
  pixel a tick) or trembles by one pixel every other tick. What flickers is the fist: 2 ticks the small one, 5 the big one, low and high in turn.
- **The background lives**: speed lines, rays, flames, flashes, colours that pulse. The whole picture is hardly ever the same for more than 28 ticks
  (12 in a blow). A still background is the clearest sign of a move that is not the game's.
- **Every attack has an arrival.** Without `scene_arrive` the last picture freezes.
- **Length of one's own shots** (`length` + 45 each): blows 115-140, down 190-655 (half of them 276-541), up 190-550, answers 55-85. Two or three
  shots are enough.
- **Text**: none or one in a shot, seldom two, mostly from tick 5 to 30 on, for 30 to 100 ticks, "Name: words". First he calls out, in the next shot he names the
  move. The packs' letters have no Japanese brackets.
- **The picture he gathers his strength with is gone once he lets go**: after the cut it is seen for a few ticks at most.

## The steps

`E` is the program, `PACKS` the folder that holds the pack's folder. Work on a copy of your pack.

1. **Look at the fighter.** `python tools/move_lab.py parts @0 --exe E` -> his pictures, what each stands with and where, and a sheet. Then
   `move_lab.py film @0/down.x` for two or three of his moves that are nearest to what is wanted. Look at the sheets, do not guess from names.
2. **Choose the places** from the table below, or `move_lab.py places @0 @5 @9` -> every shot of the special moves in three pictures, each under the name that
   `background` and `then` take. Any fighter's place can be borrowed.
3. **Write the story in two or three shots** before any number: what he does, what is let go, what flies.
4. **Take the body from the game.** `move_lab.py score @0/down.x` writes an original's scenes as a pack writes them. Copy the pictures, their distances
   and the entrance (the first 10 to 30 ticks) from there, and put them before the new background with
   `"effects": ["layers", "sounds"]`.
5. **Let a flight be the game's own**: `"then": "@5/down.x/arrive2"`.
6. **Film it and look at every picture**: `move_lab.py film pack:move --packs PACKS --exe E`.
7. **Check it**: `move_lab.py check pack:move --packs PACKS --exe E`. FAIL: a rule is broken. "Look": the game does this rarely; have a
   reason. The check does not see whether it is beautiful or whether the story is clear: step 6 does.
8. Then the values (`cost`, `damage`, `hits`), and play it from both sides.

## What goes wrong, and why

| What is seen | Why | What to do |
|---|---|---|
| a picture freezes after the blow | no `scene_arrive` | write one |
| the body jumps away or stands still at the end of a shot | keys end at `length` | let them go on 50 to 70 ticks past it |
| fists float, a body without arms | a part alone or at a wrong distance | `parts`, and copy the pair |
| the background stands still | `effects` left out | `"effects": ["layers", "sounds"]` |
| somebody else's spark or ball in the picture | `"effects": "all"` on a borrowed place | leave `"sprites"` out |
| a borrowed place is shifted or has wrong colours | it goes on from the shot before it (`@0/down.x/arrive`, `@8/down.x/arrive`) | take a strike's place (`"@N/MOVE"`), or film the arrival first |
| boxes in the text | letters the packs do not have | plain letters |
| one tick of mixed picture at a cut | the game's own way of cutting; its moves have it too | nothing |

## Places by what they show

Each was tried behind another fighter than its own (Yusuke's drawn-back fist, `"effects": ["layers", "sounds"]`, 2026-12-17) and looked at. Sheets of all shots of all 20:
`build/moves/places/places_N.png`, of these trials `borrowed_0.png` (made by `move_lab.py places` on your computer; never shared, they show the game's pictures).

| As `background` | |
|---|---|
| speed lines, level | `@0/down.b`, `@0/down.b/arrive`; they come up over the stadium: `@14/up.b` |
| speed lines, slanting | `@3/down.y/arrive2`, `@3/down.a` (then the floor) |
| speed lines, upright | `@14/up.b/arrive`; they turn red: `@7/down.x/arrive2` |
| rays from the middle | green `@3/down.y/arrive`, `@3/down.a/arrive2`; violet `@10/down.a`, `@9/down.a/arrive3`; olive `@11/down.b/arrive2`; black and white `@14/down.a/arrive2`; pink `@4/up.y/arrive`; over the stadium `@10/down.y`, `@11/down.a/arrive2`; blue with a growing light `@8/down.x/arrive3` |
| an aura that grows | on blue `@0/down.y`; on the floor `@0/down.a`; orange `@6/down.b/strike2`, `@6/down.x`, `@11/down.a`; with red `@7/up.y/arrive`; with falling lines `@1/up.y/arrive`; blue `@9/down.b`; violet `@2/up.y/arrive`; yellow on violet `@0/up.b/arrive` |
| beams of light | blue `@0/down.x`, `@4/down.a`, `@14/down.y/arrive`; white `@7/down.a`; red `@2/down.b` |
| lightning, storm, water, snow | `@5/down.x`, `@5/down.b`; `@8/up.b`; `@5/down.y/arrive`; `@9/up.y/arrive`, `@9/down.x/arrive` |
| petals | on black `@2/down.x/arrive`; on pink, before the body `@2/up.b/arrive2` |
| the stadium turning red | `@8/down.y` |

| As `then`: what flies | |
|---|---|
| one ball | white `@0/down.x/arrive2`, pink `@8/down.x/arrive4`, blue-white over the floor `@4/down.b/arrive2`, ice `@9/down.b/arrive3`, lightning `@5/down.b/arrive3`, fire `@7/down.b/arrive2` |
| many | white `@0/down.y/arrive3`, `@8/down.y/arrive3`; fire `@7/down.a/arrive2`, `@7/down.y/arrive2`; golden `@1/down.x/arrive2`; petals `@2/down.x/arrive3` |
| other | golden comet `@5/down.x/arrive2`, star `@2/down.y/arrive2`, crescent `@10/down.x/arrive4`, black dragon `@3/down.x/arrive2`; the cut of a sword `@3/down.b/arrive2` |

Not to be borrowed alone, they go on from the shot before them: `@1/up.y/arrive2` and `@14/up.a/arrive2` (a broken picture), `@7/down.x/arrive3` (the fire is missing), `@0/down.x/arrive`,
`@8/down.x/arrive`, `@2/down.a/arrive2`, `@10/down.b/arrive` (something of the original's comes into it). One of the game's scenes as `then` brings what follows it there: after
`@10/down.x/arrive2` (a cross of light) its own fighter appears.

## A whole one

Hiei, written with these steps. He comes in with his sword before another fighter's flames, leaps, and the sword's cut of his own original follows.

```json
"moves": {"flash": {"base": "@3/down.b", "name": "Black Flash", "cost": 4, "damage": "+16", "scene": "draw", "scene_arrive": "leap"}},
"scenes": {
  "draw": {"length": 80, "background": "@0/down.y", "effects": ["layers", "sounds"], "images": {"sword": "self/#83DECB"},
    "message": {"t": 30, "ticks": 60, "text": "Hiei: Too slow..."},
    "actors": [{"who": "self", "keys": [{"t": 1, "frame": "sword", "x": -32, "y": 112, "ease": "linear"}, {"t": 21, "x": 148, "tremble": 1}, {"t": 140, "x": 142}]}]},
  "leap": {"length": 60, "background": "@3/down.y/arrive", "effects": ["layers", "sounds"], "images": {"leap": "self/#83DCBF"},
    "message": {"t": 10, "ticks": 60, "text": "Hiei: Black Flash!!"},
    "actors": [{"who": "self", "keys": [{"t": 1, "frame": "leap", "x": 10, "y": 170, "ease": "linear"}, {"t": 16, "x": 132, "y": 112, "tremble": 1}, {"t": 120, "x": 126}]}],
    "then": "cut"},
  "cut": {"length": 30, "background": "@3/down.b/arrive2", "effects": "all", "actors": []}
}
```

## Yusuke's pictures

Alone: #87998D fist drawn back, #838E9E crouched with his hands together. Together (places of a pack, he looks left):
torso #879920 with the big fist #87971A at (+24, +8), or high at (+14, -44) with `"flip": "hv"`; the small fist #879757 at (+24, +8), high at
(+16, -48) with `"hv"`; #838F6D at (-28, +12) with `"h"`. The finger gun #838DE4 with the hand #838E55 at (-12, 0). Every other fighter: `move_lab.py parts @N`.

## Proof that this is how the game does it

`move_lab.py rebuild` copies every original move with the studio's reader, plays the copy as a pack's move and compares each picture with the game's.
`move_lab.py check --control`: the game's 300 moves break no rule, and each of 15 faults built in on purpose is found.
