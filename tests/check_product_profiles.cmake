# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
#
# Every product profile under products/ must be reachable from
# include/eos/eos_config.h.
#
# -DEOS_PRODUCT=<name> only defines EOS_PRODUCT_<NAME>; the profile's feature
# flags take effect only if eos_config.h maps that macro to
# products/<name>.h. Six profiles (cast_device, desktop, home_camera,
# iptv_stb, smart_speaker, tv_os) had a header but no entry in that chain, so
# selecting one compiled with every EOS_ENABLE_* flag at its default of 0 --
# no networking, no OTA, no filesystem -- and nothing said so.
#
# For each products/<name>.h this check requires, in eos_config.h,
#   #elif defined(EOS_PRODUCT_<NAME>)   (or #if for the first entry)
# immediately followed by
#   #include "products/<name>.h"
#
# cmake -DROOT=<source dir> -P check_product_profiles.cmake

cmake_minimum_required(VERSION 3.16)

if(NOT ROOT)
    message(FATAL_ERROR "usage: cmake -DROOT=<source dir> -P check_product_profiles.cmake")
endif()

file(READ "${ROOT}/include/eos/eos_config.h" _cfg)
file(GLOB _profiles RELATIVE "${ROOT}/products" "${ROOT}/products/*.h")
list(SORT _profiles)

if(NOT _profiles)
    message(FATAL_ERROR "no product profiles found under ${ROOT}/products")
endif()

set(_missing "")
foreach(_file IN LISTS _profiles)
    string(REGEX REPLACE "\\.h$" "" _name "${_file}")
    string(TOUPPER "${_name}" _upper)
    set(_re "#(el)?if defined\\(EOS_PRODUCT_${_upper}\\)[ \t]*\r?\n#include \"products/${_name}\\.h\"")
    if(NOT _cfg MATCHES "${_re}")
        list(APPEND _missing "${_name}")
    endif()
endforeach()

if(_missing)
    string(REPLACE ";" ", " _missing_text "${_missing}")
    message(FATAL_ERROR
        "product profiles not reachable from include/eos/eos_config.h: "
        "${_missing_text}")
endif()

list(LENGTH _profiles _count)
message(STATUS "all ${_count} product profiles are reachable from eos_config.h")
