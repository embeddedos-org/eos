# Testing and CI

## Test suites

| Suite | Location | Runner | Count |
|---|---|---|---|
| C unit and integration tests | `tests/test_*.c` | `ctest` | 74 registered tests |
| Build-hygiene checks | `tests/check_*.cmake` | `ctest` (included in the 74) | include guards, standalone headers, version banners |
| Fuzz targets | `tests/fuzz/` | libFuzzer (Clang, `-DEOS_ENABLE_FUZZING=ON`) | AES, SHA-256, devicetree, OTA header |
| Python suites | `tests/unit`, `functional`, `performance`, `simulation` | `pytest` via `run_all_tests.py` | — |
| Target tests | `sim/qemu_*` | QEMU, in CI | see [Simulation](Simulation) |

## Running the C tests

```bash
cmake -B build/host -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure
```

Useful variations:

```bash
ctest --test-dir build/host -R crypto            # only tests matching a pattern
ctest --test-dir build/host -R test_kernel -V    # one test, verbose
cmake --preset dynamic-analysis                  # ASan + UBSan build
cmake --preset coverage                          # coverage build
```

Without `-DEOS_BUILD_TESTS=ON`, no tests are built and `ctest` reports none.

### What the 74 tests cover

| Area | Tests |
|---|---|
| Kernel | `test_kernel`, `test_priority_inherit`, `test_heap`, `test_multicore`, `test_mpu_validate`, `test_stress` |
| HAL and drivers | `test_hal`, `test_hal_stm32f4`, `test_esp32_adc_cal`, `test_drivers`, `test_driver_recovery`, `test_devicetree`, `test_board_configs` |
| Crypto | `test_crypto`, `test_crypto_aes`, `test_crypto_sha512`, `test_crc`, `test_ed25519_rfc8032_kat`, `test_ed25519_contract`, `test_ed25519_canonical_s`, `test_crypto_ed25519_loworder`, `test_crypto_rsa`, `test_crypto_ecc`, `test_crypto_failclosed` |
| Security and OTA | `test_security`, `test_ota`, `test_linux_security_paths`, `test_linux_security_fit` |
| Packages | `test_package`, `test_pkg_trust_anchor`, `test_pkg_anchor_usable`, `test_pkg_envelope_caps`, `test_pkg_install_paths`, `test_pkg_stop_pid`, `test_pkg_fetch` |
| Networking | `test_net`, `test_net_invalid_destination`, `test_net_nonlocal_destination`, `test_mqtt_codec` |
| Services | `test_filesystem`, `test_sensor`, `test_motor_ctrl`, `test_power`, `test_gps`, `test_gps_nmea_unified`, `test_service`, `test_os_services`, `test_os_adapter`, `test_ui_gesture`, `test_ui_touch_drv`, `test_datacenter`, `test_datacenter_vm`, `test_debug` |
| Compatibility | `test_posix_io`, `test_posix_time`, `test_posix_threads`, `test_vxworks_task` |
| Build tool | `test_config`, `test_config_size`, `test_config_headers`, `test_cache`, `test_scheduler_cache_key`, `test_log`, `test_graph`, `test_shell_cmd`, `test_exec_argv`, `test_firmware`, `test_backend_install`, `test_toolchain_path_overflow`, `test_e2e` |
| Hygiene | `eos_cli_version`, `eos_include_guards`, `eos_headers_standalone`, `eos_sim_banner_version` |

### The network test and WSL

`test_net` performs a real TCP loopback round-trip. Some WSL setups redirect or disable `127.0.0.1`. If that is confirmed for your host, set `EOS_TEST_NET_DESTINATION` to a local IPv4 address that reaches the same listener. The value must be in `127.0.0.0/8` or assigned to a local interface, so test traffic never leaves the machine; anything else makes the test exit with code 2.

## Fuzzing

Fuzz targets need Clang and are off by default.

```bash
cmake -B build/fuzz -DEOS_BUILD_TESTS=ON -DEOS_ENABLE_FUZZING=ON -DCMAKE_C_COMPILER=clang
cmake --build build/fuzz
./build/fuzz/tests/fuzz/fuzz_sha256 -max_total_time=60
```

They are built with libFuzzer, AddressSanitizer and UBSan.

## Running the Python suites

```bash
python -m venv .venv && source .venv/bin/activate
pip install -r requirements-dev.txt
python run_all_tests.py          # or: python -m pytest tests/ -v
```

## Testing standards

From [`TESTING.md`](https://github.com/embeddedos-org/eos/blob/master/TESTING.md):

- **Break the code and watch the test fail.** A test never observed failing has not been shown to test anything.
- Every fixed defect gets a regression test that would have caught it.
- Test error paths, not only the happy path.
- Tests are deterministic: no dependence on wall-clock time, network, ordering or unseeded randomness.
- Test through the public interface; mock at the boundary you own, never the code under test.
- Never delete or skip a failing test to get green.
- Target 95% coverage on new and changed code where it can be measured. Coverage is a floor, not a goal.
- Report real command output. A test that could not be run is reported as `NOT RUN`, not estimated.

## Continuous integration

Workflows live in `.github/workflows/`. The repository may only have the workflow files that `governance/workflows.json` in [embeddedos-org/.github](https://github.com/embeddedos-org/.github) allows; the `workflow-guard` job in `ci.yml` fails on any other file, so a new job goes into one of these.

On a pull request, CI/CD runs only after an approving review. Before approval only the review-stage checks run: the workflow guard and `pr-policy.yml`. The approval starts the CI/CD jobs, and later pushes to the approved pull request run them again. Push, tag, release, schedule and manual runs are not gated.

### On every push and pull request

| Workflow | Jobs |
|---|---|
| `ci.yml` | Build and test on Linux x86_64 and Windows MSVC; default configuration with no tests and no product; optional-feature matrix; Cortex-M4 cross-compile; static analysis with cppcheck and clang-tidy; CI gate. Host tests; ARM build; QEMU boot test (Cortex-M3 scheduler, Cortex-M33 FPU context); QEMU ESP32 boot test (scheduler, context integrity, SMP, secure boot and flash encryption); build gate. Python unit tests; third-party dependency policy; full-stack simulation; EoSim sanity and simulation (also nightly); dispatch to dependent repositories on pushes to `master`; workflow guard |
| `codeql.yml` | CodeQL analysis (also scheduled) |
| `pr-policy.yml` | Linked-issue policy and reviewer auto-assign (pull requests only, before and after approval) |

### Scheduled

| Workflow | When | What |
|---|---|---|
| `scheduled.yml` | 02:00 UTC daily | Nightly: native builds on three OSes, six product profiles, cross-compiles for AArch64, ARM hard-float and RISC-V 64, sanitizers |
| `scheduled.yml` | Mondays 06:00 UTC | Weekly: full build matrix, a longer product list, cross-compiles, Valgrind |
| `scheduled.yml` | 06:17 UTC daily | Upstream drift check |
| `scheduled.yml`, `ci.yml` | 04:00 UTC daily | EoSim artifact watch (`scheduled.yml`); EoSim sanity (`ci.yml`) |
| `ci.yml` | 03:00 UTC daily | Simulation against EoSim |
| `scorecard.yml` | Mondays | OSSF Scorecard |

### Release and docs

`release.yml` (on `v*` tags: release builds and the GitHub release, and the `release` branch sync), `docs.yml` (book PDF, promo video, and the product page from `docs/site/`).

Release artifacts can be checked with the steps in [`docs/release/artifact-verification.md`](https://github.com/embeddedos-org/eos/blob/master/docs/release/artifact-verification.md).

## Before you open a pull request

```bash
cmake -B build -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
cmake --build build --config Release
ctest --test-dir build --output-on-failure -C Release

cmake -B build-robot -DEOS_PRODUCT=robot && cmake --build build-robot   # at least one product
```

The rest of the checklist is on [Development](Development).
