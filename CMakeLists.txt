# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)
project(f29-retaliator VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(CTest)
include(GNUInstallDirs)
find_package(SDL3 REQUIRED CONFIG)
find_package(ZLIB REQUIRED)

# Head-mounted displays (--vr) through OpenXR, where its loader is installed
# (desktop Linux: GLX or EGL contexts). Without it --vr only has the simulated
# headset (F29_VR_SIM) used by tests.
set(F29_OPENXR_DEFAULT OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
  find_package(OpenXR CONFIG QUIET)
  if(OpenXR_FOUND)
    set(F29_OPENXR_DEFAULT ON)
  endif()
endif()
option(F29_OPENXR "Build --vr with OpenXR" ${F29_OPENXR_DEFAULT})
if(F29_OPENXR)
  find_package(OpenXR CONFIG REQUIRED)
endif()
message(STATUS "OpenXR (--vr): ${F29_OPENXR}")

add_library(amiga STATIC
  src/m68k/cpu.cpp
  src/amiga/blitter.cpp
  src/amiga/cia.cpp
  src/amiga/disk_image.cpp
  src/amiga/display.cpp
  src/amiga/floppy.cpp
  src/amiga/machine.cpp
  src/amiga/paula.cpp
  src/amiga/savestate.cpp)
target_include_directories(amiga PUBLIC src)
target_link_libraries(amiga PUBLIC ZLIB::ZLIB)
target_compile_options(amiga PRIVATE -Wall -Wextra)

# Native drawing of the 3D scenes, independent of the emulator
add_library(did STATIC src/did/exact.cpp src/did/frame.cpp src/did/painter.cpp src/did/smooth.cpp)
target_include_directories(did PUBLIC src)
target_compile_options(did PRIVATE -Wall -Wextra)

add_executable(f29-retaliator src/main.cpp src/frontend.cpp src/gl_view.cpp src/native_view.cpp src/vr.cpp)
target_compile_options(f29-retaliator PRIVATE -Wall -Wextra)
target_link_libraries(f29-retaliator PRIVATE amiga did SDL3::SDL3)
if(F29_OPENXR)
  target_compile_definitions(f29-retaliator PRIVATE F29_OPENXR=1)
  target_link_libraries(f29-retaliator PRIVATE OpenXR::openxr_loader ${CMAKE_DL_LIBS})
endif()
install(TARGETS f29-retaliator DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
  add_executable(did_trace tools/did_trace.cpp)
  target_link_libraries(did_trace PRIVATE amiga)
  add_executable(did_render tools/did_render.cpp src/native_view.cpp)
  target_link_libraries(did_render PRIVATE amiga did)

  # 68000 conformance: build/cpu_sst <suite>/v1/*.json.bin
  add_executable(cpu_sst tests/cpu_sst.cpp)
  target_link_libraries(cpu_sst PRIVATE amiga)

  add_executable(floppy_test tests/floppy_test.cpp)
  target_link_libraries(floppy_test PRIVATE amiga)
  add_test(NAME floppy COMMAND floppy_test)

  add_executable(menu_test tests/menu_test.cpp)
  target_include_directories(menu_test PRIVATE src)
  target_compile_options(menu_test PRIVATE -Wall -Wextra)
  add_test(NAME menu COMMAND menu_test)

  add_executable(card_test tests/card_test.cpp)
  target_include_directories(card_test PRIVATE src)
  target_link_libraries(card_test PRIVATE SDL3::SDL3)
  target_compile_options(card_test PRIVATE -Wall -Wextra)
  add_test(NAME card COMMAND card_test)

  add_executable(states_test tests/states_test.cpp)
  target_link_libraries(states_test PRIVATE amiga)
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
