# eos: execution flow

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Kind | Path |
| --- | --- | --- |
| Application `main` linking eos libraries | Library calls: `eos_hal_init`, `eos_kernel_init`, `eos_task_create`, `eos_kernel_start` | `hal/include/eos/hal.h`, `kernel/include/eos/kernel.h`; example: `sim/qemu_cortex_m3/scheduler_test.c` |
| Cortex-M reset and context switch | Boot | `boards/startup_stm32f407.S`, `boards/stm32f407_discovery/startup_stm32f407.s`, `kernel/src/arch/arm_cm/port.c`, `kernel/src/arch/arm_cm/context_switch.S`, `kernel/src/arch/arm_cm/systick.c` |
| ESP32 (Xtensa LX6) reset and vectors | Boot | `boards/esp32/startup_esp32.S`, `kernel/src/arch/xtensa_lx6/vectors.S`, `kernel/src/arch/xtensa_lx6/port.c`, `sim/qemu_esp32/` |
| AArch64, Raspberry Pi 4 and STM32MP1 harnesses | Boot (simulation only) | `sim/qemu_arm64/start.S` branches to `eos_kernel_entry` in `sim/qemu_arm64/eos_entry.c`; `sim/rpi4/start.S`; `sim/stm32mp1/start_a7.S` |
| Boot parameters from eBoot | Boot (declared) | `kernel/include/eos/boot_params.h` (`eos_boot_params_read`, no definition in the tree) |
| `eos` CLI | Host command | `cmd/eos/main.c`: `build`, `system`, `firmware`, `hybrid`, `add`, `clean`, `info`, `help` |
| `eos-pkg` | Host command source with a `main`; no CMake target builds it | `services/pkg/eos_pkg_cli.c`; library `eos_eapp` in `services/pkg/CMakeLists.txt` |
| Service manager | Service start (in-image) | `services/init/include/eos/service.h` (`eos_svc_start_all`, `eos_svc_tick`) |
| Kernel tick | ISR | `eos_kernel_tick` (`kernel/include/eos/kernel.h`), called from the SysTick or port timer handler |
| C tests | `ctest` | `tests/CMakeLists.txt` (75 `add_test` entries) |
| Python suites | `pytest` | `run_all_tests.py`, `tests/unit/`, `tests/functional/`, `tests/performance/`, `tests/simulation/` |
| Fuzz targets | libFuzzer (Clang, `EOS_ENABLE_FUZZING=ON`) | `tests/fuzz/CMakeLists.txt`; no workflow builds them |
| ESP32 board scripts | Shell on a developer machine | `sim/qemu_esp32/build.sh`, `run.sh`, `board_suite.sh`, `secure_image.sh`, `secure_rehearse.sh`, `secure_burn.sh` |
| Repository scripts | Shell and Python on a developer machine or CI | `scripts/generate_sbom.py`, `scripts/check_third_party.py`, `scripts/check_traceability.py`, `scripts/measure_footprint.py`, `scripts/build_arm.sh`, `scripts/build_qemu.sh` |

## Main sequence diagrams

### Device start (current, from the QEMU scheduler test)

```mermaid
sequenceDiagram
  participant R as Reset or host main
  participant H as eos_hal (hal_common.c)
  participant B as HAL backend
  participant K as eos_kernel
  participant T as Tasks
  R->>H: eos_hal_init()
  H->>B: register platform default if none registered
  B-->>H: backend vtable
  R->>K: eos_kernel_init()
  K-->>R: EOS_KERN_OK or error
  R->>K: eos_task_create(name, entry, arg, priority, stack)
  R->>K: eos_kernel_start()
  K->>T: schedule by priority on tick (systick or port timer)
```

The sequence reflects `sim/qemu_cortex_m3/scheduler_test.c` and `sim/qemu_esp32/scheduler_test.c`. No eos code reads boot parameters from eBoot before `eos_kernel_init` today.

### CLI build (current)

```mermaid
sequenceDiagram
  participant U as Developer
  participant C as cmd/eos/main.c
  participant CFG as core/src/config.c
  participant G as core/src/graph.c
  participant S as core/src/scheduler.c
  participant BE as backends/src (EosBackend)
  U->>C: eos build [-c eos.yaml] [-n] [-j N]
  C->>CFG: parse eos.yaml
  CFG-->>C: EosConfig or EosResult error
  C->>G: build package graph and topological order
  G-->>C: order or EOS_ERR_CYCLE
  loop each package
    C->>S: schedule (cache key, .eos/build)
    S->>BE: configure, build, install
    BE-->>S: EosResult
  end
  C-->>U: exit status
```

`eos system` and `eos hybrid` continue into `systems/src/image.c` and `systems/src/rootfs.c`, whose Linux kernel and image steps are scaffolds (see [ERROR-HANDLING.md](ERROR-HANDLING.md)).

### Device OTA (current library sequence)

```mermaid
sequenceDiagram
  participant P as Platform update task
  participant O as services/ota (ota.c)
  participant W as Storage writer callback
  participant A as Authenticator callback
  P->>O: eos_ota_begin(source with version_code, sha256, signature)
  loop chunks
    P->>O: eos_ota_write_chunk(data)
    O->>W: persist bytes
  end
  P->>O: eos_ota_finish() then eos_ota_verify()
  P->>O: eos_ota_apply()
  O->>O: refuse unless verified, persisted and version_code at or above rollback floor
  O->>A: digest of received bytes plus signature
  A-->>O: 0 if authentic
  O-->>P: slot switched or error
```

### Target device sequence (v10.2.1)

```mermaid
sequenceDiagram
  participant EB as eBoot
  participant P as eos payload start
  participant K as eos kernel or portable RTOS
  participant C as Controller (Z0)
  participant RX as Request receiver
  participant DD as eos-deviced (Z2, gateway)
  EB->>P: handoff record (EC15, one authority per EI05 ADR)
  P->>P: validate magic, version, length, integrity, placement
  P->>K: start with validated parameters or enter defined fallback
  K->>C: run bounded control loop
  DD->>RX: typed request (EC10, flow F09)
  RX->>RX: check authorization, epoch, expiry, bounds
  RX->>C: accepted request
  C-->>DD: correlated result (EC17 status, flow F10)
```

## Build, test and release flow through the allowlisted workflows

The organisation allows seven workflow file names: `ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml` and `docs.yml`, enforced by a reusable workflow guard and an approval gate from the `.github` repository. At 72237db eos has 20 workflow files, and `ci.yml` does not call the guard or the approval gate.

| eos workflow today | Triggers | Jobs | Allowlisted home (target) |
| --- | --- | --- | --- |
| `ci.yml` | push, pull_request | `test`, `windows-test`, `default-config`, `optional-features`, `build-arm`, `static-analysis`, `release` (tag), `ci-gate` (`.github/scripts/ci-gate-check.sh`) | `ci.yml` |
| `build.yml` | push, pull_request | `test-host`, `build-arm`, `test-qemu`, `test-qemu-esp32`, `build-gate` | `ci.yml` |
| `python-tests.yml` | push, pull_request | `test` (pytest with JUnit XML) | `ci.yml` |
| `third-party.yml` | push, pull_request, dispatch | `policy` (`scripts/check_third_party.py`, SBOM) | `ci.yml` |
| `eos-simulation.yml` | push, pull_request, dispatch | `build-kernel`, `simulate-qemu`, `test-middleware` (ten other repositories at `master`), `test-cad-pipeline` (steps commented out), `integration-summary` | `ci.yml` or `scheduled.yml` |
| `eosim-sanity.yml` | schedule, dispatch, pull_request | `published-artifact-watch`, `install-validate`, `nested-simulation`, `nested-guest-install`, `windows-sanity`, `macos-sanity`, `sanity-gate` | `scheduled.yml` |
| `simulation-test.yml` | schedule, dispatch, pull_request | `simulate`, `cross-platform`, `sanity-gate` | `scheduled.yml` |
| `nightly.yml` | schedule, dispatch | `native-build`, `product-builds`, `cross-compile`, `sanitizers`, `report` | `scheduled.yml` |
| `weekly.yml` | schedule, dispatch | `full-build`, `product-builds`, `cross-compile`, `valgrind`, `report` | `scheduled.yml` |
| `upstream-drift.yml` | schedule, dispatch | `drift` (eBoot and ebuild pins against their default branches) | `scheduled.yml` |
| `codeql.yml` | push, pull_request, schedule | `analyze` | unchanged |
| `scorecard.yml` | schedule, push, dispatch | `analysis` | unchanged |
| `release.yml` | push of `v*` tags | `validate`, `linux-cross`, `linux-native`, `macos-build`, `windows-build`, `product-builds`, `release` (checksums, CycloneDX and SPDX SBOMs, cosign keyless) | `release.yml` |
| `book-build.yml` | push, pull_request, release, dispatch | `validate`, `build-pdf`, `attach-to-release`, `dev-release`, `summary` | `docs.yml` |
| `deploy-pages.yml` | push, dispatch | `deploy` | `docs.yml` |
| `video-build.yml` | push, release, dispatch | `render-video` | `docs.yml` |
| `linked-issue.yml` | pull_request | `policy` (reusable `.github` workflow at a pinned commit), `linked-issue-gate` | `pr-policy.yml` |
| `auto-assign.yml` | pull_request | `assign` | `pr-policy.yml` |
| `cross-repo-dispatch.yml` | push | `notify-dependents` | to be decided |
| `sync-release-branch.yml` | push | `sync` (force-pushes the tag commit to the release branch) | to be decided |

```mermaid
flowchart LR
  PR["Pull request"] --> CI["ci.yml: test, windows-test, default-config, optional-features, build-arm, static-analysis"]
  CI --> GATE["CI Gate (ci-gate-check.sh)"]
  PR --> BLD["build.yml: host tests, ARM, QEMU M3, QEMU ESP32"]
  PR --> SIM["eos-simulation.yml (eBoot pinned)"]
  PR --> TP["third-party.yml, python-tests.yml"]
  TAG["Tag v*"] --> REL["release.yml: builds, SHA256SUMS, SBOM, cosign"]
  TAG --> CIREL["ci.yml job release (second tag path)"]
  CRON["Schedule"] --> NIGHT["nightly.yml, weekly.yml, upstream-drift.yml, eosim-sanity.yml, simulation-test.yml"]
```

Release history from GitHub metadata, read on 2026-12-15: the last five `release.yml` runs (tags v1.3.1 to v1.6.0) concluded with failure, the latest release (v1.6.0) carries a single video asset, and tags range from v0.1.0 to v3.0.1 while the project version in `CMakeLists.txt` and `build.yaml` is 0.5.0 ([eos#652](https://github.com/embeddedos-org/eos/issues/652)).

## Place in the build DAG (diagram 05)

Nodes from `diagrams/05-build-dag.mmd`.

| Node | eos role | eos today |
| --- | --- | --- |
| `RES` (resolve project, target, exact lock) | Resolved by ebuild; eos is a locked input | No composer pin (EC08); eos's own lockfile (`core/include/eos/lockfile.h`) is a separate lock |
| `HSI` (pinned HSI and board bindings) | Consumer of HSI; board descriptors | `boards/*.yaml` without board ID (EI34) |
| `ENV` (pinned host, tools and SDK) | Toolchain files and pins | Espressif toolchain and QEMU pinned with SHA-256 (`.github/workflows/build.yml`); Arm toolchain unpinned |
| `FW` (firmware native build) | Producer | CMake static libraries (`CMakeLists.txt`); arch ports and BSP built by workflow scripts (`build.yml`, `scripts/build_arm.sh`) |
| `OS` (Linux image, optional) | Overlapping code | `systems/src/image.c`, `systems/src/rootfs.c` (scaffold) |
| `HGG`, `CAD` (hardware generation gate, exports) | None | Not applicable; `sim/cad_pipeline_output/` holds generated board artifacts outside this path (gap) |
| `VERIFY` (declared test suites and manifests) | Producer of component tests | CTest and pytest suites; no artifact manifest |
| `REL`, `APPROVE`, `LOCK` | Producer of a component release | `release.yml`; independent approval and signer separation not in place (EI27, OD-11) |

## Update and feedback loop (diagram 07)

Nodes from `diagrams/07-update-feedback.mmd`.

| Node | eos role | eos today |
| --- | --- | --- |
| `ISSUE` (triage, issue, ADR) | Issue and ADR records | `docs/adr/`, linked-issue policy (`.github/workflows/linked-issue.yml`) |
| `TEST` (build, affected tests, evidence in allowlisted workflows) | Producer | 20 workflow files, not yet in the allowlist ([eos#598](https://github.com/embeddedos-org/eos/issues/598)) |
| `APPROVE` (approving review and release signature) | Producer repository | `release.yml` cosign keyless on tag push |
| `STAGE`, `COMP` (staging and compatibility check) | Device-side library | `services/ota/src/ota.c` (`eos_ota_write_chunk`, digest, authenticator, rollback floor); no compatibility or maintenance-mode check |
| `TRIAL`, `COMMIT`, `REC` (trial boot, confirm, recovery) | Payload side with eBoot | `eos_ota_mark_slot_valid`, `eos_ota_rollback`; no trial-health check; boot-time decisions are eBoot's |

## Qualification lanes (diagram 08)

Nodes from `diagrams/08-qualification-lanes.mmd`.

| Lane | eos role | eos today |
| --- | --- | --- |
| `E0` (G0: inventory, contracts, ownership, EI15, EI16) | Truthful inventory and claims | This set; claims gaps [eos#653](https://github.com/embeddedos-org/eos/issues/653) and the LTS and production statements in [README.md](README.md#gaps) |
| `E1` (G1 to G2: real device, boot, storage, control) | Primary | Not met: no selected target (OD-6), no boot-parameter reader, RAM-only storage, no controller |
| `E2` (G3 to G4: identity, link, lifecycle) | Device link and update | Not met: MQTT publish missing (eos#268), no EC10 envelope |
| `G5` (AI profile only) | Consumer of EC11 | Not applicable unless the AI profile is selected |
| `X` (native, epu, eFPGA research) | Accelerator driver interface (EI13) | Research sketch only |

## Place in the end-to-end flow

| Stage | eos role (from `end-to-end-flow.md`) | eos today |
| --- | --- | --- |
| 3 Hardware design and validation | "Do not create separate HAL or driver repositories; extend `eos/hal` and `eos/drivers`" | HAL and drivers live in `hal/` and `drivers/`; generated board artifacts committed in `sim/cad_pipeline_output/` without a validation bundle |
| 4 Native build (EP4) | Kernel research, portable adapters, BSP, HAL, drivers; eos `ci.yml` cross builds for the selected target (job TBD); EB:B12, EI05 at G1 | `ci.yml` job `build-arm` (Cortex-M4); `backends/src/zephyr_backend.c` is a separate path from ebuild's adapter (EB:B05) |
| 5 Verification (EP5) | eos `ci.yml`: payload-side boot-handoff conformance test against the eBoot commit eos CI pins (proposed) | No conformance test; eBoot pinned only in `eos-simulation.yml` |
| 6 Composition | eos pinned in a stack lock (EC08) | No composer pin |
| 7 Release (EP6) | Each producing repository releases its component through one tag-triggered `release.yml` with a tag-equals-version check, dry run, checksums, SBOM and provenance | Two tag paths, no tag-equals-version check, recent tag runs failed ([eos#652](https://github.com/embeddedos-org/eos/issues/652)) |
| 8 Factory and provisioning | Not an eos stage | `sim/qemu_esp32/secure_burn.sh` provisions ESP32 eFuses (gap in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#gaps)) |
| 9 Deploy | Device runtime; `eos-deviced` home in `eos/services`; EI08, EB:B12, EI19 | No `eos-deviced`; one recorded ESP32 board run |
| 10 Operate | Controller, HAL, drivers, `eos-deviced`; EC10, EC17, EC18; devices speak MQTT 3.1.1 today | MQTT 3.1.1 codec with connect and disconnect only |
| 11 Update and recovery | Payload side of the handoff (EC15); EI05 | Reader declared, not implemented; OTA slot logic in `services/ota/` |
| 12 Feedback and change | ADR records in `docs/adr` (ADR-012 to ADR-019); EI17 | `docs/adr/`; this document set |

## Current state

Device start is driven by the application through library calls; the kernel schedules tasks on a tick from the architecture port. The host CLI parses `eos.yaml`, orders packages and calls build-system adapters. CI runs host tests, Windows tests, an Arm cross build and QEMU Cortex-M3 and ESP32 tests on push and pull request; scheduled workflows add sanitizers, Valgrind, product and cross builds. The arch ports and BSP files are compiled by workflow command lines and shell scripts rather than by a CMake target; `scripts/build_qemu.sh` changes into a fixed developer home directory, so it runs only on that machine. The four fuzz targets are built by no workflow (`tests/fuzz/CMakeLists.txt`, `EOS_ENABLE_FUZZING` default OFF). The AArch64 harness used by `eos-simulation.yml` prints fixed initialisation and handoff status lines without calling eos initialisation functions (`sim/qemu_arm64/eos_entry.c`, [eos#650](https://github.com/embeddedos-org/eos/issues/650)), so its output is not evidence about eos or eBoot behaviour.

## Target state (v10.2.1)

- All CI lanes inside the seven allowlisted files, behind the `.github` reusable workflow guard and the approval gate; required jobs without `continue-on-error` (EI18).
- `ci.yml`: cross build for the selected target (EB:B12) and an EC15 payload-side conformance test against the pinned eBoot commit with shared good and bad vectors (EI05).
- `release.yml`: the single tag-triggered release path, with tag-equals-version, dry run, publishing only from a green run, checksums, SBOM, provenance and an EC07 manifest; signing on tag push only, by a signer separate from the CI identity (end-to-end flow stage 7, ADR-205, EI27, OD-11).
- Native-kernel and portable-target runs produce separate evidence records (EB:B12).
- `eos-deviced` readiness and negative tests in `ci.yml` once the unit exists (end-to-end flow stage 9, EI19, `baseline/diagrams/04-daemon-readiness.mmd` node `D`).
- Negative tests for forbidden flows F28 to F34 in `ci.yml` once the receiver exists ([SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md)).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| 20 workflow files against a 7-name allowlist; no workflow guard or approval gate in `ci.yml` | `.github/workflows/` listing; `.github/workflows/ci.yml` | [eos#598](https://github.com/embeddedos-org/eos/issues/598); EI18 |
| No EC15 payload-side conformance test in `ci.yml` | `.github/workflows/ci.yml` (no such job); `kernel/include/eos/boot_params.h` | EI05 ([eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262)) |
| Two tag-triggered release paths and no tag-equals-version check; tags up to v3.0.1 against project version 0.5.0; recent tag runs failed | `.github/workflows/ci.yml` (job `release`), `.github/workflows/release.yml` ("Extract version" step), `CMakeLists.txt`; GitHub run metadata | [eos#652](https://github.com/embeddedos-org/eos/issues/652) (EI27) |
| The AArch64 simulation harness prints fixed "OK" lines without calling eos code | `sim/qemu_arm64/eos_entry.c`; `.github/workflows/eos-simulation.yml` | [eos#650](https://github.com/embeddedos-org/eos/issues/650) |
| CLI help lists a ThreadX provider, but no ThreadX backend exists | `cmd/eos/main.c` (`print_firmware_help`); `backends/src/` listing | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| No selected physical target and no cross-build job for one | `.github/workflows/ci.yml` builds Cortex-M4 generically | EB:B12 ([eos#616](https://github.com/embeddedos-org/eos/issues/616)) |
| The ESP32 board suite and provisioning scripts are programming paths outside the allowlisted workflows and outside the EI21 programming-owner decision | `sim/qemu_esp32/board_suite.sh`, `sim/qemu_esp32/secure_burn.sh` | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) (see [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#gaps)) |
