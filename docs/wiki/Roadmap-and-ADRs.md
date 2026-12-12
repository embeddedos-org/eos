# Roadmap and ADRs

EoS records planned work in two places: architecture decision records under [`docs/adr/`](https://github.com/embeddedos-org/eos/blob/master/docs/adr) and the "planned state" section of [`docs/architecture.md`](https://github.com/embeddedos-org/eos/blob/master/docs/architecture.md). Nothing on this page exists in the code yet unless it says so.

## Architecture decision records

All eight records on `master` have status **Proposed**: written, not yet ratified. A record is never edited after it is accepted; a later record supersedes it.

| ADR | Decision proposed | What it would change |
|---|---|---|
| [012](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-012-cryptographic-provider-selection.md) | Mbed TLS through the PSA Crypto API as the crypto provider | `eos/crypto.h` stays as the API and becomes a thin shim; replaces the hand-written AES and SHA code and fills the RSA/ECC gap |
| [013](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-013-devicetree-via-libfdt.md) | `libfdt` as the flattened-devicetree parser, for EoS and eBoot | `devicetree.h` stays; its implementation becomes a shim |
| [014](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-014-tcpip-via-lwip.md) | lwIP as the TCP/IP stack for bare-metal profiles | `net.h` stays; sockets map onto lwIP. Hosts keep the POSIX mapping |
| [015](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-015-vendor-hal-adapter-policy.md) | A policy for adapting vendor HALs | How extended peripherals get real implementations |
| [016](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-016-devicetree-and-kconfig.md) | Devicetree source for boards, Kconfig for features | `boards/*.yaml` becomes a generated artifact |
| [017](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-017-third-party-and-sbom-policy.md) | Third-party dependency, vendoring and SBOM policy | Rules for importing the libraries above |
| [018](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-018-test-framework.md) | Unity (with CMock) as the C test framework; JUnit XML from `ctest` | Per-test results in CI |
| [019](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-019-ebuild-pinned-dependencies.md) | ebuild consumes EoS and eBoot as pinned dependencies | Removes the copy of this repository carried inside ebuild |

ADR-001 to ADR-011 live on the `reconcile/tier-1` branch and have not reached `master`; the numbering here starts at 012 so those numbers are not reused.

## Planned work, by theme

```mermaid
flowchart LR
  subgraph Now["Present"]
    N1["Host sockets"]
    N2["MQTT codec + connect"]
    N3["Hand-written AES / SHA<br/>Ed25519"]
    N4["RTOS firmware pipeline"]
    N5["YAML board descriptors"]
  end
  subgraph Planned
    P1["lwIP on bare metal"]
    P2["MQTT publish / subscribe / loop"]
    P3["Mbed TLS via PSA<br/>RSA / ECC"]
    P4["Linux and hybrid images"]
    P5["Devicetree + Kconfig"]
  end
  N1 --> P1
  N2 --> P2
  N3 --> P3
  N4 --> P4
  N5 --> P5
```

| Theme | Planned | Source |
|---|---|---|
| Networking | lwIP behind the existing `net.h` API. Open questions: integration mode and zero-copy buffer ownership | ADR-014 |
| MQTT | Publish, subscribe, unsubscribe and loop on top of the existing codec, written against the socket API so the same code runs on POSIX now and lwIP later | [`docs/eos-mqtt-client-design.md`](https://github.com/embeddedos-org/eos/blob/master/docs/eos-mqtt-client-design.md) |
| HTTP, CoAP | Separate adoption decisions; no design in the tree | — |
| Crypto | Mbed TLS provider; real RSA and ECC verification | ADR-012 |
| Image pipeline | Real kernel build, rootfs package installation, writing kernel and rootfs into the image, a hybrid combine step | scaffold notes in `systems/src/` |
| Configuration | One product and board selection spanning both halves of the repository | `docs/architecture.md` |
| AI bridge | A live eIPC connection behind the `eos_ai` API, which is a stub today | `layers/ai/` |
| Accelerators | Tiered accelerator HAL profiles for on-device inference (a design sketch, not yet an ADR) | [`docs/track1/accelerator-hal-profiles.md`](https://github.com/embeddedos-org/eos/blob/master/docs/track1/accelerator-hal-profiles.md) |
| Robotics | An on-device robot control and safety contract (a contract slice, not code) | [`docs/safety/robot-control-contract.md`](https://github.com/embeddedos-org/eos/blob/master/docs/safety/robot-control-contract.md) |
| Hardware | On-hardware evidence for more than one board | `STATUS.md` |

## Recently landed

From the `[Unreleased]` section of the [changelog](https://github.com/embeddedos-org/eos/blob/master/CHANGELOG.md):

- The GDB stub no longer serves an unauthenticated peer.
- `eos_pkg_stop()` kills the recorded PID rather than matching a name pattern.
- Package fetching and all eleven build backends no longer pass unchecked configuration to a shell.
- One shared `eos_gps_data_t` for both NMEA parsers.
- RTC timestamps and the EoS POSIX `timespec` are 64-bit.
- `eos_task_delete(0)` and `eos_task_suspend(0)` return `EOS_KERN_INVALID`: the idle task is permanent.
- The devicetree parser rejects blobs with more than one root node.
- MQTT codec fixes for CONNACK and QoS 0 DUP handling.

## Related design documents

| Document | Topic |
|---|---|
| [`docs/api-versioning-policy.md`](https://github.com/embeddedos-org/eos/blob/master/docs/api-versioning-policy.md) | What the version number covers and when it changes |
| [`docs/api-release-process.md`](https://github.com/embeddedos-org/eos/blob/master/docs/api-release-process.md) | Release mechanics (superseded in part by the policy above) |
| [`docs/patch-release-cadence.md`](https://github.com/embeddedos-org/eos/blob/master/docs/patch-release-cadence.md) | Patch release cadence |
| [`docs/integration-guide.md`](https://github.com/embeddedos-org/eos/blob/master/docs/integration-guide.md) | EoS, eBoot and ebuild together |
| [`docs/security-hardening-guide.md`](https://github.com/embeddedos-org/eos/blob/master/docs/security-hardening-guide.md) | Production hardening checklist |
| [`docs/compliance/`](https://github.com/embeddedos-org/eos/blob/master/docs/compliance) | Lifecycle, supply-chain and quality-model mappings, risk register, traceability matrix |
