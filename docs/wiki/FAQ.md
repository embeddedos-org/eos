# FAQ

## About the project

### What is EoS?

An embedded OS framework in C11: an RTOS kernel, a HAL, drivers, networking, power management and runtime services, plus a host-side build tool. See [Home](Home) and [Architecture](Architecture).

### Can I use it in a product?

Not yet. The repository is **Experimental**: APIs may change, only one board has recorded on-hardware runs, and there is no bare-metal network stack. [Project Status](Project-Status) has the details.

### Which boards are supported?

One board has been observed running EoS: an ESP-WROOM-32 DevKit. The kernel also runs in QEMU on Cortex-M3, Cortex-M33 and ESP32. The 86 files in `boards/` are descriptors, not ports. See [Boards and Toolchains](Boards-and-Toolchains).

### Is it a real-time OS? What are the latency numbers?

The kernel is a priority-based preemptive scheduler with priority-inheriting mutexes. No latency, throughput, boot-time or power figure is published, and no real-time guarantee is claimed, because no reproducible benchmark exists yet.

### How big is it?

The full library set for Cortex-M4 measures 15.8 KB flash and 26.0 KB RAM with `arm-none-eabi-size -t`. That is the only published size figure.

### What is the difference between `eos` and `ebuild`?

`eos` is the C command-line tool in this repository. `ebuild` is a separate Python tool in its own repository that can build EoS and generate configuration. See [Build Tool and CLI](Build-Tool-and-CLI).

### What license?

MIT.

### Which branch and commit does this wiki describe?

`master` at [`1213bb8`](https://github.com/embeddedos-org/eos/commit/1213bb81f068c2a46e21097787ed7bf8fe8e3403) (11 Dec 2026).

### Is the wiki authoritative?

No. The [source tree](https://github.com/embeddedos-org/eos) is. Some older guides inside `docs/` also predate the current status record; where they disagree with [`docs/process/STATUS.md`](https://github.com/embeddedos-org/eos/blob/master/docs/process/STATUS.md), the status file wins.

## Building and running

### How do I build and test?

```bash
cmake -B build/host -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure
```

[Getting Started](Getting-Started) has the full walkthrough.

### Do I need hardware?

No. The libraries, the CLI and the tests build on a host, and the kernel runs under QEMU.

### Does it build on Windows?

Yes. CI builds and tests with MSVC, and the HAL has a Win32 backend.

### How do I run my own tasks without a board?

Build your source with a QEMU target: `sim/qemu_cortex_m3/build.sh out.elf my_app.c`. See [Simulation](Simulation).

### Does EoS have Wi-Fi, Bluetooth, TCP/IP, TLS?

Not on bare-metal targets. Host builds have POSIX sockets, DNS and MQTT connect/disconnect. See [Services](Services#networking) and [Roadmap and ADRs](Roadmap-and-ADRs).

## Troubleshooting

### `ctest` says "No tests were found"

Tests are off by default. Configure with `-DEOS_BUILD_TESTS=ON`.

### Undefined reference to `eos_port_init_stack`, `eos_port_yield`, `eos_port_enter_critical`

You linked `eos_kernel` into a host executable. The kernel needs an architecture port, and none exists for hosts. Link only `eos_hal` for a host program, or build for a QEMU target. See [Kernel](Kernel#where-it-runs).

### Undefined reference to a service function such as `eos_ota_init`

The service compiled to an empty object because its `EOS_ENABLE_*` flag is `0`. Select a [product profile](Product-Profiles) that enables it, for example `-DEOS_PRODUCT=gateway`, and link the service library (`eos_ota`).

### Unknown type such as `eos_spinlock_t` or `eos_ota_source_t`

Same cause: the declaring header is gated by a feature flag the current profile leaves off.

### A HAL call returns `-1`

- For extended peripherals (ADC, PWM, CAN and others), the root build links stubs that return `-1` unless a backend implements the call. See [HAL and Drivers](HAL-and-Drivers#extended-peripherals-hal_extendedh).
- For core calls, check that `eos_hal_init()` returned `0`.

### `eos_net_connect()` always fails on my target

Expected in a cross build: there is no IP stack for bare-metal targets yet.

### `eos_rsa_verify_sha256()` or `eos_ecc_verify()` fails

Expected: they are fail-closed stubs. Use Ed25519, or wait for the Mbed TLS provider proposed in ADR-012. Do not define `EOS_ALLOW_STUB_CRYPTO`.

### `eos_ota_apply()` refuses the update

Check, in order: an authenticator is registered (`eos_ota_set_authenticator`); a storage writer persisted the bytes; the version is at or above the rollback floor; `eos_ota_verify()` passed.

### `test_net` fails under WSL

Some WSL setups redirect `127.0.0.1`. Set `EOS_TEST_NET_DESTINATION` to a verified local IPv4 address. See [Testing and CI](Testing-and-CI#the-network-test-and-wsl).

### `arm-none-eabi-gcc: command not found`

```bash
sudo apt install gcc-arm-none-eabi        # Ubuntu / Debian
brew install --cask gcc-arm-embedded      # macOS
```

### The cross build compiled the Linux HAL backend

`EOS_PLATFORM` defaults to `linux`. Pass `-DEOS_PLATFORM=rtos`.

### The `eos` binary is missing from my cross build

The CLI is host-only and is skipped when cross-compiling.

### `eos firmware` says "No RTOS firmware targets defined in config"

Add a `system.rtos` section to `eos.yaml`. See [Build Tool and CLI](Build-Tool-and-CLI#the-project-file).

### An example does not build

Only some examples build natively on a host. [Examples](Examples) lists each one and the reason.

## Contributing and support

### How do I contribute?

Read [Development](Development), then open a pull request against `master`.

### How do I report a security issue?

Privately, by email. See [Security](Security).

### Where do I ask a question?

Open a [GitHub issue](https://github.com/embeddedos-org/eos/issues) with the `question` label.
