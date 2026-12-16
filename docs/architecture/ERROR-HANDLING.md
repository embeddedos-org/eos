# eos: error handling

- Status: Proposed
- Last verified against: master at 72237db
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Error model and codes

eos has no single error contract. Each part defines its own codes:

| Code set | Values | Where | Used by |
| --- | --- | --- | --- |
| `EosResult` | `EOS_OK` (0) and 13 positive enumerators: `NOMEM`, `IO`, `PARSE`, `NOT_FOUND`, `INVALID`, `CYCLE`, `BUILD`, `FETCH`, `CHECKSUM`, `TOOLCHAIN`, `SYSTEM`, `COMMAND`, `OVERFLOW`; `eos_error_str()`; `EOS_CHECK` and `EOS_CHECK_NULL` early-return macros | `core/include/eos/error.h` | Host build tool (`core/`, `backends/`, `systems/`, `cmd/eos/`, `pkg/`) |
| Kernel codes | `EOS_KERN_OK` 0, `ERR` -1, `TIMEOUT` -2, `FULL` -3, `EMPTY` -4, `INVALID` -5, `NO_MEMORY` -6 | `kernel/include/eos/kernel.h` | Kernel tasks, sync, queues, timers |
| Power codes | `EOS_POWER_OK` 0, `EINVAL` -1, `ENOTSUP` -2 | `power/include/eos/power.h` | Power management |
| MQTT decode status | `EOS_MQTT_OK` 0, `INCOMPLETE` 1, `MALFORMED` -1; encoders return a byte count or -1 | `net/src/mqtt_codec.h` | MQTT codec |
| AI bridge status | `EOS_AI_OK` 0 and positive `ERR_INIT`, `ERR_CONFIG`, `ERR_RUNTIME`, `ERR_CONNECT`, `ERR_NOT_READY` | `layers/ai/include/eos_ai.h` | `layers/ai` |
| POSIX errno shim | `EPERM` 1, `ENOENT` 2, `ESRCH` 3, `EINTR` 4, `EBADF` 9, `EAGAIN` 11 and others, one set for every POSIX header | `services/posix/include/eos/posix_errno.h` | POSIX compatibility layer |
| VxWorks status | `STATUS` with `OK` 0 and `ERROR` -1 | `services/vxworks/include/eos/vxworks_int.h` | VxWorks compatibility layer |
| HAL and most services | `int` 0 on success, -1 on failure; several HAL calls return `void` or `bool` | `hal/include/eos/hal.h`, `hal/src/hal_extended_stubs.c`, `services/*/include/eos/*.h` | HAL, net, services |
| State enums that carry failure | `EOS_DRV_STATE_ERROR` (`drivers/include/eos/drivers.h`), `EOS_SVC_FAILED` (`services/init/include/eos/service.h`), `EOS_OTA_STATE_ERROR` (`services/ota/include/eos/ota.h`), `EAPP_STATE_ERROR` (`services/pkg/eos_pkg.h`) | As listed | Lifecycle reporting |
| Crash causes | `EOS_CRASH_HARDFAULT`, `MEMFAULT`, `BUSFAULT`, `USAGEFAULT`, `ASSERT`, `WATCHDOG`, `STACK_OVF`, `UNKNOWN` | `debug/include/eos/coredump.h` | Core dump |
| Process exit codes | CLI returns non-zero on failure; `test_net` exits 2 when `EOS_TEST_NET_DESTINATION` is rejected (`README.md`, "Test") | `cmd/eos/main.c`, `tests/test_net.c` | CLI and tests |

The sign convention differs between sets (positive errors in `EosResult` and the AI bridge, negative in the kernel, power and VxWorks codes), and a positive value is a non-error in the MQTT decoder. Register CP04 (unified error codes) and contract EC17 ask for one namespaced set.

## Timeouts and retries

| Mechanism | Behaviour | Path |
| --- | --- | --- |
| Kernel waits | Every blocking call takes `timeout_ms`; `EOS_WAIT_FOREVER` is `0xFFFFFFFFU` and `EOS_NO_WAIT` is 0; expiry returns `EOS_KERN_TIMEOUT`; deadlines use 32-bit wrap arithmetic on the low tick word, valid for deadlines under 2^31 ms (`eos_tick_get` comment) | `kernel/include/eos/kernel.h`, `kernel/src/sync.c` |
| UART read | `eos_uart_read(port, data, len, timeout_ms)` | `hal/include/eos/hal.h` |
| Socket receive | `eos_net_recv(sock, buf, len, timeout_ms)` | `net/include/eos/net.h` |
| SPI and I2C | No timeout parameter | `hal/include/eos/hal.h` |
| Service restart | `EOS_SVC_RESTART_NEVER`, `ALWAYS`, `ON_FAIL`; `max_restarts`, `restart_delay_ms`, `watchdog_timeout_ms`, health callback | `services/init/include/eos/service.h` |
| Software watchdog | `eos_watchdog_init`, `start`, `kick`, `stop`, `check` | `services/os/src/os_services.c` |
| Hardware watchdog | `eos_wdt_init`, `start`, `feed`, `stop` declared; host stub returns `-1` | `hal/include/eos/hal_extended.h`, `hal/src/hal_extended_stubs.c` |
| CI test timeout | `ctest --timeout 120 --no-tests=error` in the Linux and optional-feature jobs | `.github/workflows/ci.yml` |
| QEMU runs | Bounded by the run script's timeout argument (`run.sh IMAGE 90 TEXT` in the board suite) | `sim/qemu_esp32/run.sh`, `sim/qemu_esp32/board_suite.sh` |
| Network retries | None implemented; MQTT publish and subscribe are not implemented | `net/src/net.c` |

The design forbids blind retry of a side-effecting command after reboot; state must be read and ambiguous actions reconciled (`architecture.md` §5.2, flow F10 negative acceptance "unknown after reboot, reconcile actual state"). eos has no command path today, so there is nothing that retries.

## What counts as pass, fail and not run

ADR-208 (applied here because the template requires it): a timeout or a stub is never a pass; a skipped, cached or mocked result is not a fresh pass.

| Situation | Treatment today | Path |
| --- | --- | --- |
| Hung C test | Fails after 120 seconds in `ci.yml` | `.github/workflows/ci.yml` |
| Test that hangs by design | `tests/test_net_integration.c` is left unregistered rather than reported as not run | `tests/CMakeLists.txt` |
| No tests found | `--no-tests=error` in `ci.yml` and in one `nightly.yml` step; missing in the `weekly.yml`, sanitizer `nightly.yml` and `release.yml` `ctest` steps | `.github/workflows/weekly.yml`, `.github/workflows/nightly.yml`, `.github/workflows/release.yml` |
| Job skipped or cancelled | CI gate fails on any result other than `success`, including `skipped` and `cancelled` | `.github/scripts/ci-gate-check.sh`, `tests/unit/test_ci_gate.py` |
| Static analysis findings | The `cppcheck` step in the `static-analysis` job has `continue-on-error: true`, while the CI gate requires that job | `.github/workflows/ci.yml` |
| Valgrind memcheck | The `weekly.yml` Valgrind `ctest` step ends with `\|\| true`, so its result cannot fail the job | `.github/workflows/weekly.yml` |
| Middleware test job | `test-middleware` pipes pytest into `tee` and then echoes an exit code | `.github/workflows/eos-simulation.yml` |
| Unimplemented asymmetric crypto | RSA and ECC routines refuse to run unless a build defines `EOS_ALLOW_STUB_CRYPTO`; a test checks the refusal | `services/crypto/src/rsa_ecc_sha512.c`, `tests/test_crypto_failclosed.c` |
| Unimplemented extended HAL | Returns -1 | `hal/src/hal_extended_stubs.c` |
| Linux kernel build in `eos system` | Logs "skipping in scaffold" and returns `EOS_OK` | `systems/src/image.c` (`eos_system_build_kernel`) |
| Firmware flash in the build tool | Logs "scaffold only" and returns `EOS_OK` | `systems/src/firmware.c` |
| AI bridge send and receive | Returns `EOS_AI_OK` without transmitting | `layers/ai/src/eos_ai.c` |
| AArch64 simulation harness | Prints fixed "OK" status lines | `sim/qemu_arm64/eos_entry.c` |
| Network test destination rejected | Exits 2 before any check instead of skipping | `README.md` ("Test"), `tests/test_net.c` |
| ESP32 board suite | Prints one PASS or FAIL line per test and exits 1 on any failure; a build failure is reported as FAIL | `sim/qemu_esp32/board_suite.sh` |

## Recovery and rollback

| Mechanism | Behaviour | Path |
| --- | --- | --- |
| OTA apply | Refused unless verification passed, every byte was persisted through the storage writer, the version code is not below the rollback floor and the installed authenticator accepted the image | `services/ota/src/ota.c`, `tests/test_ota.c` |
| OTA rollback floor | `eos_ota_set_rollback_floor`; enforced at apply; exposed in `eos_ota_status_t`; rollback itself is not floor-gated | `services/ota/include/eos/ota.h` |
| OTA rollback | `eos_ota_rollback` switches slot; the boot-time downgrade decision is eBoot's (`docs/architecture.md` §7.2) | `services/ota/src/ota.c` |
| Slot validity | `eos_ota_mark_slot_valid` requires a verified slot | `services/ota/include/eos/ota.h` |
| File-based update rollback | `eos_ota_update_rollback` | `services/os/include/eos/os_services.h` |
| Driver recovery | Driver lifecycle recovery covered by a unit test | `drivers/src/driver_framework.c`, `tests/test_driver_recovery.c` |
| Service restart | Restart policy per service | `services/init/include/eos/service.h` |
| Motor stop | `eos_motor_ctrl_stop`, `eos_motor_ctrl_emergency_stop`; status reports `stalled` | `services/motor/include/eos/motor_ctrl.h` |
| Fault capture | Core dump handler with cause and CRC | `debug/src/coredump.c` |

End-to-end OTA against eBoot is recorded as not validated (`docs/process/STATUS.md`, OTA row). The design's function-specific local fallback (flow F01 negative acceptance "protective fallback"; `baseline/diagrams/06-control-authority.mmd` state `PROTECTIVE`) has no implementation.

## Logging

`core/include/eos/log.h` defines levels `TRACE` to `FATAL` and `NONE`, per-module levels, outputs (stderr, UART, file, ring, syslog), colour, and a 64-entry ring (`EOS_LOG_RING_SIZE`) with count, dump and clear. `services/rtos/include/eos/rtos_security.h` declares a lightweight audit and fault log for constrained targets; `services/os/include/eos/os_services.h` declares a 256-entry audit trail with file persistence. The design asks for bounded logs, metrics and crash records and for no secrets in topics or logs (`architecture.md` §5.2, end-to-end flow stage 10; register E01).

```mermaid
flowchart TD
  CALL["API call"] --> RES{"Result"}
  RES -->|"0 or EOS_OK"| OK["Success"]
  RES -->|"EOS_KERN_TIMEOUT"| TO["Timeout: caller decides; never a pass in tests"]
  RES -->|"negative or EosResult error"| ERR["Error: propagate (EOS_CHECK) and log"]
  RES -->|"stub returning success (scaffold paths)"| STUB["Not a pass under ADR-208: gap"]
  ERR --> LOG["eos_log ring, UART, file"]
  TO --> LOG
  ERR --> REC{"Recovery available?"}
  REC -->|"service"| RST["Restart policy (services/init)"]
  REC -->|"update"| RB["OTA rollback and floor (services/ota)"]
  REC -->|"fault"| CD["Core dump (debug/)"]
  REC -->|"actuator"| ES["Motor stop or emergency stop (services/motor)"]
```

## Current state

Errors are reported through seven local code sets plus bare -1, `void` and state enums. Kernel waits are bounded by caller-supplied timeouts; SPI and I2C are not. CI turns hangs into failures and refuses skipped jobs at the gate. Several scaffold or bridge paths return success without doing the work, and some scheduled and release `ctest` steps would pass with no tests.

## Target state (v10.2.1)

- EC17 namespaced status and error codes with stable values, unknown-code handling, retryability and side-effect fields, used on every cross-component result; transport or tool exit kept distinct from the application result (`architecture.md` §5.2; register CP04).
- HAL v2 (EI23): explicit status and bounded timeout on every HAL call, with tests of timeout and error paths on host and on one board or emulator.
- Application statuses received, authorized, accepted, executing, completed, rejected, expired and outcome_unknown on device requests; a broker acknowledgement is not command completion (flow F34 negative acceptance).
- On reboot: re-establish the epoch, read actual state, expire previous handles and leases, reconcile ambiguous actions (EC18, flow F10).
- Function-specific local fallback on failure, not universal power-off; the control loop does not depend on network, model, gateway or audit disk (end-to-end flow stage 10).
- Every scaffold or unimplemented path returns an error, so a stub is never a pass (ADR-208, EI28); required CI jobs use no `continue-on-error` (EI18).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| Seven incompatible local error code sets and no EC17 mapping | `core/include/eos/error.h`, `kernel/include/eos/kernel.h`, `power/include/eos/power.h`, `net/src/mqtt_codec.h`, `layers/ai/include/eos_ai.h`, `services/posix/include/eos/posix_errno.h`, `services/vxworks/include/eos/vxworks_int.h` | EI23 (HAL); EI09 (EC17 in its contract references) |
| SPI and I2C calls have no timeout; several HAL calls return `void` or `bool` | `hal/include/eos/hal.h` | EI23 ([eos#638](https://github.com/embeddedos-org/eos/issues/638)) |
| Scaffold and bridge paths return success without doing the work, which ADR-208 does not allow to count as a pass | `systems/src/image.c`, `systems/src/firmware.c`, `layers/ai/src/eos_ai.c` | [eos#651](https://github.com/embeddedos-org/eos/issues/651) (EI28) |
| `ctest` steps in `weekly.yml`, the sanitizer step of `nightly.yml` and `release.yml` lack `--no-tests=error` | Those workflow files | [eos#326](https://github.com/embeddedos-org/eos/issues/326) |
| Two example-configuration tests skip and are counted as passes under `ctest` | `tests/test_firmware.c` | [eos#399](https://github.com/embeddedos-org/eos/issues/399) |
| A step inside the required `static-analysis` job uses `continue-on-error: true`, and the weekly Valgrind step is masked with `\|\| true` | `.github/workflows/ci.yml` (`cppcheck` step), `.github/workflows/weekly.yml` (Valgrind step) | EI18 ([.github#58](https://github.com/embeddedos-org/.github/issues/58)) |
| No application-level request statuses or reboot reconciliation, because no command path exists | `net/src/net.c`; no request receiver in eos | EI09 ([eSec#21](https://github.com/embeddedos-org/eSec/issues/21)) |
| No protective fallback state or controller authority lifecycle | No implementation of `baseline/diagrams/06-control-authority.mmd` | Register gap in [README.md](README.md#gaps) (tracked in [eos#657](https://github.com/embeddedos-org/eos/issues/657)) |
| `EOS_ENABLE_WATCHDOG` and `EOS_ENABLE_SAFETY` are set by product profiles but read by no source file, while the device profile requires a watchdog | `products/gateway.h`, `products/plc.h` and other profiles; no reader outside `products/` and docs | [eos#407](https://github.com/embeddedos-org/eos/issues/407) |
