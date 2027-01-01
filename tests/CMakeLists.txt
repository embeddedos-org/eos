# ---------------------------------------------------------------------------
# Assertions must be live in test binaries.
#
# These suites express nearly every check as assert(). CI configures
# -DCMAKE_BUILD_TYPE=Release, Release defines NDEBUG, and NDEBUG deletes
# assert() together with the expression inside it -- so 684 assertions across
# 16 files compiled to nothing and every one of those tests passed by
# reaching the end of main().
#
# That is not theoretical: test_net wrapped its connect/send calls in
# assert(), so under Release no client ever connected, the echo thread blocked
# in accept() forever, and the suite hung until ctest killed it.
#
# Stripping NDEBUG from test targets only -- not from the libraries under
# test, which stay exactly as CI builds them for release -- keeps every
# existing assert() meaningful without rewriting 684 call sites.
# ---------------------------------------------------------------------------
if(MSVC)
    foreach(config RELEASE RELWITHDEBINFO MINSIZEREL)
        string(REPLACE "/DNDEBUG" "" CMAKE_C_FLAGS_${config}
               "${CMAKE_C_FLAGS_${config}}")
    endforeach()
    add_compile_options("/FI${CMAKE_CURRENT_SOURCE_DIR}/assertions_enabled.h")
else()
    add_compile_options(-UNDEBUG)
    add_compile_options(-include "${CMAKE_CURRENT_SOURCE_DIR}/assertions_enabled.h")
endif()

# ---------------------------------------------------------------------------
# A check macro that is not declared is not a check.
#
# test_net.c called assert() with no <assert.h>: `assert` became an implicit
# declaration, so the file did not compile on Clang >= 15 and did not link on
# any toolchain (undefined reference to `assert`). ctest reported the whole
# suite as Not Run.
#
# gcc-12, which the CI test job uses, only warns about an implicit
# declaration, so nothing failed at the point the mistake was introduced.
# Promoting it to an error here catches the next one at the same place.
#
# Test targets only, and only for the compiler families that spell the flag
# this way -- MSVC uses /we4013 and nightly.yml builds these tests on
# windows-latest. Mirrors the guard at CMakeLists.txt:14.
# ---------------------------------------------------------------------------
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Werror=implicit-function-declaration)
endif()

# EoS Unit Tests
# --- test_toolchain_path_overflow: reject truncated target descriptor paths ---
add_executable(test_toolchain_path_overflow test_toolchain_path_overflow.c)
target_include_directories(test_toolchain_path_overflow PRIVATE
    ${EoS_SOURCE_DIR}/core/include)
target_link_libraries(test_toolchain_path_overflow PRIVATE eos_toolchains)
add_test(NAME test_toolchain_path_overflow COMMAND test_toolchain_path_overflow)

# --- test_esp32_adc_cal: ESP32 ADC eFuse calibration against ESP-IDF's values ---
add_executable(test_esp32_adc_cal test_esp32_adc_cal.c)
target_include_directories(test_esp32_adc_cal PRIVATE
    ${EoS_SOURCE_DIR}/boards/esp32 ${EoS_SOURCE_DIR}/hal/src/hal_esp32
    ${EoS_SOURCE_DIR}/hal/include)
add_test(NAME test_esp32_adc_cal COMMAND test_esp32_adc_cal)

# --- test_stm32f4_gpio_bounds: STM32F4 GPIO driver against fake registers ---
add_executable(test_stm32f4_gpio_bounds test_stm32f4_gpio_bounds.c)
add_test(NAME test_stm32f4_gpio_bounds COMMAND test_stm32f4_gpio_bounds)

# --- test_board_configs: Board YAML schema shape ---
add_executable(test_board_configs test_board_configs.c)
add_test(NAME test_board_configs COMMAND test_board_configs boards)
set_tests_properties(test_board_configs PROPERTIES
    WORKING_DIRECTORY ${EoS_SOURCE_DIR}
)

# --- test_stm32f4_uart_timer_args: STM32F4 UART/timer drivers, fake registers ---
add_executable(test_stm32f4_uart_timer_args test_stm32f4_uart_timer_args.c)
add_test(NAME test_stm32f4_uart_timer_args COMMAND test_stm32f4_uart_timer_args)

# --- test_os_adapter: OS abstraction layer and its adapters ---
add_executable(test_os_adapter test_os_adapter.c)
target_link_libraries(test_os_adapter PRIVATE eos_compat)
add_test(NAME test_os_adapter COMMAND test_os_adapter)

# --- test_touch_evdev: Linux evdev touch backend (needs <linux/input.h>) ---
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(test_touch_evdev test_touch_evdev.c)
    target_include_directories(test_touch_evdev PRIVATE
        ${EoS_SOURCE_DIR}/hal/include)
    # hal_extended.h declares the touch types only with this on.
    target_compile_definitions(test_touch_evdev PRIVATE EOS_ENABLE_TOUCH=1)
    add_test(NAME test_touch_evdev COMMAND test_touch_evdev)
endif()

# --- test_config: OS configuration ---
add_executable(test_config test_config.c)
target_link_libraries(test_config PRIVATE eos_core)
add_test(NAME test_config COMMAND test_config)

# --- test_config_size: EosConfig size-budget guard (#148) ---
add_executable(test_config_size test_config_size.c)
target_link_libraries(test_config_size PRIVATE eos_core)
add_test(NAME test_config_size COMMAND test_config_size)

# --- test_config_headers: both config headers in one translation unit (#260) ---
# eos/config.h and eos/eos_config.h shared an include guard; this is the
# first translation unit that needs both. A compile-time test: eos_core gives
# core/include, the root include_directories() gives include/.
add_executable(test_config_headers test_config_headers.c)
target_link_libraries(test_config_headers PRIVATE eos_core)
add_test(NAME test_config_headers COMMAND test_config_headers)

# --- test_cache: cache marker validation (#205) ---
# Implementation is core/src/cache.c, which lives in eos_core.
add_executable(test_cache test_cache.c)
target_link_libraries(test_cache PRIVATE eos_core)
add_test(NAME test_cache COMMAND test_cache)

# --- test_scheduler_cache_key: the cache key against oversized options ---
# #includes core/src/scheduler.c to reach its static compute_cache_key(), the
# same way test_ed25519_canonical_s.c reaches ed25519_verify.c's -- so that
# source is not listed here. eos_core is still linked for the cache/graph
# helpers the included unit calls: a static archive contributes only the
# objects needed for still-undefined symbols, and scheduler.c.o is not one of
# them because the test object already defines everything in it.
add_executable(test_scheduler_cache_key test_scheduler_cache_key.c)
# eos_backends supplies eos_backend_find_by_type(), which the included
# scheduler.c calls from eos_scheduler_execute().
target_link_libraries(test_scheduler_cache_key PRIVATE eos_backends eos_core)
add_test(NAME test_scheduler_cache_key COMMAND test_scheduler_cache_key)

# --- test_log: a truncated log line keeps its newline ---
add_executable(test_log test_log.c)
target_link_libraries(test_log PRIVATE eos_core)
add_test(NAME test_log COMMAND test_log)

# --- test_graph: Dependency graph ---
add_executable(test_graph test_graph.c)
target_link_libraries(test_graph PRIVATE eos_core)
add_test(NAME test_graph COMMAND test_graph)

# --- test_hal: Hardware abstraction layer ---
add_executable(test_hal test_hal.c)
target_link_libraries(test_hal PRIVATE eos_hal)
add_test(NAME test_hal COMMAND test_hal)

# --- test_kernel: RTOS kernel (tasks, sync, IPC) ---
add_executable(test_kernel test_kernel.c)
target_link_libraries(test_kernel PRIVATE eos_kernel)
add_test(NAME test_kernel COMMAND test_kernel)

# --- test_priority_inherit: Mutex priority inheritance ---
add_executable(test_priority_inherit test_priority_inherit.c)
target_link_libraries(test_priority_inherit PRIVATE eos_kernel)
add_test(NAME test_priority_inherit COMMAND test_priority_inherit)

# --- test_heap: Kernel allocator and overflow handling ---
add_executable(test_heap test_heap.c)
target_link_libraries(test_heap PRIVATE eos_kernel)
add_test(NAME test_heap COMMAND test_heap)

# --- test_datacenter: RAID bookkeeping in the datacenter service ---
add_executable(test_datacenter test_datacenter.c)
target_link_libraries(test_datacenter PRIVATE eos_datacenter)
add_test(NAME test_datacenter COMMAND test_datacenter)

# --- test_multicore: Multicore framework ---
add_executable(test_multicore test_multicore.c)
target_link_libraries(test_multicore PRIVATE eos_kernel)
add_test(NAME test_multicore COMMAND test_multicore)

# --- test_linux_ipc_defaults: sockets and SysV queues work at default sizes ---
# #includes the emulation source: eos_linux_ipc is off by default. Not MSVC:
# nothing builds this layer there yet.
if(NOT MSVC)
    add_executable(test_linux_ipc_defaults test_linux_ipc_defaults.c)
    target_include_directories(test_linux_ipc_defaults PRIVATE
        ${EoS_SOURCE_DIR}/services/linux_ipc/include)
    target_link_libraries(test_linux_ipc_defaults PRIVATE eos_kernel eos_hal)
    add_test(NAME test_linux_ipc_defaults COMMAND test_linux_ipc_defaults)
endif()

# --- test_drivers: Driver framework ---
add_executable(test_drivers test_drivers.c)
target_link_libraries(test_drivers PRIVATE eos_drivers)
add_test(NAME test_drivers COMMAND test_drivers)

# --- test_linux_ipc_recv_len: recv returns the length that was sent ---
# #includes the emulation source: eos_linux_ipc is off by default. Not MSVC:
# nothing builds this layer there yet.
if(NOT MSVC)
    add_executable(test_linux_ipc_recv_len test_linux_ipc_recv_len.c)
    target_include_directories(test_linux_ipc_recv_len PRIVATE
        ${EoS_SOURCE_DIR}/services/linux_ipc/include)
    target_link_libraries(test_linux_ipc_recv_len PRIVATE eos_kernel eos_hal)
    add_test(NAME test_linux_ipc_recv_len COMMAND test_linux_ipc_recv_len)
endif()

# --- test_crypto: SHA-256, CRC32 ---
add_executable(test_crypto test_crypto.c)
target_link_libraries(test_crypto PRIVATE eos_crypto)
add_test(NAME test_crypto COMMAND test_crypto)

# --- test_crypto_aes: AES-128/192/256 ECB + CBC, NIST FIPS-197 / SP 800-38A ---
add_executable(test_crypto_aes test_crypto_aes.c)
target_link_libraries(test_crypto_aes PRIVATE eos_crypto)
add_test(NAME test_crypto_aes COMMAND test_crypto_aes)

# --- test_crypto_ecc: ECC point arithmetic and ECDSA ---
add_executable(test_crypto_ecc test_crypto_ecc.c)
target_link_libraries(test_crypto_ecc PRIVATE eos_crypto)
add_test(NAME test_crypto_ecc COMMAND test_crypto_ecc)

# --- test_crypto_rsa: RSA modular exponentiation and verify ---
add_executable(test_crypto_rsa test_crypto_rsa.c)
target_link_libraries(test_crypto_rsa PRIVATE eos_crypto)
add_test(NAME test_crypto_rsa COMMAND test_crypto_rsa)

# --- test_crypto_ed25519_loworder: reject keys outside the prime-order subgroup ---
add_executable(test_crypto_ed25519_loworder test_crypto_ed25519_loworder.c)
target_link_libraries(test_crypto_ed25519_loworder PRIVATE eos_crypto)
add_test(NAME test_crypto_ed25519_loworder COMMAND test_crypto_ed25519_loworder)

# --- test_pkg_anchor_usable: the trust-anchor decision, minus the host-only deps ---
# test_pkg_trust_anchor proves the full package-signing path but links the whole
# host-only eos_eapp library, so it cannot build for cross targets (#133). The
# anchor decision itself lives in eos_pkg_anchor.c, which needs only eos_crypto
# and libc -- this suite links just that and is registered unconditionally, the
# same as the low-order suite above.
add_executable(test_pkg_anchor_usable test_pkg_anchor_usable.c)
target_link_libraries(test_pkg_anchor_usable PRIVATE eos_pkg_anchor eos_crypto)
add_test(NAME test_pkg_anchor_usable COMMAND test_pkg_anchor_usable)

# --- test_ed25519_canonical_s: the [0, L) boundary, reached directly ---
# The corpus cannot reach this boundary: through the public API, S == L and
# a failed group equation are both simply 0.
# The test #includes ed25519_verify.c to reach its static, so that source is
# not listed here. eos_crypto is still linked for the ge_*/sha512 helpers the
# included unit calls: a static archive contributes only the objects needed
# for still-undefined symbols, and ed25519_verify.c.o is not one of them
# because the test object already defines everything in it.
add_executable(test_ed25519_canonical_s test_ed25519_canonical_s.c)
target_include_directories(test_ed25519_canonical_s PRIVATE
    ${EoS_SOURCE_DIR}/services/crypto/include
    ${EoS_SOURCE_DIR}/services/crypto/src)
target_link_libraries(test_ed25519_canonical_s PRIVATE eos_crypto)
add_test(NAME test_ed25519_canonical_s COMMAND test_ed25519_canonical_s)

# --- test_ed25519_contract: the corpus shared byte-for-byte with eBoot ---
# tests/vectors/ed25519_contract_vectors.h is committed, not generated at
# build time. What the signature verifier was tested against belongs in the
# repository: from a tag you should be able to see which 76 vectors ran.
#
# Generating it also created a shadowing hazard -- CMAKE_CURRENT_SOURCE_DIR
# came first on the include path, so a stale tests/vectors/ copy in the
# working tree silently won over the generated one, and the PR body's own
# re-derivation command wrote to exactly that path. And it made Python 3 a
# hard configure-time dependency of a pure-C test suite.
#
# The reason it was generated -- two repos holding the same file and keeping
# it in step by hand -- is what the digest pinned in test_ed25519_contract.c
# now handles: neither copy can change without failing.
add_executable(test_ed25519_contract test_ed25519_contract.c)
target_link_libraries(test_ed25519_contract PRIVATE eos_crypto)
target_include_directories(test_ed25519_contract PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_ed25519_contract COMMAND test_ed25519_contract)

# --- test_ed25519_rfc8032_kat: keygen and signing are bit-exact ---
# The contract corpus pins what the verifier accepts; this pins what the
# signer emits, so a change to the ref10 field/scalar arithmetic that broke
# both sides alike cannot round-trip its way to green.
add_executable(test_ed25519_rfc8032_kat test_ed25519_rfc8032_kat.c)
target_link_libraries(test_ed25519_rfc8032_kat PRIVATE eos_crypto)
target_include_directories(test_ed25519_rfc8032_kat PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_ed25519_rfc8032_kat COMMAND test_ed25519_rfc8032_kat)

# --- test_crypto_sha512: SHA-512 against NIST vectors ---
add_executable(test_crypto_sha512 test_crypto_sha512.c)
target_link_libraries(test_crypto_sha512 PRIVATE eos_crypto)
add_test(NAME test_crypto_sha512 COMMAND test_crypto_sha512)

# --- test_mpu_validate: MPU region programmability ---
# Landed with the fix it guards (#109) and lost its registration to a merge,
# so the six cases stopped being compiled while the file stayed in the tree.
add_executable(test_mpu_validate test_mpu_validate.c)
target_link_libraries(test_mpu_validate PRIVATE eos_rtos_security)
add_test(NAME test_mpu_validate COMMAND test_mpu_validate)

# --- test_rtos_acl: deny rules apply to any overlapping request ---
add_executable(test_rtos_acl test_rtos_acl.c)
target_link_libraries(test_rtos_acl PRIVATE eos_rtos_security)
add_test(NAME test_rtos_acl COMMAND test_rtos_acl)

# --- test_e2e: kernel boot-to-task end-to-end path ---
add_executable(test_e2e test_e2e.c)
target_link_libraries(test_e2e PRIVATE eos_kernel)
add_test(NAME test_e2e COMMAND test_e2e)

# --- test_hal_stm32f4: STM32F4 peripheral register behaviour ---
# Builds on the host against the simulated register block; it needed only the
# board header directory on the include path, which is why it never ran.
add_executable(test_hal_stm32f4 test_hal_stm32f4.c)
target_include_directories(test_hal_stm32f4 PRIVATE
    ${EoS_SOURCE_DIR}/boards/stm32f407_discovery)
target_link_libraries(test_hal_stm32f4 PRIVATE eos_hal)
add_test(NAME test_hal_stm32f4 COMMAND test_hal_stm32f4)

# --- test_hal_no_driver: the RTOS backend on an MCU it has no drivers for ---
# hal_rtos.c compiles to nothing on a hosted platform, so its own copy here is
# built without __linux__, which hal.h takes for one, and without
# EOS_MCU_STM32F4. Only GCC and Clang take -U this way.
if(NOT MSVC)
    add_executable(test_hal_no_driver test_hal_no_driver.c
        ${EoS_SOURCE_DIR}/hal/src/hal_rtos.c)
    set_source_files_properties(${EoS_SOURCE_DIR}/hal/src/hal_rtos.c PROPERTIES
        COMPILE_OPTIONS "-U__linux__;-UEOS_MCU_STM32F4")
    target_link_libraries(test_hal_no_driver PRIVATE eos_hal)
    add_test(NAME test_hal_no_driver COMMAND test_hal_no_driver)
endif()

# --- test_shell_cmd: the checked command builder, and every backend through it ---
add_executable(test_shell_cmd test_shell_cmd.c)
target_link_libraries(test_shell_cmd PRIVATE eos_backends eos_core)
add_test(NAME test_shell_cmd COMMAND test_shell_cmd)

# --- test_firmware: firmware build graph over the backend registry ---
# Could not link while backends/ was outside the build: eos_systems
# calls eos_backend_find() and nothing defined it. eos_backends is not
# named here -- eos_systems declares that dependency itself now, so it
# arrives transitively.
add_executable(test_firmware test_firmware.c)
target_link_libraries(test_firmware PRIVATE eos_systems eos_core)
add_test(NAME test_firmware COMMAND test_firmware)

# --- test_backend_install: install backends must not report EOS_OK when the
# copy moved nothing (issue #166). Negative tests fail against the old
# "|| true" tails; positive tests pin the artifact contracts. ---
add_executable(test_backend_install test_backend_install.c)
target_link_libraries(test_backend_install PRIVATE eos_backends eos_core)
add_test(NAME test_backend_install COMMAND test_backend_install)

# --- test_security: Keystore, ACL ---
add_executable(test_security test_security.c)
target_link_libraries(test_security PRIVATE eos_security eos_crypto)
add_test(NAME test_security COMMAND test_security)

# --- test_os_services: Watchdog, audit ---
add_executable(test_os_services test_os_services.c)
# For os_services_test_hook.h, the internal seam that substitutes the
# watchdog clock. Deliberately not in services/os/include: it is not API.
target_include_directories(test_os_services PRIVATE
    ${EoS_SOURCE_DIR}/services/os/src)
target_link_libraries(test_os_services PRIVATE eos_os_services eos_crypto)
add_test(NAME test_os_services COMMAND test_os_services)

# --- test_ota: OTA update with SHA-256 verify ---
add_executable(test_ota test_ota.c)
target_link_libraries(test_ota PRIVATE eos_ota eos_crypto)
add_test(NAME test_ota COMMAND test_ota)

# --- test_sensor: Sensor framework with filters ---
add_executable(test_sensor test_sensor.c)
target_link_libraries(test_sensor PRIVATE eos_sensor eos_hal)
if(UNIX AND NOT APPLE)
    target_link_libraries(test_sensor PRIVATE m)
endif()
add_test(NAME test_sensor COMMAND test_sensor)

# --- test_filesystem: RAM filesystem ---
add_executable(test_filesystem test_filesystem.c)
target_link_libraries(test_filesystem PRIVATE eos_filesystem)
add_test(NAME test_filesystem COMMAND test_filesystem)

# --- test_service: Service manager ---
add_executable(test_service test_service.c)
target_link_libraries(test_service PRIVATE eos_service)
add_test(NAME test_service COMMAND test_service)

# --- test_gps: GPS NMEA sentence parsing ---
add_executable(test_gps test_gps.c)
target_link_libraries(test_gps PRIVATE eos_gps)
if(UNIX AND NOT APPLE)
    target_link_libraries(test_gps PRIVATE m)
endif()
add_test(NAME test_gps COMMAND test_gps)

# --- test_gps_nmea_unified: both GPS headers + GGA/GPRMC on one struct ---
add_executable(test_gps_nmea_unified test_gps_nmea_unified.c)
target_link_libraries(test_gps_nmea_unified PRIVATE eos_gps eos_drivers)
if(UNIX AND NOT APPLE)
    target_link_libraries(test_gps_nmea_unified PRIVATE m)
endif()
add_test(NAME test_gps_nmea_unified COMMAND test_gps_nmea_unified)

# --- test_debug: GDB stub + core dump ---
add_executable(test_debug test_debug.c)
target_include_directories(test_debug PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../debug/include
)
target_link_libraries(test_debug PRIVATE eos_debug eos_core)
add_test(NAME test_debug COMMAND test_debug)

# --- test_ui_gesture: UI gesture recognition ---
add_executable(test_ui_gesture test_ui_gesture.c)
target_compile_definitions(test_ui_gesture PRIVATE
    EOS_ENABLE_UI=1
    EOS_ENABLE_TOUCH=1
    EOS_ENABLE_DISPLAY=1
)
target_include_directories(test_ui_gesture PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../services/ui/include
    ${CMAKE_CURRENT_SOURCE_DIR}/mocks
)
add_test(NAME test_ui_gesture COMMAND test_ui_gesture)

# --- test_ui_touch_drv: LVGL touch read callback (rotation) ---
add_executable(test_ui_touch_drv test_ui_touch_drv.c)
target_compile_definitions(test_ui_touch_drv PRIVATE
    EOS_ENABLE_UI=1
    EOS_ENABLE_TOUCH=1
    EOS_ENABLE_DISPLAY=1
)
target_include_directories(test_ui_touch_drv PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${CMAKE_CURRENT_SOURCE_DIR}/../hal/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../services/ui/include
    ${CMAKE_CURRENT_SOURCE_DIR}/mocks
)
add_test(NAME test_ui_touch_drv COMMAND test_ui_touch_drv)

# --- test_power: Power management framework ---
add_executable(test_power test_power.c)
target_link_libraries(test_power PRIVATE eos_power)
add_test(NAME test_power COMMAND test_power)

# --- test_net: Networking abstraction ---
# --- test_mqtt_codec: MQTT 3.1.1 codec fixtures (#199 slice 1) ---
add_executable(test_mqtt_codec test_mqtt_codec.c)
target_link_libraries(test_mqtt_codec PRIVATE eos_net)
target_include_directories(test_mqtt_codec PRIVATE ${EoS_SOURCE_DIR}/net/src)
add_test(NAME test_mqtt_codec COMMAND test_mqtt_codec)

add_executable(test_net test_net.c)
target_link_libraries(test_net PRIVATE eos_net)
# The POSIX round-trip cases need the same switch the library was built with,
# plus pthreads for the listener they connect to.
if(NOT CMAKE_CROSSCOMPILING AND UNIX)
    target_compile_definitions(test_net PRIVATE EOS_NET_POSIX=1)
    find_package(Threads REQUIRED)
    target_link_libraries(test_net PRIVATE Threads::Threads)
    # A bad EOS_TEST_NET_DESTINATION is a configuration error, not a reason
    # to fall back to loopback. Each case passes only on its own rejection
    # message, not on any non-zero exit as WILL_FAIL would, and fails if any
    # check ran first. test_net validates the variable before any socket
    # work, so these cases bind no ports and can run beside test_net under
    # ctest -j.
    add_test(NAME test_net_invalid_destination COMMAND test_net)
    set_tests_properties(test_net_invalid_destination PROPERTIES
        ENVIRONMENT "EOS_TEST_NET_DESTINATION=not-an-ip"
        PASS_REGULAR_EXPRESSION "EOS_TEST_NET_DESTINATION rejected: 'not-an-ip' is not a numeric IPv4 address"
        FAIL_REGULAR_EXPRESSION "\\[PASS\\]"
    )
    # 192.0.2.1 (TEST-NET-1) is never on this host: the override must not
    # send test traffic off the machine.
    add_test(NAME test_net_nonlocal_destination COMMAND test_net)
    set_tests_properties(test_net_nonlocal_destination PROPERTIES
        ENVIRONMENT "EOS_TEST_NET_DESTINATION=192.0.2.1"
        PASS_REGULAR_EXPRESSION "EOS_TEST_NET_DESTINATION rejected: '192[.]0[.]2[.]1' is not in 127[.]0[.]0[.]0/8 or assigned to a local interface"
        FAIL_REGULAR_EXPRESSION "\\[PASS\\]"
    )
endif()
add_test(NAME test_net COMMAND test_net)

# --- test_motor_ctrl: Motor control PID ---
add_executable(test_motor_ctrl test_motor_ctrl.c)
target_include_directories(test_motor_ctrl PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../services/motor/include
)
target_link_libraries(test_motor_ctrl PRIVATE eos_motor_ctrl)
if(UNIX AND NOT APPLE)
    target_link_libraries(test_motor_ctrl PRIVATE m)
endif()
add_test(NAME test_motor_ctrl COMMAND test_motor_ctrl)

# --- test_pkg_trust_anchor: eos_pkg refuses to verify without a real key ---
# eos_eapp exists only in a host build; see the comment on services/pkg in the
# top-level CMakeLists.txt.
if(NOT CMAKE_CROSSCOMPILING)
    add_executable(test_pkg_trust_anchor test_pkg_trust_anchor.c)
    target_link_libraries(test_pkg_trust_anchor PRIVATE eos_eapp eos_crypto)
    add_test(NAME test_pkg_trust_anchor COMMAND test_pkg_trust_anchor)

    # --- test_pkg_install_paths: header name fields are path components ---
    add_executable(test_pkg_install_paths test_pkg_install_paths.c)
    target_link_libraries(test_pkg_install_paths PRIVATE eos_eapp eos_crypto)
    add_test(NAME test_pkg_install_paths COMMAND test_pkg_install_paths)

    # --- test_pkg_envelope_caps: eos_pkg_run enforces the #162 capabilities ---
    # A signed capability the loader cannot enforce must refuse the run, and
    # the pre-authentication allocation from hdr.binary_size is capped.
    add_executable(test_pkg_envelope_caps test_pkg_envelope_caps.c)
    target_link_libraries(test_pkg_envelope_caps PRIVATE eos_eapp eos_crypto)
    add_test(NAME test_pkg_envelope_caps COMMAND test_pkg_envelope_caps)

    # --- test_pkg_stop_pid: eos_pkg_stop kills the recorded PID, not a name ---
    # run() records the child PID and persists RUNNING; stop() signals
    # exactly that PID and refuses fail-closed with no PID record.
    add_executable(test_pkg_stop_pid test_pkg_stop_pid.c)
    target_link_libraries(test_pkg_stop_pid PRIVATE eos_eapp eos_crypto)
    add_test(NAME test_pkg_stop_pid COMMAND test_pkg_stop_pid)
endif()

# --- test_package: Package management ---
add_executable(test_package test_package.c)
target_include_directories(test_package PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${CMAKE_CURRENT_SOURCE_DIR}/../core/include
)
target_link_libraries(test_package PRIVATE eos_pkg eos_core)
add_test(NAME test_package COMMAND test_package)

# --- test_devicetree: Flattened device tree parser ---
add_executable(test_devicetree test_devicetree.c)
target_link_libraries(test_devicetree PRIVATE eos_devicetree)
add_test(NAME test_devicetree COMMAND test_devicetree)


# ---------------------------------------------------------------------------
# Suites that existed in tests/ but were never registered.
#
# Each of these has a main() and compiles; none was in any add_executable(),
# so CI never built or ran them. test_crypto_failclosed.c is the one that
# matters most -- it asserts that the stub RSA/ECC routines refuse to run,
# written after a 256-byte file with the right trailing bytes made secure
# boot report VERIFIED for an arbitrary image. A regression guard that is
# never executed is exactly the failure it was written to prevent.
# ---------------------------------------------------------------------------
add_executable(test_crypto_failclosed test_crypto_failclosed.c)
target_link_libraries(test_crypto_failclosed PRIVATE eos_crypto)
add_test(NAME test_crypto_failclosed COMMAND test_crypto_failclosed)

add_executable(test_crc test_crc.c)
target_link_libraries(test_crc PRIVATE eos_crypto)
add_test(NAME test_crc COMMAND test_crc)

# --- test_datacenter_vm: VM ids stay bound to their VM across destroy ---
add_executable(test_datacenter_vm test_datacenter_vm.c)
target_link_libraries(test_datacenter_vm PRIVATE eos_datacenter)
add_test(NAME test_datacenter_vm COMMAND test_datacenter_vm)

add_executable(test_driver_recovery test_driver_recovery.c)
target_link_libraries(test_driver_recovery PRIVATE eos_drivers)
add_test(NAME test_driver_recovery COMMAND test_driver_recovery)

# --- test_driver_registry: registration order in the EosDrvRegistry API ---
# #includes drivers/src/driver.c, which no library target builds.
add_executable(test_driver_registry test_driver_registry.c)
target_include_directories(test_driver_registry PRIVATE
    ${EoS_SOURCE_DIR}/drivers/include)
add_test(NAME test_driver_registry COMMAND test_driver_registry)

# test_net_integration.c is deliberately NOT registered. It hangs.
#
# test_accept_no_client() asserts that eos_net_accept() returns
# EOS_SOCKET_INVALID with no client pending -- its own comment says
# "No connection pending in stub". That was true of the net.c stub, which
# returned INVALID unconditionally. Since the POSIX implementation landed,
# accept() on a blocking listening socket waits for a connection that
# never arrives, so the suite never returns.
#
# eos_net_accept() takes no timeout and there is no non-blocking option in
# the API, so the test cannot simply be retimed: either it grows a client
# to accept, or the API grows a way to poll. That is a design decision,
# not a registration, so it is left out here rather than bundled in.

add_executable(test_stress test_stress.c)
target_link_libraries(test_stress PRIVATE eos_kernel)
add_test(NAME test_stress COMMAND test_stress)

# --- test_linux_security_paths: the inputs linux_security must not shell out ---
# Registered by #119, replaced by #115's block in a three-way replay, then
# #118 replaced that; both suites compiled against nothing until
# test_cmake_test_registration.py named them.
# POSIX only: the suite proves refused inputs never reach a shell by probing
# with access()/open(O_CREAT)/rmdir, and the MSVC leg (#132) has no unistd.h.
# On Windows the shell-building bodies are compiled out (#ifndef _WIN32), so
# a path that passes is_path_safe() still reaches no shell there; the
# predicate itself is portable and is exercised by the POSIX legs.
if(UNIX)
    add_executable(test_linux_security_paths test_linux_security_paths.c)
    target_link_libraries(test_linux_security_paths PRIVATE eos_linux_security)
    add_test(NAME test_linux_security_paths COMMAND test_linux_security_paths)
endif()

# --- test_pkg_fetch: source fetch refuses an unverifiable download ---
add_executable(test_pkg_fetch test_pkg_fetch.c)
target_link_libraries(test_pkg_fetch PRIVATE eos_pkg eos_core)
add_test(NAME test_pkg_fetch COMMAND test_pkg_fetch)

# --- test_linux_security_fit: SELinux/IMA paths are stored whole or refused ---
# Portable: the setters run no shell.
add_executable(test_linux_security_fit test_linux_security_fit.c)
target_link_libraries(test_linux_security_fit PRIVATE eos_linux_security)
add_test(NAME test_linux_security_fit COMMAND test_linux_security_fit)

# --- test_exec_argv: argv-form exec never invokes a shell (issue #172) ---
add_executable(test_exec_argv test_exec_argv.c ../cmd/eos/exec_argv.c)
target_include_directories(test_exec_argv PRIVATE ../cmd/eos)
add_test(NAME test_exec_argv COMMAND test_exec_argv)

# --- test_posix_io: POSIX file layer flags, lseek and stat over the RAM fs ---
# #includes services/posix/src/posix_io.c with its POSIX names renamed (it
# defines open/read/write/... which would otherwise replace the host libc's),
# so that source is not listed here and eos_posix -- off by default, and not
# buildable on every host -- is not needed. UNIX only: the harness keeps the
# host ssize_t from <sys/types.h>, which MSVC does not provide.
if(UNIX)
    add_executable(test_posix_io test_posix_io.c)
    target_include_directories(test_posix_io PRIVATE
        ${EoS_SOURCE_DIR}/services/posix/include
        ${EoS_SOURCE_DIR}/kernel/include
        ${EoS_SOURCE_DIR}/hal/include)
    target_link_libraries(test_posix_io PRIVATE eos_filesystem)
    # The console hooks and eos_fs_fstat() are weak references nothing here
    # defines. ELF linkers leave those NULL; ld64 needs to be told to.
    if(APPLE)
        target_link_options(test_posix_io PRIVATE
            -Wl,-U,_eos_console_read -Wl,-U,_eos_console_write
            -Wl,-U,_eos_fs_fstat)
    endif()
    add_test(NAME test_posix_io COMMAND test_posix_io)
endif()

# --- test_posix_time: 64-bit time (T64 slice 1, #269) — RTC conversion past
# the 2038 and 2106 boundaries and the widened EoS timespec, with the tick
# stubbed. #includes services/posix/src/posix_time.c with its POSIX names
# renamed (it defines clock_gettime/sleep/nanosleep/..., which would
# otherwise replace the host libc's), the way test_posix_io.c does; the
# kernel/HAL calls it needs are stubbed in the suite, so eos_posix -- off by
# default, and not buildable on every host -- is not needed. Portable: no
# UNIX-only header is used, so it is registered on every host including MSVC.
add_executable(test_posix_time test_posix_time.c)
target_include_directories(test_posix_time PRIVATE
    ${EoS_SOURCE_DIR}/services/posix/include
    ${EoS_SOURCE_DIR}/kernel/include
    ${EoS_SOURCE_DIR}/hal/include)
add_test(NAME test_posix_time COMMAND test_posix_time)

# --- test_vxworks_task: VxWorks task layer over the EoS kernel ---
# #includes services/vxworks/src/vxworks_task.c with the kernel task calls
# stubbed in the suite, so eos_vxworks (EOS_ENABLE_VXWORKS, off by default) is
# not needed. Pins that a task whose entry point returns is deleted and frees
# its table slot, as a VxWorks task ends. Portable: setjmp/longjmp only.
add_executable(test_vxworks_task test_vxworks_task.c)
target_include_directories(test_vxworks_task PRIVATE
    ${EoS_SOURCE_DIR}/services/vxworks/include
    ${EoS_SOURCE_DIR}/kernel/include
    ${EoS_SOURCE_DIR}/hal/include
    ${EoS_SOURCE_DIR}/include)
add_test(NAME test_vxworks_task COMMAND test_vxworks_task)

# --- test_posix_threads: pthread attributes, create/join error paths (#270) ---
# #includes services/posix/src/posix_threads.c with its POSIX names renamed
# (it defines pthread_create/join/exit/self and the pthread_attr_* set, which
# would otherwise collide with the host libc's), the way test_posix_io.c and
# test_posix_time.c do; the kernel calls it needs are stubbed in the suite, so
# eos_posix -- off by default -- is not needed. That is the point: the file
# could not compile at all (its errno defines sat below their first use) for as
# long as nothing built it, and building it here does not wait for
# EOS_ENABLE_POSIX to be switched on. Portable: no UNIX-only header is used.
add_executable(test_posix_threads test_posix_threads.c)
target_include_directories(test_posix_threads PRIVATE
    ${EoS_SOURCE_DIR}/services/posix/include
    ${EoS_SOURCE_DIR}/kernel/include
    ${EoS_SOURCE_DIR}/hal/include)
add_test(NAME test_posix_threads COMMAND test_posix_threads)

# --- example_secure_ota: examples/secure-ota must keep compiling ---
# It includes eos/ota.h and eos/os_services.h together, which failed while
# both declared eos_ota_init/verify/rollback with different signatures. It
# is compiled, not linked: there is no host port for eos_kernel (only
# kernel/src/arch/arm_cm), so no kernel example links on the host. The
# object library is part of ALL, so a regression fails the build.
add_library(example_secure_ota OBJECT
    ${EoS_SOURCE_DIR}/examples/secure-ota/main.c)
target_link_libraries(example_secure_ota PRIVATE
    eos_hal eos_kernel eos_ota eos_crypto eos_os_services)

# --- Fuzz targets ---
# Opt-in (-DEOS_ENABLE_FUZZING=ON, Clang only); the subdirectory guards itself.
add_subdirectory(fuzz)

# --- eos_cli_version: the CLI banner prints the version from project() ---
# The banner used to print a literal "0.2.0" from cmd/eos/main.c while the
# project was at 0.5.0. Registered here because enable_testing() runs after
# add_subdirectory(cmd/eos); the target only exists on non-cross builds.
if(TARGET eos)
    string(REPLACE "." "\\." _eos_version_re "${EoS_VERSION}")
    add_test(NAME eos_cli_version COMMAND eos help)
    set_tests_properties(eos_cli_version PROPERTIES
        PASS_REGULAR_EXPRESSION "EoS v${_eos_version_re} "
    )
endif()

# --- eos_include_guards: no two headers share an include guard ---
# Three guards were each used by two headers (#260), so whichever header of a
# pair was included first silently suppressed the other. Pure CMake script:
# it reads the tracked headers (git ls-files; a directory scan where there is
# no git work tree), compiles nothing, and runs on every host.
add_test(NAME eos_include_guards
    COMMAND ${CMAKE_COMMAND}
        -DROOT=${EoS_SOURCE_DIR}
        -DBINARY=${EoS_BINARY_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_include_guards.cmake)

# --- eos_headers_standalone: every public header compiles on its own ---
# services/posix/include/eos/posix_ipc.h used ssize_t but included only
# <stdint.h>, <stddef.h> and <stdbool.h> (#264), so a translation unit
# including it first failed with "unknown type name 'ssize_t'". Pure CMake
# script: it compiles each tracked public header alone (-fsyntax-only) and
# runs on every host except MSVC -- cl spells the syntax-only check /Zs,
# not -fsyntax-only (same reason eos_sim_banner_version is skipped there).
if(NOT MSVC)
    add_test(NAME eos_headers_standalone
        COMMAND ${CMAKE_COMMAND}
            -DROOT=${EoS_SOURCE_DIR}
            -DBINARY=${EoS_BINARY_DIR}
            -DCC=${CMAKE_C_COMPILER}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_headers_standalone.cmake)
endif()

# --- eos_sim_banner_version: the sim/ boot banners use the same version ---
# They used to hard-code "EoS v0.6.0". Preprocess-only (-E), so no cross
# toolchain is needed; MSVC's cl spells -E differently, so it is skipped there.
if(NOT MSVC)
    add_test(NAME eos_sim_banner_version
        COMMAND ${CMAKE_COMMAND}
            -DCC=${CMAKE_C_COMPILER}
            -DINC=${EOS_GENERATED_INCLUDE_DIR}
            -DVERSION=${EoS_VERSION}
            "-DSOURCES=${EoS_SOURCE_DIR}/sim/qemu_arm64/eos_entry.c;${EoS_SOURCE_DIR}/sim/rpi4/eos_entry_rpi4.c;${EoS_SOURCE_DIR}/sim/stm32mp1/eos_entry_stm32mp1.c;${EoS_SOURCE_DIR}/sim/stm32mp1/eos_entry_stm32mp1_qemu.c"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_sim_banner_version.cmake)
endif()
