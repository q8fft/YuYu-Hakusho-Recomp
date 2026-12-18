# engine/CMakeLists.txt - the native game, standalone: the engine, its data under port/, and SDL3.
#   yyh_rt       frame image, audio ring, input, the options, the player's ROM file
#   eng_audio    the sound engine (engine/audio)
#   yyh_video    the picture (engine/video) over the compositor (engine/render)
#   yyh_engine   the game's memory, its logic's thread and frame (engine/game), content packs (engine/content)
#   yyh_logic    the game's logic as plain C, made from the player's ROM by tools/lift816/native.py (YYH_GAME_DIR)
#   yyh          the program: app, SDL3 host
# Build: sh tools/build_native.sh. Holds no game data.
cmake_minimum_required(VERSION 3.20)
project(yyh_native C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(WIN32)
  add_link_options(-Wl,--no-insert-timestamp)   # the same sources give the same program: no link time in the header (tools/release/package.py)
endif()
get_filename_component(YYH_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(YYH_OUT_DIR "${CMAKE_BINARY_DIR}/out" CACHE PATH "game-derived test outputs (never in git)")
set(YYH_GAME_DIR "" CACHE PATH "folder of the game's logic written by tools/lift816/native.py")
set(YYH_TEST_ROM "${YYH_ROOT}/original/yyh.smc" CACHE FILEPATH "the player's ROM for the ROM tests")
set(YYH_WARN -Wall -Wextra -Werror)
enable_testing()
file(MAKE_DIRECTORY "${YYH_OUT_DIR}")

# ---- ROM identity: port/rom_identity.txt is the single source; the digest goes into a generated header ------------
set(_idf "${YYH_ROOT}/port/rom_identity.txt")
if(NOT EXISTS "${_idf}")
  message(FATAL_ERROR "yyh_native: ${_idf} is missing")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_idf}")
file(STRINGS "${_idf}" _idlines REGEX "^[a-z_0-9]+[ \t]*=")
foreach(_l IN LISTS _idlines)
  if(_l MATCHES "^([a-z_0-9]+)[ \t]*=[ \t]*\"?([^\"#]*[^\" \t#])\"?")
    set(ROMID_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
  endif()
endforeach()
if(NOT ROMID_expected_sha256 MATCHES "^[0-9a-f]+$" OR NOT ROMID_rom_size MATCHES "^[0-9]+$")
  message(FATAL_ERROR "yyh_native: no expected_sha256 / rom_size in ${_idf}")
endif()
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gen/eng_rom_identity.h" CONTENT
"/* generated from port/rom_identity.txt by engine/CMakeLists.txt: an identity, not ROM data */
#define ENG_ROM_SHA256 \"${ROMID_expected_sha256}\"
#define ENG_ROM_SIZE ${ROMID_rom_size}u
#define ENG_ROM_TITLE \"${ROMID_display_name}\"
")

add_subdirectory(audio)

# for the damage test only: the edges of every block of memory and of every array are watched (tests/guard_malloc.c)
option(YYH_GUARD "stop at the first wrong access" OFF)
if(YYH_GUARD)
  add_compile_options(-g -fsanitize=bounds,integer-divide-by-zero,float-cast-overflow,vla-bound,object-size -fsanitize-trap=all)
  add_compile_definitions(YYH_GUARD)                 # the code's own checks: what is freed is held by no list for the screen
  foreach(_f malloc calloc realloc free)
    add_link_options(-Wl,--wrap=${_f})
  endforeach()
endif()

add_library(yyh_rt STATIC rt/eng_io.c rt/eng_rom.c rt/eng_sha256.c rt/options.c)
target_include_directories(yyh_rt PUBLIC rt "${CMAKE_BINARY_DIR}/gen")
target_compile_options(yyh_rt PRIVATE ${YYH_WARN})

add_library(yyh_video STATIC video/vid.c render/er.c render/fine.c)
target_include_directories(yyh_video PUBLIC video render)
target_compile_options(yyh_video PRIVATE ${YYH_WARN})
target_link_libraries(yyh_video PUBLIC yyh_rt)

add_library(yyh_engine STATIC game/game_rt.c game/clock.c game/game_state.c content/content.c content/pack.c content/json.c content/space.c
  content/png.c content/wav.c content/lz.c content/image.c content/orig.c content/move.c content/fighter.c content/rules.c
  content/scene.c content/select.c content/sprites.c content/ai.c content/run.c content/stage.c content/song.c content/text.c content/story.c content/rights.c
  content/files.c content/words.c content/state.c)
target_include_directories(yyh_engine PUBLIC game content)
target_compile_options(yyh_engine PRIVATE ${YYH_WARN})
target_link_libraries(yyh_engine PUBLIC yyh_video eng_audio)

file(GLOB YYH_LOGIC_SRC CONFIGURE_DEPENDS "${YYH_GAME_DIR}/game_*.c")
if(NOT YYH_LOGIC_SRC)
  message(FATAL_ERROR "yyh_native: no game_*.c in YYH_GAME_DIR=${YYH_GAME_DIR} (run tools/lift816/native.py build)")
endif()
add_library(yyh_logic OBJECT ${YYH_LOGIC_SRC})
target_include_directories(yyh_logic PRIVATE "${YYH_GAME_DIR}")
target_compile_options(yyh_logic PRIVATE -Wall -Wextra -Wno-unused-but-set-variable -Wno-unused-parameter)
target_link_libraries(yyh_logic PUBLIC yyh_engine)

add_executable(test_audio_ring tests/test_audio_ring.c)
target_compile_options(test_audio_ring PRIVATE ${YYH_WARN})
target_link_libraries(test_audio_ring PRIVATE yyh_rt)
add_test(NAME audio_ring COMMAND test_audio_ring)
add_test(NAME audio_ring_control COMMAND test_audio_ring --control)
set_tests_properties(audio_ring_control PROPERTIES WILL_FAIL TRUE)

add_executable(test_fine tests/test_fine.c)
target_compile_options(test_fine PRIVATE ${YYH_WARN})
target_link_libraries(test_fine PRIVATE yyh_video)
add_test(NAME fine_frame COMMAND test_fine)
add_test(NAME fine_frame_control COMMAND test_fine --control)
set_tests_properties(fine_frame_control PROPERTIES WILL_FAIL TRUE)

find_package(SDL3 CONFIG REQUIRED)
add_library(yyh_app STATIC app/yyh_app.c app/against.c app/yyh_serve.c app/yyh_studio.c app/agents.c app/report.c host/eng_host.c host/input.c)
target_include_directories(yyh_app PUBLIC app host)
target_compile_options(yyh_app PRIVATE ${YYH_WARN})
target_link_libraries(yyh_app PUBLIC yyh_engine SDL3::SDL3 ws2_32 shell32 ntdll)

add_executable(test_host EXCLUDE_FROM_ALL tests/test_host.c host/input.c)
target_include_directories(test_host PRIVATE host)
target_compile_options(test_host PRIVATE ${YYH_WARN})
target_link_libraries(test_host PRIVATE yyh_video yyh_rt SDL3::SDL3)

add_executable(yyh app/yyh_main.c $<TARGET_OBJECTS:yyh_logic>)
target_compile_options(yyh PRIVATE ${YYH_WARN})
target_link_libraries(yyh PRIVATE yyh_app yyh_engine)
if(YYH_GUARD)
  target_sources(yyh PRIVATE tests/guard_malloc.c)
  target_sources(test_fine PRIVATE tests/guard_malloc.c)   # the renderer's own test, with the same watch on its memory
endif()

# ---- hashes of the engine's 32 kHz sound: the base line of a version; the engine's code as it is
add_executable(sound_log tests/sound_log.c $<TARGET_OBJECTS:yyh_logic>)
target_compile_options(sound_log PRIVATE ${YYH_WARN})
target_link_options(sound_log PRIVATE -Wl,--wrap=aud_mix_sample,--wrap=aud_mix_post,--wrap=aud_mix_keyon,--wrap=aud_mix_keyoff,--wrap=eng_audio_port_write_at,--wrap=eng_audio_port_read_at)
target_link_libraries(sound_log PRIVATE yyh_app yyh_engine)

# ---- the program as it is given away: without the game's logic, which it has made on the player's computer (tools/release/package.py)
set(YYH_OPEN_DIR "" CACHE PATH "folder with build.h and app.ico, written by tools/release/package.py")
if(YYH_OPEN_DIR)
  enable_language(RC)
  add_executable(yyh_open WIN32 app/yyh_open.c app/logic_load.c app/yyh_open.rc)
  # the manifest as git keeps it, whatever the checkout made of its line ends: the resource compiler finds this copy first
  configure_file(app/yyh_open.manifest "${YYH_OPEN_DIR}/yyh_open.manifest" @ONLY NEWLINE_STYLE LF)
  target_include_directories(yyh_open PRIVATE "${YYH_OPEN_DIR}" app)
  target_compile_options(yyh_open PRIVATE $<$<COMPILE_LANGUAGE:C>:${YYH_WARN}>)
  target_link_libraries(yyh_open PRIVATE yyh_app yyh_engine comctl32 comdlg32)
endif()
