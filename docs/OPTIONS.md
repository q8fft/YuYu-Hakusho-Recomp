# Options

Made from `engine/rt/options.def` by `tools/options_check.py docs`; not edited by hand.

In `yyh.cfg`, beside the program: one line each, `key = value`; `#` begins a comment (a value that holds one stands in quotes). On the command line: `--key value`, which counts more than the
file. What cannot be used is said in the log (`game/last.log`), with its line. `YuYu-Hakusho.exe --help` prints this list.

`mode = enhanced` is what runs when nothing is said; `mode = classic` sets the column Classic. Any further line changes one option; the game then calls itself `custom`, unless the option only
touches the window, the keys, the devices or files (HOST). Packs loaded in Classic make it custom too. The log's line `yyh: mode ...` says which one runs and what differs.

| Option | Takes | Classic | Enhanced | Touches | |
|---|---|---|---|---|---|
| `mode` | classic, enhanced, custom | classic | enhanced | LOGIC | what the options below start from: classic, the game as it was; enhanced, freed of the console's limits. Any option that is then set otherwise makes it custom; custom by itself starts from enhanced |
| `rom` | text | - | - | HOST | your own copy of the original game (.smc, .sfc); a name ending so on the command line means the same |
| `packs` | text | - | - | HOST | the folder with the content packs |
| `scale` | whole number from 1 | 3 | 3 | HOST | the window's size at the start: so many times 256 x 224 |
| `fit` | whole, fill | whole | whole | HOST | the picture in the window: whole, every pixel of the game's so many whole pixels of the screen; fill, as large as the window allows, its edges still sharp |
| `pixel` | square, tv | square | square | HOST | the shape of the game's pixels: square; tv, as wide as a television showed them (8 to 7) |
| `display` | whole number from 0 | 0 | 0 | HOST | the screen the window opens on: 1, 2 ... as the system counts them; 0, its own choice |
| `window_memory` | yes, no | no | no | HOST | the window opens where it was and as large as it was (game/window.txt) |
| `hide_pointer` | yes, no | no | no | HOST | the mouse pointer is not shown in full screen |
| `detail` | whole number from 0, auto | auto | auto | SHOW | pixels for one of the game's while drawings finer than the game's are in view; auto: as fine as they are and the window shows |
| `sprite_limit` | yes, no | yes | no | SHOW | the console's limit: no more than 32 sprites and 34 pieces of them on a line, the rest is not drawn (the 34 are proved on 52 pictures of the emulator Mesen, the 32 only follow the known rule of the hardware: the game never passes them after its start) |
| `pause_focus` | yes, no | no | no | HOST | the game stands still while another window is in use |
| `pause_pad` | yes, no | no | no | HOST | the game stands still when a player's gamepad goes, until it or another one is there or a key is pressed |
| `p1_pad` | whole number from 0 | 1 | 1 | HOST | which gamepad is player 1's, counted in the order they came; 0, none |
| `p2_pad` | whole number from 0 | 2 | 2 | HOST | which gamepad is player 2's. One gamepad against the keyboard: p1_pad = 0, p2_pad = 1 |
| `opposite` | both, none | both | both | HOST | left and right, or up and down, held together: both reach the game; none, neither does, as on the console's pad |
| `stick` | whole number 1 to 32766 | 16000 | 16000 | HOST | how far a stick or a trigger must be moved to count, of 32767 |
| `p1_up` | text | Up, pad:dpup, pad:lefty- | Up, pad:dpup, pad:lefty- | HOST | player 1's up |
| `p1_down` | text | Down, pad:dpdown, pad:lefty+ | Down, pad:dpdown, pad:lefty+ | HOST | player 1's down |
| `p1_left` | text | Left, pad:dpleft, pad:leftx- | Left, pad:dpleft, pad:leftx- | HOST | player 1's left |
| `p1_right` | text | Right, pad:dpright, pad:leftx+ | Right, pad:dpright, pad:leftx+ | HOST | player 1's right |
| `p1_a` | text | X, pad:b | X, pad:b | HOST | player 1's A |
| `p1_b` | text | Z, pad:a | Z, pad:a | HOST | player 1's B |
| `p1_x` | text | S, pad:y | S, pad:y | HOST | player 1's X |
| `p1_y` | text | A, pad:x | A, pad:x | HOST | player 1's Y |
| `p1_l` | text | Q, pad:leftshoulder | Q, pad:leftshoulder | HOST | player 1's L |
| `p1_r` | text | W, pad:rightshoulder | W, pad:rightshoulder | HOST | player 1's R |
| `p1_start` | text | Return, pad:start | Return, pad:start | HOST | player 1's Start |
| `p1_select` | text | Right Shift, Backspace, pad:back | Right Shift, Backspace, pad:back | HOST | player 1's Select |
| `p2_up` | text | pad:dpup, pad:lefty- | pad:dpup, pad:lefty- | HOST | player 2's up |
| `p2_down` | text | pad:dpdown, pad:lefty+ | pad:dpdown, pad:lefty+ | HOST | player 2's down |
| `p2_left` | text | pad:dpleft, pad:leftx- | pad:dpleft, pad:leftx- | HOST | player 2's left |
| `p2_right` | text | pad:dpright, pad:leftx+ | pad:dpright, pad:leftx+ | HOST | player 2's right |
| `p2_a` | text | pad:b | pad:b | HOST | player 2's A |
| `p2_b` | text | pad:a | pad:a | HOST | player 2's B |
| `p2_x` | text | pad:y | pad:y | HOST | player 2's X |
| `p2_y` | text | pad:x | pad:x | HOST | player 2's Y |
| `p2_l` | text | pad:leftshoulder | pad:leftshoulder | HOST | player 2's L |
| `p2_r` | text | pad:rightshoulder | pad:rightshoulder | HOST | player 2's R |
| `p2_start` | text | pad:start | pad:start | HOST | player 2's Start |
| `p2_select` | text | pad:back | pad:back | HOST | player 2's Select |
| `audio_device` | text | - | - | HOST | the sound device, by its name or a part of it; empty, the system's own choice |
| `volume` | whole number 0 to 100 | 100 | 100 | SHOW | how loud everything is, in percent |
| `limiter` | yes, no | no | yes | SHOW | holds back peaks while sounds of packs are heard, so that they do not distort |
| `audio_internal_rate` | number from 1 | 32000 | 32000 | SHOW | samples a second the game's sound is made with |
| `pace` | fast, original | original | fast | LOGIC | fast: every step of the game takes one picture; original: as many as the console needed, with its slowdown |

SHOW: how the game is shown or heard. HOST: window, keys, devices, files. LOGIC: what the game computes; only these may change a byte of its memory.

## Switches

Only on the command line, for this one run and for the checks.

| Switch | |
|---|---|
| `--cfg FILE` | this file in place of yyh.cfg (looked for in the current folder, then beside the program) |
| `--help` | this list |
| `--options` | every option as a table: key, type, low, high, classic, enhanced, what it touches, its value now |
| `--studio` | the studio, in your browser |
| `--port N` | with --studio: its address on this computer |
| `--pages DIR` | with --studio: its pages |
| `--no-open` | with --studio: the browser is not opened |
| `--serve` | the engine for tools: commands on the standard input (docs/CONTENT_FORMAT.md) |
| `--fighter SIDE=ID` | the next fighter that enters on side 1 or 2; may be given more than once |
| `--fixed-seed` | the same random numbers at every start |
| `--seed N` | the start of the random numbers |
| `--boot-count N` | exactly this start value of the game's own random numbers |
| `--no-audio` | no sound device |
| `--headless` | no window and no sound device |
| `--hidden` | the window is not shown, and nothing is heard |
| `--frames N` | ends after so many pictures |
| `--hz N` | pictures a second; a large number runs as fast as it can |
| `--input FILE` | pads from a file: lines "TICK PAD1 [PAD2]" in hex, each from that tick on |
| `--shot FILE` | the last picture as a PPM file |
| `--shots PREFIX` | with --shot-frames: the files' names begin so |
| `--shot-frames A,B,C` | the pictures of these ticks |
| `--shot-wram` | with --shots: the game's memory too |
| `--digest-out FILE` | sums of the picture and of the game's memory |
| `--digest-every N` | with --digest-out: every so many ticks (3600) |
| `--tick-log FILE` | every byte of the game's memory that changed, tick by tick |
| `--frame-log FILE` | sums of every picture and of all sound up to it |
| `--frame-log-after FILE` | another run's --frame-log: the sound of each tick is summed from its sum of the tick before |
| `--row-log FILE` | sums of every picture's rows |
| `--state-log FILE` | tick by tick a sum of the game's memory and one of the picture's |
| `--sound-log FILE` | every command to the sound side, and the sound data loaded |
| `--stray-log FILE` | every read and write where the game has nothing |
| `--stray-value N` | with --stray-log: what such a read gives (0) |
| `--state-save FRAME:FILE` | a saved state of the first frame from that one on at which the logic is at rest |
| `--state-load FRAME:FILE` | goes on from such a state: FRAME is the one the saving run named |
| `--memory-dump TICK:FILE` | after that tick the tiles, the colours and the sprite list |
| `--no-draw` | no picture is made; the game computes the same |
| `--no-sound` | no sound is made; the game computes the same |
| `--sound-as-1.2` | the voices' registers as release 1.2 read them, none a sample early: for a comparison with it |
| `--against LOG` | holds every tick to a recorded log of the original (a development check; the logs are not part of this source) |
| `--against-out FILE` | with --against: where the two differ |
| `--against-leave RANGES` | with --against: addresses not compared |
| `--against-late FILE` | with --against: pads the console read again in the middle of a tick |
| `--against-free` | with --against: the run goes its own way and is only compared |
| `--pace` | without a word after it: at the end, how even the pictures came |
| `--test-fault KIND@TICK` | [early-]memory, stack, abort, heap, print, stop or long (5 seconds): something for the reports to report, early: before the tick's logic; byte: one byte of the game's memory is changed, for tools/options_check.py |
| `--content-report FILE` | what the packs brought, and their errors |
