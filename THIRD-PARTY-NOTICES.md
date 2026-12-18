# Third-party notices

The project's own code is under the PolyForm Noncommercial License 1.0.0 (`LICENSE`), with one exception: the sound mixer
`engine/audio/aud_mix.c` follows SPC_DSP of snes_spc by Shay Green and is under the GNU Lesser General Public License 2.1
or later. Every work below keeps its own licence. The texts are in `licenses/` (in this source tree) and in the folder
`licenses` of the release zip. None of them requires the rest of the project to be published as source; the LGPL asks that
a changed mixer can be linked into the program again, which the public source allows.

## In this source tree

| Work | Used for | Terms | Text |
|---|---|---|---|
| snes_spc's SPC_DSP, © 2007 Shay Green (blargg) | the sound mixer, `engine/audio/aud_mix.c` (BRR decoding, interpolation, envelopes, noise, echo) | LGPL 2.1 or later | `spc_dsp.txt`, `lgpl-2.1.txt` |
| LakeSnes, © 2021-2023 angelo_wf and contributors | two hardware tables of the sound chip, as published there (`aud_gauss.c`, `aud_time.c`) | MIT | `lakesnes.txt` |
| puff, by Mark Adler | the slow Huffman decoding of `engine/content/png.c` follows it | zlib | none required |

## In the release zip

| Work | Used for | Terms | Text |
|---|---|---|---|
| [SDL 3](https://www.libsdl.org) 3.4 | window, sound, gamepads (linked into the program) | zlib | `sdl3.txt` |
| yuv2rgb, © Adrien Descamps (inside SDL 3) | picture formats | BSD 3-clause | `sdl3-yuv2rgb.txt` |
| HIDAPI, © Alan Ott, Signal 11 Software (inside SDL 3) | gamepads | HIDAPI original licence | `sdl3-hidapi.txt` |
| mingw-w64 runtime | start-up and C library of the program (and of the NDK's Clang in test packages only) | ZPL 2.1 and others | `mingw-w64-runtime.txt` |
| GCC runtime library | the program | GPL 3 with the GCC Runtime Library Exception | none required |
| [Clang](https://llvm.org) 23.1.7 for Windows, LLVM's official release (in test packages: Clang 21 as built for Android NDK r29, with Android's patches) | preparing the player's own copy | Apache 2.0 with LLVM exceptions | `llvm.txt`; test packages also `clang-notice.txt`, the NDK build's own notice |
| zstd (inside Clang) | needed by Clang | BSD | `zstd.txt` |
| zlib 1.3.2 (inside the official Clang) | needed by Clang | zlib | `zlib.txt` |
| rpmalloc (inside the official Clang; LLVM's own copy) | Clang's memory allocator | Apache 2.0 with LLVM exceptions, as the rest of LLVM | `llvm.txt` |
| winpthreads (mingw-w64) | needed by the NDK's Clang only (test packages) | MIT and BSD | `winpthreads.txt` |
| [Python](https://www.python.org) 3.13 | running the lifter on the player's computer | PSF License 2 | `python.txt`, `python-incorporated.txt` |
| mimalloc, HACL* and others (inside Python) | needed by Python | MIT and others | `python-incorporated.txt` |
| Microsoft Visual C++ runtime | needed by Python | Visual Studio redistributable file | conditions in `python.txt` |

## Used in development, not distributed

| Work | Used for | Terms |
|---|---|---|
| [SNESRecomp](https://github.com/RetroPortingToolKit/snesrecomp) | the method, and the reference build whose recordings Classic mode is compared with | PolyForm Noncommercial 1.0.0 (with its PERMISSIONS.md) |

SNESRecomp is not distributed with this project, and no part of it is linked into the program.

---
