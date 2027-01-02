# eos: architecture document set

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This directory is the eos architecture document set required by the EoS v10.2.1 organisation design (adoption step 2, backlog item EI17). It follows the organisation architecture template, including rules 7 to 9 (depth follows the project, trace to the ecosystem design flows, reconcile every in-repository design document). It describes what the default branch contains at commit 72237db (current state) separately from what the organisation design asks of eos (target state). Nothing in this set is ratified; every target-state statement is a proposal.

Unqualified references to `architecture.md`, `end-to-end-flow.md`, `open-decisions.md`, the adoption map, `baseline/*` and `contracts/contract-index.csv` mean files in the organisation package (`.github/docs/ecosystem/`). `docs/architecture.md` always means the file in this repository. "Flow F05" means row F05 of `baseline/flow-matrix.csv`; a bare ID such as A11 or HW10 means a capability register entry.

## Role in the ecosystem

| Field | Value | Source |
| --- | --- | --- |
| Role | Runtime, HAL, drivers and current home of net, crypto, security, OTA and package code | Adoption map row for eos |
| Runtime layers | L3 runtime (native kernel research, scheduler, synchronization); L2 firmware and platform adaptation (BSP, storage, HAL, drivers); L5 platform services (device service, `net/` until eNet's move criteria are met); L4 trust code hosted for eSec (`services/crypto`, `services/security`) | `architecture.md` §1.2 and §2 |
| Engineering plane | The host build tool (`cmd/eos/`, `core/`, `backends/`, `systems/`, `pkg/`) sits in EP2 to EP4 territory that the design gives to ebuild | `architecture.md` §2; [eos#649](https://github.com/embeddedos-org/eos/issues/649) |
| Zones | Z0 (device runtime), with code serving Z1 (crypto and security), Z2 (`eos-deviced`, target), Z3 (AI bridge), Z4 (OTA) and Z5 (host tool, CI) | ADR-207; [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) |
| Product family | EoS Core (with eBoot and eFirmware) | `architecture.md` §1.1 |
| Variant | Full set; `architecture.md` §5.2 seeds [DATA-FLOW.md](DATA-FLOW.md) | Adoption map |
| Audited maturity | Alpha (Phase 1 audit, 2026-12-15) | Adoption map |
| Self-declared maturity | Experimental (`README.md`, `docs/process/STATUS.md`) | Repository |

## Audited maturity

Phase 1 audit (2026-12-15), as printed in the adoption map: **Alpha** on the organisation maturity scale. The repository's own statement is **Experimental** on the scale defined in `docs/process/STATUS.md`. The two use different scales; this set does not raise either, and it makes no claim of compliance, certification, production readiness, coverage or release.

## Document index

| File | Content |
| --- | --- |
| [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) | Purpose, scope, context, build targets |
| [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) | Component table and one subsection per subsystem (path, responsibility, public interface, internal structure, build, dependencies, tests, design placement) |
| [DATA-FLOW.md](DATA-FLOW.md) | Data objects and formats, flow-matrix rows eos takes part in, communication matrix (seeded from `architecture.md` §5.2), stores, evidence |
| [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) | Build and runtime dependencies with pins and where they are pinned, upstream-derived code, consumers |
| [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | Entry points, boot and CLI sequences, every workflow and job, place in the build DAG, update loop, qualification lanes and end-to-end flow stages |
| [ERROR-HANDLING.md](ERROR-HANDLING.md) | Error code sets, timeouts, pass/fail/not-run rules, recovery, logging |
| [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) | Assets, zones, forbidden flows to deny, controls present and required |

### Subsystem coverage

Every top-level subsystem at 72237db (from `git ls-files`), one level deeper where a directory holds independent parts (`services/`, `hal/`, `drivers/`, `layers/`). Vendored or generated content: none under `third_party/`; generated board artifacts in `sim/cad_pipeline_output/`; upstream-derived Ed25519 code in `services/crypto/src/` (see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md)). "Described" means a `COMPONENT-DESIGN.md` subsection; the status column adds what the design-flow reading found.

| Subsystem | Path | Where described | Status |
| --- | --- | --- | --- |
| Kernel and arch ports | `kernel/` | [Kernel](COMPONENT-DESIGN.md#kernel-kernel) | Described; diagram |
| HAL core and extended | `hal/include/eos/`, `hal/src/hal_common.c`, `hal/src/hal_extended_stubs.c` | [HAL core](COMPONENT-DESIGN.md#hal-core-and-extended-hal-halincludeeos-halsrchal_commonc-halsrchal_extended_stubsc) | Described; diagram; HAL v2 not met (EI23) |
| HAL backends | `hal/src/hal_*.c`, `hal/src/hal_esp32/`, `hal/src/hal_stm32f4/`, `hal/src/backends/` | [HAL backends](COMPONENT-DESIGN.md#hal-backends-halsrchal_linuxc-hal_win32c-hal_rtosc-halsrchal_esp32-halsrchal_stm32f4-halsrchal_extendedc-halsrcbackends) | Described; some sources built by nothing (gap) |
| Drivers | `drivers/src/`, `drivers/include/` | [Drivers](COMPONENT-DESIGN.md#drivers-drivers) | Described; lifecycle differs from design (gap) |
| Devicetree | `drivers/devicetree/` | [Devicetree](COMPONENT-DESIGN.md#devicetree-parser-driversdevicetree) | Described |
| Power | `power/` | [Power](COMPONENT-DESIGN.md#power-power) | Described |
| Networking | `net/` | [Networking](COMPONENT-DESIGN.md#networking-net) | Described; hosted for eNet |
| Debug | `debug/` | [Debug](COMPONENT-DESIGN.md#debug-debug) | Described |
| Crypto | `services/crypto/` | [Crypto](COMPONENT-DESIGN.md#crypto-servicescrypto) | Described; hosted for eSec |
| Security | `services/security/` | [Security services](COMPONENT-DESIGN.md#security-services-servicessecurity-servicesrtos-serviceslinux) | Described; hosted for eSec |
| RTOS security | `services/rtos/` | Same subsection | Described |
| Linux image security | `services/linux/` | Same subsection | Described; not placed by the design (gap) |
| OS services | `services/os/` | [OS services](COMPONENT-DESIGN.md#os-services-servicesos) | Described; not placed by the design (gap) |
| OTA | `services/ota/` | [OTA](COMPONENT-DESIGN.md#ota-servicesota) | Described; hosted for eFirmware and eBoot |
| Package manager | `services/pkg/`, `pkg/` | [Package manager](COMPONENT-DESIGN.md#package-manager-servicespkg-pkg) | Described; no target owner (eos#649) |
| Filesystem | `services/filesystem/` | [Filesystem](COMPONENT-DESIGN.md#filesystem-servicesfilesystem) | Described; RAM only |
| Service manager | `services/init/` | [Service manager](COMPONENT-DESIGN.md#service-manager-servicesinit) | Described |
| OS adapter | `services/compat/` | [Compatibility layers](COMPONENT-DESIGN.md#compatibility-layers-servicescompat-servicesposix-serviceslinux_ipc-servicesvxworks) | Described |
| POSIX shims | `services/posix/` | Same subsection | Described |
| Linux IPC shims | `services/linux_ipc/` | Same subsection | Described |
| VxWorks shims | `services/vxworks/` | Same subsection | Described |
| Sensor | `services/sensor/` | [Device services](COMPONENT-DESIGN.md#device-services-servicessensor-servicesmotor-servicesgps-servicesui) | Described |
| Motor control | `services/motor/` | Same subsection | Described |
| GNSS | `services/gps/` | Same subsection | Described |
| UI | `services/ui/` | Same subsection | Described |
| Datacenter helpers | `services/datacenter/` | [Datacenter helpers](COMPONENT-DESIGN.md#datacenter-helpers-servicesdatacenter) | Described; not placed by the design (gap) |
| AI bridge | `layers/ai/` | [AI bridge](COMPONENT-DESIGN.md#ai-bridge-layersai) | Described; not in the root build |
| Build layers | `layers/` (YAML) | [Layers](COMPONENT-DESIGN.md#layers-layers) | Described; no target owner (eos#649) |
| Build tool CLI | `cmd/eos/` | [Build tool CLI](COMPONENT-DESIGN.md#build-tool-cli-cmdeos) | Described; no target owner (eos#649) |
| Build core | `core/` | [Build core](COMPONENT-DESIGN.md#build-core-core) | Described; diagram |
| Build backends | `backends/` | [Build backends](COMPONENT-DESIGN.md#build-backends-backends) | Described |
| Systems | `systems/` | [Systems](COMPONENT-DESIGN.md#systems-systems) | Described |
| Toolchains | `toolchains/` | [Toolchains](COMPONENT-DESIGN.md#toolchains-toolchains) | Described |
| Shared headers | `include/eos/` | [Shared headers](COMPONENT-DESIGN.md#shared-headers-includeeos) | Described |
| Boards and BSP | `boards/` | [Boards and BSP](COMPONENT-DESIGN.md#boards-and-bsp-boards) | Described; no board ID (EI34) |
| Product profiles | `products/` | [Product profiles](COMPONENT-DESIGN.md#product-profiles-products) | Described |
| Schemas | `schemas/` | [Schemas](COMPONENT-DESIGN.md#schemas-schemas) | Described; not in the contract index (gap) |
| Simulation harnesses | `sim/` | [Simulation harnesses](COMPONENT-DESIGN.md#simulation-harnesses-sim) | Described; diagram; programming path and CAD output gaps |
| Examples | `examples/` | [Examples](COMPONENT-DESIGN.md#examples-examples) | Described |
| Tests | `tests/` | [Tests](COMPONENT-DESIGN.md#tests-tests) | Described |
| Repository tooling | `scripts/`, `tools/`, `run_all_tests.py` | [Repository tooling](COMPONENT-DESIGN.md#repository-tooling-scripts-tools-run_all_testspy-cmake) | Described |
| CMake helpers | `cmake/` | Same subsection | Described |
| Third-party area | `third_party/` | [Third-party area](COMPONENT-DESIGN.md#third-party-area-third_party) | Described |
| CI and automation | `.github/` | [CI and automation](COMPONENT-DESIGN.md#ci-and-automation-github); [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | Described |
| Documentation | `docs/` | [Documentation collections](COMPONENT-DESIGN.md#documentation-collections-docs); [reconciliation below](#in-repository-design-documents-and-local-adrs) | Described |
| Promo | `promo/` | [Promo and agent prompts](COMPONENT-DESIGN.md#promo-and-agent-prompts-promo-ai) | Described; no runtime role |
| Agent prompts | `.ai/` | Same subsection | Described; no runtime role |
| Root packaging and metadata | `Dockerfile`, `build.yaml`, `sbom.json`, `CMakePresets.json` and others | [Root packaging](COMPONENT-DESIGN.md#root-packaging-and-metadata) | Described |

## Design-flow traceability

Each row traces eos to the organisation design's flow material and says "implemented", "partial", "not implemented" or "not applicable" with evidence at 72237db or the reason. Register owners are taken from `baseline/capability-register.json` (v10 owner). Seed matches that name a non-existent owner (eos-specs) or a domain package were checked and kept only as "not applicable" rows with the reason.

```mermaid
flowchart LR
  CAT["Catalog clusters: BSP/HAL, Drivers, OS/runtime, Board/storage, Protection/control ..."] --> EOS["eos"]
  REG["Register: A01-A11, D01-D07, E01-E07, G, H, L, HW, V10xx"] --> EOS
  FLOW["Flow matrix: produce F01, F02, F05, F10, F21; deny F28-F34"] --> EOS
  DIAG["Diagrams 05, 06, 07, 08, 09; baseline 01, 03, 04, 06"] --> EOS
  CON["Contracts EC01, EC02, EC04, EC07, EC10, EC11, EC15-EC19"] --> EOS
  EOS --> STAGE["Stages 3, 4, 5, 7, 9, 10, 11, 12"]
```

### Catalog clusters (`baseline/component-catalog.md`)

| Cluster (home) | eos role | Status | Evidence or reason |
| --- | --- | --- | --- |
| Interconnect/clock/reset/DMA (ePhysicalAI-PCB-Hardware-Designs + eos) | Software side: IRQ, DMA, clocks | Partial | IRQ registration `hal/include/eos/hal.h`, NVIC `kernel/src/arch/arm_cm/nvic.c`; DMA calls declared in `hal/include/eos/hal_extended.h`, STM32F4 implementation `hal/src/hal_extended.c` built by nothing; no bounds, coherency or common-cause tests |
| Board, memory, storage (ePhysicalAI-PCB-Hardware-Designs + eos) | Descriptors, linker scripts, storage | Partial | `boards/*.yaml`, `boards/*.ld`; filesystem RAM only (`services/filesystem/src/filesystem.c`); no flash or durability tests |
| BSP/HAL (eos) | Owner | Partial | `hal/`, `boards/stm32f407_discovery/`, `boards/esp32/`; explicit error and ownership per HAL v2 not met (EI23) |
| Drivers (eos/upstream) | Owner | Partial | `drivers/src/driver_framework.c`, `tests/test_driver_recovery.c`; lifecycle states differ from the design; no real-hardware test |
| OS/runtime/libs (eos/selected OS) | Owner | Partial | `kernel/`, `services/compat/`; host and QEMU tests (`tests/test_kernel.c`, `.github/workflows/build.yml` `test-qemu`); no verified hardware timing evidence |
| Protection/control (eos and independent hardware) | Owner | Not implemented | No controller, protection or receiver component; `services/motor/` PID with `eos_motor_ctrl_emergency_stop` is application code, not an independent protection function |
| eNet/link/time/discovery (eos/net, eNet) | Implementation home | Partial | `net/src/net.c` (MQTT connect and disconnect only), `net/src/net_posix.c`; 64-bit tick `eos_tick_get64`; no time sync, no discovery (`eos_mdns_*` return `-1`) |
| Local device service (`eos-deviced`) | Owner (EI19) | Not implemented | No `services/deviced` or equivalent |
| Events and state (`eos-eventd`/eDB) | Event producer only | Not applicable as owner | Owner is the eDB adapter; eos's producer side is flow F05, not implemented |
| Observability (eos/eObserve/eSec) | Device logging, health, crash | Partial | `core/src/log.c`, `debug/src/coredump.c`, `services/os/src/os_services.c` (watchdog), `services/rtos/src/rtos_security.c` (audit log) |
| Media/graphics/audio (eos media/upstream) | Device media capture and drivers | Partial | Camera, audio, display declarations in `hal/include/eos/hal_extended.h` return `-1`; `services/ui/` LVGL glue; EC19 fields absent (EI26) |
| Fusion/world model (eos control/eAI) | Control-side estimator | Not implemented | Only per-sensor filters (`eos_sensor_read_filtered`) |
| Domain packages (eos-health/eos-aero) | None | Not applicable | Owners are domain packages; `docs/autonomous-drones-mavlink-surface.md` scopes a flight-link surface in eos (EI31) |
| Firmware/OTA/flashing (eFirmware/eBoot) | Current home of device-side OTA | Partial | `services/ota/`; target owner eFirmware and eBoot |
| Trust/key/identity/policy (eSec) | Current home of crypto and security code | Partial | `services/crypto/`, `services/security/`; move open in eSec#5 |
| Build/SDK/CI (ebuild/.github/EoStudio) | Not an owner | Not applicable | Owner is ebuild; eos's host tool overlaps it ([eos#649](https://github.com/embeddedos-org/eos/issues/649)) |
| Simulation/HIL (EoSim) | Harness supplier | Not applicable as owner | `sim/` programs run in eos CI; receipts belong to EoSim (EB:B11) |
| Specifications/composer (OD-4 + embeddedos-stack) | Schema contributor | Not applicable as owner | `schemas/` is listed under OD-4 as duplicated in ebuild |

### Capability register entries (`baseline/capability-register.md`)

| Register ID | eos role (v10 owner text) | Status | Evidence or reason |
| --- | --- | --- | --- |
| A01 TCP/IP stack for MCU | eos/net; eNet | Not implemented | No IP stack; lwIP is Proposed (`docs/adr/ADR-014-tcpip-via-lwip.md`); host mapping only (`net/src/net_posix.c`) |
| A02 Network interface manager | eos/net; platform drivers | Not implemented | `eos_wifi_*`, `eos_eth_*`, `eos_cellular_*` return `-1` (`hal/src/hal_extended_stubs.c`) |
| A03 DNS resolver | eos/net; selected stack | Partial | `eos_net_resolve` through POSIX on hosts (`net/src/net_posix.c`); mDNS returns `-1` |
| A04 DHCP service | eos/net; selected stack | Not implemented | No code |
| A09 Bluetooth stack | eos/drivers; eNet | Not implemented | `eos_ble_*` declared, stubbed |
| A10 Network diagnostics | eos/net; operational health adapter | Not implemented | No code |
| A11 Time synchronization | eos time/clock service | Partial | Monotonic 64-bit tick (`kernel/include/eos/kernel.h`), 64-bit RTC timestamp (`hal/include/eos/hal_extended.h`); no NTP, SNTP or PTP |
| B07 Remote diagnostics | eos diagnostics; eFleet; eSec | Partial | Core dump capture (`debug/src/coredump.c`); no redacted support bundle |
| C05 Hardware security | eSec hardware trust adapter; eos/HAL | Not implemented | No secure-element or TRNG HAL interface in `hal/include/eos/` |
| C07 Authorization | eSec policy; receiver-side enforcement | Not implemented | No device request receiver (seed missed this entry) |
| C10 Cryptographic provider | eSec; eos/services/crypto; upstream | Partial | `services/crypto/`; provider choice eos ADR-012 (Proposed) |
| D01 Filesystem framework | eos/services/filesystem; upstream | Partial | API present, RAM backend only (`services/filesystem/src/filesystem.c`) |
| D02 Flash translation layer | eos storage/HAL | Not implemented | No flash layer |
| D03 Secure storage | eSec + eos storage | Partial | Key-value store `eos_storage_*` (`services/os/include/eos/os_services.h`); protection properties are not assessed in this set |
| D05 Backup and restore | eDB; eos storage | Not implemented | No code |
| D07 Data streaming | eos acquisition; eNet/eIPC | Partial | Acquisition only (`services/sensor/`, `eos_camera_start_stream` declared); no streaming transport |
| E01 Logging service | eos core logging | Partial | `core/src/log.c` (levels, module levels, 64-entry ring), `tests/test_log.c`; no gateway adapter |
| E02 Metrics service | eos operational health | Partial | `eos_task_get_stats`, `eos_heap_stats`; no exporter |
| E04 Health monitoring | eos watchdog and health | Partial | `services/os/` software watchdog, `services/init/` health callback; `EOS_ENABLE_WATCHDOG` read by nothing ([eos#407](https://github.com/embeddedos-org/eos/issues/407)) |
| E06 Crash reporting | eos diagnostics; eSec redaction | Partial | `debug/include/eos/coredump.h` |
| E07 Performance monitoring | eos kernel/runtime instrumentation; EoSim/lab | Partial | Task statistics; `scripts/measure_footprint.py` |
| G01 Application manager | eos runtime; eApps distribution adapter | Partial | Host-side `.eapp` manager `services/pkg/eos_pkg.c` |
| G02 Service manager | eos task supervision | Partial | `services/init/src/service.c`, `tests/test_service.c` |
| G07 Audio framework | eos audio drivers | Not implemented | `eos_audio_*` declared, stubbed |
| G08 Media framework | eos media driver | Not implemented | `eos_camera_*` declared, stubbed |
| G09 Input framework | eos input/HAL | Partial | `services/ui/` touch and gesture glue; desktop input backends built by nothing |
| H01 Automotive bus | eos/drivers CAN | Not implemented | `eos_can_*` declared, stubbed |
| H05 Motion control | eos local controller | Partial | `services/motor/` PID, trajectories, `tests/test_motor_ctrl.c` |
| H07 Sensor fusion | eos sensor pipeline | Not implemented | Per-sensor filters only |
| H09 Functional safety | eos control/protection | Not implemented | No protection component; `EOS_ENABLE_SAFETY` read by nothing ([eos#407](https://github.com/embeddedos-org/eos/issues/407)) |
| H11 Flight systems | eos-aero domain | Not applicable | Seed false match; owner eos-aero (EI31) |
| H12 Power management | eos/power; HAL/BSP | Partial | `power/src/power.c`, `tests/test_power.c` |
| L01 Board support manager | eos/boards; EoSim; hardware lab | Partial | `boards/`; no board ID (EI34) |
| L02 Device tree manager | eos devicetree/BSP | Partial | `drivers/devicetree/devicetree.c`, `tests/test_devicetree.c` |
| L04 Driver registry | eos/drivers | Partial | `drivers/src/driver_framework.c` |
| L05 Power profiling | eos/power; EoSim/lab | Not implemented | No measurement code |
| L06 Hardware diagnostics | eos diagnostics; EoSim/lab | Partial | `sim/qemu_esp32/board_suite.sh`; `boards/validation/bsp_test_runner.c` built by nothing ([eos#329](https://github.com/embeddedos-org/eos/issues/329)) |
| L07 FPGA runtime | eFPGA research + eos FPGA adapter | Not implemented | No adapter (X2 research) |
| L08 Accelerator runtime | OS accelerator drivers + eAI delegate | Not implemented | Design sketch only (`docs/track1/accelerator-hal-profiles.md`, EI13; seed missed this entry) |
| L09 Hardware inventory | eos/BSP identity | Partial | Board names in descriptors; no stable board ID (EI34) |
| HW02 ISA/ABI/privilege | eos | Partial | `kernel/src/arch/arm_cm/`, `kernel/src/arch/xtensa_lx6/`; QEMU tests; no named-target hardware run verified |
| HW04 Clock/reset/power domains | ePhysicalAI-PCB-Hardware-Designs + eos | Partial | `power/`; STM32F4 RCC `hal/src/hal_stm32f4/hal_stm32f4_rcc.c` built by nothing |
| HW05 Interconnect access control | ePhysicalAI-PCB-Hardware-Designs + eos | Not implemented | No bus-master access rules |
| HW06 DMA/cache/IRQ ownership | eos | Partial | IRQ calls; DMA declared; no ownership model or stress test |
| HW07 Memory hierarchy and map | eos/ePhysicalAI-PCB-Hardware-Designs | Partial | Linker scripts in `boards/` and `sim/`; MPU region planner `services/rtos/` |
| HW08 DRAM init (BSP) | BSP | Not implemented | No DRAM-class target selected (OD-6); seed missed this entry |
| HW09 Flash cell/media taxonomy | ePhysicalAI-PCB-Hardware-Designs/eos | Not implemented | No documented storage part |
| HW10 Raw flash geometry/program semantics | eos | Partial | `eos_flash_get_info`, `eos_flash_erase_sector` declared; STM32F4 implementation built by nothing |
| HW11 Raw NAND ECC/OOB/bad blocks | eos | Not implemented | No API (`architecture.md` §4.3) |
| HW12 Managed storage flush/cache | eos | Not implemented | `eos_sdio_*` declared, stubbed |
| HW13 Wear/retention budgeting | eos + ePhysicalAI-PCB-Hardware-Designs | Not implemented | No code |
| HW14 Media health and full behaviour | eos/health | Not implemented | No code |
| HW20 XIP and storage contention | eos | Not implemented | No code |
| HW22 Independent control/protection | eos/ePhysicalAI-PCB-Hardware-Designs | Not implemented | No protection component |
| V1004 Controller authority lifecycle | eos control | Not implemented | No state machine for `baseline/diagrams/06-control-authority.mmd` |
| V1007 Platform and HSI capability admission | eos/ePhysicalAI-PCB-Hardware-Designs/eos-specs | Partial | `schemas/board.schema.yaml`, `tests/test_board_configs.c`; no revision admission |
| V1008 Media buffer ABI | eos media/eos-specs | Not implemented | EI26 ([eos#639](https://github.com/embeddedos-org/eos/issues/639)) |
| V1012 Time-aligned sensor fusion | eos control/eAI | Not implemented | No fusion code |
| V1017 Heterogeneous contention and timing | eos/ePhysicalAI-PCB-Hardware-Designs/eAI | Not implemented | No contention tests |
| V1021 Independent protection analysis | ePhysicalAI-PCB-Hardware-Designs/eos/domain lead | Not implemented | No analysis document |
| V1029 Clinical and domain separation | domain lead/eos-health/eos-aero | Not applicable | Seed false match (EI31) |
| S2-06, S2-08, S2-12, S2-13, S2-14, S2-18, S2-24, S2-25, S2-51, S2-55, S2-56, S2-57, S2-59 | Source-B aggregates whose eos parts are the A, D, E, G, H and L rows above | As the mapped rows | S2-56 maps to `services/sensor/` (partial); S2-55 to H05; S2-57 to H01; S2-59 to H09; S2-13 and S2-14 to D01 to D05 |
| S2-07, S2-32 | eos/HAL part of secrets and HSM | Not implemented | As C05 |
| S2-19 | Device service part of configuration | Not implemented | No versioned device configuration service |
| CP01 to CP12 | "eos-specs + relevant implementation owner" | Not applicable as owner | eos-specs does not exist (OD-4); as implementation owner eos does not meet CP04 unified error codes (seven local code sets, EI09, [ERROR-HANDLING.md](ERROR-HANDLING.md)) |
| V1001, V1003, V1039, L03, B08 | eos-specs or stack | Not applicable | Seed false matches; V1003 negative tests for denied flows are listed as required controls in [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) |

None of the eos-owned register entries above is allocated to a backlog item or marked deferred; the backlog references register IDs only for H11 and V1029 (EI31). This is recorded as a gap.

### Flow-matrix flows (`baseline/flow-matrix.csv`)

| Flow | eos role | Status | Evidence or reason |
| --- | --- | --- | --- |
| flow F01 (Z0 capture to Z0 control) | Produce | Partial | `services/sensor/` readings carry `timestamp_ms`, `valid`, calibration; kernel queues bounded; no controller consumes them |
| flow F02 (Z0 control to output driver) | Produce | Partial | `services/motor/` PID with output clamps; no single-output-owner rule |
| flow F03 (protection to output stage) | Produce | Not implemented | No protection path |
| flow F04 (capture to Z3 inference worker) | Produce | Not implemented | No granted-handle API (EC19, EI26) |
| flow F05 (device publisher to broker) | Produce | Not implemented | `eos_mqtt_publish` returns `-1` (`net/src/net.c`); eos#268 |
| flow F09 (`eos-deviced` to controller ingress) | Carry (unit) and receive (device) | Not implemented | No `eos-deviced`, no receiver (EI19, EI08) |
| flow F10 (controller to `eos-deviced`) | Produce | Not implemented | No result path |
| flow F20 (updater to boot/update path) | Device side | Partial | `services/ota/src/ota.c` slot write and apply |
| flow F21 (boot/update path to updater) | Produce | Partial | `eos_ota_get_status` reports slot, version code and floor; no trial-health result |
| flow F24, F25 (CI to signer, signer to artifact service) | Producing repository | Partial | `.github/workflows/release.yml` signs with cosign keyless on tag push; signer separation is OD-11 and ADR-205 |
| flow F28 to F34 (forbidden) | Deny | Not implemented as tested controls | Required controls in [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md); no negative tests exist yet |
| flow F06, F07, F08, F11 to F19, F22, F23, F26, F27 | None | Not applicable | Gateway, agent, fleet and factory flows owned by other units |

### Ecosystem diagrams

| Diagram | Node | Status | Evidence or reason |
| --- | --- | --- | --- |
| `diagrams/00-end-to-end-flow.mmd` | `S4`, `S5`, `S7`, `S9`, `S10`, `S11` | Partial | Stage table in [EXECUTION-FLOW.md](EXECUTION-FLOW.md) |
| `diagrams/01-ecosystem.mmd` | `SW` ("Build: native SDKs, eos, firmware, AI, RTL") | Partial | eos builds with CMake (`CMakeLists.txt`); no composer pin |
| `diagrams/02-ownership-and-dependencies.mmd` | `RT` ("eos, eBoot, eFirmware, eNet, eIPC, eSec") | Partial | eos also carries host-tool code the node does not show (eos#649) |
| `diagrams/03-adoption-journeys.mmd` | `EVAL` ("Optional EoS modules, virtual target, physical target") | Partial | QEMU targets in `sim/`; no selected physical target (OD-6) |
| `diagrams/04-hardware-authorization.mmd` | None | Not applicable | eos is not a hardware producer; `sim/cad_pipeline_output/` bypasses this path (gap) |
| `diagrams/05-build-dag.mmd` | `HSI`, `ENV`, `FW`, `OS`, `VERIFY` | Partial | [EXECUTION-FLOW.md](EXECUTION-FLOW.md#place-in-the-build-dag-diagram-05) |
| `diagrams/06-runtime.mmd` | `S`, `C`, `LIM`, `ACT`, `RX`, `OBS`, `DEVD`, `UPD` | Partial (`S` only) | HAL and drivers exist; controller, protection, receiver, typed observation and `eos-deviced` do not |
| `diagrams/07-update-feedback.mmd` | `TEST`, `STAGE`, `TRIAL` | Partial | [EXECUTION-FLOW.md](EXECUTION-FLOW.md#update-and-feedback-loop-diagram-07) |
| `diagrams/08-qualification-lanes.mmd` | `E1` (G1 to G2), `E2` (G3 to G4) | Not implemented | No typed device evidence ([EXECUTION-FLOW.md](EXECUTION-FLOW.md#qualification-lanes-diagram-08)) |
| `diagrams/09-storage-and-silicon.mmd` | `BSP`, `MTD`, `BLK`, `STORE`, `BOOT` (payload side) | Partial (`BSP` only) | No raw-flash or block API; boot-parameter reader not implemented |
| `baseline/diagrams/01-system.mmd` | `S`, `C`, `D`, `P`, `V` | Partial (`S` only) | As diagram 06 |
| `baseline/diagrams/02-hardware.mmd` | `MCU`, `BUS`, `SEN`, `PWM` | Partial | Cortex-M and ESP32 ports; `kernel/include/eos/multicore.h` `eos_rproc_*` for AMP messaging |
| `baseline/diagrams/03-storage.mmd` | `NOR`, `PART`, `MTD`, `S` | Not implemented | No flash driver in a build target |
| `baseline/diagrams/04-daemon-readiness.mmd` | `D` (`eos-deviced`), `S` (supervisor) | Not implemented | EI19 |
| `baseline/diagrams/05-update.mmd` | `Staged`, `Authenticated`, `Trial`, `Recovery` | Partial | `eos_ota_state_t` covers download, verify, apply; no trial-health state |
| `baseline/diagrams/06-control-authority.mmd` | All states | Not implemented | V1004 |
| `baseline/diagrams/07-engineering.mmd` | `S`, `V` | Partial | Source and CI (`.github/workflows/ci.yml`) |
| `baseline/diagrams/08-gates.mmd` | `G1`, `G2`, `G3` | Not implemented | No gate evidence recorded |

### End-to-end flow stages and contracts

Stages: 3, 4, 5, 7, 9, 10, 11 and 12 (table in [EXECUTION-FLOW.md](EXECUTION-FLOW.md#place-in-the-end-to-end-flow)). Stage 6 (composition) has no eos pin in the composer; stage 8 (factory) is not an eos stage, but eos holds an ESP32 provisioning procedure (gap). Contracts:

| Contract | eos role | Current eos artefact (path) | Status |
| --- | --- | --- | --- |
| EC01 product intent envelope | Consumer (own `eos.yaml` reader) and source of `eos.yaml` examples | `cmd/eos/main.c`, `core/src/config.c`, `examples/*/eos.yaml`, `build.yaml` | Partial; EC01 does not list eos as a consumer (EI29) |
| EC02 target capability record | Producer (one of the target owners) | `boards/*.yaml`, `schemas/board.schema.yaml` | Partial; the index cites no eos file |
| EC04 hardware/software interface | Consumer and co-authority (software side) | `hal/include/eos/hal.h`, `hal/include/eos/hal_extended.h` | Partial; no register description consumed |
| EC06 test receipt | Evidence source | `tests/`, `.github/workflows/python-tests.yml` (JUnit XML) | Not implemented (no typed receipt) |
| EC07 component release | Producer | `.github/workflows/release.yml`, `sbom.json` | Partial; recent tag runs failed ([eos#652](https://github.com/embeddedos-org/eos/issues/652)) |
| EC08 stack lock | Pinned component | None | Not implemented (no composer pin) |
| EC09 programming and installation | None in the design | `sim/qemu_esp32/board_suite.sh`, `systems/src/firmware.c` | Not applicable by design; eos holds programming paths (gap) |
| EC10 observation, request and result | Producer (device side) | `net/include/eos/net.h` (transport only) | Not implemented |
| EC11 model bundle and task | Consumer | `layers/ai/include/eos_ai.h` | Partial (scaffold, not in the root build) |
| EC15 boot-handoff ABI | Consumer (payload side) | `kernel/include/eos/boot_params.h` | Not implemented (layout differs from eBoot's; reader declared only) |
| EC16 firmware image format | Neighbour (OTA payload) | `services/ota/include/eos/ota.h` (`eos_ota_source_t`) | Not applicable as producer; eos OTA metadata not mapped to EC16 |
| EC17 status and error | Producer and consumer | `core/include/eos/error.h`, `kernel/include/eos/kernel.h` and others | Partial (local code sets; EI09) |
| EC18 time and counter | Producer (device side) | `kernel/include/eos/kernel.h` (`eos_tick_get64`), `hal/include/eos/hal_extended.h` (`eos_rtc_get_unix_timestamp`) | Partial (64-bit monotonic tick and RTC; no epoch or uncertainty field) |
| EC19 media buffer | Producer (media capture, drivers) | `hal/include/eos/hal_extended.h` (`eos_camera_frame_t`) | Partial (format, size, `timestamp_ms` only) |
| EC03, EC05, EC12, EC13, EC14 | None | None | Not applicable |

## In-repository design documents and local ADRs

Every design document and local ADR found by listing `docs/**`, root `*.md` and `schemas/README.md`, reconciled against this set and the organisation ADRs.

| Document | Verdict | Note |
| --- | --- | --- |
| `docs/architecture.md` | Superseded (conflicts recorded) | Present-state narrative against an earlier snapshot; §1 hardware-run statement conflicts with `README.md` ([eos#657](https://github.com/embeddedos-org/eos/issues/657)); which description is authoritative is open ([eos#632](https://github.com/embeddedos-org/eos/issues/632)) |
| `docs/wiki/Architecture.md` | Agrees | Same two-halves model as [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) |
| `docs/book/part1-foundations/ch03-architecture.md` | Superseded | Narrative "6-layer" model predates L0 to L10 |
| `docs/eos-mqtt-client-design.md` | Agrees | Design input for eos#199 slices; this set adds the EC10 envelope (ADR-207 decision 6) |
| `docs/hardware-alignment.md` | Superseded | Self-marked superseded by `docs/three-way-alignment.md`; board authority now ADR-206 and EI34 |
| `docs/three-way-alignment.md` | Superseded (board authority) | Measurement record kept; board facts come from ePhysicalAI-PCB-Hardware-Designs (EI34) |
| `docs/integration-guide.md` | Superseded (generation path) | Describes ebuild generating `board.yaml` from hardware documents; the design gates hardware-derived generation (ADR-205, EB:B02a) |
| `docs/eosconfig-size-inventory.md`, `docs/eosconfig-options-indirection.md`, `docs/eosconfig-options-migration-plan.md`, `docs/eosconfig-step2-scoping.md` | Agree | Build-core internals; ownership of the build core is [eos#649](https://github.com/embeddedos-org/eos/issues/649) |
| `docs/api-versioning-policy.md` | Agrees | One version source (`CMakeLists.txt`), the EI35 rule |
| `docs/api-release-process.md` | Superseded in part | Release path is the single tag-triggered `release.yml` (EI27) |
| `docs/patch-release-cadence.md` | Conflict | Its LTS table promises two- and three-year support terms; ADR-210 decisions 2 and 3 say support is declared later and no term is promised yet (gap) |
| `docs/release/artifact-verification.md` | Conflict | Lists assets `release.yml` does not produce ([eos#657](https://github.com/embeddedos-org/eos/issues/657)) |
| `docs/autonomous-drones-mavlink-surface.md` | Conflict | Scopes a MAVLink link and lost-link failsafe in eos while register H11 (flight systems) belongs to eos-aero; tracked by EI31 ([eos-health#114](https://github.com/embeddedos-org/eos-health/issues/114)) |
| `docs/safety/robot-control-contract.md` | Agrees in part | Proposed control period and latched stop; silent on receiver-side authorization, epoch and expiry, which ADR-207 decision 2 requires |
| `docs/safety/work-in-progress/**` (DO-178C, IEC 61508, ISO 26262) | Superseded for architecture | Self-labelled "NOT A CERTIFIED SAFETY CASE"; claims under EI16 |
| `docs/track1/accelerator-hal-profiles.md` | Agrees | Research sketch under EI13 and `architecture.md` §5.4 |
| `docs/process/STATUS.md` | Agrees in part | Evidence-based maturity ledger; HAL host row conflicts with code ([eos#657](https://github.com/embeddedos-org/eos/issues/657)) |
| `docs/process/*.md` (agent process files) | Not architectural | Agent workflow; engineering agents do not approve or sign (ADR-205) |
| `docs/compliance/*.md`, `docs/qms/quality_management_system.md` | Conflict (claims) | Standards claims without evidence ([eos#653](https://github.com/embeddedos-org/eos/issues/653)); `docs/compliance/traceability_matrix.md` is superseded by the traceability tables above |
| `docs/security-hardening-guide.md`, `docs/tutorials/configuration-examples.md` | Agree in part | Name flags no source reads ([eos#407](https://github.com/embeddedos-org/eos/issues/407)) |
| `DEPLOYMENT.md` | Conflict (claims) | "Production-ready, QEMU-tested" for Cortex-M and port directories (`kernel/src/arch/arm_ca/`, `x86_64/`, `riscv/`) that do not exist (gap) |
| `QUALITY.md`, `TESTING.md`, `SECURITY-STANDARDS.md` | Agree | Engineering standards; QUALITY.md example rule open in [eos#306](https://github.com/embeddedos-org/eos/issues/306) |
| `schemas/README.md` | Agrees with code | Calls `schemas/` the eos-to-ebuild contract; the contract index does not cite it (gap) |
| `llms-full.txt` | Agrees in part | Machine-readable summary with its own gap list; not authoritative |
| User guides and reference (`docs/api-reference.md`, `docs/getting-started.md`, `docs/quickstart-*.md`, `docs/adding-hardware.md`, `docs/choosing-a-product-profile.md`, `docs/troubleshooting.md`, `docs/ui-guide.md`) | Not design documents | Not reconciled further |

## Organisation ADRs to ratify or reference

eos keeps its ADRs in `docs/adr/`. The adoption issue asks for one record per organisation ADR under that directory.

| ADR | Kind for eos | Ratification status at 72237db |
| --- | --- | --- |
| ADR-207 runtime domains, trust zones and local control authority | Ratify (R) | No record in `docs/adr/`; not started |
| ADR-203 one composer, one contract index, domain-owned schemas | Reference | No record; not started |
| ADR-205 separate draft, evidence, generation, signing and field authority | Reference | No record; not started |
| ADR-206 hardware, silicon and low-level homes (extend `eos/hal` and `eos/drivers`) | Reference | No record; not started |
| ADR-209 EnviroSense first reference product | Reference | No record; not started |

ADR-208 (typed evidence) and ADR-210 (maintenance records now, support later) are not in the eos row of the adoption map. This set still applies ADR-208's rule that a timeout or a stub is never a pass, because the template requires it in ERROR-HANDLING, and records the conflict between `docs/patch-release-cadence.md` and ADR-210.

```mermaid
flowchart LR
  ORG["Org ADR register (.github decisions)"] --> R207["ADR-207: ratify"]
  ORG --> REF["ADR-203, ADR-205, ADR-206, ADR-209: reference"]
  R207 --> LOCAL["eos docs/adr: records not yet written"]
  REF --> LOCAL
  LOCAL --> ADRS["eos ADR-012 to ADR-019 (all Proposed)"]
  ADRS --> MISSING["ADR-001 to ADR-011: unpublished"]
```

## Contracts produced and consumed

The contract table with roles, artefacts and status is under [End-to-end flow stages and contracts](#end-to-end-flow-stages-and-contracts). Contract IDs are from `contracts/contract-index.csv` in the organisation package.

## Backlog items owned, with their GitHub issues

| Item | Title | eos role | Issue |
| --- | --- | --- | --- |
| EB:B12 | Native EoS and vendor-board reference | Primary (co-owners ebuild, EoSim) | [embeddedos-org/eos#616](https://github.com/embeddedos-org/eos/issues/616) |
| EI05 | Boot image/handoff and target program contract | Co-owner (with eBoot, eFirmware) | [embeddedos-org/eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262) |
| EI08 | Reference EnviroSense profile and coherent deployment | Co-owner | [embeddedos-org/embeddedos-stack#68](https://github.com/embeddedos-org/embeddedos-stack/issues/68) |
| EI09 | Authenticated runtime events, model admission, context | Co-owner | [embeddedos-org/eSec#21](https://github.com/embeddedos-org/eSec/issues/21) |
| EI13 | Silicon and accelerator research interface | Co-owner | [embeddedos-org/epu#3](https://github.com/embeddedos-org/epu/issues/3) |
| EI17 | Architecture doc set wave 1 | Co-owner | [embeddedos-org/ebuild#571](https://github.com/embeddedos-org/ebuild/issues/571) (eos mirror: [embeddedos-org/eos#633](https://github.com/embeddedos-org/eos/issues/633)) |
| EI19 | Gateway base units | Primary (co-owners eSec, eFirmware, eDB); eos owns `eos-deviced` | [embeddedos-org/eos#629](https://github.com/embeddedos-org/eos/issues/629) |
| EI23 | HAL v2 contract migration | Primary (co-owner eBoot) | [embeddedos-org/eos#638](https://github.com/embeddedos-org/eos/issues/638) |
| EI26 | Media-buffer contract | Primary (co-owner eAI) | [embeddedos-org/eos#639](https://github.com/embeddedos-org/eos/issues/639) |
| EI27 | Component release-lane conformance | Co-owner | [embeddedos-org/.github#60](https://github.com/embeddedos-org/.github/issues/60) |
| EI28 | Typed results and not-run reporting | Co-owner | [embeddedos-org/.github#61](https://github.com/embeddedos-org/.github/issues/61) |
| EI31 | Domain-package (L10) integration path | Co-owner | [embeddedos-org/eos-health#114](https://github.com/embeddedos-org/eos-health/issues/114) |
| EI33 | Owners for unassigned components and tracks | Co-owner | [embeddedos-org/.github#63](https://github.com/embeddedos-org/.github/issues/63) |
| EI34 | Board-ID derivation for board descriptors | Co-owner | [embeddedos-org/ePhysicalAI-PCB-Hardware-Designs#152](https://github.com/embeddedos-org/ePhysicalAI-PCB-Hardware-Designs/issues/152) |

Prerequisite named by the design but not a backlog item: MQTT publish, subscribe and event loop, [embeddedos-org/eos#268](https://github.com/embeddedos-org/eos/issues/268), before EI09.

## Repository-local ADRs

All local ADRs are in `docs/adr/` and indexed in `docs/adr/README.md`. Every one is Proposed. The verdict column reconciles each with this set and the organisation ADRs.

| Local ADR | Title | Status | Verdict |
| --- | --- | --- | --- |
| ADR-012 | Cryptographic provider selection (Mbed TLS through PSA Crypto) | Proposed | Agrees: ADR-207 and EI19 build `eos-trustd` and `eos-auditd` on this provider |
| ADR-013 | Flattened device tree parsing via libfdt | Proposed | Agrees (register L02) |
| ADR-014 | TCP/IP via lwIP | Proposed | Agrees: ADR-207 decision 6 and EI09 name it as the MQTT prerequisite |
| ADR-015 | Vendor HAL adapter policy | Proposed | Conflict: decision 1 ("The EoS HAL API does not change") against EI23; EI23 asks for it to be amended or superseded |
| ADR-016 | Board and feature description via devicetree and Kconfig | Proposed | Conflict: makes DTS the board source of truth, while ADR-206 and `architecture.md` §4.3 make ePhysicalAI-PCB-Hardware-Designs the source and require a board ID (EI34, [eos#657](https://github.com/embeddedos-org/eos/issues/657)) |
| ADR-017 | Third-party dependency, vendoring and SBOM policy | Proposed | Agrees; acceptance asked by the adoption map (EB:B01) |
| ADR-018 | Test framework and machine-readable CI results | Proposed | Agrees in part: JUnit XML is a step towards EC06 typed receipts (ADR-208, EI28) |
| ADR-019 | ebuild consumes eos and eBoot as pinned dependencies | Proposed | Agrees; acceptance asked by the adoption map (EB:B01) |

`docs/adr/README.md` states that ADR-001 to ADR-011 exist on a `reconcile/tier-1` branch. A `git ls-remote --heads origin` run on 2026-12-15 listed no branch with that name, so those records are unpublished.

## How to keep the set current

1. Any pull request that changes a public header, a CMake target, a workflow file or a contract artefact listed above updates the matching file here in the same pull request; a pull request that adds a top-level subsystem adds its `COMPONENT-DESIGN.md` subsection and a coverage row.
2. When a statement is re-checked, update "Last verified against" in that file's header to the new commit.
3. A new gap goes into the file's Gaps table with its tracking item or issue, or "untracked" until an issue is opened.
4. When a traceability row changes status, cite the new evidence path in the same pull request.
5. Organisation IDs follow the glossary in the organisation package. Local ADRs keep their local numbers.
6. Security findings are never recorded here; see [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md).

## Organisation design

- Package: <https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem>
- End-to-end flow: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md>
- Architecture: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture.md>
- Adoption map: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md>
- Template: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture-template.md>
- Adoption issue: [embeddedos-org/eos#632](https://github.com/embeddedos-org/eos/issues/632)
- Backlog issues: [eos#616](https://github.com/embeddedos-org/eos/issues/616), [eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262), [embeddedos-stack#68](https://github.com/embeddedos-org/embeddedos-stack/issues/68), [eSec#21](https://github.com/embeddedos-org/eSec/issues/21), [epu#3](https://github.com/embeddedos-org/epu/issues/3), [ebuild#571](https://github.com/embeddedos-org/ebuild/issues/571), [eos#629](https://github.com/embeddedos-org/eos/issues/629), [eos#638](https://github.com/embeddedos-org/eos/issues/638), [eos#639](https://github.com/embeddedos-org/eos/issues/639)

## Gap tracking

The gaps in this set that no existing backlog item covered are tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) (one checklist; P1 gaps have their own linked issues). Organisation-level gaps found in the same pass became backlog items EI27 to EI35 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml). Gaps found in the second pass (2026-12-16, design-flow traceability) are in the "Second pass" section of [eos#657](https://github.com/embeddedos-org/eos/issues/657); those whose fix belongs in the organisation design are tracked there by EI36 to EI40 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml) or by open decisions OD-13 to OD-16 ([open decisions](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/open-decisions.md)).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No ratification record for ADR-207 and no reference records for ADR-203, ADR-205, ADR-206 and ADR-209 | `docs/adr/` holds only ADR-012 to ADR-019 and `README.md` | EI17; [eos#632](https://github.com/embeddedos-org/eos/issues/632) |
| ADR-001 to ADR-011 are unpublished, and ADR-012 refers to ADR-011 | `docs/adr/README.md` ("Note on numbering"); no `reconcile/tier-1` branch on the remote | EI17 |
| eos ADR-017 and ADR-019 are still Proposed; the adoption map asks for them to be accepted or revised | `docs/adr/ADR-017-third-party-and-sbom-policy.md`, `docs/adr/ADR-019-ebuild-pinned-dependencies.md` | EB:B01 |
| Two architecture descriptions coexist (`docs/architecture.md` and this directory) with no statement of which is authoritative | `docs/architecture.md` header ("living architecture document") | [eos#632](https://github.com/embeddedos-org/eos/issues/632) |
| The eos-owned capability register entries (A01 to A04, A09 to A11, D01, D02, E01 to E07, G02, H05, H09, H12, L01 to L09, HW02 to HW22, V1004, V1012, V1017, V1021 and others in the table above) are allocated to no backlog item and not marked deferred; only HAL, media, accelerator and board-reference work has items (EI23, EI26, EI13, EB:B12) | `backlog/ecosystem-backlog.yaml` references register IDs only in EI31 (H11, V1029); register table above | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| `docs/patch-release-cadence.md` promises LTS terms (two and three years) that ADR-210 says are not promised yet, and `DEPLOYMENT.md` calls the Cortex-M port "Production-ready" and lists port directories that do not exist | `docs/patch-release-cadence.md` ("Long-Term Support (LTS) Policy"), `DEPLOYMENT.md` ("Supported Architectures"), `run_all_tests.py` ("production-ready tests"); ADR-210 decisions 2 and 3 | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| The contract index does not cite eos's `schemas/` files or the `sim/*/sim.yaml` descriptors that ebuild consumes, although `schemas/README.md` calls them the eos-to-ebuild contract | `schemas/README.md`, `sim/qemu_cortex_m3/sim.yaml` ("Consumed by `ebuild sim`"); `contracts/contract-index.csv` rows EC02 and EC04 | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
