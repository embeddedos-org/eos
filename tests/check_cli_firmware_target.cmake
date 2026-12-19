# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
#
# `eos firmware <target>` builds only the RTOS targets <target> names.
#
# The filter skipped a target only if it had a core that did not match, so a
# target without a `core:` key was built whatever was asked for:
# `eos firmware zephyr` against a FreeRTOS-only config built the FreeRTOS
# firmware and exited 0. A name that matches no target has to fail instead.
#
# Inputs: EOS (path to the eos executable), WORK (a scratch directory).

if(NOT EOS OR NOT WORK)
    message(FATAL_ERROR "usage: cmake -DEOS=<eos> -DWORK=<dir> -P check_cli_firmware_target.cmake")
endif()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/eos.yaml"
"project:
  name: firmware-target
  version: 0.1.0
system:
  kind: rtos
  rtos:
    provider: freertos
    board: stm32h743
    output: firmware.bin
")

function(run_firmware target out_rc out_text)
    execute_process(
        COMMAND "${EOS}" firmware ${target} --dry-run --no-docs -c eos.yaml
        WORKING_DIRECTORY "${WORK}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err)
    set(${out_rc} "${rc}" PARENT_SCOPE)
    set(${out_text} "${out}${err}" PARENT_SCOPE)
endfunction()

# The provider's own name selects the core-less target.
run_firmware(freertos rc text)
if(NOT rc EQUAL 0 OR NOT text MATCHES "Provider: freertos")
    message(FATAL_ERROR "eos firmware freertos: expected the FreeRTOS target to build (exit ${rc}):\n${text}")
endif()

# Another provider's name selects nothing, and says so.
run_firmware(zephyr rc text)
if(text MATCHES "Provider: freertos")
    message(FATAL_ERROR "eos firmware zephyr built the FreeRTOS target:\n${text}")
endif()
if(rc EQUAL 0)
    message(FATAL_ERROR "eos firmware zephyr matched no target but exited 0:\n${text}")
endif()

file(REMOVE_RECURSE "${WORK}")
