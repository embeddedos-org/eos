# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
#
# Configuring with an EOS_PLATFORM other than "linux" or "rtos" must fail.
#
# EOS_PLATFORM is read only as `EOS_PLATFORM STREQUAL "linux"`, so any other
# value -- a typo such as "linx", or "Linux" -- quietly meant "rtos": a cross
# build for a Linux target compiled hal_rtos.c instead of hal_linux.c and
# configure said nothing.
#
# This configures the source tree once per value in a scratch directory and
# requires: the unknown values fail with a message naming the valid ones, and
# "rtos" still configures.
#
# cmake -DROOT=<source dir> -DBINARY=<build dir> -DGENERATOR=<generator>
#       -DCC=<C compiler> -P check_platform_values.cmake

cmake_minimum_required(VERSION 3.16)

foreach(_var ROOT BINARY GENERATOR CC)
    if(NOT ${_var})
        message(FATAL_ERROR "usage: cmake -DROOT=<src> -DBINARY=<build> "
                            "-DGENERATOR=<gen> -DCC=<cc> -P check_platform_values.cmake")
    endif()
endforeach()

set(_scratch "${BINARY}/check_platform_values")
set(_failures "")

function(_configure value out_result out_output)
    file(REMOVE_RECURSE "${_scratch}")
    execute_process(
        COMMAND ${CMAKE_COMMAND} -S "${ROOT}" -B "${_scratch}" -G "${GENERATOR}"
                "-DCMAKE_C_COMPILER=${CC}" "-DEOS_PLATFORM=${value}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    set(${out_result} "${_rc}" PARENT_SCOPE)
    set(${out_output} "${_out}${_err}" PARENT_SCOPE)
endfunction()

foreach(_bad linx Linux RTOS)
    _configure("${_bad}" _rc _output)
    if(_rc EQUAL 0)
        list(APPEND _failures "EOS_PLATFORM=${_bad} configured successfully")
    elseif(NOT _output MATCHES "EOS_PLATFORM")
        list(APPEND _failures "EOS_PLATFORM=${_bad} failed without naming EOS_PLATFORM")
    endif()
endforeach()

_configure(rtos _rc _output)
if(NOT _rc EQUAL 0)
    list(APPEND _failures "EOS_PLATFORM=rtos no longer configures:\n${_output}")
endif()

file(REMOVE_RECURSE "${_scratch}")

if(_failures)
    string(REPLACE ";" "\n  " _text "${_failures}")
    message(FATAL_ERROR "EOS_PLATFORM validation:\n  ${_text}")
endif()
message(STATUS "unknown EOS_PLATFORM values are refused; rtos configures")
