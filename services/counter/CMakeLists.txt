add_library(eos_counter STATIC
    src/counter.c
)

# The HAL declares eos_flash_*() only with this flag.
target_compile_definitions(eos_counter PRIVATE EOS_ENABLE_FLASH=1)

target_include_directories(eos_counter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${EoS_SOURCE_DIR}/include
)

target_link_libraries(eos_counter PUBLIC eos_hal eos_crypto)
