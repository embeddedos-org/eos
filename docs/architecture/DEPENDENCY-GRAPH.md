# eos: dependency graph

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

### Build

| Dependency | Version or pin | Where it is pinned |
| --- | --- | --- |
| CMake | Minimum 3.16 | `CMakeLists.txt` (`cmake_minimum_required`) |
| C compiler | C11 (`CMAKE_C_STANDARD 11`); GCC or Clang, MSVC on Windows | `CMakeLists.txt`; CI uses `gcc-12` in `ci.yml` job `test` |
| Arm GNU toolchain | Distribution package `gcc-arm-none-eabi`, version not pinned | `.github/workflows/ci.yml` job `build-arm`; toolchain file `toolchains/arm-cortex-m4.cmake` |
| Other cross toolchains | Toolchain files only (`aarch64-linux-gnu`, `arm-linux-gnueabihf`, `riscv64-linux-gnu`, `arm-none-eabi-r5`, `arm-none-eabi-stm32f4`, `xtensa-esp32`) | `toolchains/` |
| CI runners | `ubuntu-22.04` in `ci.yml`; `ubuntu-latest` and `windows-latest` elsewhere | `.github/workflows/*.yml` |
| GitHub Actions | Third-party actions pinned by commit SHA (for example `actions/checkout@3d3c42e…` v7.0.1) | `.github/workflows/*.yml` |
| Doxygen | Optional (`find_package(Doxygen QUIET)`) | `CMakeLists.txt` |
| Threads | `find_package(Threads REQUIRED)` for tests and the compat layer on hosts | `tests/CMakeLists.txt`, `services/compat/CMakeLists.txt` |
| Python test tools | `pytest>=7,<9`, `pytest-cov>=4,<7`, `pyyaml>=6` (ranges, not exact pins) | `requirements-dev.txt`; `ci.yml` installs `pytest pytest-cov pyyaml` unpinned |
| eBoot (simulation job only) | Commit `a172a6d6e1e66877413ed546401a65ee4f4f90db` | `.github/workflows/eos-simulation.yml` (`EBOOT_COMMIT`) |
| ebuild (simulation job only) | Commit `e5d8052f3e2cfdcb1c91bab8300087aa07e02679` | `.github/workflows/eos-simulation.yml` (`EBUILD_COMMIT`) |
| EoSim (simulation sanity jobs) | Commit `7dec3460cba76083b6645eb4a867e39aa2af97df` (comment: v1.5.0 as of 2026-09-03) | `.github/workflows/eosim-sanity.yml` (`EOSIM_COMMIT`); installer `.github/actions/install-eosim/action.yml` |
| Drift watch for the eBoot and ebuild pins | Scheduled comparison with their default branches | `.github/workflows/upstream-drift.yml` |

`cmake/deps.cmake` defines a FetchContent-based helper, but no `CMakeLists.txt` includes it at this commit.

### Runtime

The runtime libraries depend only on the C library and the selected HAL backend. Hosted builds add POSIX sockets for `net/src/net_posix.c` and POSIX process and directory APIs for the host-only package manager (`CMakeLists.txt` comments on `services/pkg`). There are no vendored third-party sources: `third_party/` holds only `README.md`, and `NOTICE` lists "(none yet)". `sbom.json` lists no components.

Proposed runtime dependencies recorded in local ADRs, none imported yet:

| Dependency | Local ADR | Status |
| --- | --- | --- |
| Mbed TLS through PSA Crypto | `docs/adr/ADR-012-cryptographic-provider-selection.md` | Proposed |
| libfdt | `docs/adr/ADR-013-devicetree-via-libfdt.md` | Proposed |
| lwIP | `docs/adr/ADR-014-tcpip-via-lwip.md` | Proposed |
| Unity and CMock (test only) | `docs/adr/ADR-018-test-framework.md` | Proposed |

## Organisation repositories consumed and consuming

| Repository | Direction | Evidence |
| --- | --- | --- |
| eBoot | eos consumes (CI simulation build at a pinned commit; boot handoff EC15; shared Ed25519 vectors) | `.github/workflows/eos-simulation.yml`, `kernel/include/eos/boot_params.h`, `tests/test_ed25519_contract.c` |
| ebuild | eos consumes in the simulation job; ebuild consumes eos through a vendored copy that eos ADR-019 (Proposed) replaces with a pin | `.github/workflows/eos-simulation.yml`, `build.yaml`, `docs/adr/ADR-019-ebuild-pinned-dependencies.md` |
| EoSim | eos CI installs EoSim at a pinned commit | `.github/actions/install-eosim/action.yml`, `.github/workflows/eosim-sanity.yml`, `.github/workflows/simulation-test.yml` |
| eBoot, eAI, eNI, ebuild, eIPC, eApps, EoSim, EoStudio | Notified on each push to master as dependants | `.github/workflows/cross-repo-dispatch.yml` |
| ePhysicalAI-PCB-Hardware-Designs | Target producer of EC04 board facts; not consumed by eos today | `boards/*.yaml` carry no board ID |
| eSec | Target owner of `services/crypto` and `services/security` (eSec#5) | `architecture.md` §2 |
| eNet | Design owner of `net/` | `README.md` ("Where it fits") |
| eAI | EC11 producer; eos bridge scaffold | `layers/ai/include/eos_ai.h` |
| embeddedos-stack | Composer (EC08); no eos pin in its manifests was found during this review; its `manifests/enet-wifi.yml` (read at embeddedos-stack commit bf799e0) describes a Wi-Fi component as implemented in eos `net/` | Design: `architecture.md` §6 |

## Dependency diagram

```mermaid
flowchart LR
  subgraph EOS["eos libraries"]
    HAL["eos_hal"]
    KER["eos_kernel"] --> HAL
    DRV["eos_drivers"] --> HAL
    PWR["eos_power"] --> HAL
    NET["eos_net"] --> HAL
    SVC["services (eos_crypto, eos_ota, eos_security, ...)"] --> KER
    SYS["eos_systems"] --> BK["eos_backends"]
    CLI["eos CLI (host only)"] --> BK
    CLI --> CORE["eos_core"]
  end
  LIBC["C library"] --> HAL
  POSIX["POSIX sockets (host only)"] --> NET
  EBOOT["eBoot @ a172a6d (CI sim)"] -.-> EOS
  EBUILD["ebuild @ e5d8052 (CI sim)"] -.-> EOS
  EOSIM["EoSim @ 7dec346 (CI sanity)"] -.-> EOS
  EOS -->|"vendored copy (ADR-019 Proposed)"| EBUILDC["ebuild core/eos"]
  EOS -->|"dispatch on push"| DEPS["eBoot, eAI, eNI, ebuild, eIPC, eApps, EoSim, EoStudio"]
```

## Licence notes

- eos is MIT (`LICENSE`), with SPDX headers in source files and a REUSE file at `.reuse/dep5`.
- ADR-017 (Proposed) and `third_party/README.md` require every external source to live in `third_party/<name>/` with `UPSTREAM` (name, version, repository, revision, licence) and a verbatim `LICENSE`, and to be listed in `NOTICE`; `scripts/check_third_party.py` checks this and `.github/workflows/third-party.yml` runs it.
- The proposed providers carry their own licences (Mbed TLS Apache-2.0; libfdt BSD-2-Clause arm of its dual licence; lwIP BSD-3-Clause), recorded in the ADRs as inferred until import.

## Current state

eos builds with CMake and a C11 compiler and has no vendored or fetched runtime dependency. Toolchain packages on CI runners are not version-pinned; Python test tools are pinned by range. Cross-repository pins exist only in simulation workflows. The SBOM file lists no components, which matches the empty `third_party/`.

## Target state (v10.2.1)

- Component release (EC07) with manifest, SBOM and provenance from one green tag-triggered `release.yml`; the composer pins eos by commit and digest in a stack lock (EC08, ADR-203).
- eos is consumed by ebuild as a pinned dependency rather than a copy (eos ADR-019, EB:B01) once eos ADR-017 settles the mechanism.
- The eBoot commit that eos CI pins is also the reference for the EC15 payload-side conformance test (EI05, end-to-end flow stage 5).
- Board descriptors are derived from ePhysicalAI-PCB-Hardware-Designs and carry its board ID (EC04, `architecture.md` §4.3).
- Builds pinned by default: exact toolchain and SDK identities for each supported target (EB:B12: "select exact supported target and SDK").

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| Cross toolchains and Python test tools are not pinned to exact versions; EB:B12 asks for an exact target and SDK | `.github/workflows/ci.yml` (`apt-get install gcc-arm-none-eabi`), `requirements-dev.txt` | EB:B12 ([eos#616](https://github.com/embeddedos-org/eos/issues/616)) |
| The eBoot pin lives in a simulation workflow outside the allowlist, and no EC15 conformance test uses it | `.github/workflows/eos-simulation.yml` (`EBOOT_COMMIT`) | EI05 ([eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262)) |
| ebuild still carries a vendored copy; eos ADR-017 and ADR-019 are Proposed | `docs/adr/ADR-019-ebuild-pinned-dependencies.md` | EB:B01 |
| No composer pin of eos found in embeddedos-stack manifests | Design `architecture.md` §6; this review's search of the composer manifests | EI08 ([embeddedos-stack#68](https://github.com/embeddedos-org/embeddedos-stack/issues/68)) |
| A consumer manifest describes Wi-Fi station and AP management as implemented in eos `net/`, but `net/` has no Wi-Fi code, `README.md` states Wi-Fi on ESP32 is not implemented, and the `net.h` file comment says the API works over Wi-Fi, Ethernet, BLE or cellular | embeddedos-stack `manifests/enet-wifi.yml` (commit bf799e0); `net/` listing; `README.md` ("Status"); `net/include/eos/net.h` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| `cmake/deps.cmake` is unused; its role relative to ADR-017's `third_party/` rule is undocumented | `cmake/deps.cmake`; no `include()` of it in any `CMakeLists.txt` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
