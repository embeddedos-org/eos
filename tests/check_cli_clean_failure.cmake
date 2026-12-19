# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
#
# `eos clean` exits non-zero when it cannot remove the build directory.
#
# It used to log "Clean returned non-zero" as a warning and exit 0, so
# `eos clean && eos build` went on to build on top of the artifacts the
# clean had left behind.
#
# The failure injected here is the one eos_rmtree_win32() documents: a
# child whose path does not fit in MAX_PATH is an error, not a truncated
# name. Windows only -- on POSIX `rm -rf` removes such a tree.
#
# Inputs: EOS (path to the eos executable), WORK (a scratch directory).

if(NOT EOS OR NOT WORK)
    message(FATAL_ERROR "usage: cmake -DEOS=<eos> -DWORK=<dir> -P check_cli_clean_failure.cmake")
endif()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/eos.yaml"
"project:
  name: clean-failure
  version: 0.1.0
workspace:
  build_dir: stale
")

# More than MAX_PATH (260) characters below the build directory.
string(REPEAT "d" 100 seg)
set(deep "${WORK}/stale/${seg}/${seg}/${seg}")
file(WRITE "${deep}/artifact.o" "stale\n")
if(NOT EXISTS "${deep}/artifact.o")
    message(FATAL_ERROR "could not create the long path to clean")
endif()

execute_process(
    COMMAND "${EOS}" clean -c eos.yaml
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)

set(left_behind FALSE)
if(EXISTS "${deep}/artifact.o")
    set(left_behind TRUE)
endif()
file(REMOVE_RECURSE "${WORK}")

if(NOT left_behind)
    message(FATAL_ERROR "the build directory was removed; this test needs a clean that fails")
endif()
if(rc EQUAL 0)
    message(FATAL_ERROR "eos clean left the build directory behind but exited 0:\n${out}${err}")
endif()
