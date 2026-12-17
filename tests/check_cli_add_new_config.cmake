# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
#
# `eos add` into a config file that does not exist yet must write a config
# eos can load: the package has to land under a top-level `packages:` key.
# Runs `eos -c <CONFIG> add zlib` with CONFIG removed first, then
# `eos -c <CONFIG> info`, and requires the package to be loaded.
#
# cmake -DEOS=<path to eos> -DCONFIG=<scratch path> -P check_cli_add_new_config.cmake

foreach(var EOS CONFIG)
    if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
        message(FATAL_ERROR "check_cli_add_new_config: ${var} is not set")
    endif()
endforeach()

get_filename_component(dir "${CONFIG}" DIRECTORY)
file(MAKE_DIRECTORY "${dir}")
file(REMOVE "${CONFIG}")

execute_process(
    COMMAND "${EOS}" -c "${CONFIG}" add zlib
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "eos add failed (${rc}):\n${out}${err}")
endif()

file(READ "${CONFIG}" written)
if(NOT written MATCHES "(^|\n)packages:")
    message(FATAL_ERROR "eos add wrote no top-level 'packages:' key:\n${written}")
endif()

execute_process(
    COMMAND "${EOS}" -c "${CONFIG}" info
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "eos info failed (${rc}) on the config eos add wrote:\n${out}${err}")
endif()
if(NOT "${out}${err}" MATCHES "Packages \\(1\\)")
    message(FATAL_ERROR "eos info did not load the added package:\n${out}${err}")
endif()
