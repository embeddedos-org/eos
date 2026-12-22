cmake_minimum_required(VERSION 3.16)
project(multicore-amp LANGUAGES C)

get_filename_component(EOS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

# The example uses the multicore API (eos_spinlock_t, eos_shmem_create,
# eos_ipi_send, ...), which kernel/include/eos/multicore.h declares only under
# EOS_ENABLE_MULTICORE. That flag defaults to 0 in include/eos/eos_config.h
# and the iot profile the README selects does not set it; a
# -DEOS_ENABLE_MULTICORE=1 on the cmake command line only sets a cache
# variable, never the macro, so main.c failed at line 26 with "unknown type
# name 'eos_spinlock_t'". Same fix as ble-sensor (#406): define it before
# add_subdirectory() so it reaches the library translation units too.
add_compile_definitions(EOS_ENABLE_MULTICORE=1)

add_subdirectory(${EOS_ROOT} ${CMAKE_BINARY_DIR}/eos)

# Compile-only on the host: there is no host port for eos_kernel, so no
# kernel example links on the host (undefined eos_port_* symbols). As for
# ble-sensor and secure-ota, the object library keeps main.c compiling; a
# real binary links only once a port is provided for the target.
add_library(multicore-amp OBJECT main.c)
target_link_libraries(multicore-amp PRIVATE eos_hal eos_kernel)
target_include_directories(multicore-amp PRIVATE
    ${EOS_ROOT}/hal/include
    ${EOS_ROOT}/kernel/include
    ${EOS_ROOT}/include
)
