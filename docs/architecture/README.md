# eos: architecture document set

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This directory is the eos architecture document set required by the EoS v10.2.1 organisation design (adoption step 2, backlog item EI17). It follows the organisation architecture template. It describes what the default branch contains at commit 72237db (current state) separately from what the organisation design asks of eos (target state). Nothing in this set is ratified; every target-state statement is a proposal.

Unqualified references to `architecture.md`, `end-to-end-flow.md`, `open-decisions.md`, the adoption map and `contracts/contract-index.csv` mean files in the organisation package (`.github/docs/ecosystem/`). `docs/architecture.md` always means the file in this repository.

## Role in the ecosystem

| Field | Value | Source |
| --- | --- | --- |
| Role | Runtime, HAL, drivers and current home of net, crypto, security, OTA and package code | Adoption map row for eos |
| Runtime layers | L3 runtime (native kernel research, scheduler, synchronization); L2 firmware and platform adaptation (BSP, storage, HAL, drivers); L5 platform services (device service, `net/` until eNet's move criteria are met); L4 trust code hosted for eSec (`services/crypto`, `services/security`) | `architecture.md` §1.2 and §2 |
| Product family | EoS Core (with eBoot and eFirmware) | `architecture.md` §1.1 |
| Variant | Full set; `architecture.md` §5.2 seeds [DATA-FLOW.md](DATA-FLOW.md) | Adoption map |
| Audited maturity | Alpha (Phase 1 audit, 2026-12-15) | Adoption map |
| Self-declared maturity | Experimental (`README.md`, `docs/process/STATUS.md`) | Repository |

## Audited maturity

Phase 1 audit (2026-12-15), as printed in the adoption map: **Alpha** on the organisation maturity scale. The repository's own statement is **Experimental** on the scale defined in `docs/process/STATUS.md`. The two use different scales; this set does not raise either, and it makes no claim of compliance, certification, production readiness or release.

## Document index

| File | Content |
| --- | --- |
| [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) | Purpose, scope, context, build targets |
| [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) | Components, public interfaces, current-location notes for code owned elsewhere in the target design |
| [DATA-FLOW.md](DATA-FLOW.md) | Data objects, communication matrix (seeded from `architecture.md` §5.2), persistence, evidence |
| [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) | Build and runtime dependencies, pins, consumers |
| [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | Entry points, boot and CLI sequences, CI and release flow, end-to-end flow stages |
| [ERROR-HANDLING.md](ERROR-HANDLING.md) | Error codes, timeouts, pass/fail/not-run rules, recovery, logging |
| [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) | Assets, trust boundaries, controls present and required |

The older single-file document `docs/architecture.md` remains in the repository. It holds a longer present-state narrative written against an earlier snapshot. Where the two disagree, this set records the disagreement as a gap rather than resolving it silently.

## Organisation ADRs to ratify or reference

eos keeps its ADRs in `docs/adr/`. The adoption issue asks for one record per organisation ADR under that directory.

| ADR | Kind for eos | Ratification status at 72237db |
| --- | --- | --- |
| ADR-207 runtime domains, trust zones and local control authority | Ratify (R) | No record in `docs/adr/`; not started |
| ADR-203 one composer, one contract index, domain-owned schemas | Reference | No record; not started |
| ADR-205 separate draft, evidence, generation, signing and field authority | Reference | No record; not started |
| ADR-206 hardware, silicon and low-level homes (extend `eos/hal` and `eos/drivers`) | Reference | No record; not started |
| ADR-209 EnviroSense first reference product | Reference | No record; not started |

ADR-208 (typed evidence) is not in the eos row of the adoption map. This set still applies its rule that a timeout or a stub is never a pass, because the template requires it in ERROR-HANDLING.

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

Contract IDs are from `contracts/contract-index.csv` in the organisation package.

| Contract | eos role | Current eos artefact (path) | Status |
| --- | --- | --- | --- |
| EC02 target capability record | Producer (one of the target owners) | `boards/*.yaml`, `schemas/board.schema.yaml` | No record schema in the index; descriptors only |
| EC04 hardware/software interface | Consumer and co-authority (software side) | `hal/include/eos/hal.h`, `hal/include/eos/hal_extended.h` | Index names these headers as the current software-side interface |
| EC07 component release | Producer | `.github/workflows/release.yml`, `sbom.json` | The last five `release.yml` tag runs failed (see [EXECUTION-FLOW.md](EXECUTION-FLOW.md)) |
| EC10 observation, request and result | Producer (device side) | `net/include/eos/net.h` (transport only) | No typed envelope in eos |
| EC11 model bundle and task | Consumer | `layers/ai/include/eos_ai.h` | API scaffold; no model admission |
| EC15 boot-handoff ABI | Consumer (payload side) | `kernel/include/eos/boot_params.h` | Layout differs from eBoot's; reader declared, not implemented |
| EC17 status and error | Producer and consumer | `core/include/eos/error.h`, `kernel/include/eos/kernel.h` | Several local code sets; no namespaced contract |
| EC18 time and counter | Producer (device side) | `kernel/include/eos/kernel.h` (`eos_tick_get`) | 32-bit tick; no epoch field |
| EC19 media buffer | Producer (media capture, drivers) | `hal/include/eos/hal_extended.h` (`eos_camera_frame_t`) | Draft contract; descriptor lacks most required fields |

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

Prerequisite named by the design but not a backlog item: MQTT publish, subscribe and event loop, [embeddedos-org/eos#268](https://github.com/embeddedos-org/eos/issues/268), before EI09.

## Repository-local ADRs

All local ADRs are in `docs/adr/` and indexed in `docs/adr/README.md`. Every one is Proposed.

| Local ADR | Title | Status |
| --- | --- | --- |
| ADR-012 | Cryptographic provider selection (Mbed TLS through PSA Crypto) | Proposed |
| ADR-013 | Flattened device tree parsing via libfdt | Proposed |
| ADR-014 | TCP/IP via lwIP | Proposed |
| ADR-015 | Vendor HAL adapter policy | Proposed |
| ADR-016 | Board and feature description via devicetree and Kconfig | Proposed |
| ADR-017 | Third-party dependency, vendoring and SBOM policy | Proposed |
| ADR-018 | Test framework and machine-readable CI results | Proposed |
| ADR-019 | ebuild consumes eos and eBoot as pinned dependencies | Proposed |

`docs/adr/README.md` states that ADR-001 to ADR-011 exist on a `reconcile/tier-1` branch. A `git ls-remote --heads origin` run on 2026-12-15 listed no branch with that name, so those records are unpublished.

## How to keep the set current

1. Any pull request that changes a public header, a CMake target, a workflow file or a contract artefact listed above updates the matching file here in the same pull request.
2. When a statement is re-checked, update "Last verified against" in that file's header to the new commit.
3. A new gap goes into the file's Gaps table with its tracking item or issue, or "untracked" until an issue is opened.
4. Organisation IDs follow the glossary in the organisation package. Local ADRs keep their local numbers.
5. Security findings are never recorded here; see [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md).

## Organisation design

- Package: <https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem>
- End-to-end flow: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md>
- Architecture: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture.md>
- Adoption map: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md>
- Template: <https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture-template.md>
- Adoption issue: [embeddedos-org/eos#632](https://github.com/embeddedos-org/eos/issues/632)
- Backlog issues: [eos#616](https://github.com/embeddedos-org/eos/issues/616), [eBoot#262](https://github.com/embeddedos-org/eBoot/issues/262), [embeddedos-stack#68](https://github.com/embeddedos-org/embeddedos-stack/issues/68), [eSec#21](https://github.com/embeddedos-org/eSec/issues/21), [epu#3](https://github.com/embeddedos-org/epu/issues/3), [ebuild#571](https://github.com/embeddedos-org/ebuild/issues/571), [eos#629](https://github.com/embeddedos-org/eos/issues/629), [eos#638](https://github.com/embeddedos-org/eos/issues/638), [eos#639](https://github.com/embeddedos-org/eos/issues/639)

## Gap tracking

The gaps in this set that no existing backlog item covered are tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657) (one checklist; P1 gaps have their own linked issues). Organisation-level gaps found in the same pass became backlog items EI27 to EI35 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No ratification record for ADR-207 and no reference records for ADR-203, ADR-205, ADR-206 and ADR-209 | `docs/adr/` holds only ADR-012 to ADR-019 and `README.md` | EI17; [eos#632](https://github.com/embeddedos-org/eos/issues/632) |
| ADR-001 to ADR-011 are unpublished, and ADR-012 refers to ADR-011 | `docs/adr/README.md` ("Note on numbering"); no `reconcile/tier-1` branch on the remote | EI17 |
| eos ADR-017 and ADR-019 are still Proposed; the adoption map asks for them to be accepted or revised | `docs/adr/ADR-017-third-party-and-sbom-policy.md`, `docs/adr/ADR-019-ebuild-pinned-dependencies.md` | EB:B01 |
| Two architecture descriptions coexist (`docs/architecture.md` and this directory) with no statement of which is authoritative | `docs/architecture.md` header ("living architecture document") | [eos#632](https://github.com/embeddedos-org/eos/issues/632) (adoption step "Add or complete `docs/architecture/`") |
