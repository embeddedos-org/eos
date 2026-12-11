cmake_minimum_required(VERSION 3.16)
project(ble-sensor LANGUAGES C)

get_filename_component(EOS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

# The example uses the BLE HAL (eos_ble_config_t, eos_ble_init, ...), which
# hal/include/eos/hal_extended.h declares only under EOS_ENABLE_BLE. That
# flag defaults to 0 in include/eos/eos_config.h and this example selects no
# product profile, so without this the build fails at main.c:119 with
# "unknown type name 'eos_ble_config_t'" (#406). The definition must come
# before add_subdirectory(): it has to reach the eos library translation
# units (hal_extended_stubs.c) as well as this example's own main.c.
add_compile_definitions(EOS_ENABLE_BLE=1)

add_subdirectory(${EOS_ROOT} ${CMAKE_BINARY_DIR}/eos)

# Compile-only on the host: there is no host port for eos_kernel (only
# kernel/src/arch/arm_cm and kernel/src/arch/xtensa_lx6, neither wired into
# any CMake target), so no kernel example links on the host -- the link
# would fail on the undefined eos_port_* symbols. This is the same shape
# tests/CMakeLists.txt uses for the secure-ota example (example_secure_ota):
# the object library keeps main.c compiling, and a real binary links only
# once a port is provided for the target. Do not "fix" the missing binary
# with stub port functions: eos_kernel_start() never returns by design, so
# a stub port would build a binary that hangs after "Starting kernel..."
# without ever running the sensor task.
add_library(ble-sensor OBJECT main.c)
target_link_libraries(ble-sensor PRIVATE eos_hal eos_kernel eos_crypto)
target_include_directories(ble-sensor PRIVATE
    ${EOS_ROOT}/hal/include
    ${EOS_ROOT}/kernel/include
    ${EOS_ROOT}/services/crypto/include
    ${EOS_ROOT}/include
)
