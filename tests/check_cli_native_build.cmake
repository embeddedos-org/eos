# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
#
# "eos build" with no toolchain.target is a native build. The CLI used to
# hand the detected host triple (x86_64-linux-gnu, x86_64-pc-windows-msvc)
# to the backends, and the CMake backend passed it as
# -DCMAKE_TOOLCHAIN_FILE=<triple>, so every CMake package failed with
# "Could not find toolchain file". Builds one CMake package in a scratch
# project and checks the configure command that was logged. The command is
# logged before it runs, so the check does not depend on Ninja or a
# compiler being installed.
#
# cmake -DEOS=<eos binary> -DWORK=<scratch dir> -P check_cli_native_build.cmake

foreach(var EOS WORK)
    if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
        message(FATAL_ERROR "check_cli_native_build: ${var} is not set")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/.eos/build/src/hello-1.0")
file(WRITE "${WORK}/.eos/build/src/hello-1.0/CMakeLists.txt"
     "cmake_minimum_required(VERSION 3.16)\nproject(hello NONE)\n")
file(WRITE "${WORK}/eos.yaml"
"project:
  name: native-build-check
  version: 0.1.0

workspace:
  build_dir: .eos/build

packages:
  - name: hello
    version: 1.0
    build:
      type: cmake
")

execute_process(
    COMMAND "${EOS}" build
    WORKING_DIRECTORY "${WORK}"
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    RESULT_VARIABLE rc)
set(all "${out}${err}")

if(NOT all MATCHES "CMake configure: cmake -S")
    message(FATAL_ERROR "check_cli_native_build: no CMake configure ran:\n${all}")
endif()
if(all MATCHES "CMAKE_TOOLCHAIN_FILE")
    message(FATAL_ERROR "check_cli_native_build: a native build passed a "
                        "toolchain file to CMake:\n${all}")
endif()
file(REMOVE_RECURSE "${WORK}")
message(STATUS "check_cli_native_build: native configure passes no toolchain file")
