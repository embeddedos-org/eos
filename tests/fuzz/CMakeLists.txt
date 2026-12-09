# EoS Fuzz Testing Targets
#
# Build with: CC=clang cmake -B build/fuzz -DEOS_ENABLE_FUZZING=ON \
#                 -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
#             cmake --build build/fuzz --target fuzz_sha256 fuzz_aes \
#                 fuzz_devicetree fuzz_ota_header fuzz_mqtt_decode
# Run:        ./build/fuzz/tests/fuzz/fuzz_sha256 -max_total_time=60
#
# tests/ is only added with EOS_BUILD_TESTS=ON, so that flag is required.
# The root CMakeLists.txt instruments every library with
# -fsanitize=fuzzer-no-link,address,undefined when EOS_ENABLE_FUZZING is on;
# the flags below add the libFuzzer driver to the harnesses.

option(EOS_ENABLE_FUZZING "Build libFuzzer fuzz targets" OFF)

if(EOS_ENABLE_FUZZING)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(WARNING "Fuzzing requires Clang — skipping fuzz targets")
        return()
    endif()

    set(FUZZ_FLAGS "-fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer")

    add_executable(fuzz_sha256 fuzz_sha256.c)
    target_link_libraries(fuzz_sha256 PRIVATE eos_crypto)
    set_target_properties(fuzz_sha256 PROPERTIES
        COMPILE_FLAGS "${FUZZ_FLAGS}"
        LINK_FLAGS "${FUZZ_FLAGS}"
    )

    add_executable(fuzz_aes fuzz_aes.c)
    target_link_libraries(fuzz_aes PRIVATE eos_crypto)
    set_target_properties(fuzz_aes PROPERTIES
        COMPILE_FLAGS "${FUZZ_FLAGS}"
        LINK_FLAGS "${FUZZ_FLAGS}"
    )

    add_executable(fuzz_devicetree fuzz_devicetree.c)
    target_link_libraries(fuzz_devicetree PRIVATE eos_devicetree)
    set_target_properties(fuzz_devicetree PROPERTIES
        COMPILE_FLAGS "${FUZZ_FLAGS}"
        LINK_FLAGS "${FUZZ_FLAGS}"
    )

    add_executable(fuzz_ota_header fuzz_ota_header.c)
    target_link_libraries(fuzz_ota_header PRIVATE eos_ota)
    set_target_properties(fuzz_ota_header PROPERTIES
        COMPILE_FLAGS "${FUZZ_FLAGS}"
        LINK_FLAGS "${FUZZ_FLAGS}"
    )

    add_executable(fuzz_mqtt_decode fuzz_mqtt_decode.c)
    target_link_libraries(fuzz_mqtt_decode PRIVATE eos_net)
    target_include_directories(fuzz_mqtt_decode PRIVATE ${EoS_SOURCE_DIR}/net/src)
    set_target_properties(fuzz_mqtt_decode PROPERTIES
        COMPILE_FLAGS "${FUZZ_FLAGS}"
        LINK_FLAGS "${FUZZ_FLAGS}"
    )

    message(STATUS "  Fuzz targets: fuzz_sha256, fuzz_aes, fuzz_devicetree, fuzz_ota_header, fuzz_mqtt_decode")
endif()
