# eos: execution flow

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Kind | Path |
| --- | --- | --- |
| Application `main` linking eos libraries | Library calls: `eos_hal_init`, `eos_kernel_init`, `eos_task_create`, `eos_kernel_start` | `hal/include/eos/hal.h`, `kernel/include/eos/kernel.h`; example: `sim/qemu_cortex_m3/scheduler_test.c` |
| Cortex-M reset and context switch | Boot | `boards/startup_stm32f407.S`, `kernel/src/arch/arm_cm/port.c`, `kernel/src/arch/arm_cm/context_switch.S`, `kernel/src/arch/arm_cm/systick.c` |
| ESP32 (Xtensa LX6) vectors | Boot | `kernel/src/arch/xtensa_lx6/vectors.S`, `kernel/src/arch/xtensa_lx6/port.c`, `sim/qemu_esp32/` |
| AArch64 QEMU harness | Boot (simulation only) | `sim/qemu_arm64/start.S` branches to `eos_kernel_entry` in `sim/qemu_arm64/eos_entry.c` |
| Boot parameters from eBoot | Boot (declared) | `kernel/include/eos/boot_params.h` (`eos_boot_params_read`, no definition in the tree) |
| `eos` CLI | Host command | `cmd/eos/main.c`: `build`, `system`, `firmware`, `hybrid`, `add`, `clean`, `info`, `help` |
| Service manager | Service start (in-image) | `services/init/include/eos/service.h` |
| Package tool | Host command source with a `main`; no CMake target builds it at this commit | `services/pkg/eos_pkg_cli.c`; library `eos_eapp` in `services/pkg/CMakeLists.txt` |
| C tests | `ctest` | `tests/CMakeLists.txt` (75 `add_test` entries) |
| Python suites | `pytest` | `run_all_tests.py`, `tests/unit/`, `tests/functional/`, `tests/performance/`, `tests/simulation/` |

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
    C->>S: schedule (cache key)
    S->>BE: configure, build, install
    BE-->>S: EosResult
  end
  C-->>U: exit status
```

`eos system` and `eos hybrid` continue into `systems/src/image.c` and `systems/src/rootfs.c`, whose Linux kernel and image steps are scaffolds (see [ERROR-HANDLING.md](ERROR-HANDLING.md)).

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
  DD->>RX: typed request (EC10)
  RX->>RX: check authorization, epoch, expiry, bounds
  RX->>C: accepted request
  C-->>DD: correlated result (EC17 status)
```

## Build, test and release flow through the allowlisted workflows

The organisation allows seven workflow file names: `ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml` and `docs.yml`, enforced by a reusable workflow guard and an approval gate from the `.github` repository. At 72237db eos has 20 workflow files, and `ci.yml` does not call the guard or the approval gate.

| eos workflow today | Purpose | Allowlisted home (target) |
| --- | --- | --- |
| `ci.yml` | Linux tests (C and Python), Windows tests, default configuration, optional features, Arm cross build, static analysis, tag release job, CI gate (`.github/scripts/ci-gate-check.sh`) | `ci.yml` |
| `build.yml` | Host tests, Arm build, QEMU scheduler and context tests, build gate | `ci.yml` |
| `python-tests.yml` | pytest with JUnit XML | `ci.yml` |
| `eos-simulation.yml` | AArch64 simulation with eBoot and ebuild at pinned commits | `ci.yml` or `scheduled.yml` |
| `eosim-sanity.yml`, `simulation-test.yml` | EoSim install and simulation sanity | `scheduled.yml` |
| `nightly.yml`, `weekly.yml`, `upstream-drift.yml` | Scheduled regression, sanitizers, Valgrind, pin drift | `scheduled.yml` |
| `third-party.yml` | `scripts/check_third_party.py` | `ci.yml` |
| `codeql.yml`, `scorecard.yml` | Code scanning and OpenSSF Scorecard | unchanged |
| `release.yml` | Tag-triggered multi-platform builds, checksums, SBOMs, cosign signing | `release.yml` |
| `book-build.yml`, `deploy-pages.yml`, `video-build.yml` | Book, product page and promo video | `docs.yml` |
| `linked-issue.yml`, `auto-assign.yml` | Pull-request policy | `pr-policy.yml` |
| `cross-repo-dispatch.yml`, `sync-release-branch.yml` | Dependant notification, release branch sync | to be decided |

```mermaid
flowchart LR
  PR["Pull request"] --> CI["ci.yml: test, windows-test, default-config, optional-features, build-arm, static-analysis"]
  CI --> GATE["CI Gate (ci-gate-check.sh)"]
  PR --> BLD["build.yml: QEMU scheduler tests"]
  PR --> SIM["eos-simulation.yml (eBoot pinned)"]
  TAG["Tag v*"] --> REL["release.yml: builds, SHA256SUMS, SBOM, cosign"]
  TAG --> CIREL["ci.yml job release (second tag path)"]
  CRON["Schedule"] --> NIGHT["nightly.yml, weekly.yml, upstream-drift.yml, eosim-sanity.yml"]
```

Release history from GitHub metadata, read on 2026-12-15: the last five `release.yml` runs (tags v1.3.1 to v1.6.0) concluded with failure, the latest release (v1.6.0) carries a single video asset, and tags range from v0.1.0 to v3.0.1 while the project version in `CMakeLists.txt` and `build.yaml` is 0.5.0.

## Place in the end-to-end flow

| Stage | eos role (from `end-to-end-flow.md`) | eos today |
| --- | --- | --- |
| 3 Hardware design and validation | "Do not create separate HAL or driver repositories; extend `eos/hal` and `eos/drivers`" | HAL and drivers live in `hal/` and `drivers/` |
| 4 Native build (EP4) | Kernel research, portable adapters, BSP, HAL, drivers; eos `ci.yml` cross builds for the selected target (job TBD); EB:B12, EI05 at G1 | `ci.yml` job `build-arm` (Cortex-M4); `backends/src/zephyr_backend.c` is a separate path from ebuild's adapter (EB:B05) |
| 5 Verification (EP5) | eos `ci.yml`: payload-side boot-handoff conformance test against the eBoot commit eos CI pins (proposed) | No conformance test; eBoot pinned only in `eos-simulation.yml` |
| 7 Release (EP6) | Each producing repository releases its component through one tag-triggered `release.yml` with a tag-equals-version check, dry run, checksums, SBOM and provenance | Two tag paths, no tag-equals-version check, recent tag runs failed |
| 9 Deploy | Device runtime; `eos-deviced` home in `eos/services`; EI08, EB:B12, EI19 | No `eos-deviced`; one recorded ESP32 board run |
| 10 Operate | Controller, HAL, drivers, `eos-deviced`; EC10, EC17, EC18; devices speak MQTT 3.1.1 today | MQTT 3.1.1 codec with connect and disconnect only |
| 11 Update and recovery | Payload side of the handoff (EC15); EI05 | Reader declared, not implemented; OTA slot logic in `services/ota/` |
| 12 Feedback and change | ADR records in `docs/adr` (ADR-012 to ADR-019); EI17 | `docs/adr/`; this document set |

## Current state

Device start is driven by the application through library calls; the kernel schedules tasks on a tick from the architecture port. The host CLI parses `eos.yaml`, orders packages and calls build-system adapters. CI runs host tests, Windows tests, an Arm cross build and QEMU scheduler tests on push and pull request; scheduled workflows add sanitizers and cross builds. The AArch64 harness used by `eos-simulation.yml` prints fixed initialisation and handoff status lines without calling eos initialisation functions (`sim/qemu_arm64/eos_entry.c`), so its output is not evidence about eos or eBoot behaviour.

## Target state (v10.2.1)

- All CI lanes inside the seven allowlisted files, behind the `.github` reusable workflow guard and the approval gate; required jobs without `continue-on-error` (EI18).
- `ci.yml`: cross build for the selected target (EB:B12) and an EC15 payload-side conformance test against the pinned eBoot commit with shared good and bad vectors (EI05).
- `release.yml`: the single tag-triggered release path, with tag-equals-version, dry run, publishing only from a green run, checksums, SBOM and provenance; signing on tag push only (end-to-end flow stage 7, ADR-205).
- Native-kernel and portable-target runs produce separate evidence records (EB:B12).
- `eos-deviced` readiness and negative tests in `ci.yml` once the unit exists (end-to-end flow stage 9, EI19).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| 20 workflow files against a 7-name allowlist; no workflow guard or approval gate in `ci.yml` | `.github/workflows/` listing; `.github/workflows/ci.yml` | [eos#598](https://github.com/embeddedos-org/eos/issues/598); EI18 |
| No EC15 payload-side conformance test in `ci.yml` | `.github/workflows/ci.yml` (no such job); `kernel/include/eos/boot_params.h` | EI05 ([eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262)) |
| Two tag-triggered release paths and no tag-equals-version check; tags up to v3.0.1 against project version 0.5.0; recent tag runs failed | `.github/workflows/ci.yml` (job `release`, `tags: ["v*"]`), `.github/workflows/release.yml` ("Extract version" step), `CMakeLists.txt`; GitHub run metadata | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| The AArch64 simulation harness prints fixed "OK" lines for HAL, scheduler, network, driver, IPC, filesystem and the eBoot handoff without calling eos code, and releases v1.5.0 to v1.6.0 are titled "Full-Stack Simulation" | `sim/qemu_arm64/eos_entry.c` (`eos_kernel_entry`; `eos_hal_init` and `eos_kernel_init` declared, never called); `.github/workflows/eos-simulation.yml` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| CLI help lists a ThreadX provider, but no ThreadX backend exists | `cmd/eos/main.c` (`print_firmware_help`); `backends/src/` listing | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| No selected physical target and no cross-build job for one | `.github/workflows/ci.yml` builds Cortex-M4 generically | EB:B12 ([eos#616](https://github.com/embeddedos-org/eos/issues/616)) |
