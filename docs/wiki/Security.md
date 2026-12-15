# Security

## Reporting a vulnerability

> [!IMPORTANT]
> **Do not open a public issue for a vulnerability.** Email **security@embeddedos.org**.

The policy in [`SECURITY.md`](https://github.com/embeddedos-org/eos/blob/master/SECURITY.md) commits to a response within 48 hours and CVE assignment for confirmed issues.

A useful report includes:

- A clear description and the impact you expect
- The affected commit or version
- Steps or a proof of concept that reproduces it
- The build configuration: host or target, compiler, product profile
- Any mitigation you know of

`SECURITY.md` lists `0.1.x` as the supported version, while the project version is 0.5.0. If you are unsure whether a version is covered, report anyway.

## Know the security posture before you build on EoS

EoS is experimental. These limits are part of its present design:

| Area | Present state |
|---|---|
| Crypto implementation | AES and SHA are hand-written; Ed25519 follows ref10. Tested against NIST and RFC 8032 vectors. **Not independently audited** |
| RSA and ECC signatures | **Do not exist.** The routines are stubs that refuse to run unless `EOS_ALLOW_STUB_CRYPTO` is defined. Never define it in a shipped image |
| OTA | `eos_ota_apply()` refuses without a registered authenticator. Not validated end-to-end against eBoot |
| Package loader | No confinement mechanism, so any package that declares a capability is refused |
| GDB stub | Off by default. **Must never be enabled in a shipped image** |
| Transport security | No TLS in the tree; there is no bare-metal network stack at all |
| Secure boot | The verify path is only as strong as the crypto behind it |

## Fail-closed by design

Several components are built to refuse rather than to guess:

- **OTA:** a declared hash is integrity, not authenticity. `apply()` needs an authenticator, persisted bytes and a version at or above the rollback floor. A slot that failed verification can never be marked valid.
- **Packages:** the trust anchor fails closed; capabilities are enforced by refusal; payloads over 64 MiB are rejected before allocation.
- **Stub crypto:** refuses to run; `test_crypto_failclosed` asserts it.
- **File-based updater:** `eos_ota_update_verify()` returns an error when no expected hash is supplied.
- **GDB stub:** memory access only within explicitly registered ranges; the default is none.
- **ACL:** over-long fields are refused, not truncated.

## Hardening a build

[`docs/security-hardening-guide.md`](https://github.com/embeddedos-org/eos/blob/master/docs/security-hardening-guide.md) covers thirteen topics and ends with a production checklist:

1. Disable the debug UART in production
2. Enable the MPU for memory protection
3. Stack canaries
4. ASLR on Linux targets
5. Secure boot chain verification
6. Key rotation
7. Least-privilege ACL defaults
8. Network encryption
9. Firmware signing and verification
10. Disable JTAG/SWD in production
11. Secure key storage
12. Runtime integrity checks, including the watchdog
13. Parsing untrusted binary input

Read it alongside [Project Status](Project-Status): the guide describes practices, and not every mechanism it mentions is implemented on every target.

## How the project guards itself

| Mechanism | Where |
|---|---|
| CodeQL | `codeql.yml`, on push, pull request and a schedule |
| OSSF Scorecard | `scorecard.yml`, weekly |
| Static analysis | cppcheck and clang-tidy in `ci.yml` |
| Sanitizers | ASan and UBSan nightly; Valgrind weekly; `cmake --preset dynamic-analysis` locally |
| Fuzzing | `tests/fuzz/`: AES, SHA-256, devicetree, OTA header |
| Third-party policy | `policy` job in `ci.yml`; [ADR-017](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-017-third-party-and-sbom-policy.md) |
| SBOM | `sbom.json` (CycloneDX) |
| License metadata | SPDX headers on source files; `.reuse/` |
| Release verification | Cosign, GPG, SHA-256 and SBOM checks in [`docs/release/artifact-verification.md`](https://github.com/embeddedos-org/eos/blob/master/docs/release/artifact-verification.md) |
| Pinned actions | Workflow actions are pinned by commit SHA |

## Standards the project references

[`SECURITY-STANDARDS.md`](https://github.com/embeddedos-org/eos/blob/master/SECURITY-STANDARDS.md) and [`docs/compliance/`](https://github.com/embeddedos-org/eos/blob/master/docs/compliance) map the project to ISO/IEC 20243 (supply chain), ISO/IEC/IEEE 15288 (lifecycle) and ISO/IEC 25000 (quality). These are references and mappings. EoS holds no certification.
