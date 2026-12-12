# Architecture

EoS is two cooperating halves in one repository. Descriptions that name only one of them are incomplete.

| Half | What it is | Where it lives |
|---|---|---|
| **A. RTOS framework** | Kernel, HAL, drivers, networking, power and runtime services, built as static libraries and linked into your firmware or host binary | `kernel/`, `hal/`, `drivers/`, `net/`, `power/`, `services/`, `debug/`, `boards/`, `products/` |
| **B. Build and system tool** | A host program that parses a project file, resolves a package and layer graph, drives external build systems and assembles firmware and images | `core/`, `backends/`, `cmd/eos/`, `pkg/`, `systems/`, `toolchains/`, `layers/` |

There is no single process that "is" EoS at runtime: half B runs on the developer's machine, half A is linked into the image.

```mermaid
flowchart TB
  DEV(["Developer"])
  subgraph B["Half B — build and system tool (host only)"]
    direction TB
    CLI["cmd/eos<br/>eos CLI"] --> CORE["core/<br/>Config → Graph → Scheduler → Cache"]
    CORE --> BK["backends/<br/>11 build-system adapters"]
    CORE --> PKG["pkg/<br/>resolve and fetch"]
    CORE --> SYS["systems/<br/>rootfs · image · firmware"]
    CORE --> LT["toolchains/ · layers/"]
  end
  subgraph A["Half A — RTOS framework (libraries in the image)"]
    direction TB
    APP["Application"] --> SVC["services/<br/>18 runtime services"]
    APP --> NP["net/ · power/ · debug/"]
    SVC --> K["kernel/<br/>tasks · sync · IPC · heap · multicore"]
    DRV["drivers/ + devicetree"] --> HAL
    K --> HAL["hal/<br/>dispatch to one registered backend"]
    HAL --> PB["hal_linux · hal_win32 · hal_rtos · hal_esp32 · hal_stm32f4"]
  end
  DEV --> CLI
  BK -. "RTOS libraries are ordinary CMake targets" .-> A
  PB --> T(["Host OS or bare metal"])
```

## Half A: the RTOS framework

| Layer (top to bottom) | CMake target | Public header | Role |
|---|---|---|---|
| Application | yours | — | Links whichever libraries it needs |
| Runtime services | one per service, for example `eos_crypto`, `eos_ota`, `eos_filesystem` | `services/<svc>/include/eos/*.h` | See [Services](Services) |
| Networking | `eos_net` | `net/include/eos/net.h` | Socket-shaped API, MQTT codec |
| Power | `eos_power` | `power/include/eos/power.h` | Sleep modes, wake sources, battery, peripheral gating |
| Drivers | `eos_drivers`, `eos_devicetree` | `drivers/include/eos/drivers.h` | Driver registration and a flattened-devicetree parser |
| Kernel | `eos_kernel` | `kernel/include/eos/kernel.h` | See [Kernel](Kernel) |
| HAL | `eos_hal` | `hal/include/eos/hal.h`, `hal_extended.h` | See [HAL and Drivers](HAL-and-Drivers) |

A host build with tests produces 27 static libraries:

```
eos_backends  eos_compat  eos_core  eos_crypto  eos_datacenter  eos_debug
eos_devicetree  eos_drivers  eos_eapp  eos_filesystem  eos_gps  eos_hal
eos_kernel  eos_linux_security  eos_motor_ctrl  eos_net  eos_os_services
eos_ota  eos_pkg  eos_pkg_anchor  eos_power  eos_rtos_security  eos_security
eos_sensor  eos_service  eos_systems  eos_toolchains
```

Link order that matters: `eos_hal` → `eos_kernel` (which links the HAL publicly) → `eos_drivers`.

### Feature gating

Module sources are wrapped in `#if EOS_ENABLE_<MODULE>`. [`include/eos/eos_config.h`](https://github.com/embeddedos-org/eos/blob/master/include/eos/eos_config.h) defaults every flag to `0`, and a product profile header from `products/` sets the ones a device needs. Selecting a product is therefore what switches services on, not decoration. [Product Profiles](Product-Profiles) has the list.

## Half B: the build and system tool

| Component | Location | Role |
|---|---|---|
| CLI | `cmd/eos/` | The `eos` command; built only when not cross-compiling |
| Core engine | `core/` | Parses the project file into `EosConfig`, builds a dependency graph, schedules builds, caches by hash |
| Backends | `backends/src/` | One adapter per build system: CMake, Ninja, Make, Kbuild, Autotools, Buildroot, Cargo, Meson, FreeRTOS, NuttX, Zephyr |
| Packages | `pkg/` | Metadata, dependency resolution, source fetching with checksums |
| Systems | `systems/src/` | Assembly pipelines: rootfs, image, firmware |
| Toolchains, layers | `toolchains/`, `layers/` | Cross-compile definitions and configuration layering |

The RTOS firmware phase (configure → build → `bin`/`elf`/`hex`/`uf2`) is the working part. The Linux image pipeline is a scaffold: the kernel step is skipped, the raw image is an empty file with a partition table, and the rootfs is a directory skeleton. The hybrid command runs both phases with no combine step. [Build Tool and CLI](Build-Tool-and-CLI) covers usage.

## Where the halves meet

1. The RTOS libraries are ordinary CMake targets, so the tool's CMake backend builds them like any other package.
2. The tool's config types model RTOS firmware as one of three output kinds: `linux`, `rtos` and `hybrid`.

Configuration is **not** shared. Half A picks a product profile through the `EOS_PRODUCT` CMake variable. Half B reads its own board string from the project file and loads no `boards/*.yaml`. One selection spanning both halves is planned, not present.

## Configuration surfaces

| Surface | Count in the tree | What it does |
|---|---|---|
| Boards (`boards/*.yaml`) | 86 descriptors, 72 named `generic-*` | Memory, peripheral and toolchain facts. A descriptor is not a port |
| Products (`products/*.h`) | 48 headers, 42 selectable | `EOS_ENABLE_*` feature flags |
| Layers (`layers/`) | 6 types: `ai`, `bsp`, `core`, `distro`, `product`, `rtos` | Layered configuration for the build tool; only `layers/ai` contains code |
| Toolchains (`toolchains/`) | 7 CMake files plus YAML descriptors | Cross-compilation |

## Public API conventions

The contract surface is the set of public C headers: `include/eos/*.h`, each module's `include/eos/*.h` and each service's `include/eos/*.h`.

- C11, `eos_` prefix, `snake_case`, `<stdint.h>` types.
- RTOS-half functions return `0` on success and `-1` (or a negative `EOS_KERN_*` code) on failure. Build-tool functions return `EosResult` and use PascalCase `Eos*` types.
- `EOS_API_VERSION` in `include/eos/quality.h` is `0.5.0` and matches the project version. While the version is 0.x there is no ABI promise, a MINOR bump may break API, and consumers should pin a commit. See the [API versioning policy](https://github.com/embeddedos-org/eos/blob/master/docs/api-versioning-policy.md).

## Where EoS sits in EmbeddedOS

| Repository | Relationship, as established by files in this repository |
|---|---|
| **eBoot** | Boots EoS images. The contract is a flash layout, a signed image and A/B OTA slots. The OTA path has not been validated end-to-end against eBoot |
| **ebuild** | Builds EoS (root `build.yaml`, CMake backend) and generates board and product configuration. [ADR-019](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-019-ebuild-pinned-dependencies.md) proposes that ebuild consume EoS as a pinned dependency |
| **eAI / eNI** | `layers/ai/` declares a bridge API. Its send and receive functions are stubs that return success without transferring anything |
| **EoSim** | CI workflows install and run against EoSim; `sim/` in this repository holds EoS's own QEMU targets |
| **eNet** | Inside this repository, the name of the networking subsystem in `net/`; no external eNet code is imported |

## Known structural gaps

The architecture document tracks defects that are part of the present design until a change removes them. The open ones:

| ID | Gap |
|---|---|
| G-3 | `hal/src/hal_extended.c`, a partial real implementation of the extended HAL, is compiled by no target |
| G-4 | Two driver frameworks exist; the root build compiles only `driver_framework.c` |
| G-5 | The kernel links the HAL publicly, so the HAL is part of the kernel's link interface |
| G-6 | A few public headers sit outside the `include/eos/` convention |
| G-7 | Documented counts for boards, products and examples have drifted from the tree in several older documents |

## Further reading

- [`docs/architecture.md`](https://github.com/embeddedos-org/eos/blob/master/docs/architecture.md) — the full living document this page condenses, with verification notes
- [Project Status](Project-Status) — maturity of each subsystem
- [Roadmap and ADRs](Roadmap-and-ADRs) — recorded decisions and planned state
