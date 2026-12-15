# eos: component design

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Component table

"Owner today" is the single default rule in `CODEOWNERS` (eos maintainers); per-path owners do not exist, and named owners and backups are open decision OD-7. "Target owner" is from `architecture.md` §2 and §5.1.

| Component | Path | Responsibility (current) | Owner today | Target owner (v10.2.1) |
| --- | --- | --- | --- | --- |
| Kernel | `kernel/src/task.c`, `sync.c`, `ipc.c`, `multicore.c`, `mem/heap.c`; arch ports `kernel/src/arch/arm_cm/`, `kernel/src/arch/xtensa_lx6/` | Tasks, mutexes, semaphores, queues, software timers, multicore affinity, heap; builds `eos_kernel` | eos maintainers | eos (native kernel research, L3) |
| HAL | `hal/include/eos/hal.h`, `hal/include/eos/hal_extended.h`, `hal/src/hal_common.c` | Dispatch of GPIO, UART, SPI, I2C, timer, IRQ and tick calls to a registered `eos_hal_backend_t`; extended peripherals declared | eos maintainers | eos (`eos/hal`, ADR-206) |
| HAL backends | `hal/src/hal_linux.c`, `hal_win32.c`, `hal_rtos.c`, `hal/src/hal_esp32/`, `hal/src/hal_stm32f4/`, `hal/src/backends/` | Platform implementations; extended calls return `-1` unless a backend provides them (`hal/src/hal_extended_stubs.c`) | eos maintainers | eos |
| Drivers | `drivers/src/driver_framework.c`, `drivers/src/gps_nmea.c`, `drivers/devicetree/devicetree.c` | Driver registration and lifecycle; flattened devicetree parser | eos maintainers | eos (`eos/drivers`, ADR-206) |
| Power | `power/src/power.c` | Power-state abstraction over the HAL | eos maintainers | eos |
| Networking | `net/src/net.c`, `net/src/net_posix.c`, `net/src/mqtt_codec.c` | Socket-shaped API (POSIX on host), MQTT 3.1.1 codec with connect and disconnect | eos maintainers | eNet holds the design; implementation stays in `eos/net` until eNet's move criteria are met |
| Crypto | `services/crypto/` | AES, SHA-256, SHA-512, CRC, Ed25519; RSA and ECC routines refuse to run without a test-only build flag (`services/crypto/src/rsa_ecc_sha512.c`) | eos maintainers | eSec (L4); move open in eSec#5 |
| Security services | `services/security/`, `services/rtos/`, `services/linux/` | Keystore, access-control list, secure-boot verify path, MPU task-isolation API, Linux security surface | eos maintainers | eSec policy; eos security maintainers for implementation (adoption map, eSec row) |
| OTA | `services/ota/` | Slot model, authenticator-gated apply, storage-writer hook, rollback floor | eos maintainers | `eos-updated` integration owned by eFirmware and eBoot (Z4) |
| Package manager | `services/pkg/`, `pkg/` | Host-side `.eapp` install, verify and run; trust-anchor state; package metadata and fetch for the build tool | eos maintainers | Not named in the design; listed as "code for other owners" in `architecture.md` §2 |
| Filesystem | `services/filesystem/` | File API over an in-memory inode table | eos maintainers | eos (storage services) |
| Service manager | `services/init/` | Service lifecycle with restart policy, health callback and watchdog timeout fields (`services/init/include/eos/service.h`) | eos maintainers | eos (candidate substrate for unit readiness; not verified) |
| OS services | `services/os/` | Software watchdog and OS helpers (`services/os/src/os_services.c`) | eos maintainers | eos |
| Compatibility layers | `services/compat/`, `services/posix/`, `services/linux_ipc/`, `services/vxworks/` | POSIX, SysV and VxWorks-shaped APIs over eos primitives | eos maintainers | eos |
| Domain services | `services/sensor/`, `services/motor/`, `services/gps/`, `services/ui/`, `services/datacenter/` | Sensor, motor, GNSS, UI and datacenter helpers | eos maintainers | eos (device services) |
| AI bridge | `layers/ai/include/eos_ai.h`, `layers/ai/src/eos_ai.c` | Lifecycle and intent API; bridge functions do not transmit | eos maintainers | eAI (EC11 producer); eos is a consumer |
| Debug | `debug/src/gdb_stub.c`, `debug/src/coredump.c` | GDB remote stub (compiled out unless `EOS_ENABLE_GDB_STUB`) and core-dump capture | eos maintainers | eos |
| Build tool CLI | `cmd/eos/main.c`, `cmd/eos/exec_argv.c` | `eos build`, `system`, `firmware`, `hybrid`, `add`, `clean`, `info` | eos maintainers | Not eos in the target design (ebuild owns the engineering plane) |
| Build core | `core/src/config.c`, `graph.c`, `scheduler.c`, `cache.c`, `lockfile.c`, `layer.c`, `log.c`, `shell_cmd.c` | Parses `eos.yaml`, builds a dependency graph, schedules builds, caches, logs | eos maintainers | Logging stays with eos; graph and scheduler are ebuild's (EP2, EP3) |
| Build backends | `backends/src/` (CMake, Ninja, Make, Kbuild, Autotools, Buildroot, Cargo, Meson, FreeRTOS, NuttX, Zephyr) | `EosBackend` adapters (configure, build, install, clean) declared in `include/eos/backend.h` | eos maintainers | ebuild adapters (EB:B05 names the Zephyr path) |
| Systems | `systems/src/system.c`, `image.c`, `rootfs.c`, `firmware.c`, `docs.c` | Linux image, rootfs and RTOS firmware assembly; Linux path is a scaffold | eos maintainers | "Code for other owners" (`architecture.md` §2) |
| Configuration data | `boards/*.yaml`, `products/*.h`, `layers/`, `schemas/`, `toolchains/` | Board descriptors, product feature profiles, layer definitions, schemas read by ebuild, toolchain files | eos maintainers | Board facts: ePhysicalAI-PCB-Hardware-Designs; eos descriptors derived and carry the board ID (`architecture.md` §4.3) |
| Simulation harnesses | `sim/` | QEMU and board test programs used by CI | eos maintainers | eos (EoSim owns simulator infrastructure and receipts) |

## Public interfaces

The public C surface is the set of `include/eos/*.h` headers plus each component's `<component>/include/eos/*.h`, as `docs/architecture.md` §7.1 lists. `docs/api-versioning-policy.md` holds the versioning policy; `include/eos/quality.h` defines `EOS_API_VERSION` 0.5.0.

| Interface | Header | Notes |
| --- | --- | --- |
| Kernel | `kernel/include/eos/kernel.h` | `eos_kernel_init`, `eos_task_create`, mutex, semaphore, queue and timer calls with `timeout_ms`; `EOS_WAIT_FOREVER`, `EOS_NO_WAIT`; return codes `EOS_KERN_*` |
| Boot parameters | `kernel/include/eos/boot_params.h` | `eos_boot_params_t` (magic "EOSB", version 1, checksum field); reader functions declared only |
| HAL core | `hal/include/eos/hal.h` | Backend registration (`eos_hal_register_backend`), GPIO, UART, SPI, I2C, timer, IRQ, tick |
| HAL extended | `hal/include/eos/hal_extended.h` | ADC through GPU, including watchdog, RTC and camera, each behind an `EOS_ENABLE_*` flag |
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

## Extension points

| Extension point | Mechanism | Path |
| --- | --- | --- |
| New HAL platform | Implement an `eos_hal_backend_t` and register it before `eos_hal_init`, or add a backend source chosen in `CMakeLists.txt` | `hal/include/eos/hal.h`, `hal/src/hal_common.c` |
| Vendor SDK adapters | Proposed policy: thin adapters onto CMSIS and vendor SDKs below the eos HAL | `docs/adr/ADR-015-vendor-hal-adapter-policy.md` (Proposed) |
| Product feature set | Add a header in `products/` and a branch in `include/eos/eos_config.h` | `include/eos/eos_config.h` |
| Board descriptor | Add `boards/<name>.yaml` matching `schemas/board.schema.yaml` | `schemas/board.schema.yaml` |
| Build backend | Register an `EosBackend` | `include/eos/backend.h`, `backends/src/backend.c` |
| OTA authentication and storage | `eos_ota_set_authenticator`, `eos_ota_set_storage_writer` callbacks | `services/ota/include/eos/ota.h` |
| Package trust anchor | `eos_pkg_set_trust_anchor` or a build-time anchor | `services/pkg/eos_pkg_anchor.c` |
| Third-party code | `third_party/<name>/` with `UPSTREAM` and `LICENSE`, listed in `NOTICE` | `third_party/README.md`, `docs/adr/ADR-017-third-party-and-sbom-policy.md` |

## Current state

- Every module translation unit is gated by an `EOS_ENABLE_<MODULE>` flag that defaults to 0 in `include/eos/eos_config.h`; a product profile or the test block in `CMakeLists.txt` turns modules on.
- The HAL core uses `void` returns for writes, a `bool` `eos_gpio_read` and SPI and I2C calls without a timeout parameter (`hal/include/eos/hal.h`, GPIO, SPI and I2C sections).
- Code hosted for other owners, by current location: `net/` (eNet), `services/crypto/` and `services/security/` (eSec), `services/ota/` (eFirmware and eBoot), `services/pkg/` and `pkg/` (no target owner named), `systems/` (no target owner named), `layers/ai/` (eAI), `backends/src/zephyr_backend.c` (ebuild `firmware.py` is the authoritative Zephyr adapter, EB:B05).
- No component implements a Z0 local controller, a receiver for typed requests or the `eos-deviced` unit.
- `docs/process/STATUS.md` lists per-subsystem maturity with evidence; this document does not restate it as stronger.

## Target state (v10.2.1)

- **HAL v2** (EI23): every call returns an explicit status, states output capacity, a bounded timeout, calling context, ownership and reset behaviour; deprecation window for existing callers; EC17 status codes; host tests plus one board or emulator test of timeout and error paths; no arbitrary MMIO from userspace agents.
- **Device runtime components** (`architecture.md` §5.1, §5.3): a deterministic local controller (Z0) fed by qualified acquisition; function-specific protection; a receiver that checks the authorization, epoch, expiry and bounds of every typed request before the controller acts; a watchdog; bounded queues with an overflow policy.
- **`eos-deviced`** (EI19, Z2): restricted typed requests from the workflow to the device receiver, with a first design record in `docs/architecture`, an entry in `gateway.units[]` (name, owner, zone, depends_on, readiness, restart).
- **Media capture** (EI26): an EC19 descriptor with format, size, DMA ownership, timestamps, backpressure, release and privacy fields; unknown authority-critical fields fail closed.
- **HSI alignment** (EC04, `architecture.md` §4.3): board descriptors derived from ePhysicalAI-PCB-Hardware-Designs and carrying its board ID; generated headers, BSP, device tree and driver agree with one register description.
- **Accelerator interface** (EI13): research only; an accelerator delegate calls an approved OS driver and never maps arbitrary registers (`architecture.md` §5.4). The current design sketch is `docs/track1/accelerator-hal-profiles.md`.
- **Hosted code** moves only when each target repository's move criteria are met (eNet README, eSec#5).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| HAL v2 requirement not met: `void` writes, `bool` `eos_gpio_read`, SPI and I2C without timeouts | `hal/include/eos/hal.h` | EI23 ([eos#638](https://github.com/embeddedos-org/eos/issues/638)) |
| Local ADR-015 (Proposed) states "The EoS HAL API does not change", which contradicts the signature changes EI23 requires; EI23's acceptance criteria do not mention ADR-015 | `docs/adr/ADR-015-vendor-hal-adapter-policy.md` (Decision 1) | EI23 (acceptance criterion added in embeddedos-org/.github#44) |
| No Z0 local controller or typed-request receiver component exists in eos | No such component under `services/`, `drivers/` or `kernel/`; `docs/safety/robot-control-contract.md` is labelled a contract slice | EI08 |
| `eos-deviced` is not implemented and has no first design record | `services/` listing | EI19 ([eos#629](https://github.com/embeddedos-org/eos/issues/629)) |
| Board descriptors carry no ePhysicalAI-PCB-Hardware-Designs board ID, and local ADR-016 (devicetree and Kconfig) is not related to the HSI authority in the design | `boards/stm32f4.yaml`, `schemas/board.schema.yaml`, `docs/adr/ADR-016-devicetree-and-kconfig.md` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| The design names no target owner for `services/pkg/`, `pkg/` and `systems/`, and does not mention `core/`, `backends/` or `cmd/eos/` | `architecture.md` §2 eos row; paths above | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| Crypto and security code has no move criteria to eSec | `services/crypto/`, `services/security/`; design cites eSec#5 | [eSec#5](https://github.com/embeddedos-org/eSec/issues/5) |
| Existing documents disagree with the code and with each other: the `docs/process/STATUS.md` "HAL — host backend" row says `eos_hal_linux_register()` is never called and declared in no public header, while `hal/src/hal_common.c` calls it from `eos_hal_init` and `hal/include/eos/hal.h` declares it; `docs/architecture.md` §1 says nothing has booted on hardware, while `docs/process/STATUS.md` and `README.md` record ESP32 board runs | `docs/process/STATUS.md`, `hal/src/hal_common.c`, `hal/include/eos/hal.h`, `docs/architecture.md`, `README.md` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| Accelerator HAL exists only as a design sketch | `docs/track1/accelerator-hal-profiles.md` | EI13 |
