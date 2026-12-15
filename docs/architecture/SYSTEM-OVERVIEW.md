# eos: system overview

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Purpose and scope

eos is a C11 embedded OS framework (`CMakeLists.txt`: `project(EoS VERSION 0.5.0 ... LANGUAGES C)`). One source tree holds two cooperating parts, as `docs/architecture.md` §1 already records:

1. **Runtime framework.** A small RTOS kernel (`kernel/`), a hardware abstraction layer with registered backends (`hal/`), a driver framework and devicetree parser (`drivers/`), networking (`net/`), power management (`power/`), runtime services (`services/`) and debug support (`debug/`). These build as static libraries that an application links.
2. **Host build and system tool.** The `eos` command-line tool (`cmd/eos/main.c`) with a configuration, graph, scheduler and cache core (`core/`), build-system adapters (`backends/src/`), package handling (`pkg/`) and image and firmware assembly (`systems/`).

In the organisation design, eos is the home of native kernel research, portable contracts and adapters, BSP, HAL, drivers, local control and device and storage services (`architecture.md` §2). It is also the current home of code whose target owner is another repository: networking (eNet), crypto and security (eSec), OTA (eFirmware and eBoot) and package code. [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) records the current location of each.

## Out of scope

- LLM reasoning, cloud control authority and the engineering build scheduler are explicitly not owned by eos in the target design (`architecture.md` §2). The build-tool half in this repository conflicts with the last of these; see the gaps below.
- Boot authentication, slot selection and recovery belong to eBoot; image format and install integration belong to eFirmware (end-to-end flow stage 11). eos owns only the payload side of the boot handoff.
- Board facts, BOM and HSI register descriptions belong to ePhysicalAI-PCB-Hardware-Designs (ADR-206). eos must not create separate HAL or driver repositories; HAL and driver work extends `hal/include/eos` and `drivers/` (ADR-206, end-to-end flow stage 3).
- Gateway units other than `eos-deviced` (for example `eos-trustd`, `eos-auditd`, `eos-eventd`, `eos-updated`) are owned by eSec, eDB, eFirmware and eBoot (`architecture.md` §5.1).

## Context diagram

```mermaid
flowchart TB
  DEV["Developer or CI runner"] -->|"cmake, ctest, eos CLI"| EOS
  subgraph EOS["eos repository"]
    RT["Runtime framework: kernel, HAL, drivers, net, power, services"]
    BT["Host build tool: cmd/eos, core, backends, systems"]
  end
  EBOOT["eBoot (boot, handoff producer EC15)"] -->|"boot handoff (EC15, mismatched today)"| RT
  HW["ePhysicalAI-PCB-Hardware-Designs (HSI, EC04)"] -.->|"board facts (not consumed today)"| RT
  EBUILD["ebuild (vendored copy of eos, ADR-019 Proposed)"] -->|"builds eos via build.yaml"| EOS
  EOSIM["EoSim (installed by eos CI)"] -->|"simulation jobs"| EOS
  RT -->|"MQTT 3.1.1 codec, POSIX sockets on host"| NET["Broker or host network (outside org)"]
  ESEC["eSec (target owner of crypto and security)"] -.->|"move open in eSec#5"| RT
  STACK["embeddedos-stack (composer, EC08)"] -.->|"no eos pin in manifests today"| EOS
  RT --> TGT["Targets: host POSIX, Windows, Cortex-M, ESP32 (Xtensa LX6)"]
```

Dashed edges are design relationships that the code at 72237db does not exercise.

## Deployment and build targets

| Target | How it is selected | Evidence in the repository |
| --- | --- | --- |
| Host (Linux, macOS) | Default; `hal/src/hal_linux.c` chosen in `CMakeLists.txt` when not cross-compiling on a Unix-like host | `ci.yml` job `test`; `README.md` reports 74 C tests passing on macOS on 11 Dec 2026 (not re-run for this document) |
| Windows (MSVC) | `hal/src/hal_win32.c` | `ci.yml` job `windows-test` |
| Bare-metal Cortex-M | `toolchains/arm-cortex-m4.cmake` and other files in `toolchains/`; `hal/src/hal_rtos.c` | `ci.yml` job `build-arm`; footprint recorded in `docs/process/STATUS.md` |
| QEMU Cortex-M3, Cortex-M33, ESP32, AArch64 | `sim/qemu_cortex_m3/`, `sim/qemu_cortex_m33/`, `sim/qemu_esp32/`, `sim/qemu_arm64/` | `build.yml` (Cortex-M3, Cortex-M33 and ESP32 scheduler steps); `eos-simulation.yml` (AArch64 with eBoot at a pinned commit) |
| ESP32 (Xtensa LX6) | `toolchains/xtensa-esp32.cmake`, `kernel/src/arch/xtensa_lx6/`, `hal/src/hal_esp32/` | `sim/qemu_esp32/README.md` records board output; the Phase 1 audit marked that run unverified (end-to-end flow stage 9) |
| Product profiles | `EOS_PRODUCT=<name>` selects one of 48 headers in `products/` through `include/eos/eos_config.h` | `ci.yml` uses `products/vbox_test.h` for tests |
| Board descriptors | 86 `boards/*.yaml` files (72 named `generic-*`) | A descriptor is not a port (`README.md`) |

## Current state

- Builds as static libraries from the root `CMakeLists.txt`; tests are built only with `EOS_BUILD_TESTS=ON` (`tests/CMakeLists.txt` registers 75 `add_test` entries).
- Repository maturity statement: Experimental (`docs/process/STATUS.md`, "Repository-level"). Audited maturity: Alpha (adoption map).
- The only recorded on-hardware runs are for an ESP32 DevKit (`sim/qemu_esp32/README.md`); this document did not repeat them.
- Networking on bare metal has no IP stack; lwIP is the recorded but Proposed decision (`docs/adr/ADR-014-tcpip-via-lwip.md`). MQTT publish and subscribe return `-1` (`net/src/net.c`).
- The filesystem is an in-memory store (`services/filesystem/src/filesystem.c`).
- No gateway unit (`eos-deviced` or any other) exists under `services/`.
- The Linux and hybrid image pipelines in `systems/src/image.c` are scaffolds; `docs/architecture.md` §5 describes them.

## Target state (v10.2.1)

- **Device runtime for profile D** (`architecture.md` §5.1): one documented MCU with a portable RTOS or a separately evaluated native eos kernel, plus BSP, HAL, drivers, local controller, watchdog and protection, calibrated acquisition, bounded communications and persistence. Native-kernel and portable-target evidence stay separate (EB:B12, ADR-208).
- **First physical target** chosen under open decision OD-6 and EI08; eos supplies the device runtime for EnviroSense (ADR-209).
- **Payload side of EC15** with one boot-handoff authority named by the EI05 ADR, frozen formats and shared good and bad vectors until then, and a payload-side conformance test in eos `ci.yml` (EI05).
- **HAL v2** (EI23): explicit status, output capacity, bounded timeout, calling context, ownership and reset behaviour on every call, with EC17 status codes.
- **`eos-deviced`** in `eos/services` as the Z2 gateway device unit (EI19), listed in `gateway.units[]` of the EC01 profile.
- **MQTT device client** in `eos/net` as the single device client, with eos#268 and eos ADR-014 as prerequisites, carrying expiry and correlation in the EC10 envelope (EI09).
- **Persistent storage** chosen from an upstream (for example littlefs on NOR) with 64-bit offsets and power-cut tests (`architecture.md` §4.3).
- **Ownership moves** for code hosted on behalf of eNet, eSec, eFirmware and eAI follow those repositories' move criteria; until then eos records their current location.

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| The host build tool (CLI, graph, scheduler, backends, image assembly) lives in eos, but `architecture.md` §2 lists "build scheduler" as explicitly not owned by eos; the design's current-state column names `systems/` but not `core/`, `backends/` or `cmd/eos/`, and only the Zephyr backend path is tracked (EB:B05) | `cmd/eos/main.c`, `core/src/graph.c`, `core/src/scheduler.c`, `backends/src/` (11 adapters), `systems/src/` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| No physical target is selected and the only recorded board run (ESP32) is unverified in the audit | `sim/qemu_esp32/README.md`; open decision OD-6 | EI08 |
| No persistent filesystem backend; the design asks for an upstream choice with power-cut tests | `services/filesystem/src/filesystem.c` (static in-memory inode table) | [eos#632](https://github.com/embeddedos-org/eos/issues/632) (adoption action; no backlog ID) |
| `eos-deviced` gateway unit does not exist | `services/` has no such directory | EI19 |
