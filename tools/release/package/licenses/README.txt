What is in this folder, and under which terms

  YuYu-Hakusho.exe, Studio.exe   the project's own engine (PolyForm Noncommercial 1.0.0, LICENSE.txt), with linked in:
                                 SDL 3 (zlib licence, sdl3.txt; inside it yuv2rgb, sdl3-yuv2rgb.txt, and HIDAPI, sdl3-hidapi.txt),
                                 the mingw-w64 run-time (mingw-w64-runtime.txt) and the GCC run-time library (GPL 3 with the
                                 GCC Runtime Library Exception: no notice needed).
                                 Its sound mixer (engine/audio/aud_mix.c) follows snes_spc's SPC_DSP by Shay Green and is under
                                 the GNU Lesser General Public License 2.1 or later (spc_dsp.txt, lgpl-2.1.txt): the program's
                                 complete source is public, so a changed mixer can be linked into it again.
                                 Two tables of the sound chip are hardware constants as published in LakeSnes (MIT, lakesnes.txt).
  studio, docs, make/tools, make/engine, make/port
                                 the project's own: PolyForm Noncommercial 1.0.0 (LICENSE.txt). The example pack "demo": CC0 1.0
  make/clang.exe                 LLVM's clang, Apache License 2.0 with LLVM Exceptions (llvm.txt). The release zip packs LLVM's
                                 official build for Windows, which has zstd (BSD, zstd.txt) and zlib (zlib.txt) built in.
                                 Other builds may hold more: clang-notice.txt, when present, is the notice that came with the
                                 build packed (Android NDK's build lists every part in it, and uses the mingw-w64 run-time)
  make/libwinpthread-1.dll       winpthreads of mingw-w64, needed by some builds of clang.exe (MIT and BSD, winpthreads.txt);
                                 present only when this clang needs it
  make/python                    Python 3.13, PSF License Agreement (python.txt) and what it incorporates
                                 (python-incorporated.txt: mimalloc, HACL* and others); vcruntime140.dll under the
                                 conditions for the Windows build in python.txt
