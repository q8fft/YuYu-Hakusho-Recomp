#!/usr/bin/env sh
# Build the native target (engine/CMakeLists.txt, project yyh_native) with MinGW into the build tree.
#   sh tools/build_native.sh [quick|debug|release] [target...]     build (default profile quick, all targets)
#   sh tools/build_native.sh sdl                                   only the one-time SDL3 build (static, installed)
#   sh tools/build_native.sh test [quick|debug|release]            build, then run ctest in the tree
# MinGW is put on PATH for this script only (the global PATH is not changed). Jobs: 2 by default (JOBS sets
# more). Builds the engine and SDL3 only.
# Environment:
#   YYH_NATIVE_ROOT  tree root (default build/ in this checkout); the build goes to <root>/<profile>
#   YYH_BUILD_DIR    the exact build folder instead (e.g. build/lifted-quick); SDL3 stays shared
#   YYH_GAME_DIR     folder of the game's logic (default <root>/game; written from the player's ROM when it is empty)
#   YYH_SDL3_SRC     the source folder of SDL 3.4 (default <root>/sdl3-src); built once, static, into <root>/_sdl3
#   YYH_CMAKE_ARGS   extra CMake options, split on spaces
#   MINGW            folder of the MinGW-w64 gcc (default /c/msys64/mingw64/bin)
#   JOBS             parallel compile jobs (default 2)
#   CCACHE           a ccache program to launch the compiler with (none by default); CCACHE_* variables set its cache
#   YYH_NO_CCACHE=1  no compiler launcher
set -eu
MODE=${1:-quick}
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
MINGW=${MINGW:-/c/msys64/mingw64/bin}
TREE=${YYH_NATIVE_ROOT:-$ROOT/build}
JOBS=${JOBS:-2}
EXTRA=${YYH_CMAKE_ARGS:-}
export PATH="$MINGW:$PATH"
# ccache only when CCACHE names one; its settings come from its own CCACHE_* variables (or YYH_CCACHE_LAUNCHER: the whole
# launcher line, settings riding on it, so that a plain ninja in the tree uses them)
LAUNCH=
if [ "${YYH_NO_CCACHE:-0}" != 1 ]; then
  if [ -n "${YYH_CCACHE_LAUNCHER:-}" ]; then LAUNCH=$YYH_CCACHE_LAUNCHER
  elif [ -n "${CCACHE:-}" ] && [ -x "$CCACHE" ]; then LAUNCH=$CCACHE; fi
fi

# SDL3: its source (3.4.10 is the version tested), built once as a static library and installed into the native tree;
# every profile reuses the installed package (find_package(SDL3 CONFIG)).
SDL_SRC=${YYH_SDL3_SRC:-$TREE/sdl3-src}
SDL_TREE=$TREE/_sdl3
SDL_PREFIX=$SDL_TREE/prefix
build_sdl() {
  if [ -f "$SDL_PREFIX/lib/cmake/SDL3/SDL3Config.cmake" ] && [ -f "$SDL_PREFIX/lib/libSDL3.a" ]; then return 0; fi
  if [ ! -f "$SDL_SRC/CMakeLists.txt" ]; then echo "build_native.sh: no SDL3 source at $SDL_SRC (unpack SDL 3.4's source there, or name its folder in YYH_SDL3_SRC)" >&2; exit 77; fi
  mkdir -p "$SDL_TREE/build"
  cmake -S "$SDL_SRC" -B "$SDL_TREE/build" -G Ninja \
    -DCMAKE_C_COMPILER="$MINGW/gcc.exe" -DCMAKE_CXX_COMPILER="$MINGW/g++.exe" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER_LAUNCHER="$LAUNCH" -DCMAKE_CXX_COMPILER_LAUNCHER="$LAUNCH" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL=ON \
    -DCMAKE_INSTALL_PREFIX="$SDL_PREFIX"
  cmake --build "$SDL_TREE/build" --parallel "$JOBS"
  cmake --install "$SDL_TREE/build"
}

case "$MODE" in
  sdl) build_sdl; echo "SDL3 installed: $SDL_PREFIX"; exit 0;;
  test) PROFILE=${2:-quick}; shift; [ $# -gt 0 ] && shift; RUNTESTS=1;;
  quick|debug|release) PROFILE=$MODE; shift || true; RUNTESTS=0;;
  *) echo "usage: build_native.sh [quick|debug|release|sdl|test] [target...]" >&2; exit 2;;
esac
case "$PROFILE" in
  quick) BTYPE=RelWithDebInfo;; debug) BTYPE=Debug;; release) BTYPE=Release;;
  *) echo "build_native.sh: unknown profile $PROFILE" >&2; exit 2;;
esac
build_sdl
BUILD=${YYH_BUILD_DIR:-$TREE/$PROFILE}
GAME=${YYH_GAME_DIR:-$TREE/game}
[ -f "$GAME/game_tab.c" ] || python "$ROOT/tools/lift816/native.py" build --out-dir "$GAME"
mkdir -p "$BUILD"
# shellcheck disable=SC2086
cmake -S "$ROOT/engine" -B "$BUILD" -G Ninja \
  -DCMAKE_C_COMPILER="$MINGW/gcc.exe" -DCMAKE_BUILD_TYPE="$BTYPE" \
  -DCMAKE_C_COMPILER_LAUNCHER="$LAUNCH" \
  -DSDL3_DIR="$SDL_PREFIX/lib/cmake/SDL3" \
  -DYYH_OUT_DIR="$TREE/out" -DYYH_GAME_DIR="$(cygpath -m "$GAME")" $EXTRA
if [ $# -gt 0 ]; then
  for t in "$@"; do cmake --build "$BUILD" --parallel "$JOBS" --target "$t"; done
else
  cmake --build "$BUILD" --parallel "$JOBS"
fi
echo "built: $BUILD"
if [ "$RUNTESTS" = 1 ]; then
  ctest --test-dir "$BUILD" --output-on-failure -j 1 --timeout 120
fi
