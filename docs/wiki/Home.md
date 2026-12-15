# EoS — Embedded OS Framework

[![CI](https://github.com/embeddedos-org/eos/actions/workflows/ci.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/ci.yml)
[![CodeQL](https://github.com/embeddedos-org/eos/actions/workflows/codeql.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/codeql.yml)
[![Scorecard](https://github.com/embeddedos-org/eos/actions/workflows/scorecard.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/scorecard.yml)
[![Release](https://github.com/embeddedos-org/eos/actions/workflows/release.yml/badge.svg)](https://github.com/embeddedos-org/eos/actions/workflows/release.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](https://github.com/embeddedos-org/eos/blob/master/LICENSE)

**EoS** is an embedded OS framework written in C11. One source tree provides a small RTOS kernel, a hardware abstraction layer (HAL), a driver framework, networking, power management and runtime services, plus a host-side build tool (`eos`) that assembles firmware and system images. It builds on Linux, macOS and Windows hosts and cross-compiles for bare-metal MCUs.

It is the OS core of the [EmbeddedOS](https://github.com/embeddedos-org) ecosystem, alongside [eBoot](https://github.com/embeddedos-org/eBoot) (secure bootloader), [eAI](https://github.com/embeddedos-org/eAI) (on-device AI) and [eNI](https://github.com/embeddedos-org/eNI) (neural interface).

| | |
|---|---|
| **Version** | 0.5.0 (`project(EoS VERSION 0.5.0)` in `CMakeLists.txt`) |
| **Language** | C11 only, `-Wall -Wextra` |
| **License** | MIT |
| **Maturity** | **Experimental** — APIs may change; not ready for production use |
| **Default branch** | `master` |

> [!IMPORTANT]
> EoS is experimental. Only one board (an ESP32 DevKit) has recorded on-hardware runs, bare-metal networking does not exist yet, and no latency, throughput or power figure is published. [Project Status](Project-Status) lists what works and what does not, with the evidence for each.

## Try it in two minutes

```bash
git clone https://github.com/embeddedos-org/eos.git
cd eos
cmake -B build/host -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure      # 74 tests
```

No hardware is needed. [Getting Started](Getting-Started) continues from here to a running example and your first application.

## Find your way

| I want to… | Go to |
|---|---|
| Build EoS and run something | [Getting Started](Getting-Started) |
| Understand how the pieces fit | [Architecture](Architecture) |
| Write tasks, mutexes, queues, timers | [Kernel](Kernel) |
| Talk to GPIO, UART, SPI, I²C | [HAL and Drivers](HAL-and-Drivers) |
| Use crypto, OTA, filesystem, networking | [Services](Services) |
| Pick the features compiled into a build | [Product Profiles](Product-Profiles) |
| Target a board or cross-compile | [Boards and Toolchains](Boards-and-Toolchains) |
| Run the kernel in QEMU or on an ESP32 | [Simulation](Simulation) |
| Use the `eos` command-line tool | [Build Tool and CLI](Build-Tool-and-CLI) |
| Read working sample code | [Examples](Examples) |
| Run or add tests, understand CI | [Testing and CI](Testing-and-CI) |
| Know what is real and what is planned | [Project Status](Project-Status) |
| See decisions and planned work | [Roadmap and ADRs](Roadmap-and-ADRs) |
| Contribute a change | [Development](Development) |
| Report a vulnerability | [Security](Security) |
| Get a quick answer or fix a build error | [FAQ](FAQ) |

## What is in the repository

```mermaid
flowchart LR
  subgraph A["RTOS framework · static libraries"]
    direction TB
    APP["Your application"] --> SVC["services/<br/>crypto · security · OTA · filesystem · …"]
    APP --> NP["net/ · power/ · debug/"]
    SVC --> K["kernel/<br/>tasks · sync · IPC · heap · multicore"]
    K --> H["hal/<br/>GPIO · UART · SPI · I²C · timer · IRQ"]
    D["drivers/ + devicetree"] --> H
    H --> BE["Backend<br/>host · Win32 · RTOS · ESP32 · STM32F4"]
  end
  subgraph B["Build tool · runs on the host"]
    direction TB
    CLI["eos CLI"] --> CORE["core/<br/>config → graph → scheduler → cache"]
    CORE --> X["backends/ · pkg/ · systems/"]
  end
  B -. builds .-> A
```

| Path | Contents |
|---|---|
| `kernel/` | Tasks, mutexes, semaphores, queues, software timers, heap, multicore; ports for Arm Cortex-M and Xtensa LX6 |
| `hal/` | HAL dispatch layer and platform backends |
| `drivers/` | Driver framework and a bounds-checked devicetree parser |
| `net/`, `power/` | Socket/MQTT API and power-management abstraction |
| `services/` | 18 runtime services, from crypto and OTA to POSIX and VxWorks compatibility |
| `core/`, `backends/`, `cmd/eos/`, `pkg/`, `systems/` | The `eos` build tool |
| `boards/`, `products/`, `layers/`, `toolchains/` | 86 board descriptors, 48 product profiles, layer definitions, 7 toolchain files |
| `sim/` | QEMU targets: Cortex-M3, Cortex-M33, ESP32, AArch64 |
| `examples/`, `tests/` | 13 example directories; C unit tests, fuzz targets and Python suites |

## About this wiki

This wiki describes `master` at commit [`1213bb8`](https://github.com/embeddedos-org/eos/commit/1213bb81f068c2a46e21097787ed7bf8fe8e3403) (11 Dec 2026). Counts, commands and API names were read from the source tree at that commit, and the host build and test results on [Getting Started](Getting-Started) were re-run against it. The repository remains the source of truth: if a page here and the code disagree, follow the code and [open an issue](https://github.com/embeddedos-org/eos/issues).
