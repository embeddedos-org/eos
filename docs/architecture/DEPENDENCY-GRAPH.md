# eos: dependency graph

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

### Build

| Dependency | Version or pin | Where it is pinned |
| --- | --- | --- |
| CMake | Minimum 3.16 (3.15 in `layers/ai/CMakeLists.txt`) | `CMakeLists.txt` (`cmake_minimum_required`) |
| C compiler | C11 (`CMAKE_C_STANDARD 11`); GCC or Clang, MSVC on Windows; `-Wall -Wextra` or `/W3` | `CMakeLists.txt`; CI uses `gcc-12` in `ci.yml` job `test` |
| Arm GNU toolchain | Distribution package `gcc-arm-none-eabi`, version not pinned | `.github/workflows/ci.yml` and `build.yml` jobs `build-arm`; toolchain files `toolchains/arm-cortex-m4.cmake`, `toolchains/arm-none-eabi-stm32f4.cmake` |
| Espressif Xtensa toolchain | `esp-14.2.0_20241119`, SHA-256 checked | `.github/workflows/build.yml` job `test-qemu-esp32` (`XTENSA_URL`, `XTENSA_SHA256`, per ESP-IDF v5.4.2 `tools/tools.json`) |
| Espressif QEMU | `esp-develop-9.0.0-20240606`, SHA-256 checked | `.github/workflows/build.yml` (`QEMU_URL`, `QEMU_SHA256`) |
| esptool | `5.6.0` | `.github/workflows/build.yml` (`pip install esptool==5.6.0`) |
| QEMU for Arm | Distribution package `qemu-system-arm`, not pinned | `.github/workflows/build.yml` job `test-qemu`, `eos-simulation.yml` |
| Other cross toolchains | Toolchain files only (`aarch64-linux-gnu`, `arm-linux-gnueabihf`, `riscv64-linux-gnu`, `arm-none-eabi-r5`, `xtensa-esp32`) | `toolchains/` |
| CI runners | `ubuntu-22.04` in `ci.yml`, `build.yml`, `eos-simulation.yml`; `ubuntu-latest`, `windows-latest` and `macos-*` elsewhere | `.github/workflows/*.yml` |
| GitHub Actions | All third-party actions pinned by commit SHA: `actions/checkout` v7.0.1 (56 uses), `actions/upload-artifact` v7.0.1, `actions/setup-python` v7.0.0, `actions/download-artifact` v8.0.1, `softprops/action-gh-release` v3.0.3, `anchore/sbom-action` v0.24.3, `sigstore/cosign-installer` v3.10.1, `ossf/scorecard-action` v2.4.4, `github/codeql-action` v4.38.0, `actions/github-script` v9.0.0, Pages actions | `.github/workflows/*.yml` |
| Reusable organisation workflow | `embeddedos-org/.github/.github/workflows/linked-issue-policy.yml` at commit `9c70a2440f2cfca5551523fc0a18d7e77bf31ab3` | `.github/workflows/linked-issue.yml` |
| Container base | `ubuntu:22.04` (tag, not digest) | `Dockerfile` |
| Doxygen | Optional (`find_package(Doxygen QUIET)`) | `CMakeLists.txt` |
| Threads | `find_package(Threads REQUIRED)` for tests and the compat layer on hosts | `tests/CMakeLists.txt`, `services/compat/CMakeLists.txt` |
| SDL2 | Distribution package `libsdl2-dev` for desktop jobs | `.github/workflows/release.yml`, `codeql.yml` |
| LVGL | Optional; `services/ui` links an `lvgl` target only if one exists | `services/ui/CMakeLists.txt` (`EOS_BUILD_UI` default OFF) |
| Python test tools | `pytest>=7,<9`, `pytest-cov>=4,<7`, `pyyaml>=6` (ranges, not exact pins) | `requirements-dev.txt`; `ci.yml` and `python-tests.yml` install `pytest pytest-cov pyyaml` unpinned |
| Promo tools | `manim==0.18.1`; `edge-tts` and `mutagen` unpinned | `.github/workflows/video-build.yml` |
| eBoot (simulation job only) | Commit `a172a6d6e1e66877413ed546401a65ee4f4f90db` | `.github/workflows/eos-simulation.yml` (`EBOOT_COMMIT`) |
| ebuild (simulation job only) | Commit `e5d8052f3e2cfdcb1c91bab8300087aa07e02679` | `.github/workflows/eos-simulation.yml` (`EBUILD_COMMIT`) |
| EoSim (simulation sanity jobs) | Commit `7dec3460cba76083b6645eb4a867e39aa2af97df` (comment: v1.5.0 as of 2026-09-03) | `.github/workflows/eosim-sanity.yml` (`EOSIM_COMMIT`); installer `.github/actions/install-eosim/action.yml` |
| Other organisation repositories (middleware test job) | `master` branch of eAI, eNI, eosllm, eDB, eBrowser, eIPC, eOffice, EoStudio, EoSim, eApps, unpinned | `.github/workflows/eos-simulation.yml` job `test-middleware` |
| Drift watch for the eBoot and ebuild pins | Scheduled comparison with their default branches | `.github/workflows/upstream-drift.yml` |

`cmake/deps.cmake` defines a FetchContent-based helper and `cmake/ebuild_layers.cmake` would pull ebuild's EAI, ENI, EIPC and eOSuite layers into eos; no `CMakeLists.txt` includes either at this commit.

### Runtime

The runtime libraries depend only on the C library and the selected HAL backend. Hosted builds add POSIX sockets for `net/src/net_posix.c` and POSIX process and directory APIs for the host-only package manager (`CMakeLists.txt` comments on `services/pkg`). `third_party/` holds only `README.md`, `NOTICE` lists "(none yet)" and `sbom.json` lists no components.

### Vendored and upstream-derived code

| Component | Location | Provenance record |
| --- | --- | --- |
| Ed25519 field, group and scalar arithmetic, precomputed tables, fixed-width integer header | `services/crypto/src/ed25519_fe.c`, `ed25519_ge.c`, `ed25519_sc.c`, `fe.h`, `ge.h`, `sc.h`, `precomp_data.h`, `fixedint.h` | None: `services/crypto/src/ed25519_sign.c` states the "ref10 formulation", and the files carry the project's MIT header; no upstream, revision or original licence is recorded in `NOTICE`, `third_party/` or `.reuse/dep5` (not verified against an upstream by this set) |
| Generated board artifacts | `sim/cad_pipeline_output/` | Generated by ebuild `cad_pipeline.py` ("DO NOT EDIT" header in `sim/cad_pipeline_output/eos_generated.dts`); no generator commit or input digest recorded |

Proposed runtime dependencies recorded in local ADRs, none imported yet:

| Dependency | Local ADR | Status |
| --- | --- | --- |
| Mbed TLS through PSA Crypto | `docs/adr/ADR-012-cryptographic-provider-selection.md` | Proposed |
| libfdt | `docs/adr/ADR-013-devicetree-via-libfdt.md` | Proposed |
| lwIP | `docs/adr/ADR-014-tcpip-via-lwip.md` | Proposed |
| Unity and CMock (test only) | `docs/adr/ADR-018-test-framework.md` | Proposed |
| kconfiglib (build only) | `docs/adr/ADR-016-devicetree-and-kconfig.md` | Proposed |

## Organisation repositories consumed and consuming

| Repository | Direction | Evidence |
| --- | --- | --- |
| eBoot | eos consumes (CI simulation build at a pinned commit; boot handoff EC15; shared Ed25519 vectors) | `.github/workflows/eos-simulation.yml`, `kernel/include/eos/boot_params.h`, `tests/test_ed25519_contract.c` |
| ebuild | eos consumes in the simulation job; ebuild consumes eos through a vendored copy that eos ADR-019 (Proposed) replaces with a pin; ebuild reads `schemas/*.yaml` and `sim/*/sim.yaml` | `.github/workflows/eos-simulation.yml`, `build.yaml`, `docs/adr/ADR-019-ebuild-pinned-dependencies.md`, `schemas/README.md`, `sim/qemu_cortex_m3/sim.yaml` |
| EoSim | eos CI installs EoSim at a pinned commit | `.github/actions/install-eosim/action.yml`, `.github/workflows/eosim-sanity.yml`, `.github/workflows/simulation-test.yml` |
| eBoot, eAI, eNI, ebuild, eIPC, eApps, EoSim, EoStudio | Notified on each push to master as dependants | `.github/workflows/cross-repo-dispatch.yml` |
| eAI, eNI, eosllm (eLLM), eDB, eBrowser, eIPC, eOffice, EoStudio, EoSim, eApps | eos CI runs their pytest suites at `master` | `.github/workflows/eos-simulation.yml` job `test-middleware` |
| `.github` | Reusable linked-issue policy at a pinned commit | `.github/workflows/linked-issue.yml` |
| ePhysicalAI-PCB-Hardware-Designs | Target producer of EC04 board facts; not consumed by eos today | `boards/*.yaml` carry no board ID |
| eSec | Target owner of `services/crypto` and `services/security` (eSec#5) | `architecture.md` §2 |
| eNet | Design owner of `net/` | `README.md` ("Where it fits") |
| eAI | EC11 producer; eos bridge scaffold | `layers/ai/include/eos_ai.h` |
| eIPC | Optional link of `eos_ai` to `eipc_sdk_c` | `layers/ai/CMakeLists.txt` |
| embeddedos-stack | Composer (EC08); no eos pin in its manifests was found during this review; its `manifests/enet-wifi.yml` (read at embeddedos-stack commit bf799e0) describes a Wi-Fi component as implemented in eos `net/` ([eos#654](https://github.com/embeddedos-org/eos/issues/654)) | Design: `architecture.md` §6 |

## Dependency diagram

```mermaid
flowchart LR
  subgraph EOS["eos libraries"]
    HAL["eos_hal"]
    KER["eos_kernel"] --> HAL
    DRV["eos_drivers"] --> HAL
    PWR["eos_power"] --> HAL
    NET["eos_net"] --> HAL
    OSS["eos_os_services"] --> CRY["eos_crypto"]
    SVC["services (eos_ota, eos_security, ...)"] --> KER
    LSEC["eos_linux_security"] --> CORE["eos_core"]
    SYS["eos_systems"] --> BK["eos_backends"]
    CLI["eos CLI (host only)"] --> BK
    CLI --> CORE
  end
  LIBC["C library"] --> HAL
  POSIX["POSIX sockets (host only)"] --> NET
  LVGL["lvgl target (optional)"] -.-> UI["eos_ui"]
  EBOOT["eBoot @ a172a6d (CI sim)"] -.-> EOS
  EBUILD["ebuild @ e5d8052 (CI sim)"] -.-> EOS
  EOSIM["EoSim @ 7dec346 (CI sanity)"] -.-> EOS
  ESPT["Espressif toolchain esp-14.2.0 and QEMU esp-develop-9.0.0 (SHA-256 checked)"] -.-> EOS
  EOS -->|"vendored copy (ADR-019 Proposed)"| EBUILDC["ebuild core/eos"]
  EOS -->|"schemas/*.yaml, sim.yaml"| EBUILDR["ebuild analyzer and ebuild sim"]
  EOS -->|"dispatch on push"| DEPS["eBoot, eAI, eNI, ebuild, eIPC, eApps, EoSim, EoStudio"]
```

## Licence notes

- eos is MIT (`LICENSE`), with SPDX headers in source files and a REUSE file at `.reuse/dep5`.
- ADR-017 (Proposed) and `third_party/README.md` require every external source to live in `third_party/<name>/` with `UPSTREAM` (name, version, repository, revision, licence) and a verbatim `LICENSE`, and to be listed in `NOTICE`; `scripts/check_third_party.py` checks this and `.github/workflows/third-party.yml` runs it. The check covers only `third_party/`, so upstream-derived code elsewhere (the Ed25519 files above) is outside it.
- The proposed providers carry their own licences (Mbed TLS Apache-2.0; libfdt BSD-2-Clause arm of its dual licence; lwIP BSD-3-Clause), recorded in the ADRs as inferred until import.
- Build-time tools run as separate processes (QEMU, esptool, Doxygen, manim) are outside the runtime licence allow-list by ADR-017 decision 4.

## Current state

eos builds with CMake and a C11 compiler and has no imported runtime dependency. The Espressif toolchain, Espressif QEMU, esptool, the eBoot, ebuild and EoSim commits and all third-party actions are pinned; distribution toolchains, the container base and Python test tools are not pinned to exact versions. The SBOM file lists no components, which matches the empty `third_party/` but not the upstream-derived Ed25519 code.

## Target state (v10.2.1)

- Component release (EC07) with manifest, SBOM and provenance from one green tag-triggered `release.yml`; the composer pins eos by commit and digest in a stack lock (EC08, ADR-203, EI27).
- eos is consumed by ebuild as a pinned dependency rather than a copy (eos ADR-019, EB:B01) once eos ADR-017 settles the mechanism.
- The eBoot commit that eos CI pins is also the reference for the EC15 payload-side conformance test (EI05, end-to-end flow stage 5).
- Board descriptors are derived from ePhysicalAI-PCB-Hardware-Designs and carry its board ID (EC04, `architecture.md` §4.3, EI34).
- Builds pinned by default: exact toolchain and SDK identities for each supported target (EB:B12: "select exact supported target and SDK"; diagram `diagrams/05-build-dag.mmd` node `ENV`).
- Every upstream-derived source recorded with its upstream, revision and licence (eos ADR-017; register V1023 secure supply-chain evidence).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| Arm cross toolchains, Arm QEMU, the container base and Python test tools are not pinned to exact versions; EB:B12 asks for an exact target and SDK | `.github/workflows/ci.yml` (`apt-get install gcc-arm-none-eabi`), `Dockerfile` (`FROM ubuntu:22.04`), `requirements-dev.txt` | EB:B12 ([eos#616](https://github.com/embeddedos-org/eos/issues/616)) |
| The eBoot pin lives in a simulation workflow outside the allowlist, and no EC15 conformance test uses it | `.github/workflows/eos-simulation.yml` (`EBOOT_COMMIT`) | EI05 ([eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262)) |
| ebuild still carries a vendored copy; eos ADR-017 and ADR-019 are Proposed | `docs/adr/ADR-019-ebuild-pinned-dependencies.md` | EB:B01 |
| No composer pin of eos found in embeddedos-stack manifests | Design `architecture.md` §6; this review's search of the composer manifests | EI08 ([embeddedos-stack#68](https://github.com/embeddedos-org/embeddedos-stack/issues/68)) |
| A consumer manifest describes Wi-Fi station and AP management as implemented in eos `net/`, but `net/` has no Wi-Fi code | embeddedos-stack `manifests/enet-wifi.yml` (commit bf799e0); `net/` listing; `README.md` ("Status") | [eos#654](https://github.com/embeddedos-org/eos/issues/654) |
| `cmake/deps.cmake` is unused; its role relative to ADR-017's `third_party/` rule is undocumented | `cmake/deps.cmake`; no `include()` of it in any `CMakeLists.txt` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| Upstream-derived Ed25519 sources sit outside `third_party/` with no upstream, revision or original licence recorded, so `NOTICE`, `sbom.json` and the ADR-017 check do not cover them | `services/crypto/src/ed25519_sign.c` ("ref10 formulation"), `services/crypto/src/fixedint.h`, `services/crypto/src/precomp_data.h`; `NOTICE` ("(none yet)") | tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| eos CI runs other repositories' test suites at their unpinned `master` and names its summary job "Full-stack integration summary" | `.github/workflows/eos-simulation.yml` (jobs `test-middleware`, `integration-summary`) | [eos#598](https://github.com/embeddedos-org/eos/issues/598) (workflow consolidation); EI18 |
