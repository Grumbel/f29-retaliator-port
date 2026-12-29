# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

# f29-retaliator --version prints the string CMake was given (VERSION, or the
# full Nix dev string). Passed as -DCMD= and -DEXPECTED=.
if(NOT DEFINED CMD OR NOT DEFINED EXPECTED)
  message(FATAL_ERROR "check_version: CMD and EXPECTED are required")
endif()
execute_process(
  COMMAND ${CMD} --version
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "f29-retaliator --version exited ${rc}\n${err}")
endif()
string(STRIP "${out}" out)
if(NOT out STREQUAL "f29-retaliator ${EXPECTED}")
  message(FATAL_ERROR "expected 'f29-retaliator ${EXPECTED}'\ngot '${out}'")
endif()
