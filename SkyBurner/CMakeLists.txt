cmake_minimum_required(VERSION 3.20)
project(skyburner_nes_recomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED YES)

# 1. Generated static recompilation library (nesrecomp_game)
add_subdirectory(src/recomp)

# 2. SDL3 dependency in external/SDL/
set(SKYBURNER_SDL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/SDL")
set(SKYBURNER_SDL_DLL "")

if(EXISTS "${SKYBURNER_SDL_ROOT}/cmake/SDL3Config.cmake")
    set(SDL3_DIR "${SKYBURNER_SDL_ROOT}/cmake")
    find_package(SDL3 REQUIRED CONFIG)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND EXISTS "${SKYBURNER_SDL_ROOT}/x86_64-w64-mingw32/bin/SDL3.dll")
        set(SKYBURNER_SDL_DLL "${SKYBURNER_SDL_ROOT}/x86_64-w64-mingw32/bin/SDL3.dll")
    elseif(EXISTS "${SKYBURNER_SDL_ROOT}/i686-w64-mingw32/bin/SDL3.dll")
        set(SKYBURNER_SDL_DLL "${SKYBURNER_SDL_ROOT}/i686-w64-mingw32/bin/SDL3.dll")
    endif()
elseif(EXISTS "${SKYBURNER_SDL_ROOT}/CMakeLists.txt")
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory("${SKYBURNER_SDL_ROOT}" external_sdl EXCLUDE_FROM_ALL)
else()
    message(FATAL_ERROR "SDL3 not found in ${SKYBURNER_SDL_ROOT}")
endif()

# 3. Core NES/Sunsoft-4/CPU/PPU/APU + game integration library
add_library(skyburner_core STATIC
    src/recomp/game.c
    src/core/cpu/cpu6502_core.c
    src/core/cpu/cpu6502_interp.c
    src/core/cpu/cyc_hooks_rt.c
    src/core/cpu/cyc_trace_rt.c
    src/core/ppu/ppu.c
    src/core/apu/apu.c
    src/core/cartridge/rom_identity.c
    src/core/cartridge/mapper_sunsoft4.c
    src/core/cartridge/controller_input.c
    src/core/cartridge/input_config.c
    src/core/cartridge/host_config.c
    src/core/cartridge/menu_state.c
    src/core/cartridge/machine.c
    src/core/cartridge/cheats.c
    src/core/cartridge/coop.c
    src/core/cartridge/wide_playfield.c
    src/core/cartridge/savestate.c
    src/core/cartridge/rewind.c
    src/core/cartridge/replay.c
    src/core/cartridge/netplay.c
)

target_include_directories(skyburner_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/framework/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/cpu"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/ppu"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/apu"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/cartridge"
)

target_link_libraries(skyburner_core PUBLIC nesrecomp_game)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(
        src/recomp/game.c
        src/core/cpu/cpu6502_core.c
        src/core/cpu/cyc_hooks_rt.c
        src/core/cpu/cyc_trace_rt.c
        src/core/ppu/ppu.c
        src/core/apu/apu.c
        src/core/cartridge/rom_identity.c
        src/core/cartridge/mapper_sunsoft4.c
        src/core/cartridge/controller_input.c
        src/core/cartridge/input_config.c
        src/core/cartridge/host_config.c
        src/core/cartridge/menu_state.c
        src/core/cartridge/machine.c
        src/core/cartridge/cheats.c
        src/core/cartridge/coop.c
        src/core/cartridge/wide_playfield.c
        src/core/cartridge/savestate.c
        src/core/cartridge/rewind.c
        src/core/cartridge/replay.c
        src/core/cartridge/netplay.c
        PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wno-unused-parameter"
    )
endif()

# 4. SDL3 playable host & headless/CLI runner
add_executable(skyburner
    src/platform/sdl3/window.c
    src/platform/sdl3/video.c
    src/platform/sdl3/overlay.c
    src/platform/sdl3/audio.c
    src/platform/sdl3/input.c
    src/platform/sdl3/main.c
)

target_link_libraries(skyburner PRIVATE skyburner_core SDL3::SDL3)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(skyburner PRIVATE -Wall -Wextra)
endif()

if(SKYBURNER_SDL_DLL)
    add_custom_command(TARGET skyburner POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SKYBURNER_SDL_DLL}"
            "$<TARGET_FILE_DIR:skyburner>/SDL3.dll"
        COMMENT "Copying SDL3.dll next to skyburner executable"
    )
endif()

# 5. Deterministic core & SDL3 smoke tests
enable_testing()
add_executable(skyburner_tests tests/test_skyburner.c)
target_link_libraries(skyburner_tests PRIVATE skyburner_core)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(skyburner_tests PRIVATE -Wall -Wextra)
endif()

add_test(
    NAME skyburner_core_suite
    COMMAND skyburner_tests --rom_dir "${CMAKE_CURRENT_SOURCE_DIR}/../rom"
)

add_test(
    NAME skyburner_sdl3_smoke
    COMMAND skyburner --rom "${CMAKE_CURRENT_SOURCE_DIR}/../rom/After Burner (Japan) (En).nes" --sdl-check --frames 15 --enable-hooks
)
set_tests_properties(skyburner_sdl3_smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy"
)

add_test(
    NAME skyburner_sdl3_overlay_smoke
    COMMAND skyburner --rom "${CMAKE_CURRENT_SOURCE_DIR}/../rom/After Burner (Japan) (En).nes" --sdl-check --menu-smoke --frames 12 --aspect-4-3 --scanlines light --hud-overlay
)
set_tests_properties(skyburner_sdl3_overlay_smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy"
)

add_test(
    NAME skyburner_sdl3_startup_smoke
    COMMAND skyburner --rom "${CMAKE_CURRENT_SOURCE_DIR}/../rom/After Burner (Japan) (En).nes" --sdl-check --startup-smoke --frames 12
)
set_tests_properties(skyburner_sdl3_startup_smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy"
)

add_test(
    NAME skyburner_sdl3_extended_smoke
    COMMAND skyburner --rom "${CMAKE_CURRENT_SOURCE_DIR}/../rom/After Burner (Japan) (En).nes" --sdl-check --frames 15 --extended --coop-2jets --aspect 21:9 --resolution 4k --scanlines light --hud-overlay
)
set_tests_properties(skyburner_sdl3_extended_smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy"
)

add_test(
    NAME skyburner_sdl3_wide219_smoke
    COMMAND skyburner --rom "${CMAKE_CURRENT_SOURCE_DIR}/../rom/After Burner (Japan) (En).nes" --sdl-check --frames 15 --enhanced --aspect 21:9 --wide-static-camera
)
set_tests_properties(skyburner_sdl3_wide219_smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy"
)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Mesen/Mesen.exe")
    add_test(
        NAME skyburner_mesen_fidelity
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/compare_mesen.py"
            --skyburner $<TARGET_FILE:skyburner>
            --mesen "${CMAKE_CURRENT_SOURCE_DIR}/../Mesen/Mesen.exe"
            --rom "${CMAKE_CURRENT_SOURCE_DIR}/../rom/After Burner (Japan) (En).nes"
            --verify
    )
    set_tests_properties(skyburner_mesen_fidelity PROPERTIES TIMEOUT 180)
endif()
