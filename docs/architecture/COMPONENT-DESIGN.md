# eos: component design

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Component table

"Owner today" is the single default rule in `CODEOWNERS` (eos maintainers); per-path owners do not exist, and named owners and backups are open decision OD-7. "Target owner" is from `architecture.md` §2 and §5.1. Every subsystem in this table has its own subsection under [Subsystem detail](#subsystem-detail); the README coverage table lists them all with their status.

| Component | Path | Responsibility (current) | Owner today | Target owner (v10.2.1) |
| --- | --- | --- | --- | --- |
| Kernel | `kernel/src/task.c`, `sync.c`, `ipc.c`, `multicore.c`, `mem/heap.c`; arch ports `kernel/src/arch/arm_cm/`, `kernel/src/arch/xtensa_lx6/` | Tasks, mutexes, semaphores, queues, software timers, multicore affinity, heap; builds `eos_kernel` | eos maintainers | eos (native kernel research, L3) |
| HAL | `hal/include/eos/hal.h`, `hal/include/eos/hal_extended.h`, `hal/src/hal_common.c` | Dispatch of GPIO, UART, SPI, I2C, timer, IRQ and tick calls to a registered `eos_hal_backend_t`; extended peripherals declared | eos maintainers | eos (`eos/hal`, ADR-206) |
| HAL backends | `hal/src/hal_linux.c`, `hal_win32.c`, `hal_rtos.c`, `hal/src/hal_esp32/`, `hal/src/hal_stm32f4/`, `hal/src/hal_extended.c`, `hal/src/backends/` | Platform implementations; extended calls return `-1` unless a backend provides them (`hal/src/hal_extended_stubs.c`) | eos maintainers | eos |
| Drivers | `drivers/src/driver_framework.c`, `drivers/src/gps_nmea.c`, `drivers/src/driver.c` (not built) | Driver registration and lifecycle | eos maintainers | eos (`eos/drivers`, ADR-206) |
| Devicetree | `drivers/devicetree/` | Flattened devicetree parser (`eos_devicetree`) | eos maintainers | eos (register L02) |
| Power | `power/src/power.c` | Power-mode, wake-source, peripheral-gating and battery abstraction | eos maintainers | eos (register H12) |
| Networking | `net/src/net.c`, `net/src/net_posix.c`, `net/src/mqtt_codec.c` | Socket-shaped API (POSIX on host), MQTT 3.1.1 codec with connect and disconnect | eos maintainers | eNet holds the design; implementation stays in `eos/net` until eNet's move criteria are met |
| Debug | `debug/src/gdb_stub.c`, `debug/src/coredump.c` | GDB remote stub (compiled out unless `EOS_ENABLE_GDB_STUB`) and core-dump capture | eos maintainers | eos (registers E06, L06) |
| Crypto | `services/crypto/` | AES, SHA-256, SHA-512, CRC, Ed25519; RSA and ECC routines refuse to run without a test-only build flag (`services/crypto/src/rsa_ecc_sha512.c`) | eos maintainers | eSec (L4); move open in eSec#5 |
| Security services | `services/security/`, `services/rtos/`, `services/linux/` | Keystore, access-control list, image-signature verify path, MPU region planner, RTOS ACL and audit log, Linux image security configuration | eos maintainers | eSec policy; eos security maintainers for implementation (adoption map, eSec row) |
| OS services | `services/os/` | Software watchdog, file-based updater, audit trail, key-value store, integrity checks (`services/os/include/eos/os_services.h`) | eos maintainers | Not placed by the design (see gaps) |
| OTA | `services/ota/` | A/B slot model, authenticator-gated apply, storage-writer hook, rollback floor | eos maintainers | `eos-updated` integration owned by eFirmware and eBoot (Z4) |
| Package manager | `services/pkg/`, `pkg/` | Host-side `.eapp` install, verify and run; trust-anchor state; package metadata and fetch for the build tool | eos maintainers | Not named in the design; listed as "code for other owners" in `architecture.md` §2 |
| Filesystem | `services/filesystem/` | File API over an in-memory inode table | eos maintainers | eos (storage services, register D01) |
| Service manager | `services/init/` | Service lifecycle with restart policy, health callback and watchdog timeout fields (`services/init/include/eos/service.h`) | eos maintainers | eos (register G02; candidate substrate for unit readiness, not verified) |
| Compatibility layers | `services/compat/`, `services/posix/`, `services/linux_ipc/`, `services/vxworks/` | OS adapter, POSIX, Linux IPC, SysV and VxWorks-shaped APIs over eos primitives | eos maintainers | eos (catalog cluster "OS/runtime/libs") |
| Device services | `services/sensor/`, `services/motor/`, `services/gps/`, `services/ui/` | Sensor read, filter and calibrate; motor PID control; GNSS sentence parse; LVGL integration | eos maintainers | eos (registers S2-56, H05, G09) |
| Datacenter helpers | `services/datacenter/` | BMC, thermal, RAID, failover, load balancer, QoS, routing helpers | eos maintainers | Not placed by the design (see gaps) |
| AI bridge | `layers/ai/include/eos_ai.h`, `layers/ai/src/eos_ai.c` | Lifecycle and intent API; bridge functions do not transmit | eos maintainers | eAI (EC11 producer); eos is a consumer |
| Build tool CLI | `cmd/eos/main.c`, `cmd/eos/exec_argv.c` | `eos build`, `system`, `firmware`, `hybrid`, `add`, `clean`, `info` | eos maintainers | Not eos in the target design (ebuild owns the engineering plane); [eos#649](https://github.com/embeddedos-org/eos/issues/649), EI33 |
| Build core | `core/src/config.c`, `graph.c`, `scheduler.c`, `cache.c`, `lockfile.c`, `layer.c`, `log.c`, `shell_cmd.c` | Parses `eos.yaml`, builds a dependency graph, schedules builds, caches, logs | eos maintainers | Logging stays with eos (register E01); graph and scheduler are ebuild's (EP2, EP3) |
| Build backends | `backends/src/` (CMake, Ninja, Make, Kbuild, Autotools, Buildroot, Cargo, Meson, FreeRTOS, NuttX, Zephyr) | `EosBackend` adapters (configure, build, install, clean) declared in `include/eos/backend.h` | eos maintainers | ebuild adapters (EB:B05 names the Zephyr path) |
| Systems | `systems/src/system.c`, `image.c`, `rootfs.c`, `firmware.c`, `docs.c` | Linux image, rootfs and RTOS firmware assembly; Linux path is a scaffold | eos maintainers | "Code for other owners" (`architecture.md` §2) |
| Toolchains | `toolchains/` | CMake toolchain files, toolchain YAML descriptors and `eos_toolchain` loader | eos maintainers | Build-tool half; EB:B12 asks for exact SDK identities |
| Layers | `layers/` (except `layers/ai`) | `layer.yaml` descriptors for BSP, RTOS, distro, product and core layers read by `core/src/layer.c` | eos maintainers | Build-tool half ([eos#649](https://github.com/embeddedos-org/eos/issues/649)) |
| Shared headers | `include/eos/` | Feature configuration, version template, quality macros, backend and package interfaces, GNSS data type | eos maintainers | eos |
| Boards and BSP | `boards/` | 86 descriptors, Cortex-M and ESP32 startup, linker scripts, STM32F407 and ESP32 board code | eos maintainers | Board facts: ePhysicalAI-PCB-Hardware-Designs; eos descriptors derived and carry the board ID (`architecture.md` §4.3, EI34) |
| Product profiles | `products/` | 48 `EOS_ENABLE_*` feature headers | eos maintainers | eos (EC01 profile input) |
| Schemas | `schemas/` | Board schema, HAL map and peripheral vocabulary read by ebuild | eos maintainers | Contract home is OD-4 |
| Simulation harnesses | `sim/` | QEMU and board test programs and descriptors used by CI and `ebuild sim` | eos maintainers | eos (EoSim owns simulator infrastructure and receipts) |
| Examples | `examples/` | 13 example projects (10 with sources) | eos maintainers | eos |
| Tests | `tests/` | 75 CTest entries, pytest suites, fuzz targets, shared vectors | eos maintainers | eos (evidence producer, ADR-208) |
| Repository tooling | `scripts/`, `tools/`, `run_all_tests.py`, `cmake/` | SBOM, third-party, traceability and footprint scripts; vector generator; CMake helpers | eos maintainers | eos |
| Third-party area | `third_party/` | Policy-only directory (no imports) | eos maintainers | eos (eos ADR-017) |
| CI and automation | `.github/` | 20 workflows, the EoSim install action, CI gate script, CodeQL config | eos maintainers | `.github` allowlist and guard (EI18) |
| Documentation collections | `docs/` | ADRs, this set, process ledger, book, wiki, tutorials, safety and compliance drafts, site | eos maintainers | eos (EI16 for claims) |
| Promo and agent prompts | `promo/`, `.ai/` | Promo video generator; agent role prompts | eos maintainers | No runtime role |
| Root packaging and metadata | `Dockerfile`, `CMakePresets.json`, `build.yaml`, `sbom.json`, `mkdocs.yml`, `Doxyfile`, `llms.txt`, `llms-full.txt`, `CITATION.cff` | Container build, presets, ebuild entry config, SBOM, docs site config | eos maintainers | eos |

## Public interfaces

The public C surface is the set of `include/eos/*.h` headers plus each component's `<component>/include/eos/*.h`, as `docs/architecture.md` §7.1 lists. `docs/api-versioning-policy.md` holds the versioning policy; `include/eos/quality.h` defines `EOS_API_VERSION` 0.5.0. The per-subsystem function lists in [Subsystem detail](#subsystem-detail) were read from the headers at 72237db.

| Interface | Header | Notes |
| --- | --- | --- |
| Kernel | `kernel/include/eos/kernel.h` | `eos_kernel_init`, `eos_task_create`, mutex, semaphore, queue and timer calls with `timeout_ms`; `EOS_WAIT_FOREVER`, `EOS_NO_WAIT`; return codes `EOS_KERN_*`; `eos_tick_get` (low 32 bits) and `eos_tick_get64` (64-bit counter) |
| Boot parameters | `kernel/include/eos/boot_params.h` | `eos_boot_params_t` (magic "EOSB", version 1, checksum field); `eos_boot_params_read`, `eos_boot_params_get`, `eos_boot_params_valid` declared only |
| HAL core | `hal/include/eos/hal.h` | Backend registration (`eos_hal_register_backend`), GPIO, UART, SPI, I2C, timer, IRQ, tick |
| HAL extended | `hal/include/eos/hal_extended.h` | ADC through GPU, including watchdog, RTC, flash, DMA and camera, each behind an `EOS_ENABLE_*` flag |
| Networking | `net/include/eos/net.h` | Sockets, MQTT, HTTP and mDNS declarations |
| Crypto | `services/crypto/include/eos/crypto.h`, `services/crypto/include/ed25519.h` | Hash, CRC, AES, Ed25519; RSA and ECC declarations |
| OTA | `services/ota/include/eos/ota.h` | `eos_ota_set_authenticator`, `eos_ota_write_chunk`, `eos_ota_apply`, `eos_ota_set_rollback_floor`, `eos_ota_mark_slot_valid` |
| Service manager | `services/init/include/eos/service.h` | Service descriptor with restart policy and health callback |
| Build tool | `core/include/eos/*.h`, `include/eos/backend.h`, `include/eos/package.h` | `EosResult` C API of the host tool |
| AI bridge | `layers/ai/include/eos_ai.h` | Not under an `eos/` prefix |
| CLI | `cmd/eos/main.c` | `eos <command> [options]`, default config `eos.yaml` |

## Component diagram

```mermaid
flowchart TB
  APP["Application or example"] --> SVC["services/ (crypto, security, ota, filesystem, init, os, sensor, motor, compat ...)"]
  APP --> NET["net/ (eos_net)"]
  APP --> AI["layers/ai (bridge scaffold)"]
  SVC --> KER["kernel/ (eos_kernel)"]
  NET --> HAL["hal/ (eos_hal dispatch)"]
  KER --> HAL
  DRV["drivers/ + devicetree"] --> HAL
  PWR["power/ (eos_power)"] --> HAL
  HAL --> BE["HAL backend: linux, win32, rtos, esp32, stm32f4"]
  BE --> ARCH["kernel/src/arch: arm_cm, xtensa_lx6"]
  subgraph TOOL["Host build tool (host only)"]
    CLI["cmd/eos"] --> CORE["core/ (config, graph, scheduler, cache, log)"]
    CORE --> BK["backends/src (11 adapters)"]
    CORE --> SYS["systems/ (image, rootfs, firmware)"]
    CORE --> PKG["pkg/"]
  end
  SYS --> BK
```

## Subsystem detail

Each subsection gives path, responsibility, public interface, internal structure, how it is built, dependencies, tests and its place in the organisation design. "Built by" names the CMake target or workflow step that compiles the code at 72237db; code compiled by nothing is stated as such.

### Kernel (`kernel/`)

- **Responsibility.** Native preemptive kernel: priority scheduling with one idle task per CPU, PendSV context switch on Cortex-M, mutexes with priority inheritance, counting semaphores, fixed-size queues, software timers, best-fit heap with coalescing, SMP affinity and spinlocks, remote-processor messaging (header comments in `kernel/src/task.c`, `kernel/src/sync.c`, `kernel/src/mem/heap.c`).
- **Public interface.** `kernel/include/eos/kernel.h`: `eos_kernel_init`, `eos_kernel_start`, `eos_task_create`, `eos_task_delete`, `eos_task_suspend`, `eos_task_resume`, `eos_task_delay_ms`, `eos_task_set_core_mask`, `eos_task_get_stats`, `eos_mutex_*`, `eos_sem_*`, `eos_queue_*` (including `eos_queue_is_full`), `eos_swtimer_*`, `eos_kernel_tick`, `eos_tick_get`, `eos_tick_get64`. `kernel/include/eos/mem.h`: `eos_heap_init`, `eos_malloc`, `eos_free`, `eos_heap_stats` and `eos_mpu_*` declarations. `kernel/include/eos/multicore.h`: `eos_spin_*`, `eos_ipi_*`, `eos_shmem_*`, `eos_rproc_*`, `eos_atomic_*`. `kernel/include/eos/arch.h`: the port contract (`eos_port_init_stack`, `eos_port_start_first_task`, `eos_port_yield`, `eos_port_enter_critical`). `kernel/include/eos/boot_params.h` (see [DATA-FLOW.md](DATA-FLOW.md)).
- **Internal structure.** Static tables bounded by `EOS_MAX_TASKS` (16) and `EOS_MAX_MUTEXES`, `EOS_MAX_SEMAPHORES`, `EOS_MAX_QUEUES`, `EOS_MAX_TIMERS` (8 each) in `kernel/include/eos/kernel.h`; stack canary and idle stacks in `kernel/src/task.c` (894 lines); 64-bit tick `g_tick64` read under a critical section (`kernel/include/eos/kernel_internal.h`). Arch ports: Cortex-M (`port.c`, `context_switch.S`, `systick.c`, `nvic.c`, `atomics.S`) and Xtensa LX6 (`port.c`, `vectors.S`, `xtensa_frame.h`).
- **Built by.** `eos_kernel` in `CMakeLists.txt` (portable sources only). The arch ports are compiled by `.github/workflows/build.yml` (jobs `build-arm`, `test-qemu`, `test-qemu-esp32`), `scripts/build_arm.sh` and `sim/qemu_esp32/build.sh`, not by CMake.
- **Dependencies.** `eos_hal` (tick and IRQ), C library.
- **Tests.** `tests/test_kernel.c`, `tests/test_priority_inherit.c`, `tests/test_heap.c`, `tests/test_multicore.c`, `tests/test_stress.c`; QEMU programs `sim/qemu_cortex_m3/scheduler_test.c`, `sim/qemu_cortex_m33/fpu_context_test.c`, `sim/qemu_esp32/scheduler_test.c`, `context_test.c`, `smp_test.c`, `fault_test.c`.
- **Design placement.** Catalog "OS/runtime/libs" (eos); registers HW02 (ISA, ABI, privilege), HW06 (DMA, cache and IRQ ownership), E07 (runtime instrumentation, nearest code `eos_task_get_stats`); L3 runtime. Native-kernel evidence stays separate from portable-target evidence (EB:B12).

```mermaid
flowchart LR
  API["kernel.h API"] --> TASK["task.c: scheduler, idle per CPU, canary, delay"]
  API --> SYNC["sync.c: mutex with priority inheritance, semaphore"]
  API --> IPC["ipc.c: queues with timeout_ms"]
  API --> MC["multicore.c: affinity, spinlock, IPI, rproc"]
  API --> HEAP["mem/heap.c: best-fit, coalescing"]
  TASK --> PORT["arch.h port contract"]
  PORT --> CM["arch/arm_cm: PendSV, SysTick, NVIC"]
  PORT --> XT["arch/xtensa_lx6: vectors, windowed frames"]
  TASK --> TICK["g_tick64 read by eos_tick_get64"]
```

### HAL core and extended HAL (`hal/include/eos/`, `hal/src/hal_common.c`, `hal/src/hal_extended_stubs.c`)

- **Responsibility.** Single dispatch point from portable code to a platform backend for core peripherals; declarations and default stubs for extended peripherals.
- **Public interface.** `hal/include/eos/hal.h`: `eos_hal_init`, `eos_hal_deinit`, `eos_hal_register_backend`, the registrars `eos_hal_linux_register`, `eos_hal_win32_register`, `eos_hal_rtos_register`, `eos_hal_esp32_register`; `eos_gpio_*`, `eos_uart_*` (`eos_uart_read` takes `timeout_ms`), `eos_spi_*`, `eos_i2c_*` (including `eos_i2c_read_reg`), `eos_timer_*`, `eos_irq_*`, `eos_delay_ms`, `eos_get_tick_ms`. `hal/include/eos/hal_extended.h`: ADC, DAC, PWM, CAN, USB, Ethernet, Wi-Fi, BLE, cellular, NFC, IR, display, touch, camera, audio, IMU, GNSS, radar, haptic, motor, flash (`eos_flash_read`, `eos_flash_write`, `eos_flash_erase_sector`, `eos_flash_get_info`), DMA, watchdog (`eos_wdt_*`), RTC (`eos_rtc_get_unix_timestamp` returns `uint64_t`), SDIO, PCIe, HDMI, GPU; `eos_hal_register_ext_backend`, `eos_hal_get_ext_backend`.
- **Internal structure.** `hal_common.c` holds the registered `eos_hal_backend_t` and falls back to the platform default chosen by CMake (`EOS_HAL_BACKEND_HOST`, `EOS_HAL_BACKEND_WIN32` or `EOS_HAL_BACKEND_RTOS` in `CMakeLists.txt`). `hal_extended_stubs.c` (740 lines) returns `-1` for extended calls; the extended backend vtable is stored but not consulted ([eos#381](https://github.com/embeddedos-org/eos/issues/381)).
- **Built by.** `eos_hal` in `CMakeLists.txt`.
- **Dependencies.** C library; the selected backend source.
- **Tests.** `tests/test_hal.c`.
- **Design placement.** Catalog "BSP/HAL" (eos); EC04 software side (the contract index names `hal/include/eos` as the current interface); EI23 HAL v2; registers C05 (eos/HAL part of hardware security), G09 (input/HAL), H12 (HAL/BSP part of power management). Diagram `diagrams/09-storage-and-silicon.mmd` node `BSP`; diagram `diagrams/06-runtime.mmd` node `S` ("Sensor + HAL and driver").

```mermaid
flowchart TB
  CALL["eos_gpio_write, eos_spi_transfer, eos_uart_read ..."] --> COMMON["hal_common.c: registered eos_hal_backend_t"]
  COMMON -->|"EOS_HAL_BACKEND_HOST"| LNX["hal_linux.c"]
  COMMON -->|"EOS_HAL_BACKEND_WIN32"| WIN["hal_win32.c"]
  COMMON -->|"EOS_HAL_BACKEND_RTOS"| RTOS["hal_rtos.c"]
  COMMON -->|"registered at init"| ESP["hal_esp32/ (build.yml, sim/qemu_esp32)"]
  COMMON -.->|"no build target"| STM["hal_stm32f4/ listed only in board.cmake"]
  EXT["hal_extended.h calls"] --> STUB["hal_extended_stubs.c: returns -1"]
  EXT -.->|"no build target"| EXTC["hal_extended.c: STM32F4 flash, DMA, WDT, RTC, ADC"]
```

### HAL backends (`hal/src/hal_linux.c`, `hal_win32.c`, `hal_rtos.c`, `hal/src/hal_esp32/`, `hal/src/hal_stm32f4/`, `hal/src/hal_extended.c`, `hal/src/backends/`)

- **Responsibility.** Platform implementations of the core HAL: host simulation (`hal_linux.c`), Windows (`hal_win32.c`), bare-metal RTOS (`hal_rtos.c`), ESP32 (`hal_esp32/`: SPI, I2C, I2S, touch, analog, ADC calibration, sleep), STM32F4 register-level drivers (`hal_stm32f4/`: RCC, GPIO, UART, SPI, I2C, timer, ADC), STM32F4 extended HAL (`hal_extended.c`: flash, DMA, watchdog, RTC, ADC) and desktop display and input backends (`hal/src/backends/`: SDL2, Linux framebuffer, evdev touch).
- **Built by.** `hal_linux.c`, `hal_win32.c` and `hal_rtos.c` by `eos_hal`; `hal_esp32/` by `.github/workflows/build.yml` and `sim/qemu_esp32/CMakeLists.txt`. `hal/src/hal_stm32f4/*.c` appear only in `boards/stm32f407_discovery/board.cmake`, which no CMake file includes; `hal/src/hal_extended.c` and the six files in `hal/src/backends/` appear in no build file or workflow at 72237db.
- **Dependencies.** Register definitions in board headers (`boards/stm32f407_discovery/board_stm32f407vg.h`, `boards/esp32/board_esp32.h`); SDL2 for the desktop backends (`.github/workflows/release.yml` installs `libsdl2-dev`).
- **Tests.** `tests/test_hal_stm32f4.c` (against a simulated register block from the board header), `tests/test_esp32_adc_cal.c` (includes `hal/src/hal_esp32/hal_esp32_adc_cal.c` directly); ESP32 peripheral, bus and RTC programs in `sim/qemu_esp32/`.
- **Design placement.** Catalog "BSP/HAL"; ADR-015 (Proposed) makes the STM32F4 implementation the differential reference for vendor adapters; EB:B12 asks for one exact supported target and SDK.

### Drivers (`drivers/`)

- **Responsibility.** Driver registry with open, read, write, ioctl, suspend and resume (`drivers/include/eos/drivers.h`); NMEA GGA parser (`drivers/include/eos/gps_nmea.h`, `eos_gps_parse_gga`).
- **Public interface.** `eos_driver_register`, `eos_driver_unregister`, `eos_driver_find`, `eos_driver_find_by_type`, `eos_driver_init_all`, `eos_driver_deinit_all`, `eos_driver_open`, `eos_driver_read`, `eos_driver_write`, `eos_driver_ioctl`, `eos_driver_suspend_all`, `eos_driver_resume_all`. State set `EOS_DRV_STATE_UNINIT`, `READY`, `ACTIVE`, `ERROR`, `SUSPEND`.
- **Internal structure.** `drivers/src/driver_framework.c` (219 lines). A second registry (`drivers/include/eos/driver.h`, `drivers/src/driver.c`; `eos_drv_*` with states `UNLOADED`, `LOADED`, `PROBING`, `BOUND`, `ERROR` and classes GPIO through CAMERA) is compiled by nothing ([eos#380](https://github.com/embeddedos-org/eos/issues/380)).
- **Built by.** `eos_drivers` in `CMakeLists.txt` (`driver_framework.c`, `gps_nmea.c`).
- **Dependencies.** `eos_hal`.
- **Tests.** `tests/test_drivers.c`, `tests/test_driver_recovery.c`, `tests/test_gps_nmea_unified.c`.
- **Design placement.** Catalog "Drivers" (eos/upstream; acceptance "lifecycle, timeout, reset, invalid argument, real hardware"); register L04 (driver registry). The design's driver lifecycle (`baseline/hardware-engineering-reference.md` §7: UNBOUND, PROBED, INITIALIZED, READY, ACTIVE, QUIESCING, STOPPED or SUSPENDED, with FAULTED and REMOVED explicit) is not the state set either registry uses; see gaps.

### Devicetree parser (`drivers/devicetree/`)

- **Responsibility.** Parse a flattened devicetree blob and query nodes and properties.
- **Public interface.** `drivers/devicetree/devicetree.h`: `eos_dt_parse`, `eos_dt_find`, `eos_dt_find_compatible`, `eos_dt_find_by_phandle`, `eos_dt_get_prop`, `eos_dt_get_u32`, `eos_dt_get_string`, `eos_dt_get_reg`, `eos_dt_get_irq`, `eos_dt_walk`, `eos_dt_node_count`, `eos_dt_dump`. Bounds `EOS_DT_MAX_NODES` 128, `EOS_DT_MAX_CHILDREN` 16, `EOS_DT_MAX_DEPTH` 32.
- **Internal structure.** Hand-written walker in `drivers/devicetree/devicetree.c` (399 lines); the commit 72237db makes it refuse blobs whose `last_comp_version` is newer than 17.
- **Built by.** `eos_devicetree` (`drivers/devicetree/CMakeLists.txt`).
- **Dependencies.** C library.
- **Tests.** `tests/test_devicetree.c`; fuzz target `tests/fuzz/fuzz_devicetree.c` (built only with `EOS_ENABLE_FUZZING=ON` and Clang, `tests/fuzz/CMakeLists.txt`; no workflow sets it).
- **Design placement.** Register L02 (device tree manager); eos ADR-013 (Proposed) replaces the walker with libfdt; eos ADR-016 (Proposed) makes DTS the board description format.

### Power (`power/`)

- **Responsibility.** Power-mode transitions, wake sources, CPU frequency, peripheral gating and battery readings over a registrable backend.
- **Public interface.** `power/include/eos/power.h`: `eos_power_init`, `eos_power_enter_mode`, `eos_power_get_mode`, `eos_power_set_wake_sources`, `eos_power_get_wake_source`, `eos_power_set_cpu_freq`, `eos_power_enable_peripheral`, `eos_power_get_battery_info`, `eos_power_register_backend`. Codes `EOS_POWER_OK`, `EOS_POWER_EINVAL`, `EOS_POWER_ENOTSUP`.
- **Built by.** `eos_power` in `CMakeLists.txt`.
- **Dependencies.** `eos_hal`.
- **Tests.** `tests/test_power.c`.
- **Design placement.** Registers H12 (power management), L05 (power profiling, with EoSim or lab); HW04 (clock, reset and power domains) shared with ePhysicalAI-PCB-Hardware-Designs.

### Networking (`net/`)

- **Responsibility.** Socket-shaped transport API, an MQTT 3.1.1 packet codec and a client that connects and disconnects.
- **Public interface.** `net/include/eos/net.h`: `eos_net_init`, `eos_net_socket`, `eos_net_connect`, `eos_net_bind`, `eos_net_listen`, `eos_net_accept`, `eos_net_send`, `eos_net_recv` (with `timeout_ms`), `eos_net_sendto`, `eos_net_recvfrom`, `eos_net_close`, `eos_net_resolve`; `eos_mqtt_connect`, `eos_mqtt_disconnect`, `eos_mqtt_publish`, `eos_mqtt_subscribe`, `eos_mqtt_unsubscribe`, `eos_mqtt_loop`; `eos_http_get`, `eos_http_post`; `eos_mdns_*`. Internal codec (`net/src/mqtt_codec.h`): `eos_mqtt_encode_connect`, `encode_publish`, `encode_subscribe`, `encode_unsubscribe`, `encode_pingreq`, `encode_puback`, `encode_disconnect`, `decode_connack`, `decode_suback`, `decode_publish`, `parse_header` and remaining-length helpers.
- **Internal structure.** `net/src/net.c` (375 lines): freestanding socket functions return `-1`; the MQTT client performs the CONNECT and CONNACK handshake; publish, subscribe, unsubscribe and loop return `-1` (comment "TODO(#199 slice 3)"); mDNS returns `-1`. `net/src/net_posix.c` maps the socket API onto POSIX sockets on hosted builds (`EOS_NET_POSIX=1`, `CMakeLists.txt`). No Wi-Fi, IP-stack or TLS code.
- **Built by.** `eos_net` in `CMakeLists.txt`.
- **Dependencies.** `eos_hal`; POSIX sockets on hosts.
- **Tests.** `tests/test_net.c` (CTest entries `test_net`, `test_net_invalid_destination`, `test_net_nonlocal_destination`), `tests/test_mqtt_codec.c`; `tests/test_net_integration.c` is deliberately unregistered because it hangs (`tests/CMakeLists.txt`) and is compiled by `build.yml`.
- **Design placement.** Catalog "eNet/link/time/discovery" (eos/net, eNet); registers A01 to A04 and A10 (owner "eos/net"); flow F05 producer; `eos/net` is the single device MQTT client (ADR-207 decision 6), with eos#268 and eos ADR-014 as prerequisites.

### Debug (`debug/`)

- **Responsibility.** GDB remote serial protocol stub and crash capture.
- **Public interface.** `debug/include/eos/gdb_stub.h`: `eos_gdb_init`, `eos_gdb_set_io`, `eos_gdb_set_mem_ranges`, `eos_gdb_start`, `eos_gdb_stop`, `eos_gdb_handle_exception`, breakpoint calls. `debug/include/eos/coredump.h`: `eos_coredump_init`, `eos_coredump_capture`, `eos_coredump_save`, `eos_coredump_load`, `eos_coredump_validate`, `eos_coredump_crc32`, `eos_coredump_set_flash_addr`, `eos_coredump_set_uart`; crash causes `EOS_CRASH_HARDFAULT` to `EOS_CRASH_STACK_OVF`; targets `EOS_DUMP_TARGET_FLASH`, `UART`, `RAM`.
- **Built by.** `debug/CMakeLists.txt`; the GDB stub is compiled out unless `EOS_ENABLE_GDB_STUB=1`, which only test builds set (`CMakeLists.txt`).
- **Tests.** `tests/test_debug.c`, `tests/unit/test_gdb_stub_gate.py`, `tests/unit/test_gdb_stub_limits.py`.
- **Design placement.** Registers E06 (crash reporting, with eSec redaction), L06 (hardware diagnostics), B07 (remote diagnostics, with eFleet and eSec). Engineering debuggers have no path to actuators (ADR-207 decision 2).

### Crypto (`services/crypto/`)

- **Responsibility.** Hashes, CRC, AES, Ed25519 sign and verify; RSA and ECC declarations that refuse to run outside test builds.
- **Public interface.** `services/crypto/include/eos/crypto.h`: `eos_sha256_*`, `eos_sha512_*`, `eos_crc32`, `eos_crc64`, `eos_aes_init`, `eos_aes_encrypt_block`, `eos_aes_cbc_encrypt`, `eos_rsa_sign_sha256`, `eos_rsa_verify_sha256`, `eos_ecc_sign`, `eos_ecc_verify`. `services/crypto/include/ed25519.h`: `ed25519_create_keypair`, `ed25519_sign`, `ed25519_verify`.
- **Internal structure.** `aes.c`, `sha256.c`, `crc.c`, `rsa_ecc_sha512.c` and the Ed25519 field, group, scalar, SHA-512, sign and verify files (`ed25519_fe.c`, `ed25519_ge.c`, `ed25519_sc.c`, `ed25519_sha512.c`, `ed25519_sign.c`, `ed25519_verify.c`, `precomp_data.h`, `fixedint.h`). `ed25519_sign.c` states the "ref10 formulation".
- **Built by.** `services/crypto/CMakeLists.txt`.
- **Tests.** `tests/test_crypto.c`, `test_crypto_aes.c`, `test_crypto_sha512.c`, `test_crypto_ecc.c`, `test_crypto_rsa.c`, `test_crypto_failclosed.c`, `test_crypto_ed25519_loworder.c`, `test_ed25519_canonical_s.c`, `test_ed25519_rfc8032_kat.c`, `test_ed25519_contract.c`, `test_crc.c`; fuzz `tests/fuzz/fuzz_aes.c`, `tests/fuzz/fuzz_sha256.c`.
- **Design placement.** Catalog "Trust/key/identity/policy" (eSec); register C10 (cryptographic provider: eSec, eos/services/crypto, upstream provider); eos ADR-012 (Proposed) moves to Mbed TLS through PSA; Z1 units build on that provider (EI19).

### Security services (`services/security/`, `services/rtos/`, `services/linux/`)

- **Responsibility.** `services/security`: keystore, ACL, image-signature and secure-boot verify helpers. `services/rtos`: MPU region planner, validator and configuration generator, static RTOS ACL with header generator, lightweight audit log. `services/linux`: host-side generators for BusyBox configuration, dm-verity tables, IMA policy, kernel audit rules and SELinux labelling of a root filesystem.
- **Public interface.** `services/security/include/eos/security.h`: `eos_keystore_init`, `eos_keystore_add`, `eos_keystore_find`, `eos_acl_init`, `eos_acl_add_rule`, `eos_acl_check`, `eos_firmware_verify_sig`, `eos_secureboot_init`, `eos_secureboot_verify_image`. `services/rtos/include/eos/rtos_security.h`: `eos_mpu_add_task`, `eos_mpu_add_region`, `eos_mpu_validate`, `eos_mpu_generate_config`, `eos_rtos_acl_add`, `eos_rtos_acl_check`, `eos_rtos_acl_generate_header`, `eos_rtos_log_record`, `eos_rtos_log_fault`, `eos_rtos_log_export`. `services/linux/include/eos/linux_security.h`: `eos_busybox_*`, `eos_dmverity_*`, `eos_ima_*`, `eos_kaudit_*`, `eos_selinux_*`.
- **Built by.** `services/security/CMakeLists.txt`, `services/rtos/CMakeLists.txt`, `services/linux/CMakeLists.txt` (`eos_linux_security`, links `eos_core`).
- **Tests.** `tests/test_security.c`, `tests/test_mpu_validate.c`, `tests/test_rtos_acl.c`, `tests/test_linux_security_paths.c`, `tests/test_linux_security_fit.c`.
- **Design placement.** L4 trust code hosted for eSec; register C05 (hardware security adapter); `services/linux` is image-assembly tooling that the design does not place (see gaps).

### OS services (`services/os/`)

- **Responsibility.** Software watchdog; file-based updater (download, verify, install and roll back a file); audit trail with file persistence; key-value store with file persistence; CRC-32 and SHA-256 integrity checks.
- **Public interface.** `services/os/include/eos/os_services.h`: `eos_watchdog_init`, `start`, `kick`, `stop`, `check`, `set_callback`; `eos_ota_update_init`, `eos_ota_set_source`, `eos_ota_download`, `eos_ota_update_verify`, `eos_ota_install`, `eos_ota_update_rollback`; `eos_audit_init`, `eos_audit_record`, `eos_audit_save`, `eos_audit_load` (256 entries, levels `INFO` to `UPDATE`); `eos_storage_init`, `set`, `get`, `delete`, `save`, `load` (64 items of up to 1024 bytes); `eos_integrity_check_crc32`, `eos_integrity_check_sha256`.
- **Internal structure.** `services/os/src/os_services.c` (639 lines); `services/os/src/os_services_test_hook.h` injects a test clock for the watchdog.
- **Built by.** `eos_os_services` (`services/os/CMakeLists.txt`, links `eos_crypto`).
- **Tests.** `tests/test_os_services.c`.
- **Design placement.** Register E04 (watchdog and health service, eos). The updater overlaps the Z4 updater role (eFirmware and eBoot) and the audit trail overlaps `eos-auditd` (eSec, Z1); neither is in the design's list of code hosted for other owners (see gaps).

### OTA (`services/ota/`)

- **Responsibility.** A/B slot update on the device: receive chunks, verify the digest, call an installed authenticator, persist through a storage writer, apply, mark valid, roll back, enforce a rollback floor.
- **Public interface.** `services/ota/include/eos/ota.h`: `eos_ota_init`, `eos_ota_check_update`, `eos_ota_begin`, `eos_ota_write_chunk`, `eos_ota_finish`, `eos_ota_verify`, `eos_ota_apply`, `eos_ota_abort`, `eos_ota_rollback`, `eos_ota_mark_slot_valid`, `eos_ota_set_active_slot`, `eos_ota_set_authenticator`, `eos_ota_set_storage_writer`, `eos_ota_set_rollback_floor`, `eos_ota_set_progress_callback`, `eos_ota_get_status`. States `EOS_OTA_STATE_IDLE` to `EOS_OTA_STATE_ERROR`; slots `EOS_OTA_SLOT_A`, `EOS_OTA_SLOT_B`.
- **Internal structure.** `services/ota/src/ota.c` (267 lines). `eos_ota_status_t` carries `version_code` and `rollback_floor`; the header comment states that eBoot reads both at boot.
- **Built by.** `services/ota/CMakeLists.txt`.
- **Tests.** `tests/test_ota.c`; fuzz `tests/fuzz/fuzz_ota_header.c`; example `examples/secure-ota/`.
- **Design placement.** Catalog "Firmware/OTA/flashing" (eFirmware and eBoot); flows F20 and F21 (device side of the install path); register B04 (OTA orchestration: eFirmware plus eBoot plus local updater); `diagrams/07-update-feedback.mmd` nodes `STAGE` and `TRIAL`.

### Package manager (`services/pkg/`, `pkg/`)

- **Responsibility.** `services/pkg`: host-side `.eapp` package database, install, verify, enable, disable, run and stop; trust anchor. `pkg/`: source package model and fetch for the build tool.
- **Public interface.** `services/pkg/eos_pkg.h`: `eos_pkg_init`, `eos_pkg_install`, `eos_pkg_remove`, `eos_pkg_verify`, `eos_pkg_run`, `eos_pkg_stop`, `eos_pkg_list`, `eos_pkg_load_db`, `eos_pkg_save_db`, `eos_pkg_envelope_digest`, `eos_pkg_check_payload_sizes`, `eos_pkg_set_trust_anchor`, `eos_pkg_trust_anchor`. `pkg/include/eos/package.h` and `include/eos/package.h` (two headers of the same name with different content): `eos_package_resolve`, `eos_package_build_graph`, `eos_package_set_from_config`, `eos_fetch_source`, `eos_pkg_option_*`.
- **Internal structure.** `services/pkg/eos_pkg.c` (1809 lines), `services/pkg/eos_pkg_anchor.c`, `services/pkg/eos_pkg_cli.c` (a `main` for `eos-pkg`, built by no target); `pkg/src/package.c`, `pkg/src/fetch.c` (git or tarball sources with a digest check).
- **Built by.** `services/pkg/CMakeLists.txt` (`eos_eapp` host-only; the anchor translation unit for every target) and `pkg/CMakeLists.txt`.
- **Tests.** `tests/test_pkg_trust_anchor.c`, `test_pkg_anchor_usable.c`, `test_pkg_envelope_caps.c`, `test_pkg_install_paths.c`, `test_pkg_stop_pid.c`, `test_pkg_fetch.c`, `test_package.c`.
- **Design placement.** No target owner ([eos#649](https://github.com/embeddedos-org/eos/issues/649), EI33); the `.eapp` envelope is the eApps package format, an unlisted contract that EI29 covers ("application catalog entry and package").

### Filesystem (`services/filesystem/`)

- **Responsibility.** POSIX-like file API.
- **Public interface.** `services/filesystem/include/eos/filesystem.h`: `eos_fs_init`, `eos_fs_format`, `eos_fs_open`, `eos_fs_read`, `eos_fs_write`, `eos_fs_seek`, `eos_fs_tell`, `eos_fs_truncate`, `eos_fs_sync`, `eos_fs_close`, `eos_fs_stat`, `eos_fs_mkdir`, `eos_fs_opendir`, `eos_fs_readdir`, `eos_fs_remove`, `eos_fs_rename`, `eos_fs_exists`; `eos_fs_type_t` lists FAT, littlefs, SPIFFS and RAMFS.
- **Internal structure.** Static in-memory inode table in `services/filesystem/src/filesystem.c` (252 lines).
- **Built by.** `services/filesystem/CMakeLists.txt`.
- **Tests.** `tests/test_filesystem.c`.
- **Design placement.** Register D01 (filesystem framework: eos/services/filesystem plus upstream filesystem); D02, HW10 to HW14 and HW20 (flash and storage semantics, eos); `diagrams/09-storage-and-silicon.mmd` nodes `MTD`, `BLK`, `STORE`; `architecture.md` §4.3 asks for an upstream choice, 64-bit offsets and power-cut tests.

### Service manager (`services/init/`)

- **Responsibility.** In-image service supervision.
- **Public interface.** `services/init/include/eos/service.h`: `eos_svc_init`, `eos_svc_register`, `eos_svc_set_restart_policy`, `eos_svc_set_watchdog`, `eos_svc_add_dependency`, `eos_svc_start`, `eos_svc_stop`, `eos_svc_restart`, `eos_svc_start_all`, `eos_svc_stop_all`, `eos_svc_tick`, `eos_svc_get_state`. States `EOS_SVC_STOPPED` to `EOS_SVC_RESTARTING`; up to four dependencies per service.
- **Built by.** `services/init/CMakeLists.txt`.
- **Tests.** `tests/test_service.c`.
- **Design placement.** Register G02 (service manager: eos task supervision, systemd on Linux); `baseline/diagrams/04-daemon-readiness.mmd` node `S` (storage recovery and supervisor) only on an RTOS gateway, if one is selected.

### Compatibility layers (`services/compat/`, `services/posix/`, `services/linux_ipc/`, `services/vxworks/`)

- **Responsibility.** OS adapter interface with eos and POSIX implementations (`services/compat/src/os_adapter.c`, `os_adapter_eos.c`, `os_adapter_posix.c`); POSIX threads, sync, IPC, signals, time and I/O shims (`services/posix/`); Linux epoll, eventfd, pipe, Unix-socket and SysV IPC shapes (`services/linux_ipc/`); VxWorks task, semaphore, message queue, interrupt and watchdog shapes (`services/vxworks/`).
- **Public interface.** `services/compat/include/eos/os_adapter.h` (`eos_os_adapter_register`, `eos_osa_task_create`, `eos_osa_mutex_*`, `eos_osa_queue_*`); `services/posix/include/eos/posix_*.h` (`struct timespec` with `int64_t` fields in `posix_time.h`); `services/linux_ipc/include/eos/linux_ipc.h`, `linux_sysv_ipc.h`; `services/vxworks/include/eos/vxworks_*.h`.
- **Built by.** `services/CMakeLists.txt`: compat by default; posix, vxworks and linux_ipc only with `EOS_ENABLE_POSIX`, `EOS_ENABLE_VXWORKS`, `EOS_ENABLE_LINUX_IPC`.
- **Tests.** `tests/test_os_adapter.c`, `test_posix_io.c`, `test_posix_threads.c`, `test_posix_time.c`, `test_vxworks_task.c`; `ci.yml` job `optional-features` builds with `EOS_ENABLE_POSIX=ON`.
- **Design placement.** Catalog "OS/runtime/libs" (eos or selected OS).

### Device services (`services/sensor/`, `services/motor/`, `services/gps/`, `services/ui/`)

- **Responsibility.** Sensor registry with read, filtered read (average, median, low-pass, Kalman), calibration offset and scale (`services/sensor/include/eos/sensor.h`); motor control with speed and position PID, output clamps, trajectories, stop, emergency stop and a stall flag (`services/motor/include/eos/motor_ctrl.h`); NMEA RMC parser (`services/gps/include/eos/gps_nmea.h`); LVGL display, touch and gesture glue (`services/ui/include/eos/ui.h`).
- **Public interface.** `eos_sensor_register`, `eos_sensor_read`, `eos_sensor_read_filtered`, `eos_sensor_calibrate`, `eos_sensor_auto_calibrate` (a reading carries `value`, `min`, `max`, `timestamp_ms`, `valid`); `eos_motor_ctrl_configure`, `set_speed`, `set_position`, `run_trajectory`, `stop`, `emergency_stop`, `update`, `get_status`; `eos_gps_parse_gprmc`; `eos_ui_init`, `eos_ui_task_handler`, `eos_ui_on_gesture`.
- **Built by.** `services/sensor`, `services/motor` and `services/gps` CMake files; `services/ui` only when an `lvgl` target exists (`services/ui/CMakeLists.txt`, `EOS_BUILD_UI` default OFF).
- **Tests.** `tests/test_sensor.c`, `tests/test_motor_ctrl.c`, `tests/test_gps.c`, `tests/test_ui_gesture.c`, `tests/test_ui_touch_drv.c` (with `tests/mocks/lvgl.h`).
- **Design placement.** Nearest current code to flow F01 (capture to control) and F02 (control to output driver); registers S2-56 (sensor service), H05 (motion control, eos local controller), H07 (sensor pipeline), G09 (input); catalog "Protection/control" has no component (see [DATA-FLOW.md](DATA-FLOW.md)).

### Datacenter helpers (`services/datacenter/`)

- **Responsibility.** BMC sensor and power control, thermal zones and fans, RAID set model, failover heartbeat, load balancer, QoS queues, route table, health checks.
- **Public interface.** `services/datacenter/include/eos/datacenter.h`: `eos_bmc_*`, `eos_thermal_*`, `eos_raid_*`, `eos_failover_*`, `eos_lb_*`, `eos_qos_*`, `eos_route_*`, `eos_health_*`.
- **Built by.** `services/datacenter/CMakeLists.txt` (`eos_datacenter`).
- **Tests.** `tests/test_datacenter.c`, `tests/test_datacenter_vm.c`.
- **Design placement.** None: the design's S role covers site, fleet or server, but no catalog cluster or register entry names these functions for eos (see gaps).

### AI bridge (`layers/ai/`)

- **Responsibility.** Lifecycle and intent API between an eos application and eAI, eNI and eIPC.
- **Public interface.** `layers/ai/include/eos_ai.h`: `eos_ai_init`, `eos_ai_start`, `eos_ai_stop`, `eos_ai_state`, `eos_ai_send_intent`, `eos_ai_send_tool_request`, `eos_ai_receive_result`, `eos_ai_print_status`; status `EOS_AI_OK` to `EOS_AI_ERR_NOT_READY`.
- **Built by.** `layers/ai/CMakeLists.txt` (`eos_ai`), which the root `CMakeLists.txt` does not add; it links `eipc_sdk_c` when that target exists.
- **Tests.** None.
- **Design placement.** EC11 consumer; Z3 proposals only, with no path to HAL or actuators (flow F28 deny).

### Build tool CLI (`cmd/eos/`)

- **Responsibility.** Host command `eos`.
- **Public interface.** `cmd/eos/main.c`: `build`, `system`, `firmware`, `hybrid`, `add`, `clean`, `info`, `help` (handlers `cmd_build`, `cmd_system`, `cmd_firmware`, `cmd_hybrid`, `cmd_add`, `cmd_clean`, `cmd_info`); options `-c/--config` (default `eos.yaml`), `-n`, `-j`. `cmd/eos/exec_argv.h` runs external programs as argv vectors.
- **Built by.** `cmd/eos/CMakeLists.txt`, added only when not cross-compiling (`CMakeLists.txt`).
- **Tests.** `tests/test_exec_argv.c`; CTest `eos_cli_version`.
- **Design placement.** Engineering plane (Z5); target owner open ([eos#649](https://github.com/embeddedos-org/eos/issues/649), EI33).

### Build core (`core/`)

- **Responsibility.** Configuration model and parser, package and layer graph, scheduler, content cache, lockfile, logging, external-command helper.
- **Public interface.** `core/include/eos/config.h` (`eos_config_load`, `eos_config_init`, `eos_package_option_get`); `graph.h` (`eos_graph_add_node`, `eos_graph_add_edge`, `eos_graph_topological_sort`); `scheduler.h` (`eos_scheduler_init`, `eos_scheduler_execute`); `cache.h` (`eos_cache_check`, `eos_cache_store`, `eos_cache_compute_hash`); `lockfile.h` (`eos_lockfile_generate`, `eos_lockfile_save`, `eos_lockfile_load`, `eos_lockfile_is_current`); `layer.h` (`eos_layer_load`, `eos_layer_set_load`); `log.h` (`eos_log`, `eos_log_set_level`, `eos_log_set_module_level`, `eos_log_ring_*`); `shell_cmd.h` (`eos_shell_cmd_run`, `eos_shell_word_is_safe`); `types.h`; `error.h` (`EosResult`, `eos_error_str`).
- **Internal structure.** `core/src/config.c` (538 lines; workspace defaults `.eos/build` and `.eos/cache`); `scheduler.c` (build directory `.eos/build`); `log.c` (64-entry ring); the size of `EosConfig` is guarded by `tests/test_config_size.c` and the design notes `docs/eosconfig-*.md`.
- **Built by.** `core/CMakeLists.txt`.
- **Tests.** `tests/test_config.c`, `test_config_size.c`, `test_config_headers.c`, `test_graph.c`, `test_cache.c`, `test_scheduler_cache_key.c`, `test_log.c`, `test_shell_cmd.c`.
- **Design placement.** Logging is register E01 (eos core logging); the graph, scheduler, cache and lockfile overlap ebuild EP2 and EP3 and the EB:B03 rule against a second lock ([eos#649](https://github.com/embeddedos-org/eos/issues/649), EI33).

```mermaid
flowchart LR
  CLI["cmd/eos/main.c"] --> CFG["core/config.c: eos.yaml"]
  CFG --> LAY["core/layer.c: layers/**/layer.yaml"]
  CFG --> PKGR["pkg/: resolve, fetch with digest"]
  PKGR --> GR["core/graph.c: topological order"]
  GR --> SCH["core/scheduler.c: .eos/build"]
  SCH --> CACHE["core/cache.c: .eos/cache"]
  SCH --> BE["backends/src: configure, build, install, clean"]
  BE --> CMDH["core: external-command helper"]
  CLI --> ARGV["cmd/eos/exec_argv.c: argv runner (eos clean)"]
  CLI --> SYSB["systems/: image, rootfs, firmware, docs"]
  SYSB --> BE
  CLI --> LOCK["core/lockfile.c"]
  TC["toolchains/: cmake files, yaml, eos_toolchain"] --> SCH
```

### Build backends (`backends/`)

- **Responsibility.** Adapters from the scheduler to native build systems.
- **Public interface.** `include/eos/backend.h`: `EosBackend` with `configure`, `build`, `install`, `clean`; `eos_backend_registry_init`, `eos_backend_register`, `eos_backend_find`, `eos_backend_find_by_type`, and `eos_backend_<name>_init` for autotools, buildroot, cargo, cmake, freertos, kbuild, make, meson, ninja, nuttx and zephyr (`EOS_MAX_BACKENDS` 16).
- **Internal structure.** One file per adapter in `backends/src/` (44 to 149 lines) plus `backends/src/backend.c` (registry).
- **Built by.** `backends/CMakeLists.txt`.
- **Tests.** `tests/test_backend_install.c`, `tests/test_shell_cmd.c`, `tests/test_firmware.c`.
- **Design placement.** ebuild adapters (EB:B05 names ebuild `firmware.py` as the authoritative Zephyr adapter).

### Systems (`systems/`)

- **Responsibility.** Linux image, rootfs, hybrid and RTOS firmware assembly; documentation build.
- **Public interface.** `systems/include/eos/system.h`: `eos_system_init`, `eos_system_build`, `eos_system_build_kernel`, `eos_system_build_rootfs`, `eos_system_build_image`, `eos_firmware_init`, `eos_firmware_build`, `eos_firmware_flash`, `eos_hybrid_init`, `eos_hybrid_build`, `eos_docs_build`.
- **Built by.** `systems/CMakeLists.txt` (links `eos_backends`).
- **Tests.** `tests/test_firmware.c` (two example-configuration cases skip, [eos#399](https://github.com/embeddedos-org/eos/issues/399)).
- **Design placement.** "Code for other owners" without a named owner ([eos#649](https://github.com/embeddedos-org/eos/issues/649)); `eos_firmware_flash` is a programming entry point that EI21 does not list.

### Toolchains (`toolchains/`)

- **Responsibility.** CMake toolchain files (`aarch64-linux-gnu`, `arm-cortex-m4`, `arm-linux-gnueabihf`, `arm-none-eabi-r5`, `arm-none-eabi-stm32f4`, `riscv64-linux-gnu`, `xtensa-esp32`), YAML descriptors read by the build tool, and the `eos_toolchain` loader (`toolchains/include/eos/toolchain.h`: `eos_toolchain_load`, `eos_toolchain_load_by_target`, `eos_toolchain_detect_host`).
- **Built by.** `toolchains/CMakeLists.txt`.
- **Tests.** `tests/test_toolchain_path_overflow.c`, `tests/unit/test_toolchain_specs.py`.
- **Design placement.** Build-tool half; EB:B12 asks for exact target and SDK identities (diagram `diagrams/05-build-dag.mmd` node `ENV`).

### Layers (`layers/`)

- **Responsibility.** Declarative layers for the build tool: BSP (`layers/bsp/generic-x86`, `qemu-arm64`, `raspberrypi4`, `stm32h7`, `stm32mp1`), RTOS (`layers/rtos/freertos`, `zephyr`), distro (`layers/distro/minimal`), product (`layers/product/demo`) and core (`layers/core`). `layers/ai` is code and has its own subsection.
- **Internal structure.** One `layer.yaml` per layer, read by `core/src/layer.c`. `cmake/ebuild_layers.cmake` would pull ebuild's EAI, ENI, EIPC and eOSuite layers into eos when `EOS_WITH_EBUILD` is set; no CMake file includes it.
- **Design placement.** Build-tool half ([eos#649](https://github.com/embeddedos-org/eos/issues/649)).

### Shared headers (`include/eos/`)

- **Responsibility.** `eos_config.h` (every `EOS_ENABLE_*` default 0 and the `EOS_PRODUCT_*` branches), `version.h.in` (generates `eos/version.h` from `project(EoS VERSION 0.5.0)`), `quality.h` (attribute macros and `EOS_API_VERSION`), `backend.h`, `package.h`, `gps_data.h` (`eos_gps_data_t`, `eos_gps_coord_from_nmea`), `eos_windows.h`.
- **Tests.** `tests/check_headers_standalone.cmake`, `tests/check_include_guards.cmake` (CTest `eos_headers_standalone`, `eos_include_guards`), `tests/test_config_headers.c`.
- **Design placement.** eos public contract surface; one version source (`docs/api-versioning-policy.md`), the rule EI35 states.

### Boards and BSP (`boards/`)

- **Responsibility.** 86 YAML descriptors (72 named `generic-*`); Cortex-M startup and linker scripts (`boards/startup_stm32f407.S`, `boards/stm32f407vg.ld`, `boards/lm3s6965evb.ld`, `boards/mps2_an505.ld`); STM32F407 Discovery BSP (`boards/stm32f407_discovery/`); ESP32 BSP (`boards/esp32/`: startup, linker script, board code, syscalls); BSP validation runner (`boards/validation/bsp_test_runner.c`, built by nothing, [eos#329](https://github.com/embeddedos-org/eos/issues/329)).
- **Built by.** Descriptors are data checked by `tests/test_board_configs.c`; STM32F407 board code by `build.yml` job `build-arm`; ESP32 BSP by `build.yml` and `sim/qemu_esp32/`.
- **Design placement.** Catalog "Board, memory, storage" (ePhysicalAI-PCB-Hardware-Designs plus eos); registers L01 (board support manager), L09 (BSP identity), HW07 (memory map: linker scripts), HW08 (DRAM init, BSP); EC02 producer (target capability); EI34 board-ID derivation.

### Product profiles (`products/`)

- **Responsibility.** 48 headers of `EOS_ENABLE_*` defines selected by `EOS_PRODUCT` through `include/eos/eos_config.h`.
- **Tests.** `tests/test_board_configs.c`; `tests/test_profiles.c` is unregistered; `nightly.yml`, `weekly.yml` and `release.yml` `product-builds` jobs.
- **Design placement.** Feature input to the EC01 product envelope; flags that no source reads are tracked in [eos#407](https://github.com/embeddedos-org/eos/issues/407).

### Schemas (`schemas/`)

- **Responsibility.** `schemas/board.schema.yaml` (board format), `schemas/hal_map.yaml` (22 HAL interfaces mapped to headers, prefixes and enable flags), `schemas/peripherals.yaml` (20 peripheral types). `schemas/README.md` calls them "the contract between eos and ebuild", consumed by ebuild `EosConfigGenerator` and `EosHardwareAnalyzer`.
- **Design placement.** OD-4 (contract and schema home) names "`eos/schemas` duplicated in ebuild"; the contract index rows EC02 and EC04 do not cite these files (see gaps).

### Simulation harnesses (`sim/`)

- **Responsibility.** `sim/qemu_cortex_m3/` (LM3S6965 scheduler test; `sim.yaml` consumed by `ebuild sim` and `build.yml`), `sim/qemu_cortex_m33/` (FPU context test), `sim/qemu_esp32/` (scheduler, context, SMP, fault, bus, peripheral and RTC tests; board suite; ESP32 Secure Boot V2 and flash-encryption provisioning scripts `secure_image.sh`, `secure_burn.sh`, `secure_rehearse.sh`), `sim/qemu_arm64/` (AArch64 harness and a committed `eos_simulation_report.txt`), `sim/rpi4/`, `sim/stm32mp1/` (entry points and linker scripts), `sim/cad_pipeline_output/` (committed output of ebuild `cad_pipeline.py`: board manifest, DTS, linker script, recipe and toolchain file for "EoS Reference Board v1.0").
- **Built by.** `build.yml` (`test-qemu`, `test-qemu-esp32`), `eos-simulation.yml` (`build-kernel`, `simulate-qemu`), per-directory `build.sh`.
- **Design placement.** EoSim owns simulator infrastructure and receipts (EB:B11); harness output is not EC06 evidence. The AArch64 harness is tracked in [eos#650](https://github.com/embeddedos-org/eos/issues/650). The ESP32 provisioning scripts are a programming path and a boot choice, and the CAD output is hardware-derived; both are gaps below.

```mermaid
flowchart TB
  subgraph CI["Workflows"]
    BLD["build.yml: test-qemu, test-qemu-esp32"]
    SIMW["eos-simulation.yml: build-kernel, simulate-qemu"]
  end
  BLD --> M3["sim/qemu_cortex_m3 + sim.yaml"]
  BLD --> ESP["sim/qemu_esp32: seven test programs"]
  SIMW --> A64["sim/qemu_arm64 harness (eos#650)"]
  ESP --> BOARD["board_suite.sh: esptool write at 0x1000"]
  ESP --> SEC["secure_image.sh, secure_rehearse.sh, secure_burn.sh"]
  CAD["sim/cad_pipeline_output: generated DTS, linker script, recipe"] -.->|"read by no target or workflow"| SIMW
  EBUILDSIM["ebuild sim"] --> M3
```

### Examples (`examples/`)

- **Responsibility.** `ble-sensor`, `blink-gpio`, `hmi-panel`, `multicore-amp`, `multitask-rtos`, `posix-app`, `secure-ota`, `uart-echo`, `ui-touchscreen`, `watchface` (each with `CMakeLists.txt`, `eos.yaml`, `main.c`, `README.md`); `demo-linux`, `industrial-gateway`, `motor-controller` (only `eos.yaml`).
- **Design placement.** `eos.yaml` examples are named in EC01's current schema reference.

### Tests (`tests/`)

- **Responsibility.** 75 CTest entries (`tests/CMakeLists.txt`), including four CMake-script checks (`eos_cli_version`, `eos_include_guards`, `eos_headers_standalone`, `eos_sim_banner_version`); unregistered C files `tests/test_emulation_simulation.c`, `test_net_mock.c`, `test_performance_benchmarks.c`, `test_profiles.c`, `main_system_test.c` (the last compiled by `build.yml` and `scripts/build_arm.sh`); pytest suites in `tests/unit/` (14 files), `tests/functional/`, `tests/performance/`, `tests/simulation/`; four libFuzzer targets in `tests/fuzz/`; shared Ed25519 vectors `tests/vectors/ed25519_contract_vectors.h`.
- **Design placement.** Component tests feed end-to-end flow stage 5; ADR-208 and EC06 define what a pass is ([ERROR-HANDLING.md](ERROR-HANDLING.md)).

### Repository tooling (`scripts/`, `tools/`, `run_all_tests.py`, `cmake/`)

- **Responsibility.** `scripts/generate_sbom.py` (CycloneDX 1.5 into `sbom.json`), `scripts/check_third_party.py` (ADR-017 check), `scripts/check_traceability.py` (checks `docs/compliance/traceability_matrix.md` references), `scripts/cve_check.sh`, `scripts/measure_footprint.py`, `scripts/bootstrap.sh`, `scripts/build_arm.sh`, `scripts/build_qemu.sh` (hard-codes a developer home directory); `tools/gen_ed25519_contract_vectors.py`; `run_all_tests.py` (pytest wrapper); `cmake/cppcheck.cmake`, `cmake/deps.cmake` (unused, eos#657), `cmake/ebuild_layers.cmake` (unused).
- **Tests.** `tests/unit/test_check_third_party.py`, `test_check_traceability.py`, `test_measure_footprint.py`, `test_ci_gate.py`, `test_ci_static_analysis.py`, `test_cmake_test_registration.py`.

### Third-party area (`third_party/`)

- **Responsibility.** Holds only `third_party/README.md`, the import procedure for eos ADR-017. `NOTICE` lists "(none yet)" and `sbom.json` has zero components.
- **Design placement.** EB:B01; V1023 secure supply-chain evidence (ebuild and `.github`). Upstream-derived code outside this directory is a gap in [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md).

### CI and automation (`.github/`)

- **Responsibility.** 20 workflow files, `.github/actions/install-eosim/action.yml`, `.github/scripts/ci-gate-check.sh`, `.github/codeql/codeql-config.yml`, `.github/PULL_REQUEST_TEMPLATE.md`. Job lists are in [EXECUTION-FLOW.md](EXECUTION-FLOW.md).
- **Design placement.** Seven allowlisted file names and the reusable guard and approval gate (EI18, [eos#598](https://github.com/embeddedos-org/eos/issues/598)).

### Documentation collections (`docs/`)

- **Responsibility.** `docs/adr/` (local ADR-012 to ADR-019), `docs/architecture/` (this set), `docs/architecture.md`, design notes at the `docs/` root, `docs/process/` (status ledger and agent process files), `docs/book/` (36 chapters and a PDF build), `docs/wiki/`, `docs/tutorials/`, `docs/track1/`, `docs/safety/` (robot contract and work-in-progress standards drafts), `docs/compliance/`, `docs/qms/`, `docs/release/`, `docs/site/`, `docs/screenshots/`, `docs/videos/`. The README reconciles every design document.
- **Design placement.** EI17 (architecture docs), EI16 (claims, [eos#653](https://github.com/embeddedos-org/eos/issues/653)).

### Promo and agent prompts (`promo/`, `.ai/`)

- **Responsibility.** `promo/generate_audio.py` and `promo/promo_scene.py` (manim and edge-tts promo video, built by `video-build.yml`); `.ai/*.md` (ten agent role prompts: architect, backend, docs, frontend, performance, planner, release, reviewer, security, testing).
- **Design placement.** No runtime role. Engineering agents fall under register V1034 (owners EoStudio, `.github`, ebuild): they never self-approve or sign (ADR-205).

### Root packaging and metadata

- **Responsibility.** `Dockerfile` (`ubuntu:22.04` builder, test-runner and production stages), `CMakePresets.json`, `CTestCustom.cmake`, `build.yaml` (ebuild entry config: name `eos`, version `0.5.0`, backend `cmake`), `sbom.json`, `mkdocs.yml`, `Doxyfile`, `llms.txt`, `llms-full.txt`, `CITATION.cff`, `codecov.yml`, `.coveragerc`, `.clang-format`, `.clang-tidy`, `.editorconfig`, `.reuse/dep5`, `funding.json`, `.well-known/funding.json`.
- **Design placement.** EC01 (`build.yaml`), EC07 (SBOM), EI35 rule of one version source.

## Extension points

| Extension point | Mechanism | Path |
| --- | --- | --- |
| New HAL platform | Implement an `eos_hal_backend_t` and register it before `eos_hal_init`, or add a backend source chosen in `CMakeLists.txt` | `hal/include/eos/hal.h`, `hal/src/hal_common.c` |
| Vendor SDK adapters | Proposed policy: thin adapters onto CMSIS and vendor SDKs below the eos HAL | `docs/adr/ADR-015-vendor-hal-adapter-policy.md` (Proposed) |
| Kernel port | Implement the `eos_port_*` contract | `kernel/include/eos/arch.h` |
| Product feature set | Add a header in `products/` and a branch in `include/eos/eos_config.h` | `include/eos/eos_config.h` |
| Board descriptor | Add `boards/<name>.yaml` matching `schemas/board.schema.yaml` | `schemas/board.schema.yaml` |
| Power backend | `eos_power_register_backend` | `power/include/eos/power.h` |
| OS adapter | `eos_os_adapter_register` | `services/compat/include/eos/os_adapter.h` |
| Build backend | Register an `EosBackend` | `include/eos/backend.h`, `backends/src/backend.c` |
| Build layer | Add a `layer.yaml` | `core/src/layer.c` |
| OTA authentication and storage | `eos_ota_set_authenticator`, `eos_ota_set_storage_writer` callbacks | `services/ota/include/eos/ota.h` |
| Package trust anchor | `eos_pkg_set_trust_anchor` or a build-time anchor | `services/pkg/eos_pkg_anchor.c` |
| Third-party code | `third_party/<name>/` with `UPSTREAM` and `LICENSE`, listed in `NOTICE` | `third_party/README.md`, `docs/adr/ADR-017-third-party-and-sbom-policy.md` |

## Current state

- Every module translation unit is gated by an `EOS_ENABLE_<MODULE>` flag that defaults to 0 in `include/eos/eos_config.h`; a product profile or the test block in `CMakeLists.txt` turns modules on.
- The HAL core uses `void` returns for writes, a `bool` `eos_gpio_read` and SPI and I2C calls without a timeout parameter (`hal/include/eos/hal.h`, GPIO, SPI and I2C sections).
- Code hosted for other owners, by current location: `net/` (eNet), `services/crypto/` and `services/security/` (eSec), `services/ota/` (eFirmware and eBoot), `services/pkg/` and `pkg/` (no target owner named), `systems/` (no target owner named), `layers/ai/` (eAI), `backends/src/zephyr_backend.c` (ebuild `firmware.py` is the authoritative Zephyr adapter, EB:B05). `services/os/`, `services/linux/` and `services/datacenter/` are not in the design's list.
- No component implements a Z0 local controller, function-specific protection, a receiver for typed requests or the `eos-deviced` unit.
- Source compiled by no CMake target or workflow at 72237db: `hal/src/hal_stm32f4/*.c`, `hal/src/hal_extended.c`, `hal/src/backends/*.c`, `drivers/src/driver.c`, `services/pkg/eos_pkg_cli.c`, `boards/validation/bsp_test_runner.c`; `layers/ai` has a CMake file that the root build does not add.
- `docs/process/STATUS.md` lists per-subsystem maturity with evidence; this document does not restate it as stronger.

## Target state (v10.2.1)

- **HAL v2** (EI23): every call returns an explicit status, states output capacity, a bounded timeout, calling context, ownership and reset behaviour; deprecation window for existing callers; EC17 status codes; host tests plus one board or emulator test of timeout and error paths; no arbitrary MMIO from userspace agents.
- **Driver lifecycle** (`baseline/hardware-engineering-reference.md` §7): UNBOUND, PROBED, INITIALIZED, READY, ACTIVE, QUIESCING, STOPPED or SUSPENDED, with FAULTED and REMOVED explicit; recovery revalidates identity and state.
- **Device runtime components** (`architecture.md` §5.1, §5.3): a deterministic local controller (Z0) fed by qualified acquisition; function-specific protection; a receiver that checks the authorization, epoch, expiry and bounds of every typed request before the controller acts; a watchdog; bounded queues with an overflow policy; the controller authority lifecycle of `baseline/diagrams/06-control-authority.mmd` (register V1004).
- **Storage** (`architecture.md` §4.3, `baseline/hardware-engineering-reference.md` §4): an upstream filesystem on a raw-flash API (the design's semantic names are `flash_get_geometry`, `flash_read`, `flash_program`, `flash_erase`, `flash_sync`, `flash_get_health`) or a block API with flush; 64-bit offsets; power-cut tests.
- **`eos-deviced`** (EI19, Z2): restricted typed requests from the workflow to the device receiver, with a first design record in `docs/architecture`, an entry in `gateway.units[]` (name, owner, zone, depends_on, readiness, restart).
- **Media capture** (EI26): an EC19 descriptor with format, size, DMA ownership, timestamps, backpressure, release and privacy fields; unknown authority-critical fields fail closed.
- **HSI alignment** (EC04, `architecture.md` §4.3): board descriptors derived from ePhysicalAI-PCB-Hardware-Designs and carrying its board ID (EI34); generated headers, BSP, device tree and driver agree with one register description.
- **Accelerator interface** (EI13): research only; an accelerator delegate calls an approved OS driver and never maps arbitrary registers (`architecture.md` §5.4). The current design sketch is `docs/track1/accelerator-hal-profiles.md`.
- **Programming and boot choice** (EI21, `architecture.md` §4.3): one programming owner; a per-target ADR for any boot choice other than eBoot; no automatic OTP, eFuse or irreversible debug actions.
- **Hosted code** moves only when each target repository's move criteria are met (eNet README, eSec#5).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| HAL v2 requirement not met: `void` writes, `bool` `eos_gpio_read`, SPI and I2C without timeouts | `hal/include/eos/hal.h` | EI23 ([eos#638](https://github.com/embeddedos-org/eos/issues/638)) |
| Local ADR-015 (Proposed) states "The EoS HAL API does not change", which contradicts the signature changes EI23 requires | `docs/adr/ADR-015-vendor-hal-adapter-policy.md` (Decision 1) | EI23 (acceptance criterion names ADR-015) |
| No Z0 local controller, protection function or typed-request receiver exists in eos | No such component under `services/`, `drivers/` or `kernel/`; `docs/safety/robot-control-contract.md` is labelled a contract slice | EI08 |
| `eos-deviced` is not implemented and has no first design record | `services/` listing | EI19 ([eos#629](https://github.com/embeddedos-org/eos/issues/629)) |
| Board descriptors carry no ePhysicalAI-PCB-Hardware-Designs board ID, and local ADR-016 makes DTS the board source without relating it to the HSI authority | `boards/stm32f4.yaml`, `schemas/board.schema.yaml`, `docs/adr/ADR-016-devicetree-and-kconfig.md` | EI34; [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| The design names no target owner for `services/pkg/`, `pkg/`, `systems/`, `core/`, `backends/`, `cmd/eos/`, `layers/` and `toolchains/` | `architecture.md` §2 eos row; paths above | [eos#649](https://github.com/embeddedos-org/eos/issues/649) (EI33) |
| `services/os/` (file updater, audit trail, key-value store), `services/linux/` (image security configuration) and `services/datacenter/` are neither in the design's list of code hosted for other owners nor placed in any catalog cluster or register entry | `services/os/include/eos/os_services.h`, `services/linux/include/eos/linux_security.h`, `services/datacenter/include/eos/datacenter.h`; `architecture.md` §2 eos row; ADR-207 ratification row for eos | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| Neither driver registry has the design's driver lifecycle (no PROBED, INITIALIZED, QUIESCING, FAULTED or REMOVED state), and no backlog item covers driver conformance (EI23 covers the HAL only) | `drivers/include/eos/drivers.h` (`EOS_DRV_STATE_*`), `drivers/include/eos/driver.h` (`EosDrvState`); `baseline/hardware-engineering-reference.md` §7 | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| The STM32F4 HAL backend, the STM32F4 extended HAL and six desktop backends are compiled by no CMake target or workflow, although local ADR-015 uses the STM32F4 implementation as the differential reference | `boards/stm32f407_discovery/board.cmake` (included by no CMake file), `hal/src/hal_stm32f4/`, `hal/src/hal_extended.c`, `hal/src/backends/`; `docs/adr/ADR-015-vendor-hal-adapter-policy.md` (Decision 4) | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| eos holds an ESP32 Secure Boot V2 and flash-encryption provisioning procedure and an esptool flashing suite: a programming path EI21 does not list among the candidates for one programming owner, and a ROM boot choice with no per-target boot ADR | `sim/qemu_esp32/secure_burn.sh`, `secure_image.sh`, `secure_rehearse.sh`, `board_suite.sh`, `sim/qemu_esp32/README.md`; `architecture.md` §4.3 ("Boot choice", "Programming owner") | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| `sim/cad_pipeline_output/` holds hardware-derived artifacts generated from a KiCad board by ebuild `cad_pipeline.py`, with no pinned V0 to V4 bundle, no board ID and no HardwareGenerationGate binding; no build target or workflow reads them, and the `eos-simulation.yml` steps that would regenerate such files from eFab are commented out because that repository cannot be checked out | `sim/cad_pipeline_output/eos_generated.dts` ("Tool: ebuild cad_pipeline.py"), `sim/cad_pipeline_output/board_manifest.json`; `.github/workflows/eos-simulation.yml` (job `test-cad-pipeline`) | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| Second, unbuilt driver registry | `drivers/src/driver.c`, `drivers/include/eos/driver.h` | [eos#380](https://github.com/embeddedos-org/eos/issues/380) |
| Extended-HAL backend vtable stored but never dispatched | `hal/src/hal_extended_stubs.c` | [eos#381](https://github.com/embeddedos-org/eos/issues/381) |
| Crypto and security code has no move criteria to eSec | `services/crypto/`, `services/security/`; design cites eSec#5 | [eSec#5](https://github.com/embeddedos-org/eSec/issues/5) |
| Existing documents disagree with the code and with each other (`docs/process/STATUS.md` HAL host-backend row; `docs/architecture.md` §1 on hardware runs) | `docs/process/STATUS.md`, `hal/src/hal_common.c`, `hal/include/eos/hal.h`, `docs/architecture.md`, `README.md` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| Accelerator HAL exists only as a design sketch | `docs/track1/accelerator-hal-profiles.md` | EI13 |
