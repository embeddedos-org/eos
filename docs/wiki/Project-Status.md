# Project Status

**Overall: Experimental.** APIs and behaviour may change, and EoS is not ready for production use.

This page condenses [`docs/process/STATUS.md`](https://github.com/embeddedos-org/eos/blob/master/docs/process/STATUS.md), which records a maturity state and the evidence behind it for every subsystem. That file is authoritative; where this page and it differ, it wins.

## Maturity states

| State | Meaning | Evidence it requires |
|---|---|---|
| Planned | Design intent; not available | Roadmap, issue or design spec |
| Experimental | Working prototype; may change | Tests and known limitations |
| Implemented | Exists and is usable | Code and functional tests |
| Validated | Verified on named targets | Test reports, CI, hardware matrix, benchmarks |
| Certified | Formally certified to a named standard | Certificate or audit reference |

Nothing in EoS is above **Experimental** today.

## Evidence at repository level

| Evidence | Result |
|---|---|
| Host tests, macOS, Apple Clang 21 (11 Dec 2026) | 74 / 74 pass |
| Host tests, Ubuntu 24.04, GCC 13.3.0 (12 Dec 2026, run for this wiki) | 74 / 74 pass |
| Cross build, `arm-cortex-m4` | 23 static libraries, `armv7e-m` objects |
| Footprint, Cortex-M4, full library set | 15.8 KB flash, 26.0 KB RAM |
| QEMU in CI | Cortex-M3, Cortex-M33 with FPU, ESP32 (single and dual CPU) |
| On hardware | One board: ESP-WROOM-32 DevKit, 23 Nov 2026 |

## What works and what does not

| Works today | Does not exist yet |
|---|---|
| Host build of the libraries and the `eos` CLI on Linux, macOS, Windows | A kernel port that runs as a host program |
| 74 host tests | Networking on bare-metal targets (no IP stack) |
| Kernel under QEMU on Cortex-M3, Cortex-M33 and ESP32 | MQTT publish / subscribe, HTTP, mDNS, DHCP, CoAP, WebSocket |
| Kernel on one ESP32 board, including SMP on both cores | Wi-Fi and Bluetooth on ESP32 |
| Host sockets, DNS, MQTT connect and disconnect | RSA and ECC signature verification |
| AES, SHA-256, SHA-512, CRC, Ed25519 against published vectors | An independent audit of the crypto |
| OTA state machine with authenticator and anti-rollback | OTA validated end-to-end against eBoot |
| `eos firmware` pipeline | A working Linux or hybrid image pipeline |
| Core HAL (GPIO, UART, SPI, I²C, timer, IRQ) dispatch | Most extended peripherals on most targets |
| | Any published latency, throughput, boot-time or power figure |

## Subsystem by subsystem

| Subsystem | Library | State | Evidence and gaps |
|---|---|---|---|
| Kernel | `eos_kernel` | Experimental | Host tests pass; runs in QEMU and on one ESP32. No latency measurement |
| HAL dispatch | `eos_hal` | Experimental | `test_hal`, `test_drivers` pass |
| HAL extended peripherals | `eos_hal` | Planned | Stub file returns `-1`; ESP32 and STM32F4 backends cover a subset |
| Arm Cortex-M port | `sim/` targets | Experimental | Runs in QEMU (M3, M33). No Arm board observed to boot |
| Xtensa LX6 port | `sim/qemu_esp32` | Experimental | QEMU and one board |
| RISC-V, AArch64 | — | Unknown | Toolchain files exist and CI cross-builds; nothing has been run |
| Boards | `boards/*.yaml` | Planned (ESP32: Experimental) | 86 descriptors; board code for two |
| Drivers, devicetree | `eos_drivers`, `eos_devicetree` | Experimental | Tests pass; parser is fuzzed. Per-driver status unassessed |
| Networking | `eos_net` | Planned on bare metal; Experimental on host | See [Services](Services#networking) |
| Keystore, ACL | `eos_security` | Experimental | `test_security` passes |
| AES, SHA, Ed25519 | `eos_crypto` | Experimental | Published vectors pass. Not audited |
| RSA, ECC signatures | `eos_crypto` | Planned | Fail-closed stubs |
| Power | `eos_power` | Experimental | `test_power` passes |
| Filesystem | `eos_filesystem` | Experimental | No power-loss or wear-levelling evidence |
| OTA | `eos_ota` | Experimental | Not validated against eBoot |
| Packaging | `eos_pkg`, `eos_systems` | Experimental | Config parser is bounds-checked |
| Debug | `eos_debug` | Experimental | GDB stub is off by default and must stay off in shipped images |
| POSIX adapter | `eos_compat` | Experimental | `test_os_adapter` passes |
| Examples | — | Experimental | 3 of 10 source examples build on a host; see [Examples](Examples) |

## Claims the project does not make

The status file lists claims that must not be made until evidence exists. They are worth repeating, because they are easy to assume:

- That any board or architecture is *supported* beyond a descriptor and a clean cross-compile. One ESP32 DevKit booting is one board, not a support matrix.
- Any latency, throughput, power or boot-time figure.
- Any comparison against another operating system.
- Real-time or deterministic guarantees.
- Networking on bare-metal targets, MQTT publish/subscribe, or RSA/ECC verification.

If you find one of these claims in an older document in the repository, the status file takes precedence. Several older guides predate it.

## Versions

| | |
|---|---|
| Project and API version | 0.5.0 |
| Stability promise | None while 0.x: a MINOR bump may break API; pin a commit |
| Changelog | [`CHANGELOG.md`](https://github.com/embeddedos-org/eos/blob/master/CHANGELOG.md) |
| Versioning policy | [`docs/api-versioning-policy.md`](https://github.com/embeddedos-org/eos/blob/master/docs/api-versioning-policy.md) |
