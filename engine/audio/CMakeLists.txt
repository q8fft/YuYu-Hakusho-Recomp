# engine/audio - the engine's sound (sequencer, sound bank, mixer, PCM clips).
# Builds standalone (cmake -S engine/audio) or as engine/CMakeLists.txt's add_subdirectory(audio).
cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(yyh_engine_audio C)
endif()

add_library(eng_audio STATIC aud_seq.c aud_time.c aud_mix.c aud_front.c aud_gauss.c)
target_include_directories(eng_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(eng_audio PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_options(eng_audio PRIVATE -Wall -Wextra -Werror)

option(ENG_AUDIO_TESTS "build the engine audio tests" ON)
if(ENG_AUDIO_TESTS)
  foreach(t aud_test_pcm aud_test_voices)
    add_executable(${t} tests/${t}.c)
    target_link_libraries(${t} PRIVATE eng_audio m)
    set_target_properties(${t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_compile_options(${t} PRIVATE -Wall -Wextra -Werror)
  endforeach()
  foreach(t aud_test_pcm aud_test_voices)            # beyond-hardware legs, each with a control that must fail
    add_test(NAME ${t} COMMAND ${t})
    add_test(NAME ${t}_control COMMAND ${t} --control)
    set_tests_properties(${t}_control PROPERTIES WILL_FAIL TRUE)
  endforeach()
endif()
