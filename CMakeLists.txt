# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

# Source of truth: top-level VERSION (e.g. "0.1.0-dev"), or
# -DPROJECT_VERSION_FULL=... from packaging (Nix appends .<revCount>+g<rev>
# on a -dev version). project() only accepts a numeric version.
if(NOT DEFINED PROJECT_VERSION_FULL)
  file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PROJECT_VERSION_FULL LIMIT_COUNT 1)
endif()
string(STRIP "${PROJECT_VERSION_FULL}" PROJECT_VERSION_FULL)
string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" _project_version_cmake "${PROJECT_VERSION_FULL}")
if(NOT _project_version_cmake)
  message(FATAL_ERROR "VERSION must start with a numeric version, got '${PROJECT_VERSION_FULL}'")
endif()

project(f29rx VERSION ${_project_version_cmake} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(CTest)
include(GNUInstallDirs)

# OpenGL ES 3.0 instead of OpenGL 3.3. The shaders are the same 3.3 program
# with a GLSL ES 3.00 header. WebGL 2 and the R36S Mali-G31 provide ES 3.0.
# Emscripten always uses it.
if(EMSCRIPTEN)
  set(F29_GLES_DEFAULT ON)
else()
  set(F29_GLES_DEFAULT OFF)
endif()
option(F29_GLES "Use OpenGL ES 3.0 instead of OpenGL 3.3" ${F29_GLES_DEFAULT})

if(EMSCRIPTEN)
  # SDL3 and zlib are static builds (see nix/wasm.nix). Emscripten's toolchain
  # limits find_*() to its sysroot, so the prefixes are used directly.
  if(NOT SDL3_ROOT OR NOT EXISTS "${SDL3_ROOT}/lib/libSDL3.a" OR NOT EXISTS "${SDL3_ROOT}/include/SDL3/SDL.h")
    message(FATAL_ERROR "Set SDL3_ROOT to a static SDL3 build with lib/libSDL3.a and include/SDL3/SDL.h")
  endif()
  if(NOT ZLIB_ROOT OR NOT EXISTS "${ZLIB_ROOT}/lib/libz.a")
    message(FATAL_ERROR "Set ZLIB_ROOT to a static zlib build with lib/libz.a")
  endif()
  set(SDL3_INCLUDE_DIRS "${SDL3_ROOT}/include")
  set(SDL3_LIBRARIES "${SDL3_ROOT}/lib/libSDL3.a")
  add_library(ZLIB::ZLIB STATIC IMPORTED)
  set_target_properties(ZLIB::ZLIB PROPERTIES IMPORTED_LOCATION "${ZLIB_ROOT}/lib/libz.a"
                        INTERFACE_INCLUDE_DIRECTORIES "${ZLIB_ROOT}/include")
  set(BUILD_TESTING OFF CACHE BOOL "No tests in the WebAssembly build" FORCE)
  set(F29_OPENXR OFF CACHE BOOL "No headsets in the WebAssembly build" FORCE)
elseif(NOT SDL3_LIBRARIES)
  # A cross build whose SDL3 is not a CMake package passes SDL3_INCLUDE_DIRS
  # and SDL3_LIBRARIES (see nix/r36s.nix).
  find_package(SDL3 REQUIRED CONFIG)
  set(SDL3_LIBRARIES SDL3::SDL3)
  find_package(ZLIB REQUIRED)
endif()
if(NOT TARGET ZLIB::ZLIB)
  find_package(ZLIB REQUIRED)
endif()

# Head-mounted displays (--vr) through OpenXR, where its loader is installed
# (desktop Linux: GLX or EGL contexts; Windows: WGL). Without it --vr only has
# the simulated headset (F29_VR_SIM) used by tests.
set(F29_OPENXR_DEFAULT OFF)
if((CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID) OR WIN32)
  find_package(OpenXR CONFIG QUIET)
  if(OpenXR_FOUND)
    set(F29_OPENXR_DEFAULT ON)
  endif()
endif()
option(F29_OPENXR "Build --vr with OpenXR" ${F29_OPENXR_DEFAULT})
if(F29_OPENXR)
  find_package(OpenXR CONFIG REQUIRED)
endif()
message(STATUS "f29rx ${PROJECT_VERSION_FULL}")
message(STATUS "OpenXR (--vr): ${F29_OPENXR}")

add_library(amiga STATIC
  src/m68k/cpu.cpp
  src/amiga/blitter.cpp
  src/amiga/cia.cpp
  src/amiga/display.cpp
  src/amiga/floppy.cpp
  src/amiga/machine.cpp
  src/amiga/paula.cpp
  src/amiga/savestate.cpp)
target_include_directories(amiga PUBLIC src)
target_link_libraries(amiga PUBLIC ZLIB::ZLIB)
target_compile_options(amiga PRIVATE -Wall -Wextra)

# The PC of the DOS version
add_library(nuked_opl3 STATIC third_party/nuked-opl3/opl3.c)
target_include_directories(nuked_opl3 SYSTEM PUBLIC third_party/nuked-opl3)
add_library(pc STATIC
  src/x86/cpu.cpp
  src/pc/effects.cpp
  src/pc/machine.cpp
  src/pc/opl.cpp
  src/pc/pit.cpp
  src/pc/services.cpp
  src/pc/synth.cpp
  src/pc/uart.cpp
  src/pc/vga.cpp)
target_include_directories(pc PUBLIC src)
target_link_libraries(pc PUBLIC nuked_opl3)
if(WIN32)
  target_link_libraries(pc PUBLIC ws2_32)
endif()
target_compile_options(pc PRIVATE -Wall -Wextra)

# Finding the game
add_library(media STATIC src/media.cpp)
target_link_libraries(media PUBLIC amiga pc)
target_compile_options(media PRIVATE -Wall -Wextra)

# Native drawing of the 3D scenes, independent of the emulator
add_library(did STATIC src/did/exact.cpp src/did/frame.cpp src/did/painter.cpp src/did/smooth.cpp)
target_include_directories(did PUBLIC src)
target_compile_options(did PRIVATE -Wall -Wextra)

add_executable(f29rx src/main.cpp src/game_data.c src/user_dirs.c src/startup_report.c src/error_window.cpp src/frontend.cpp src/gl_view.cpp src/native_amiga.cpp src/native_pc.cpp src/native_view.cpp src/vr.cpp)
target_include_directories(f29rx PRIVATE ${SDL3_INCLUDE_DIRS})
target_compile_options(f29rx PRIVATE -Wall -Wextra)
target_compile_definitions(f29rx PRIVATE F29_VERSION="${PROJECT_VERSION_FULL}")
target_link_libraries(f29rx PRIVATE media did ${SDL3_LIBRARIES})
if(F29_GLES)
  target_compile_definitions(f29rx PRIVATE F29_GLES=1)
  message(STATUS "OpenGL ES 3.0")
endif()
if(WIN32)
  enable_language(RC)
  configure_file(mk/windows/f29rx.rc.in f29rx.rc @ONLY)
  target_sources(f29rx PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/f29rx.rc)
  # A console program, so --help and the log can be read. The GCC runtime
  # linked in; SDL3.dll still has to sit beside the exe.
  target_compile_definitions(f29rx PRIVATE _WIN32_WINNT=0x0601) # Windows 7 and later
  if(MINGW)
    target_link_options(f29rx PRIVATE -static-libgcc -static-libstdc++ -mconsole)
  endif()
endif()
if(F29_OPENXR)
  target_compile_definitions(f29rx PRIVATE F29_OPENXR=1)
  target_link_libraries(f29rx PRIVATE OpenXR::openxr_loader ${CMAKE_DL_LIBS})
endif()

if(EMSCRIPTEN)
  # The web page: f29rx.html (also as index.html) with its .js and .wasm.
  set_target_properties(f29rx PROPERTIES SUFFIX ".html")
  target_link_options(f29rx PRIVATE
    --shell-file ${CMAKE_CURRENT_SOURCE_DIR}/mk/wasm/shell.html
    -sALLOW_MEMORY_GROWTH=1
    # Emscripten 6 makes growable memory a resizable ArrayBuffer, which
    # TextDecoder rejects (a blank page at startup); grow the classic way.
    -sGROWABLE_ARRAYBUFFERS=0
    -sFORCE_FILESYSTEM=1
    -lidbfs.js
    -sMIN_WEBGL_VERSION=2
    -sMAX_WEBGL_VERSION=2
    -sGL_ENABLE_GET_PROC_ADDRESS=1
    -sSTACK_SIZE=1048576
    -sINVOKE_RUN=0
    "-sEXPORTED_RUNTIME_METHODS=FS,callMain"
    -sENVIRONMENT=web)
  set_property(TARGET f29rx APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/mk/wasm/shell.html)
  set(_web ${CMAKE_CURRENT_BINARY_DIR}/f29rx)
  install(FILES ${_web}.html ${_web}.js ${_web}.wasm DESTINATION .)
  install(FILES ${_web}.html DESTINATION . RENAME index.html)
else()
  install(TARGETS f29rx DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(BUILD_TESTING)
  add_test(NAME version
    COMMAND ${CMAKE_COMMAND} -DCMD=$<TARGET_FILE:f29rx> -DEXPECTED=${PROJECT_VERSION_FULL}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_version.cmake)

  add_executable(did_trace tools/did_trace.cpp src/user_dirs.c)
  target_include_directories(did_trace PRIVATE ${SDL3_INCLUDE_DIRS})
  target_link_libraries(did_trace PRIVATE media ${SDL3_LIBRARIES})
  add_executable(did_render tools/did_render.cpp src/user_dirs.c src/native_amiga.cpp src/native_pc.cpp src/native_view.cpp)
  target_link_libraries(did_render PRIVATE media did ${SDL3_LIBRARIES})

  # 68000 conformance: build/cpu_sst <suite>/v1/*.json.bin
  add_executable(cpu_sst tests/cpu_sst.cpp)
  target_link_libraries(cpu_sst PRIVATE amiga)

  # 80286 conformance: build/x86_sst <suite>/v1_real_mode/*.MOO.gz
  add_executable(x86_sst tests/x86_sst.cpp)
  target_link_libraries(x86_sst PRIVATE pc ZLIB::ZLIB)
  target_compile_options(x86_sst PRIVATE -Wall -Wextra)

  add_executable(floppy_test tests/floppy_test.cpp)
  target_link_libraries(floppy_test PRIVATE amiga)
  add_test(NAME floppy COMMAND floppy_test)

  add_executable(pit_test tests/pit_test.cpp)
  target_link_libraries(pit_test PRIVATE pc)
  target_compile_options(pit_test PRIVATE -Wall -Wextra)
  add_test(NAME pit COMMAND pit_test)

  add_executable(uart_test tests/uart_test.cpp)
  target_link_libraries(uart_test PRIVATE pc)
  target_compile_options(uart_test PRIVATE -Wall -Wextra)
  add_test(NAME uart COMMAND uart_test)

  # effects_test DIRECTORY writes the new sound effects
  add_executable(effects_test tests/effects_test.cpp)
  target_link_libraries(effects_test PRIVATE pc)
  target_compile_options(effects_test PRIVATE -Wall -Wextra)
  add_test(NAME effects COMMAND effects_test)

  add_executable(motion_test tests/motion_test.cpp)
  target_include_directories(motion_test PRIVATE src)
  target_compile_options(motion_test PRIVATE -Wall -Wextra)
  add_test(NAME motion COMMAND motion_test)

  add_executable(step_clock_test tests/step_clock_test.cpp)
  target_include_directories(step_clock_test PRIVATE src)
  target_compile_options(step_clock_test PRIVATE -Wall -Wextra)
  add_test(NAME step_clock COMMAND step_clock_test)

  add_executable(specks_test tests/specks_test.cpp)
  target_link_libraries(specks_test PRIVATE did)
  target_include_directories(specks_test PRIVATE src)
  target_compile_options(specks_test PRIVATE -Wall -Wextra)
  add_test(NAME specks COMMAND specks_test)

  add_executable(haze_test tests/haze_test.cpp)
  target_link_libraries(haze_test PRIVATE did)
  target_include_directories(haze_test PRIVATE src)
  target_compile_options(haze_test PRIVATE -Wall -Wextra)
  add_test(NAME haze COMMAND haze_test)

  add_executable(menu_test tests/menu_test.cpp)
  target_include_directories(menu_test PRIVATE src)
  target_compile_options(menu_test PRIVATE -Wall -Wextra)
  add_test(NAME menu COMMAND menu_test)

  add_executable(card_test tests/card_test.cpp)
  target_include_directories(card_test PRIVATE src ${SDL3_INCLUDE_DIRS})
  target_link_libraries(card_test PRIVATE ${SDL3_LIBRARIES})
  target_compile_options(card_test PRIVATE -Wall -Wextra)
  add_test(NAME card COMMAND card_test)

  add_executable(states_test tests/states_test.cpp)
  target_link_libraries(states_test PRIVATE media)
  target_compile_options(states_test PRIVATE -Wall -Wextra)
  add_test(NAME states COMMAND states_test)

  add_executable(vr_view_test tests/vr_view_test.cpp)
  target_include_directories(vr_view_test PRIVATE src)
  target_compile_options(vr_view_test PRIVATE -Wall -Wextra)
  add_test(NAME vr_view COMMAND vr_view_test)

  add_executable(vr_cockpit_test tests/vr_cockpit_test.cpp)
  target_include_directories(vr_cockpit_test PRIVATE src)
  target_link_libraries(vr_cockpit_test PRIVATE did)
  target_compile_options(vr_cockpit_test PRIVATE -Wall -Wextra)
  add_test(NAME vr_cockpit COMMAND vr_cockpit_test)

  find_package(Python3 3.10 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME did_assets COMMAND ${Python3_EXECUTABLE} -B
             ${CMAKE_CURRENT_SOURCE_DIR}/tests/did_assets_test.py)
    set_tests_properties(did_assets PROPERTIES ENVIRONMENT "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}/tools")
  endif()
endif()
