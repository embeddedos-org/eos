# eos: data flow

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file is seeded from `architecture.md` §5.2 (communication matrix and safe authority), as the adoption map asks, and lists the `baseline/flow-matrix.csv` rows eos takes part in. Each design path is mapped to what eos holds today.

## Data objects and formats

| Data object | Format and definition | Cross-repository contract |
| --- | --- | --- |
| Boot parameters | `eos_boot_params_t`: magic `0x454F5342` ("EOSB"), version 1, clock, RAM and flash ranges, tick rate, boot flags (`EOS_BOOT_FLAG_SECURE`, `DEBUG`, `WDT`, `DTB`), DTB address, six reserved words and an XOR checksum field (`kernel/include/eos/boot_params.h`) | EC15 (consumer); differs from eBoot's record |
| Ed25519 contract vectors | Byte-identical vector file shared with eBoot, with a digest printed by each side (`tests/vectors/ed25519_contract_vectors.h`, `tests/test_ed25519_contract.c`, generator `tools/gen_ed25519_contract_vectors.py`) | No EC row; a working example of the shared-vector pattern that EI05 asks for |
| OTA update source and status | `eos_ota_source_t` (URL, version string, `version_code`, expected size, expected SHA-256, signature pointer and length); `eos_ota_status_t` (state, bytes, slots, versions, `version_code`, `rollback_floor`) (`services/ota/include/eos/ota.h`) | EC16 is owned by eBoot and eFirmware; eos OTA metadata is not mapped to it. The header states eBoot reads `version_code` and `rollback_floor` at boot; no contract row records that read |
| File-based update record | `EosOtaUpdate` (URL, local path, expected and computed hash, versions, state) (`services/os/include/eos/os_services.h`) | None |
| `.eapp` package envelope | Signed header, capabilities, binary and resources (`services/pkg/eos_pkg.h`) | None; the eApps package entry is in the EI29 list |
| MQTT packets | MQTT 3.1.1 control packets, QoS 0 and 1, remaining length up to `EOS_MQTT_MAX_REMAINING_LENGTH` 268435455 (`net/src/mqtt_codec.h`) | EC10 transport; no envelope |
| Sensor readings | `eos_sensor_reading_t` (`value`, `min`, `max`, `timestamp_ms`, `valid`) and `eos_sensor_calib_t` (`offset`, `scale`, `calibrated`) (`services/sensor/include/eos/sensor.h`) | EC10 and EC18 for observations (not used) |
| GNSS fix | `eos_gps_data_t` (`include/eos/gps_data.h`) from GGA (`drivers/src/gps_nmea.c`) and RMC (`services/gps/src/gps_nmea.c`) sentences | None |
| Camera frame | `eos_camera_frame_t` (data pointer, size, width, height, format, `timestamp_ms`) (`hal/include/eos/hal_extended.h`) | EC19 (draft) |
| Kernel time | 64-bit free-running 1 ms tick read by `eos_tick_get64`; `eos_tick_get` returns its low 32 bits for short timeouts (`kernel/include/eos/kernel.h`) | EC18 (producer) |
| Wall-clock time | `eos_rtc_get_unix_timestamp` returns `uint64_t`; `eos_rtc_time_is_valid` checks a civil date (`hal/include/eos/hal_extended.h`); POSIX `struct timespec` uses `int64_t` fields (`services/posix/include/eos/posix_time.h`) | EC18 |
| Core dump | Crash cause enum, register snapshot and CRC-32 (`eos_coredump_crc32`), written to flash, UART or RAM (`debug/include/eos/coredump.h`) | None |
| Audit records | `EosAuditEntry` (64-bit timestamp, level, source, message, sequence) in a 256-entry log with file persistence (`services/os/include/eos/os_services.h`); RTOS fault log (`services/rtos/include/eos/rtos_security.h`) | None (Z1 audit is `eos-auditd`, eSec) |
| Board descriptor | YAML (`boards/*.yaml`) validated against `schemas/board.schema.yaml` | EC02, EC04 (index cites no eos file) |
| HAL map and peripheral vocabulary | YAML (`schemas/hal_map.yaml`, `schemas/peripherals.yaml`) read by ebuild | None (gap in [README.md](README.md#gaps)) |
| Simulation descriptor | `sim.yaml` with `schema: 1`, QEMU machine, CPU, clock and flags (`sim/qemu_cortex_m3/sim.yaml`, `sim/qemu_esp32/sim.yaml`), read by `ebuild sim` | None (same gap) |
| Product profile | C header of `EOS_ENABLE_*` defines (`products/*.h`) selected by `EOS_PRODUCT` | None |
| Layer descriptor | `layer.yaml` (`layers/**/layer.yaml`) read by `core/src/layer.c` | None |
| Toolchain descriptor | YAML (`toolchains/*.yaml`) read by `toolchains/src/toolchain.c` | None |
| Build-tool project config | `eos.yaml` read by the CLI (`cmd/eos/main.c`, `DEFAULT_CONFIG`) and `core/src/config.c` | EC01 names `eos.yaml` examples as part of the product intent envelope, consumed by ebuild only (EI29) |
| Build-tool lockfile | `EosLockfile` (project name and version; per package name, version, hash, source, build type, resolved version) (`core/include/eos/lockfile.h`) | None; a second lock beside `ebuild.lock` and the EC08 stack lock |
| ebuild entry config | `build.yaml` (name `eos`, version `0.5.0`, backend `cmake`) | EC01 |
| Generated board artifacts | DTS, linker script, recipe, CMake toolchain and board manifest for "EoS Reference Board v1.0" (`sim/cad_pipeline_output/`) | Hardware-derived output outside EC03 and the HardwareGenerationGate (gap in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#gaps)) |
| Logs | Text log lines and a 64-entry ring (`core/include/eos/log.h`, `EOS_LOG_RING_SIZE`) | None |
| SBOM | CycloneDX 1.5 (`sbom.json`, generated by `scripts/generate_sbom.py`, zero components); release-time CycloneDX and SPDX SBOMs in `.github/workflows/release.yml` | EC07 component release |

## Flow-matrix rows eos takes part in

From `baseline/flow-matrix.csv`. "Required authority" and "negative acceptance" are copied from the matrix; the eos column states what exists at 72237db. Forbidden flows F28 to F34 are listed with their controls in [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md#forbidden-flows-eos-must-deny).

| Flow | Source to destination | Class | Required authority or constraint | Negative acceptance | eos today |
| --- | --- | --- | --- | --- | --- |
| flow F01 | Z0 capture to Z0 control | data | Validated sample, calibration, clock | Reject invalid or stale; protective fallback | Partial: readings carry `valid`, `timestamp_ms` and calibration (`services/sensor/include/eos/sensor.h`); bounded kernel queues; no staleness rule and no controller |
| flow F02 | Z0 control to Z0 output driver | control | Single output owner; limits and protection | Deny other bus masters; watchdog and fault test | Partial: PID output clamps `output_min` and `output_max` (`services/motor/include/eos/motor_ctrl.h`); no output-owner rule; no fault test |
| flow F03 | Z0 protection to Z0 output stage | protective | Function-specific protection and override | Common-cause and stop or fallback test | Not implemented |
| flow F04 | Z0 capture to Z3 inference worker | data | Scope, lifetime, no write to controller memory | Deny invalid handles and stale completion | Not implemented (no granted handle; EC19 fields absent) |
| flow F05 | Z0 device publisher to Z2 broker or eventd | event | ACL, schema, epoch, freshness | Broker loss, duplicate, malformed event | Not implemented: `eos_mqtt_publish` returns `-1` (`net/src/net.c`); no EC10 envelope |
| flow F09 | Z2 deviced to Z0 controller ingress | request | Receiver auth, epoch, lease, expected mode and limits | Wrong sender or epoch, replay, stale, out of bounds | Not implemented (no receiver, no `eos-deviced`) |
| flow F10 | Z0 controller to Z2 deviced | result | Request ID, epoch, actual status and feedback | Unknown after reboot, reconcile actual state | Not implemented |
| flow F20 | Z4 updated to Z0 boot or update path | maintenance | Independent verification, compatible safe maintenance state | Interruption, denied mode, wrong board | Partial: device-side slot write, digest check, authenticator callback and rollback floor (`services/ota/src/ota.c`, `tests/test_ota.c`); no maintenance-mode or board check |
| flow F21 | Z0 boot or update path to Z4 updated | result | Actual slot, version and health trial result | Restart or failure, reconcile then recover | Partial: `eos_ota_get_status` reports slot, `version_code` and `rollback_floor`; no trial-health result |
| flow F24 | Z5 CI to Z5 independent signer | candidate or evidence | Source digest, tests, role separation | Unapproved candidate rejected; no key export | Partial: `release.yml` runs tests, checksums and SBOMs on tag push; signer separation is OD-11 |
| flow F25 | Z5 independent signer to Z6 artifact service | release | Signed manifest and actual artifact digest | Consumer verification failure | Partial: cosign keyless signatures and `SHA256SUMS.txt` on a successful tag run (`.github/workflows/release.yml`); no EC07 manifest |

Flows F06, F07, F08, F11 to F19, F22, F23, F26 and F27 have no eos endpoint: they are gateway, agent, fleet, audit and factory flows owned by other units.

## Communication matrix (from `architecture.md` §5.2), mapped to eos

| Path | Design mechanism and rule | eos today |
| --- | --- | --- |
| Driver to controller | Bounded local API, ISR, queues, DMA; calibrated valid observation, ownership, exact deadline | Kernel queues with capacity and `timeout_ms` (`eos_queue_create`, `eos_queue_send` in `kernel/include/eos/kernel.h`). No controller component; samples carry calibration and validity but no ownership field |
| MCU tasks | Direct library or RTOS queue; bounded capacity, overflow policy, no blocking LLM, disk or network on the required loop | Fixed limits (`EOS_MAX_TASKS` 16, `EOS_MAX_QUEUES` 8); `eos_queue_send` takes a timeout; `eos_queue_is_full` exists. No documented overflow policy per queue |
| MCU to host | Selected authenticated link, MQTT or CAN adapter; receiver validates identity, command, mode, fresh epoch or lease, policy; result bound to request | MQTT 3.1.1 codec and connect and disconnect over host sockets (`net/src/net.c`, `net/src/net_posix.c`); publish, subscribe, unsubscribe and loop return `-1`; no typed request or result |
| Same host processes | Unix socket or eIPC; peer and session authentication, bounded framing | `services/linux_ipc/` (Unix-socket and SysV-style IPC surface); `layers/ai` names an eIPC address but sends nothing (`layers/ai/src/eos_ai.c`) |
| Gateway events | MQTT 5 with Mosquitto in the chosen profile; ACL, QoS, dedup, no retained one-time command | Not in eos; gateway units are not implemented |
| Media and robot | V4L2, GStreamer, PipeWire; ROS 2; timestamps, frames, bounded buffers; high-rate streams never over MCP | Camera and audio HAL declarations only (`hal/include/eos/hal_extended.h`), stubs unless a backend implements them |
| Agent tools | MCP or typed local API; allowlisted schemas, eFlow and eSec approval tied to arguments | No MCP code path in eos (`docs/architecture.md` §10 records the absence) |
| Artifacts and admin | HTTPS or approved offline transfer; authenticated metadata, digest, download limits | OTA chunks through a storage-writer callback and an authenticator callback (`services/ota/src/ota.c`); HTTP calls return `-1` (`net/src/net.c`) |
| Fleet | Authenticated desired and reported state; no direct register or actuation | Not in eos |
| Engineering | Native tool adapters, signed bundles, authorized lab; CI and signer separation | Host build tool (`cmd/eos/`, `backends/src/`) calls native build tools through command helpers in `core/`; the argv runner `cmd/eos/exec_argv.c` is used by `eos clean` |

**MQTT topics.** The design proposes `eos/v1/{site}/{device}/{class}`. No topic constant or builder exists in `net/` at this commit; `docs/eos-mqtt-client-design.md` designs the client API, not the topic shape.

**Results and time.** The design's application statuses (received, authorized, accepted, executing, completed, rejected, expired, outcome_unknown) have no representation in eos. A 64-bit monotonic tick (`eos_tick_get64`) and a 64-bit RTC timestamp exist; EC18's epoch, clock-uncertainty and reset semantics do not.

## Flow diagram

```mermaid
flowchart LR
  subgraph BOOT["Boot (EC15)"]
    EB["eBoot handoff record"] -.->|"layout mismatch; reader not implemented"| BP["eos_boot_params_t"]
  end
  subgraph DEVICE["Device runtime (current)"]
    S["Sensor via HAL backend"] --> DRV["drivers/ and services/sensor"]
    DRV --> Q["Kernel queue (bounded, timeout_ms)"]
    Q --> APPT["Application task"]
    APPT --> MOT["services/motor PID (clamped output)"]
    APPT --> LOG["core log ring"]
    APPT --> MQ["net/ MQTT codec: connect and disconnect only"]
    OTA["services/ota: chunks, authenticator, rollback floor"] --> SLOT["Slot state"]
    CRASH["debug/coredump"] --> DUMP["flash, UART or RAM"]
  end
  MQ -->|"MQTT 3.1.1 over host sockets"| BRK["Broker (outside eos)"]
  ART["Update image (source outside eos)"] --> OTA
```

Target (v10.2.1) flow, from `architecture.md` §5.1 and `diagrams/06-runtime.mmd`: sensor and HAL feed a deterministic controller (Z0); typed observations go to the gateway broker and `eos-eventd` (flow F05); requests come back through `eos-deviced` to a device receiver that checks authorization, epoch, expiry and bounds before the controller acts (flow F09); correlated results return through `eos-deviced` (flow F10).

```mermaid
flowchart LR
  S2["Sensor + HAL and driver"] -->|"flow F01"| C2["Deterministic controller (Z0)"]
  C2 -->|"flow F02"| A2["Actuator driver"]
  P2["Function-specific protection"] -->|"flow F03"| A2
  S2 --> O2["Typed observation (EC10, EC18)"]
  O2 -->|"flow F05"| B2["Gateway broker (Z2)"]
  D2["eos-deviced (Z2)"] -->|"flow F09"| R2["Device receiver: auth, epoch, expiry, bounds"]
  R2 --> C2
  C2 -->|"flow F10"| D2
```

## Persistence

| Data | Store | Durability |
| --- | --- | --- |
| Files | In-memory inode table with 32-bit sizes and positions (`services/filesystem/src/filesystem.c`) | Lost at reset; `eos_fs_type_t` lists FAT, littlefs and SPIFFS (`services/filesystem/include/eos/filesystem.h`) but no such backend is implemented |
| OTA image bytes | Whatever storage writer the platform installs (`eos_ota_set_storage_writer`) | Platform-defined; no flash writer in a build target |
| Keystore | `services/security/` keystore API with load and save calls (`eos_keystore_load`, `eos_keystore_save`) | Platform-defined |
| Key-value store and audit log | Files named by the caller (`eos_storage_save`, `eos_audit_save` in `services/os/include/eos/os_services.h`) | Host filesystem |
| Logs | RAM ring plus optional file or UART output (`core/include/eos/log.h`) | Ring lost at reset |
| Core dumps | Flash address, UART or RAM target (`debug/include/eos/coredump.h`) | Target-defined; no flash target in a build |
| Package database and PID files | Package DB (`eos_pkg_load_db`, `eos_pkg_save_db`) and `<install_path>/.eos-pkg.pid` (`services/pkg/eos_pkg.c`); apps directory from `EOS_APPS_DIR` (`services/pkg/eos_pkg_cli.c`) | Host filesystem |
| Build workspace | `.eos/build` and `.eos/cache` (`core/src/config.c`, `core/src/scheduler.c`); lockfile (`core/src/lockfile.c`) | Host filesystem |

## Provenance and evidence records produced

ADR-205 separates draft, evidence, generation, signing and field authority; ADR-208 requires typed evidence per exact target, operation and artifact.

| Record | Produced by | Current form |
| --- | --- | --- |
| Host test results | `ci.yml` job `test` (`ctest`), `python-tests.yml` | Console output; `python-tests.yml` writes a JUnit XML file; no typed EC06 receipt |
| QEMU run results | `build.yml` jobs `test-qemu`, `test-qemu-esp32`; `eos-simulation.yml` | Console output and uploaded artifacts |
| Committed simulation report | `sim/qemu_arm64/eos_simulation_report.txt` | Text file in the repository; not tied to a run ([eos#650](https://github.com/embeddedos-org/eos/issues/650)) |
| Board run record | `sim/qemu_esp32/README.md` | Prose with pasted serial output |
| Cross-repository vector digest | `tests/test_ed25519_contract.c` | Printed digest compared by hand with eBoot |
| SBOM and checksums | `.github/workflows/release.yml` | Generated only on a tag run |
| Release signature | `.github/workflows/release.yml` (cosign keyless step) | Generated only on a successful tag run |
| Maturity ledger | `docs/process/STATUS.md` | Hand-maintained table with commands |

## Current state

eos moves data inside one process or image through kernel primitives and C structs. The only network data path is the MQTT 3.1.1 codec with connect and disconnect on host sockets. There is no typed observation, request or result envelope, no epoch and no persistent device storage. Of the flow-matrix rows eos takes part in, flows F01, F02, F20, F21, F24 and F25 are partial and flows F03, F04, F05, F09 and F10 have no mechanism. Evidence is console output, prose and one JUnit file; none of it is an EC06 receipt.

## Target state (v10.2.1)

- Typed observation, request and result envelopes (EC10) with identity, epoch, sequence, timestamp and clock uncertainty, freshness, units, quality, command or result ID and capability; MQTT expiry and correlation carried in the envelope because devices speak MQTT 3.1.1 (EI09).
- `eos/net` as the single device MQTT client after eos#268 and eos ADR-014; topic shape `eos/v1/{site}/{device}/{class}` with IDs and bounds checked and no secrets in topics or logs (`architecture.md` §5.2).
- A device receiver for flow F09 and a result path for flow F10, with the negative acceptance tests the flow matrix lists (EI08, EI19).
- EC18 time and counter fields: monotonic clock for local deadlines, explicit wall-clock uncertainty, epoch, wrap and reset semantics with tests.
- EC17 namespaced status codes on every cross-component result; transport or tool exit distinct from the application result.
- EC19 media-buffer descriptors for capture paths (EI26).
- Persistent storage on a chosen upstream with 64-bit offsets and power-cut tests (`architecture.md` §4.3).
- Payload-side EC15 conformance against eBoot's shared good and bad vectors (EI05).
- Native-kernel and portable-target results recorded as separate evidence records with no shared credit (EB:B12, ADR-208).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No typed EC10 observation, request or result envelope; flow F05 has no mechanism | `net/include/eos/net.h` has transport calls only | EI09 ([eSec#21](https://github.com/embeddedos-org/eSec/issues/21)) |
| MQTT publish, subscribe, unsubscribe and loop return `-1` | `net/src/net.c` (`eos_mqtt_publish`, `eos_mqtt_subscribe`, `eos_mqtt_unsubscribe`, `eos_mqtt_loop`) | [eos#268](https://github.com/embeddedos-org/eos/issues/268) |
| Flows F09 and F10 (device receiver and result path) have no mechanism | No receiver component | EI08, EI19 ([eos#629](https://github.com/embeddedos-org/eos/issues/629)) |
| No EC18 epoch or clock-uncertainty fields; observations carry 32-bit `timestamp_ms` | `kernel/include/eos/kernel.h`, `services/sensor/include/eos/sensor.h`, `hal/include/eos/hal_extended.h` (`eos_camera_frame_t`) | EI09 |
| EC19 fields (DMA ownership, release, backpressure, privacy) absent from the camera frame descriptor; flow F04 has no mechanism | `hal/include/eos/hal_extended.h` | EI26 ([eos#639](https://github.com/embeddedos-org/eos/issues/639)) |
| EC15 layout differs from eBoot's and the eos reader is declared but has no definition in the tree; no payload-side conformance test | `kernel/include/eos/boot_params.h`; `tests/test_e2e.c` only builds the struct | EI05 ([eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262)) |
| No persistent filesystem; the enum names backends that do not exist | `services/filesystem/src/filesystem.c`, `services/filesystem/include/eos/filesystem.h` | [eos#632](https://github.com/embeddedos-org/eos/issues/632); register gap in [README.md](README.md#gaps) |
| eos's CLI also parses `eos.yaml`, but EC01 names only ebuild as consumer | `cmd/eos/main.c` (`DEFAULT_CONFIG "eos.yaml"`), `core/src/config.c` | EI29 ([eos#657](https://github.com/embeddedos-org/eos/issues/657)) |
| eos-to-ebuild data files (`schemas/*.yaml`, `sim/*/sim.yaml`) are not in the contract index | `schemas/README.md`, `sim/qemu_cortex_m3/sim.yaml` | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) (see [README.md](README.md#gaps)) |
| Evidence is console output and prose; no typed receipts and no separate native versus portable evidence records | `docs/process/STATUS.md`, `sim/qemu_esp32/README.md`, `.github/workflows/ci.yml` | EB:B12 ([eos#616](https://github.com/embeddedos-org/eos/issues/616)); EI28 |
