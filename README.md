# EoS — Embedded OS Framework

[![CI](https://github.com/embeddedos-org/eos/actions/workflows/ci.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/ci.yml)
[![CodeQL](https://github.com/embeddedos-org/eos/actions/workflows/codeql.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/codeql.yml)
[![Scorecard](https://github.com/embeddedos-org/eos/actions/workflows/scorecard.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/scorecard.yml)
[![Release](https://github.com/embeddedos-org/eos/actions/workflows/release.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/release.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

EoS is an embedded OS framework written in C11. One source tree provides a
small RTOS kernel, a hardware abstraction layer (HAL), a driver framework, and
networking, power-management and runtime-service libraries. It builds on Linux
and macOS hosts and cross-compiles for bare-metal MCUs. Project version 0.5.0.

EoS is the OS core of the **EmbeddedOS** ([embeddedos-org](https://github.com/embeddedos-org))
ecosystem, alongside [eBoot](https://github.com/embeddedos-org/eBoot) (secure
bootloader), [eAI](https://github.com/embeddedos-org/eAI) (on-device AI), and
[eNI](https://github.com/embeddedos-org/eNI) (neural interface).

## Status

The repository as a whole is **Experimental**: APIs and behaviour may change,
and it is not ready for production use. Every subsystem has a maturity state,
with the evidence behind it, in [`docs/process/STATUS.md`](docs/process/STATUS.md)
(last measured 29 Aug 2026; some later work, listed below, is not yet reflected
there).

What works today, and what does not:

- **Host builds and unit tests.** The library set, the `eos` CLI and the C test
  suite build and pass on a host (see [Test](#test)).
- **Kernel ports.** Context-switch ports exist for Arm Cortex-M
  (`kernel/src/arch/arm_cm`) and Xtensa LX6 / ESP32 (`kernel/src/arch/xtensa_lx6`).
  They run under QEMU in CI: Cortex-M3 (`sim/qemu_cortex_m3`), Cortex-M33 with
  FPU (`sim/qemu_cortex_m33`) and ESP32 (`sim/qemu_esp32`).
- **Hardware.** The only board with recorded on-hardware runs is the ESP32
  (ESP-WROOM-32 DevKit): [`sim/qemu_esp32/README.md`](sim/qemu_esp32/README.md)
  records scheduler, context, SMP and peripheral test output from a real board.
  No other board has been observed to boot. Wi-Fi and Bluetooth on ESP32 are
  not implemented.
- **Boards.** `boards/` holds 86 board descriptors (`*.yaml`), 72 of them named
  `generic-*`. A descriptor is not a port.
- **Networking is partial.** `net/` has a POSIX-socket backend for host builds
  and an MQTT 3.1.1 packet codec with client connect/disconnect. MQTT
  publish/subscribe, HTTP and mDNS return `-1`. There is no IP stack for
  bare-metal targets; lwIP is the recorded decision
  ([ADR-014](docs/adr/ADR-014-tcpip-via-lwip.md)).
- **Crypto.** AES, SHA-256, SHA-512 and Ed25519 are implemented and tested
  against published vectors (NIST, RFC 8032); CRC is also implemented. AES
  and the SHA code are hand-written; the Ed25519 code follows the ref10
  formulation. None of it has been independently audited. RSA and ECC
  signature routines are stubs that refuse to run unless a build defines
  `EOS_ALLOW_STUB_CRYPTO`.
- **HAL peripherals.** The HAL dispatches to a registered backend (host, Win32,
  ESP32, STM32F4 or a generic RTOS backend). Extended peripheral calls (ADC,
  PWM, I²C, SPI and others) return `-1` unless a platform backend provides
  them (`hal/src/hal_extended_stubs.c`); the ESP32 and STM32F4 backends
  implement a subset.

No latency, throughput, real-time or power figure is published, because no
reproducible benchmark exists to link to.

## What's inside

| Path | Contents |
|------|----------|
| `kernel/` | Tasks, sync primitives, IPC, multicore, heap — builds `eos_kernel`; arch ports (`arm_cm`, `xtensa_lx6`) are compiled by the `sim/` targets |
| `hal/` | Hardware abstraction layer; backends `hal_linux.c`, `hal_win32.c`, `hal_rtos.c`, `hal_esp32/`, `hal_stm32f4/` — builds `eos_hal` |
| `drivers/` | Driver framework and the `devicetree/` parser — builds `eos_drivers` |
| `net/` | Networking API, POSIX socket backend, MQTT codec — builds `eos_net` |
| `power/` | Power-management abstraction — builds `eos_power` |
| `core/` | OS config, logging, layer plumbing |
| `services/` | Runtime services: `counter`, `crypto`, `security`, `ota`, `filesystem`, `pkg`, `sensor`, `motor`, `gps`, `ui`, `init`, `os`, `linux`, `linux_ipc`, `posix`, `compat`, `vxworks`, `rtos`, `datacenter` |
| `systems/` | Rootfs, image and firmware assembly |
| `cmd/eos/` | The `eos` host command-line tool |
| `boards/` | 86 board descriptors (`boards/*.yaml`), linker scripts, and board code for ESP32 and STM32F407 Discovery |
| `products/` | 48 product-profile headers selected by `EOS_PRODUCT` |
| `layers/` | `ai`, `bsp`, `core`, `distro`, `product`, `rtos` layer definitions |
| `toolchains/`, `cmake/` | Cross-compile toolchain files and helper CMake modules |
| `sim/` | QEMU targets (Cortex-M3, Cortex-M33, ESP32, AArch64) and related simulation material |
| `backends/`, `pkg/`, `debug/` | Backend abstraction, packaging, and debug (GDB stub, core dump) |
| `examples/` | 13 example apps (`blink-gpio`, `ble-sensor`, `multitask-rtos`, `secure-ota`, …) — not part of the root build |
| `tests/` | C unit tests, C fuzz targets (`fuzz/`), and Python suites (`unit/`, `functional/`, `performance/`, `simulation/`) |

## Where it fits in EmbeddedOS

- **ebuild** carried a copy of this repository under `ebuild/core/eos/` when
  [ADR-019](docs/adr/ADR-019-ebuild-pinned-dependencies.md) was written
  (28 Aug 2026). The ADR, still Proposed, replaces that copy with a pinned
  dependency on `eos`.
- **eBoot** boots the images: the contract is a flash layout, a signed image
  and OTA slots ([`docs/architecture.md`](docs/architecture.md) §8.1). The
  OTA path has not been validated end-to-end against eBoot
  ([`STATUS.md`](docs/process/STATUS.md)).
- **eNet**: inside this repository, eNet is the name of the networking
  subsystem in `net/` (`eos_net`); no code here imports an external eNet.

## Build

Requires CMake ≥ 3.16 and a C11 compiler (GCC or Clang; MSVC on Windows). The
project is C only (`LANGUAGES C`).

```bash
cmake -B build/host -DCMAKE_BUILD_TYPE=Release
cmake --build build/host --parallel
```

### Build options

| Option | Default | Meaning |
|--------|---------|---------|
| `EOS_BUILD_TESTS` | `OFF` | Build `tests/` and enable `ctest` |
| `EOS_PLATFORM` | `linux` | `linux` \| `rtos`; selects the HAL backend |
| `EOS_PRODUCT` | *(empty)* | One of the 48 profiles in `products/`; empty = full build |

`CMakeLists.txt` picks the HAL backend: `hal_linux.c` on a Unix-like target
when not cross-compiling or when `EOS_PLATFORM=linux` (the default);
`hal_win32.c` on Windows; otherwise `hal_rtos.c`. Pass `-DEOS_PLATFORM=rtos`
to get the RTOS backend in a cross build.

`CMakePresets.json` also defines presets: `host-tests`, `vbox`, `coverage`,
`static-analysis` and `dynamic-analysis` (for example `cmake --preset vbox`).

### Cross-compiling

```bash
cmake -B build/arm -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-cortex-m4.cmake \
  -DEOS_BUILD_TESTS=OFF
cmake --build build/arm --parallel
```

`toolchains/` has seven CMake toolchain files: `arm-cortex-m4`,
`arm-none-eabi-stm32f4`, `arm-none-eabi-r5`, `arm-linux-gnueabihf`,
`aarch64-linux-gnu`, `riscv64-linux-gnu` and `xtensa-esp32`.

- CI (`ci.yml`) cross-builds with `arm-cortex-m4` on every push and pull request.
- The nightly and weekly workflows cross-build with `aarch64-linux-gnu`,
  `arm-linux-gnueabihf` and `riscv64-linux-gnu`.
- `xtensa-esp32` builds the ESP32 image; see [`sim/qemu_esp32/README.md`](sim/qemu_esp32/README.md).
- `STATUS.md` records clean builds with `arm-cortex-m4`, `arm-none-eabi-stm32f4`
  and `arm-none-eabi-r5` (`armv7e-m` / `armv7` objects).

Footprint of the full library set on Cortex-M4, as recorded in `STATUS.md`
(29 Aug 2026, `arm-none-eabi-size -t`): **15.8 KB flash, 26.0 KB RAM**.

## Test

```bash
# C unit tests. vbox_test is the product profile meant for host-side testing.
# Without EOS_PRODUCT, a test build turns on the feature set the tests cover.
cmake -B build/host -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure

# Python suites (unit/functional/performance/simulation, via pytest)
pip install -r requirements-dev.txt
python run_all_tests.py
```

On macOS (Apple Clang 21, CMake 4.3) on 11 Dec 2026, the C suite ran 74
tests, all passing, both with `-DEOS_PRODUCT=vbox_test` and without a product.
The Python suites were not run for this README.

On native POSIX builds, `test_net` exercises a real TCP loopback round-trip.
Some WSL environments redirect or disable `127.0.0.1`; when that is confirmed
for the host, set `EOS_TEST_NET_DESTINATION` to a verified local IPv4 address
that reaches the same listener (for example, an address assigned to the WSL
interface). The default remains `127.0.0.1`. The override must be a numeric
IPv4 address in `127.0.0.0/8` or one assigned to a local interface, so test
traffic never leaves the machine. Any other value, including `0.0.0.0` or
another host's address, makes `test_net` print
`EOS_TEST_NET_DESTINATION rejected` and exit with code 2 before any check
runs, instead of silently skipping the TCP check. The separate `localhost`
resolver assertions are unchanged.

See [`TESTING.md`](TESTING.md) for the project's testing standards.

## Documentation

- [`GETTING_STARTED.md`](GETTING_STARTED.md) — from host build to flashing an nRF52 or STM32
- [`docs/quickstart-host.md`](docs/quickstart-host.md), [`docs/quickstart-stm32.md`](docs/quickstart-stm32.md), [`docs/quickstart-nrf52.md`](docs/quickstart-nrf52.md), [`docs/quickstart-rpi4.md`](docs/quickstart-rpi4.md) — per-target quick starts
- [`docs/architecture.md`](docs/architecture.md) — living architecture document: present state verified from code, planned state marked
- [`docs/process/STATUS.md`](docs/process/STATUS.md) — per-subsystem maturity and evidence
- [`docs/adr/`](docs/adr/) — architecture decision records
- [`docs/process/AGENTS.md`](docs/process/AGENTS.md) — repo orientation map (targets, options, file map, gotchas)
- [`DEPLOYMENT.md`](DEPLOYMENT.md) — deployment notes
- [`examples/`](examples/) — example applications
- [`docs/`](docs/) — full documentation set (`mkdocs.yml`); API docs via `Doxyfile`
- [`CHANGELOG.md`](CHANGELOG.md) — release history

## Contributing

See [`CONTRIBUTING.md`](CONTRIBUTING.md) and the [Code of Conduct](CODE_OF_CONDUCT.md).
Report security issues as described in [`SECURITY.md`](SECURITY.md), not in
public issues.

## License

Licensed under the [MIT License](LICENSE).
Copyright (c) 2024-2026 EmbeddedOS (EoS) Research Foundation.
