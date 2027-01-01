# EoS — Feature Maturity

§25 of the platform architecture document requires every significant feature to carry a
maturity state with the evidence that state demands. This file records them for `eos`.

Measured on **29 Aug 2026** against this branch. Host evidence, on-hardware evidence, boards,
networking and the eSec rows were re-measured on **11 Dec 2026**; those rows say so and give
the command or file. Every row below cites a command that was run, or says plainly that it was
not.

## States and the evidence each requires (§25)

| State | Definition | Required evidence |
|---|---|---|
| Planned | Design intent; not yet available | Roadmap / issue / design spec |
| Experimental | Working prototype; API/behaviour may change | Tests + known limitations |
| Implemented | Feature exists and is usable | Code + functional tests |
| Validated | Verified on named targets/use cases | Test reports / CI / hardware matrix / benchmarks |
| Certified | Formally certified to a named standard | Certificate / audit reference |

`Unknown` appears below where evidence was not collected. It is **not** a §25 state — it
is an admission of an unmeasured claim, and should be driven to zero.

## Repository-level

| | |
|---|---|
| **Overall** | **Experimental** |
| Host evidence | 11 Dec 2026, macOS, CMake 4.3.1 / AppleClang 21.0.0: `cmake -S . -B <dir> -DEOS_BUILD_TESTS=ON && cmake --build <dir> && ctest --test-dir <dir>` — **74/74 pass**. Without `-DEOS_BUILD_TESTS=ON` (default `OFF`) no tests are built and `ctest` reports none. |
| Cross evidence | `toolchains/arm-cortex-m4.cmake` builds 23 static libraries; artifacts report `architecture: armv7e-m`. Footprint **15.8 KB flash, 26 KB RAM** (`arm-none-eabi-size -t`) |
| On-hardware evidence | One board: an ESP-WROOM-32 DevKit (ESP32-D0WD-V3), 2026-11-23. Scheduler, context, SMP and peripheral test output from that board is recorded in `sim/qemu_esp32/README.md` (section "Verified on hardware" for the scheduler and context tests; the `smp_test.c`, `periph_test.c`, `bus_test.c` and `rtc_test.c` "on the board" blocks elsewhere in that file). Re-checked 11 Dec 2026 by reading that file; the runs were not repeated. |
| Blocking Implemented | No other board has on-hardware evidence. Nothing else has been observed to boot on hardware. |

## Subsystem detail

| Subsystem | Builds as | State | Evidence / gap |
|---|---|---|---|
| Kernel (task, sync, ipc, multicore, heap) | `libeos_kernel.a` | Experimental | Builds host and Cortex-M4; `test_kernel` passes. Mutex priority inheritance is transitive and recomputed from an invariant. No preemption or latency measurement. |
| HAL — dispatch layer | `libeos_hal.a` | Experimental | `hal_common.c` dispatches to a registered backend; `test_drivers` passes. |
| HAL — host backend | (in `libeos_hal.a`) | **Planned** | `hal_linux.c` implements a Linux backend, but `eos_hal_linux_register()` is **never called and is declared in no public header**. On a host build no backend registers, `eos_hal_init()` returns `-1`, and every HAL call silently no-ops. |
| HAL — extended peripherals (ADC, PWM, I²C, SPI, …) | (in `libeos_hal.a`) | **Planned** | `hal_extended_stubs.c` is 740 of the HAL's 3,185 lines and contains 144 `(void)param;` casts. The API exists; the peripherals do not. |
| Architecture — ARM Cortex-M4 / R5 | 23 `.a` targets | Experimental | Cross-compiles clean via `arm-cortex-m4`, `arm-none-eabi-stm32f4` and `arm-none-eabi-r5`; artifacts verified `armv7e-m` / `armv7` with `objdump -f`. **Never executed** — no board, no QEMU. |
| Architecture — RISC-V, Cortex-A/AArch64 | — | **Unknown** | Toolchain files exist (`riscv64-linux-gnu.cmake`, `aarch64-linux-gnu.cmake`). Neither toolchain was installed, so neither was built. **NOT RUN.** |
| Boards | `boards/*.yaml` | **Planned** (ESP32: Experimental) | 11 Dec 2026: **86 descriptors** (`ls boards/*.yaml \| wc -l`), of which **72 are named `generic-*`** (`ls boards/generic-*.yaml \| wc -l`). A descriptor is not a port. Board code exists for two boards, `boards/esp32/` and `boards/stm32f407_discovery/`; only the ESP32 has recorded on-hardware runs (see On-hardware evidence above). |
| Drivers + devicetree | `libeos_drivers.a`, `libeos_devicetree.a` | Experimental | Build; `test_drivers` and `test_devicetree` pass. The DTB parser is bounds-checked against untrusted input and has a fuzz target. Per-driver status unassessed. |
| Networking (eNet) | `libeos_net.a` | **Planned** (bare-metal); Experimental (host sockets, MQTT connect/disconnect) | 11 Dec 2026, by reading `net/` and `CMakeLists.txt`. On a non-cross UNIX host, CMake adds `net/src/net_posix.c` (POSIX sockets, `EOS_NET_POSIX`). `net/src/mqtt_codec.c` is an MQTT 3.1.1 packet codec, and `eos_mqtt_connect()` / `eos_mqtt_disconnect()` in `net/src/net.c` use it over the socket layer. MQTT publish/subscribe/unsubscribe/loop, HTTP and mDNS still return `-1`. On a cross build the freestanding fallback in `net.c` is used and `eos_net_connect()` is `return -1`: there is no IP stack for bare-metal targets (**ADR-014** records lwIP as the decision). `test_mqtt_codec`, `test_net` (including a connect/disconnect against a loopback scripted broker), `test_net_invalid_destination` and `test_net_nonlocal_destination` pass on the host. Of the §12 list, UDP/TCP sockets and DNS resolution exist on hosts only, MQTT is partial, and DHCP, CoAP, HTTP and WebSocket do not exist. |
| Security (eSec) — keystore, ACL | `libeos_security.a` | Experimental | Builds; `test_security` passes. |
| Security (eSec) — RSA / ECC signatures | (in `libeos_crypto.a`) | **Planned** | Per **ADR-011 / ADR-012**. The RSA and ECC routines are stubs: `eos_ecc_verify()` accepted any 64-byte signature and `eos_rsa_verify_sha256()` compared only the trailing 32 bytes. They now refuse to run unless a build defines `EOS_ALLOW_STUB_CRYPTO`, and `test_crypto_failclosed` asserts that refusal. **No RSA or ECC (`eos_ecc_*`) signature verification exists.** Ed25519 is separate; see below. |
| Security (eSec) — AES, SHA-256, SHA-512, Ed25519 | (in `libeos_crypto.a`) | Experimental | 11 Dec 2026: build; `test_crypto`, `test_crypto_aes` and `test_crypto_sha512` pass, including NIST vectors. Ed25519 (`services/crypto/src/ed25519_*.c`, ref10 formulation) is covered by `test_ed25519_rfc8032_kat` (RFC 8032 vectors), `test_ed25519_contract`, `test_ed25519_canonical_s` and `test_crypto_ed25519_loworder`, all passing. There is no `test_crypto_vectors` target in `tests/CMakeLists.txt`; an earlier version of this row named one. **Not independently audited**, which §4 discourages. ADR-012 selects Mbed TLS to replace the hand-written code. |
| Power management | `libeos_power.a` | Experimental | Builds; `test_power` passes. Peripheral IDs are bounds-checked against negative values. |
| Filesystem | `libeos_filesystem.a` | Experimental | Builds; `test_filesystem` passes. No power-loss or wear-levelling evidence — the properties that matter most, and the ones unit tests cannot establish. |
| Counter (a total that survives a power cut) | `libeos_counter.a` | Experimental | Builds; `test_counter` passes: a simulated flash loses power at every byte programmed or erased, and the last stored value or the one being stored is found each time. An interrupted `format` has to be repeated; ECC flash is not supported. Not run on a board; no target in the build has a flash driver yet (`eos_flash_*()` are stubs, see #383). |
| OTA | `libeos_ota.a` | Experimental | Builds; `test_ota` passes. `eos_ota_apply()` refuses without a registered authenticator, so an image's own declared hash is no longer treated as proof of origin. **Not validated end-to-end against eBoot.** |
| Packaging | `libeos_pkg.a`, `libeos_systems.a` | Experimental | Build; `test_package` and `test_config` pass. The config parser is bounds-checked against a package count exceeding `EOS_MAX_PACKAGES` (AddressSanitizer clean on the input that previously overflowed). |
| Debug (GDB stub, core dump) | `libeos_debug.a` | Experimental | Builds; `test_debug` passes. The GDB stub is compiled out by default (`EOS_ENABLE_GDB_STUB`, 0 unless a test build or an explicit opt-in enables it) and has no authentication, so it must never be enabled in a shipped image. Where enabled, memory access is range-checked against explicitly registered ranges (default: none, deny all). `M`-packet payloads are length- and charset-validated. `eos_gdb_read_mem`/`write_mem` still cast a `uint32_t` to a pointer, so the in-range accept path is untested on 64-bit hosts. |
| POSIX compat adapter | `libeos_compat.a` | Experimental | Builds; `test_os_adapter` passes. |
| Examples (13 apps) | not in the root build | Experimental | `examples/blink-gpio` builds standalone and runs on the host. The remaining twelve are **unverified**. |

## Claims that must not be made until evidence exists

- That any board or architecture is *supported* beyond a `boards/` descriptor and a clean
  cross-compile. Only the ESP32 DevKit has been observed to boot on hardware
  (`sim/qemu_esp32/README.md`), and that is one board, not a support matrix.
- Any latency, throughput, power or boot-time figure. §25 requires a link to a reproducible
  benchmark; no benchmark methodology is published. The footprint numbers above are the one
  exception — `arm-none-eabi-size -t` is reproducible and the command is given.
- Any comparison against another OS.
- Real-time or deterministic guarantees — no scheduling latency measurement exists.
- That EoS has networking on bare-metal targets, MQTT publish/subscribe, or RSA/ECC
  signature verification. All three are `Planned`. Host sockets, MQTT connect/disconnect and
  Ed25519 are `Experimental`, not production-ready.
