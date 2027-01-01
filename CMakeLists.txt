cmake_minimum_required(VERSION 3.16)
project(EoS
    VERSION 0.5.0
    DESCRIPTION "EoS — Multi-platform embedded OS framework with runtime services"
    LANGUAGES C
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# One version for everything that prints one: the eos CLI banner and the
# sim/ boot banners include the generated eos/version.h.
if(NOT EoS_VERSION)
    message(FATAL_ERROR "project(EoS) has no VERSION: the eos banner and "
                        "eos/version.h need one")
endif()
set(EOS_GENERATED_INCLUDE_DIR "${EoS_BINARY_DIR}/generated")
configure_file(${EoS_SOURCE_DIR}/include/eos/version.h.in
               ${EOS_GENERATED_INCLUDE_DIR}/eos/version.h @ONLY)

if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    add_compile_options(/W3)
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra)
endif()

option(EOS_BUILD_TESTS "Build unit tests" OFF)
set(EOS_PLATFORM "linux" CACHE STRING "Target platform (linux|rtos)")
set(EOS_PRODUCT "" CACHE STRING "Target product profile (robot|vacuum|industrial|voice|aerospace|satellite|mobile|watch|adapter|gateway|medical|automotive|drone|iot|hmi|wearable|pos|printer|cockpit|banking|crypto_hw|telecom|diagnostic|telemedicine|ground_control|space_comm|plc|autonomous|infotainment|thermostat|security_cam|smart_home|xr_headset|computer|smart_tv|gaming|server|ai_edge|router|ev|fitness)")

# ====================================================================
# Product Configuration
# ====================================================================
if(EOS_PRODUCT)
    string(TOUPPER "${EOS_PRODUCT}" EOS_PRODUCT_UPPER)
    add_compile_definitions(EOS_PRODUCT_${EOS_PRODUCT_UPPER})
    message(STATUS "  Product: ${EOS_PRODUCT}")
else()
    message(STATUS "  Product: all (no product selected — full build)")
endif()

# ====================================================================
# Test feature flags
# ====================================================================
# Module sources are wrapped in #if EOS_ENABLE_<MODULE>, and
# include/eos/eos_config.h defaults every one of those to 0 unless a product
# profile sets it. Without a product, those translation units compile to
# nothing and the unit tests that exercise them fail to link.
#
# A test defining the flag for itself is not enough — the flag has to reach
# the *library* translation unit too, so it is set here, before any
# add_library() call, rather than in tests/CMakeLists.txt.
#
# This list is exactly the set the suite in tests/ covers. It does not turn on
# every EOS_ENABLE_* flag: the others have no test and enabling them would
# build code this gate cannot verify.
if(EOS_BUILD_TESTS AND NOT EOS_PRODUCT)
    add_compile_definitions(
        EOS_ENABLE_MULTICORE=1
        EOS_ENABLE_NET=1
        EOS_ENABLE_POWER=1
        EOS_ENABLE_OTA=1
        EOS_ENABLE_SENSOR=1
        EOS_ENABLE_FILESYSTEM=1
        EOS_ENABLE_MOTOR_CTRL=1
    )
    message(STATUS "  Test features: multicore net power ota sensor filesystem motor_ctrl")
endif()

# The GDB stub is compiled out by default (EOS_ENABLE_GDB_STUB defaults to 0
# in eos_config.h) and has no authentication, so no product build ever turns
# it on. The test suite exercises it (test_debug links eos_debug), so test
# builds enable it for the library translation unit itself -- a definition
# on the test target alone would not reach gdb_stub.c. This is deliberately
# NOT part of the block above: that block is skipped when a product is
# selected, and the vbox_test CI job builds with EOS_BUILD_TESTS=ON *and* a
# product, so test_debug would fail to link there. No product profile sets
# the flag, so enabling it for test builds overrides nothing.
if(EOS_BUILD_TESTS)
    add_compile_definitions(EOS_ENABLE_GDB_STUB=1)
endif()

# Global include for eos_config.h and product profiles
include_directories(
    ${EoS_SOURCE_DIR}/include
    ${EoS_SOURCE_DIR}
)

# ====================================================================
# HAL — Hardware Abstraction Layer
# ====================================================================
add_library(eos_hal STATIC
    hal/src/hal_common.c
    hal/src/hal_extended_stubs.c
)

# PR-EOS-10 (2026-12-03): the STM32F4 register-level Flash/DMA/WDT/RTC/
# ADC implementation in hal/src/hal_extended.c used to be excluded from
# every build, so the declared extended HAL was stubs on every target.
# It is compiled into libeos_hal on STM32F4 builds, and the stubs yield
# those five peripherals to it (EOS_HAL_EXTENDED_REAL) so the two
# translation units never define the same symbol. EOS_MCU_STM32F4 is
# also defined for this target: the ARM toolchain file sets it as a
# CMake variable, but nothing ever turned it into a compile definition,
# so hal_rtos.c's STM32F4 sections were dead under CMake too.
if(EOS_MCU_STM32F4)
    target_sources(eos_hal PRIVATE hal/src/hal_extended.c)
    target_compile_definitions(eos_hal PRIVATE
        EOS_MCU_STM32F4
        EOS_HAL_EXTENDED_REAL=1
    )
endif()

# Which backend source is compiled, and which one eos_hal_init() falls back to,
# have to be the same decision. hal_common.c used to make it independently with
# `#ifdef __linux__`, which disagrees with this condition on any non-Linux host
# build -- macOS compiles hal_linux.c here and then referenced
# eos_hal_rtos_register(), which is not in the library:
#
#   Undefined symbols: "_eos_hal_rtos_register", referenced from _eos_hal_init
#
# The build system knows which file it compiled, so it says so.
if((EOS_PLATFORM STREQUAL "linux" OR NOT CMAKE_CROSSCOMPILING) AND UNIX)
    target_sources(eos_hal PRIVATE hal/src/hal_linux.c)
    target_compile_definitions(eos_hal PRIVATE EOS_HAL_BACKEND_HOST)
elseif(WIN32)
    target_sources(eos_hal PRIVATE hal/src/hal_win32.c)
    target_compile_definitions(eos_hal PRIVATE EOS_HAL_BACKEND_WIN32)
else()
    target_sources(eos_hal PRIVATE hal/src/hal_rtos.c)
    target_compile_definitions(eos_hal PRIVATE EOS_HAL_BACKEND_RTOS)
endif()

target_include_directories(eos_hal PUBLIC
    ${EoS_SOURCE_DIR}/hal/include
    ${EoS_SOURCE_DIR}/include
)

# ====================================================================
# Kernel — Lightweight RTOS kernel + Multicore
# ====================================================================
add_library(eos_kernel STATIC
    kernel/src/task.c
    kernel/src/sync.c
    kernel/src/ipc.c
    kernel/src/multicore.c
    kernel/src/mem/heap.c
)

target_include_directories(eos_kernel PUBLIC
    ${EoS_SOURCE_DIR}/kernel/include
    ${EoS_SOURCE_DIR}/include
)

target_link_libraries(eos_kernel PUBLIC eos_hal)

# ====================================================================
# Driver Framework
# ====================================================================
add_library(eos_drivers STATIC
    drivers/src/driver_framework.c
    # GPGGA parser: driver-tier TU, built here (it was compiled by no
    # target before PR-EOS-9); the GPRMC parser stays in eos_gps and
    # both share eos_gps_data_t from include/eos/gps_data.h.
    drivers/src/gps_nmea.c
)

target_include_directories(eos_drivers PUBLIC
    ${EoS_SOURCE_DIR}/drivers/include
    ${EoS_SOURCE_DIR}/include
)

target_link_libraries(eos_drivers PUBLIC eos_hal)

# ====================================================================
# Core — OS config, logging, layers
# ====================================================================
add_subdirectory(core)

# ====================================================================
# Toolchains
# ====================================================================
add_subdirectory(toolchains)

# ====================================================================
# Systems — rootfs, image, firmware assembly
# ====================================================================
# The backend registry. firmware.c calls eos_backend_find() and
# eos_backend_find_by_type(), so eos_systems cannot link without it.
add_subdirectory(backends)
# The eos command-line tool. It links eos_backends and calls
# eos_backend_registry_init() plus each eos_backend_*_init(), so it could not
# be built until the registry was: cmd/ was in no add_subdirectory() either,
# and the binary the README tells users to run did not exist.
#
# Host-only, gated the same way services/pkg is. It is a build-system driver
# that runs on the developer's machine, and it is an *executable*: the
# Cortex-M4 toolchain file puts -specs=nosys.specs in CMAKE_C_FLAGS_INIT while
# the board file adds it to the link flags too, which is harmless for static
# libraries and fatal the moment something is linked --
#
#   arm-none-eabi-gcc: fatal error: nosys.specs: attempt to rename spec
#   'link_gcc_c_sequence' to already defined spec 'nosys_link_gcc_c_sequence'
#
# so a cross build must not try to link it.
if(NOT CMAKE_CROSSCOMPILING)
    add_subdirectory(cmd/eos)
endif()
add_subdirectory(systems)

# ====================================================================
# Services — crypto, security, os, linux, rtos, sensor, motor, ota, fs
# ====================================================================
add_subdirectory(services)
# services/pkg is the host-side .eapp package manager: it lists directories,
# spawns processes and waits on them, so it needs <dirent.h>, <unistd.h> and
# <sys/wait.h>. Bare-metal newlib has none of those -- <dirent.h> is a hard
# #error there -- so the eos_eapp target stays host-only, gated inside the
# subdirectory the same way net_posix.c is. The trust-anchor TU
# (eos_pkg_anchor.c) needs only eos_crypto and libc, so it builds for every
# target and the anchor decision gets cross-target compile coverage (#133).
add_subdirectory(services/pkg)
add_subdirectory(pkg)


# ====================================================================
# Debug - GDB stub, core dump handler
# ====================================================================
add_subdirectory(debug)

# ====================================================================
# Device Tree Parser
# ====================================================================
add_subdirectory(drivers/devicetree)

# ====================================================================
# Service Manager - daemon lifecycle
# ====================================================================
add_subdirectory(services/init)
# ====================================================================
# Power Management Framework
# ====================================================================
add_library(eos_power STATIC
    power/src/power.c
)

target_include_directories(eos_power PUBLIC
    ${EoS_SOURCE_DIR}/power/include
    ${EoS_SOURCE_DIR}/include
)

target_link_libraries(eos_power PUBLIC eos_hal)

# ====================================================================
# Networking Abstraction
# ====================================================================
add_library(eos_net STATIC
    net/src/net.c
    net/src/mqtt_codec.c
)

# ADR-014 point 3 — on a host OS the eNet API maps onto POSIX sockets.
#
# Gated on CMAKE_CROSSCOMPILING alone, deliberately not on the
# `EOS_PLATFORM STREQUAL "linux" OR ...` form used above for hal_linux.c:
# EOS_PLATFORM defaults to "linux" and a cross toolchain file does not change
# it, so that condition is true even for a Cortex-M build. hal_linux.c happens
# to survive that because it uses only portable headers; net_posix.c needs
# <netdb.h> and <sys/socket.h>, which bare-metal newlib does not have.
if(NOT CMAKE_CROSSCOMPILING AND UNIX)
    target_sources(eos_net PRIVATE net/src/net_posix.c)
    target_compile_definitions(eos_net PRIVATE EOS_NET_POSIX=1)
endif()

target_include_directories(eos_net PUBLIC
    ${EoS_SOURCE_DIR}/net/include
    ${EoS_SOURCE_DIR}/include
)

target_link_libraries(eos_net PUBLIC eos_hal)

# ====================================================================
# Tests
# ====================================================================
if(EOS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ====================================================================
# Documentation
# ====================================================================
find_package(Doxygen QUIET)
if(DOXYGEN_FOUND)
    add_custom_target(docs
        COMMAND ${DOXYGEN_EXECUTABLE} ${EoS_SOURCE_DIR}/Doxyfile
        WORKING_DIRECTORY ${EoS_SOURCE_DIR}
        COMMENT "Generating API documentation with Doxygen"
        VERBATIM
    )
    message(STATUS "  Docs:  ON  (doxygen found)")
else()
    message(STATUS "  Docs:  OFF (doxygen not found)")
endif()

message(STATUS "--------------------------------------------")
message(STATUS "EoS v${PROJECT_VERSION} — Embedded OS Framework")
message(STATUS "  Platform: ${EOS_PLATFORM}")
message(STATUS "  Tests:    ${EOS_BUILD_TESTS}")
message(STATUS "--------------------------------------------")
