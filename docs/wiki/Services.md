# Services

Runtime services live under `services/`, one directory and one static library each. Networking (`net/`) and debugging (`debug/`) sit beside them and are covered here too.

> [!NOTE]
> Services are feature-gated. A service compiles to an empty object unless the selected [product profile](Product-Profiles) sets its `EOS_ENABLE_*` flag.

## At a glance

| Service | Header | What it provides | State |
|---|---|---|---|
| `crypto` | `eos/crypto.h` | SHA-256, SHA-512, CRC-32/64, AES, Ed25519 | Experimental; RSA and ECC are stubs |
| `security` | `eos/security.h` | Keystore, ACL, secure-boot image verification, firmware signing | Experimental |
| `ota` | `eos/ota.h` | A/B slot firmware update with authentication and anti-rollback | Experimental |
| `filesystem` | `eos/filesystem.h` | Files, directories, format, stat | Experimental |
| `counter` | `eos/counter.h` | A 64-bit total that survives a power cut, in two flash sectors | Experimental; no board has run it |
| `pkg` | `services/pkg/eos_pkg.h` | Host-side `.eapp` package manager with signed envelopes | Experimental |
| `sensor` | `eos/sensor.h` | Uniform register / read / calibrate interface | Experimental |
| `motor` | `eos/motor_ctrl.h` | PID loops, trajectory planning, encoder feedback | Experimental |
| `gps` | `eos/gps_nmea.h` | NMEA GPRMC parsing | Experimental |
| `ui` | `eos/ui.h` | LVGL bridge to HAL display and touch; gesture recogniser | Experimental |
| `init` | `eos/service.h` | Service manager and daemon lifecycle | Experimental |
| `os` | `eos/os_services.h` | Watchdog management, file-based updater and other OS services | Experimental |
| `compat` | `eos/os_adapter.h` | Pluggable OS adapter between POSIX and EoS | Experimental |
| `posix` | `eos/posix_*.h` | POSIX I/O, IPC, signals, sync, threads, time | Experimental |
| `vxworks` | `eos/vxworks_*.h` | VxWorks-style tasks, semaphores, message queues, watchdogs | Experimental |
| `linux`, `linux_ipc` | `eos/linux_security.h`, `eos/linux_ipc.h` | Linux security surface and SysV IPC | Experimental |
| `rtos` | `eos/rtos_security.h` | MPU-based task isolation and other RTOS security features | Experimental |
| `datacenter` | `eos/datacenter.h` | Virtualisation, IPMI/BMC, RAID, thermal management interfaces | Experimental |

"Experimental" means the code builds and its host unit tests pass. It does not mean validated on hardware. See [Project Status](Project-Status).

## Crypto

| Primitive | Functions | Evidence |
|---|---|---|
| SHA-256 | `eos_sha256_init/update/final`, `eos_sha256_data`, `eos_sha256_file`, `eos_sha256_hex` | NIST vectors, fuzz target |
| SHA-512 | `eos_sha512_init/update/final`, `eos_sha512_hex` | `test_crypto_sha512` |
| AES | `eos_aes_init`, `eos_aes_encrypt_block`, `eos_aes_decrypt_block`, `eos_aes_cbc_encrypt`, `eos_aes_cbc_decrypt` | NIST vectors, fuzz target |
| CRC | `eos_crc32`, `eos_crc32_file_ex`, `eos_crc64` | `test_crc` |
| Ed25519 | `services/crypto/src/ed25519_*.c` (ref10 formulation) | RFC 8032 known-answer tests, canonical-S and low-order-point tests |
| RSA, ECC | `eos_rsa_sign_sha256`, `eos_rsa_verify_sha256`, `eos_ecc_sign`, `eos_ecc_verify` | **Stubs** — see below |

```c
#include <eos/crypto.h>

uint8_t digest[EOS_SHA256_DIGEST_SIZE];
char    hex[EOS_SHA256_HEX_SIZE];

eos_sha256_data(buf, len, digest);
eos_sha256_hex(digest, hex);
```

> [!CAUTION]
> - The AES and SHA code is hand-written and **has not been independently audited**. [ADR-012](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-012-cryptographic-provider-selection.md) proposes replacing it with Mbed TLS through the PSA Crypto API.
> - **No RSA or ECC signature verification exists.** Those routines refuse to run unless a build defines `EOS_ALLOW_STUB_CRYPTO`, and `test_crypto_failclosed` asserts the refusal. Never define that macro in a shipped image.

## Security

`eos_keystore_*` (init, add, save, load), `eos_acl_*` (init, add rule, check), `eos_secureboot_verify_image`, `eos_firmware_sign` and `eos_firmware_verify_sig`. The secure-boot path is only as strong as the crypto behind it. `eos_acl_add_rule()` refuses over-long subjects, resources and permissions instead of truncating them.

## OTA updates

```mermaid
flowchart LR
  C["check_update"] --> B["begin"] --> W["write_chunk …"] --> F["finish"]
  F --> V["verify<br/>SHA-256 integrity"]
  V -->|ok| A["apply<br/>authenticator + rollback floor"]
  V -->|mismatch| X["abort"]
  A -->|ok| S["switch slot, reboot"]
  A -->|refused| X
  S -.->|boot fails| RB["rollback"]
```

Integrity and authenticity are separate steps:

- `eos_ota_verify()` compares the download against the SHA-256 the update source declared. That catches a corrupted transfer and nothing more, because the digest travels with the update.
- `eos_ota_apply()` calls the authenticator registered with `eos_ota_set_authenticator()`. That is where a signature check against a provisioned public key belongs. **With no authenticator installed, `apply()` refuses.**

Other guarantees enforced in code: bytes must be persisted through a storage writer (`eos_ota_set_storage_writer`) before `apply()` accepts them; an anti-rollback floor (`eos_ota_set_rollback_floor`) rejects older versions; and `eos_ota_mark_slot_valid()` requires a verified slot. `eos_ota_rollback()` is deliberately not floor-gated, since it is the recovery path.

The OTA path has **not** been validated end-to-end against eBoot.

## Filesystem

`eos_fs_init`, `eos_fs_format`, `eos_fs_stat`; file calls `open`, `close`, `read`, `write`, `seek`, `tell`, `truncate`, `sync`; directory calls `mkdir`, `opendir`, `readdir`, `closedir`; plus `remove`, `rename` and `exists`. `test_filesystem` passes. There is no power-loss or wear-levelling evidence, which are the properties that matter most on flash.

## Counter

`eos_counter_format`, `eos_counter_open`, `eos_counter_get`, `eos_counter_store`. For a total that must not be lost: volume through a meter, energy, hours run. Each store appends a 32-byte record with a sequence number and a CRC; when one sector is full the other is erased and takes over. A device that has lost its total gets an error from `open`, not 0.

`test_counter` cuts the power of a simulated flash at every byte programmed or erased and checks that the counter opens at the last stored value or the one being stored. After a store that returned an error, a restart can also find that value. `format` is the exception: if it is interrupted, run it again. Flash that reports an error when a half-written record is read (ECC) is not supported. It has not run on a board: `eos_flash_*()` is a stub that fails on every target the build supports today. On the STM32F4 it needs the driver of #383, because `hal_extended.c` on master erases sector 7 for every address from `0x08080000` up.

## Networking

Header: [`net/include/eos/net.h`](https://github.com/embeddedos-org/eos/blob/master/net/include/eos/net.h). Library: `eos_net`.

| Surface | Host build (POSIX) | Bare-metal cross build |
|---|---|---|
| Sockets: `eos_net_socket`, `connect`, `bind`, `listen`, `accept`, `send`, `recv`, `sendto`, `recvfrom`, `close` | Works, mapped to POSIX sockets | Returns `-1` |
| DNS: `eos_net_resolve` | Works | Returns `-1` |
| MQTT connect / disconnect | Works (MQTT 3.1.1 codec over the socket layer) | Returns `-1` |
| MQTT publish / subscribe / unsubscribe / loop | Returns `-1` | Returns `-1` |
| HTTP: `eos_http_get`, `eos_http_post` | Returns `-1` | Returns `-1` |
| mDNS | Returns `-1` | Returns `-1` |

There is no IP stack for bare-metal targets. lwIP is the recorded decision ([ADR-014](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-014-tcpip-via-lwip.md)); DHCP, CoAP and WebSocket do not exist. The MQTT client design is in [`docs/eos-mqtt-client-design.md`](https://github.com/embeddedos-org/eos/blob/master/docs/eos-mqtt-client-design.md).

## Package manager (`.eapp`)

The v2 package envelope signs capabilities, binary and resources, and its trust anchor fails closed. The loader has no confinement mechanism (no seccomp, namespaces or uid separation), so `eos_pkg_run()` refuses any package that declares a capability: today only capability-free packages run. Payloads over 64 MiB are refused before allocation and before signature verification.

## Compatibility layers

`compat`, `posix`, `linux`, `linux_ipc`, `vxworks` and `rtos` together let code written against POSIX, SysV, VxWorks or generic-RTOS APIs run over the native `eos_*` calls. Timeout semantics are not uniform with the kernel's, so read each header.

## Debugging

`debug/` builds `eos_debug`: a GDB remote stub and a core-dump facility.

> [!CAUTION]
> The GDB stub is compiled out by default (`EOS_ENABLE_GDB_STUB=0`; only test builds turn it on). It must never be enabled in a shipped image. Where enabled, memory access is limited to explicitly registered ranges, and the default is to deny everything.

Hardening guidance for production builds is in [`docs/security-hardening-guide.md`](https://github.com/embeddedos-org/eos/blob/master/docs/security-hardening-guide.md).
