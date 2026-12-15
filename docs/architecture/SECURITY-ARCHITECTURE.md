# eos: security architecture

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file describes assets, trust boundaries, controls that exist and controls the organisation design requires. Open security findings are tracked through private security advisories (backlog item EI15); this document does not describe them. Vulnerabilities are reported as `SECURITY.md` describes, not in public issues.

## Assets

| Asset | Where it lives in eos | Why it matters |
| --- | --- | --- |
| Device control outputs (actuators, motors) | `services/motor/`, HAL backends in `hal/src/` | Physical effect; local control authority (ADR-207) |
| Sensor and observation data | `services/sensor/`, `drivers/`, `hal/include/eos/hal_extended.h` | Input to control decisions |
| Firmware image and OTA slots | `services/ota/` | Integrity of what runs on the device |
| Rollback floor and slot validity | `services/ota/include/eos/ota.h` | Prevents reinstalling a lower version |
| Verification keys (OTA authenticator key, package trust anchor) | Supplied by the platform through `eos_ota_set_authenticator` and `eos_pkg_set_trust_anchor` (`services/pkg/eos_pkg_anchor.c`) | Root of image and package acceptance |
| Keystore and access-control lists | `services/security/` | Key material and permissions |
| Boot parameters from the boot loader | `kernel/include/eos/boot_params.h` | Memory layout and boot flags handed across the boot boundary |
| Source, release artifacts, SBOM and signatures | Repository; `.github/workflows/release.yml` | Supply chain |
| CI credentials and tokens | GitHub repository settings used by workflows | Ability to publish or dispatch |

## Trust boundaries and zones (ADR-207)

ADR-207 keeps seven trust zones Z0 to Z6 and local control authority. eos code maps to them as follows.

| Zone | eos part today | Target (v10.2.1) |
| --- | --- | --- |
| Z0 device-local controller and ingress | Runtime libraries linked into the device image (`kernel/`, `hal/`, `drivers/`, `services/`) | eos device runtime with a deterministic controller, independent protection and a receiver that validates every request |
| Z1 trust and audit | Crypto and security code hosted for eSec (`services/crypto/`, `services/security/`) | `eos-trustd` and `eos-auditd` owned by eSec, built on the eos ADR-012 provider (EI19); no implementation today |
| Z2 restricted local services | Service manager (`services/init/`) | `eos-deviced` owned by eos (EI19) |
| Z3 inference, agents, connectors | AI bridge scaffold (`layers/ai/`) | Proposals only; no direct path to HAL or actuators |
| Z4 maintenance and updater | OTA library (`services/ota/`) | `eos-updated` owned by eFirmware and eBoot integration |
| Z5 engineering, CI and lab | Host build tool (`cmd/eos/`, `core/`, `backends/`), CI workflows | Signing outside agent and untrusted CI identity (ADR-205) |
| Z6 site, fleet and cloud | Not present | Deferred |

```mermaid
flowchart LR
  subgraph Z5["Z5 engineering and CI"]
    SRC["Source and CI workflows"]
    REL["release.yml on tag: checksums, SBOM, cosign"]
  end
  subgraph BOOT["Boot boundary (EC15)"]
    EB["eBoot (authenticates and hands off)"]
  end
  subgraph Z0["Z0 device image (eos runtime)"]
    BP["Boot parameters"]
    KER["Kernel and HAL"]
    OTA["OTA: authenticator, rollback floor"]
    PKG["Package trust anchor"]
  end
  subgraph Z1["Z1 trust (target: eSec units)"]
    TRUST["eos-trustd, eos-auditd: not implemented"]
  end
  NETX["Network (untrusted)"] -->|"MQTT 3.1.1 codec"| KER
  SRC --> REL
  REL -->|"signed artifacts (target)"| OTA
  EB -->|"handoff record"| BP
  BP --> KER
  TRUST -.->|"policy decisions (target)"| Z0
```

## Identities, keys and signing (ADR-205)

- **Release signing.** `.github/workflows/release.yml` signs release archives with cosign keyless signing on tag push, alongside SHA-256 checksums and CycloneDX and SPDX SBOMs. Pull-request runs do not reach this job (it runs only on `push` of `v*` tags).
- **Image acceptance.** `eos_ota_apply` requires that `eos_ota_verify` passed and that the authenticator installed with `eos_ota_set_authenticator` accepted the image; the public key belongs to the platform, not to eos (`services/ota/include/eos/ota.h`).
- **Package acceptance.** The `.eapp` trust anchor comes from the platform (`eos_pkg_set_trust_anchor`) or from a build-time setting, never from the repository; with neither, verification refuses (`services/pkg/eos_pkg_anchor.c`).
- **Signature primitive.** Ed25519 in `services/crypto/`, checked against RFC 8032 known-answer tests and against vectors shared byte-for-byte with eBoot (`tests/test_ed25519_rfc8032_kat.c`, `tests/test_ed25519_contract.c`, `tests/vectors/ed25519_contract_vectors.h`).
- **Provider direction.** eos ADR-012 (Proposed) selects Mbed TLS through the PSA Crypto API.
- **Separation of authorities (ADR-205).** Drafting and evidence need no authorization; signing, manufacturing and field execution are separate authorities. eos holds no signing key in the repository for device images.

## Supply-chain controls

| Control | Path |
| --- | --- |
| Third-party GitHub Actions pinned by full commit SHA | `.github/workflows/*.yml` |
| Third-party source only under `third_party/` with `UPSTREAM` and verbatim `LICENSE`, listed in `NOTICE`, checked in CI | `third_party/README.md`, `scripts/check_third_party.py`, `.github/workflows/third-party.yml`, `docs/adr/ADR-017-third-party-and-sbom-policy.md` (Proposed) |
| SBOM | `sbom.json` from `scripts/generate_sbom.py`; release-time SBOMs in `.github/workflows/release.yml` |
| Code scanning | `.github/workflows/codeql.yml` with `.github/codeql/codeql-config.yml` |
| OpenSSF Scorecard | `.github/workflows/scorecard.yml` |
| Cross-repository pins with drift watch | `.github/workflows/eos-simulation.yml`, `.github/workflows/upstream-drift.yml`, `.github/actions/install-eosim/action.yml` |
| Review rule | `CODEOWNERS` default rule; `.github/workflows/linked-issue.yml` |
| Licence metadata | SPDX headers; `.reuse/dep5`; `LICENSE` |
| Fuzz targets | `tests/fuzz/` (AES, devicetree, OTA header, SHA-256) |

## Controls present today (with paths)

| Control | Path |
| --- | --- |
| OTA apply gated on verification and an installed authenticator; bytes must have been persisted | `services/ota/src/ota.c`, `tests/test_ota.c` |
| OTA rollback floor enforced at apply; slot marked valid only after verification | `services/ota/include/eos/ota.h` |
| Package trust anchor refuses verification when no anchor is installed | `services/pkg/eos_pkg_anchor.c`, `tests/test_pkg_trust_anchor.c` |
| Asymmetric routines without an implementation refuse to run outside test builds | `services/crypto/src/rsa_ecc_sha512.c`, `tests/test_crypto_failclosed.c` |
| MPU-based task isolation API and static access-control policy for constrained targets | `services/rtos/include/eos/rtos_security.h` |
| Keystore and ACL API | `services/security/include/eos/security.h` |
| GDB stub compiled out by default (`EOS_ENABLE_GDB_STUB` defaults to 0) | `include/eos/eos_config.h`, `CMakeLists.txt` |
| Host tool runs external programs in argv form, without a shell | `cmd/eos/exec_argv.h`, `cmd/eos/exec_argv.c`, `tests/test_exec_argv.c` |
| CI gate refuses skipped or cancelled jobs | `.github/scripts/ci-gate-check.sh` |

## Controls the design requires

These are design requirements stated generically, with their sources.

- Every request that reaches a device is checked by a receiver for authorization, mode, fresh epoch or lease, expiry and bounds before the controller acts; results are bound to requests (ADR-207, `architecture.md` §5.2 and §5.3).
- No LLM, MCP tool, agent, workflow, cloud service or MQTT topic has a direct path to HAL or actuators (ADR-207, end-to-end flow stage 10).
- No arbitrary MMIO from userspace agents; kernel or RTOS drivers by default (EI23).
- Distinct identities for Z1, Z2, Z3 and Z4 on the gateway; `eos-trustd` and `eos-auditd` built on the eos ADR-012 provider gate every eSec approval path (EI19).
- One boot-handoff authority with magic, version, length, integrity check, placement and lifetime, and shared good and bad vectors (EC15, EI05).
- Signed artifacts produced only in `release.yml` on tag push, with an independent reviewer and a separate signer; no signing in pull-request runs (ADR-205, end-to-end flow stage 7).
- Model bundles verified by digest and signature on load before any inference result is used (EC11, EI09).
- No secrets in MQTT topics or logs (`architecture.md` §5.2).
- Enforcement uses real MPU, MMU or IOMMU, ACLs, credentials and resource controls; names and containers alone are not isolation evidence (`architecture.md` §5.3).
- A component with open private security findings cannot enter a profile until they are fixed or owner-accepted (EI15).

## Current state

eos has image, package and signature-acceptance controls in its OTA, package and crypto code, a release workflow that signs and produces SBOMs on tag runs, SHA-pinned actions, a third-party import policy check, code scanning and Scorecard. The trust units of Z1 and the device request receiver that ADR-207 requires do not exist in eos or elsewhere yet. No release run has completed recently (see [EXECUTION-FLOW.md](EXECUTION-FLOW.md)), so no signed eos artifact is cited here.

## Target state (v10.2.1)

- Ratify ADR-207 in `docs/adr/` with eos-specific consequences: device runtime as Z0, `eos-deviced` as Z2, OTA code serving the Z4 updater, crypto and security code serving Z1 until it moves to eSec.
- Reference ADR-205 in `docs/adr/`: eos release signing and device-image acceptance stay separate authorities.
- Implement the controls listed above in the components that own them, and pass the EI15 admission check before eos enters the EnviroSense profile (EI08).

## Gaps that are not security findings

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No ADR-207 ratification record and no ADR-205 reference record | `docs/adr/` listing | EI17; [eos#632](https://github.com/embeddedos-org/eos/issues/632) |
| Compliance and standards-alignment documents and statements cite no evidence (for example "ISO/IEC 25000 SQuaRE Compliance", "Aligned with ISO 9001:2015", the "Standards" list in `SECURITY.md`) | `docs/compliance/ISO_25000_SQuaRE.md`, `docs/compliance/ISO_20243_OTTPS.md`, `docs/compliance/ISO_15288_lifecycle.md`, `docs/qms/quality_management_system.md`, `SECURITY.md` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| The release verification guide lists GPG signatures and per-file `.sha256` assets that `release.yml` does not produce (it produces `SHA256SUMS.txt`, SBOMs and cosign bundles) | `docs/release/artifact-verification.md`, `.github/workflows/release.yml` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| `SECURITY.md` "Supported Versions" names 0.1.x while the project version is 0.5.0 | `SECURITY.md`, `CMakeLists.txt` | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| `CODEOWNERS` has only a default rule; the split ownership of `services/crypto/` and `services/security/` (eos security maintainers for implementation, eSec for policy) is not expressed | `CODEOWNERS`; adoption map eSec row | [eos#657](https://github.com/embeddedos-org/eos/issues/657) |
| Z1 trust units (`eos-trustd`, `eos-auditd`) have no implementation | `architecture.md` §5.3; no such code in eos | EI19 ([eos#629](https://github.com/embeddedos-org/eos/issues/629)) |
