# Boards and Toolchains

## Read this first

> [!IMPORTANT]
> **A board descriptor is not a port.** `boards/` holds 86 YAML descriptors, 72 of them named `generic-*`. A descriptor records memory, peripheral and toolchain facts. It does not mean EoS boots on that board. Only one board has recorded on-hardware runs.

| Level of support | Targets |
|---|---|
| **Run on real hardware** | HiLetGo ESP-WROOM-32 DevKit (ESP32-D0WD-V3), 23 Nov 2026: scheduler, context, SMP and peripheral tests. See [Simulation](Simulation#esp32-qemu-and-a-real-board) |
| **Run in QEMU, in CI** | Cortex-M3 (`lm3s6965evb`), Cortex-M33 with FPU (`mps2-an505`), ESP32 |
| **Board code in the tree** | `boards/esp32/`, `boards/stm32f407_discovery/` |
| **Cross-compiles cleanly** | Cortex-M4, STM32F4, Cortex-R5 toolchains (recorded); AArch64, ARM hard-float, RISC-V 64 (nightly and weekly CI) |
| **Descriptor only** | Everything else in `boards/` |

## Board descriptors

Named boards (14): `am64x`, `esp32`, `hiletgo-esp-wroom-32`, `imx8m`, `nrf52840`, `qemu-arm64`, `raspberrypi4`, `rp2350`, `samd51`, `sifive_u`, `stm32f4`, `stm32h743`, `stm32mp1`, `tms570`.

The 72 `generic-*` descriptors span architecture families from 8051, AVR, MSP430 and PIC through Cortex-M/R/A, RISC-V, MIPS, PowerPC, SPARC, x86 and several DSPs.

A descriptor looks like this ([`boards/stm32f4.yaml`](https://github.com/embeddedos-org/eos/blob/master/boards/stm32f4.yaml), abridged):

```yaml
board:
  name: stm32f4
  mcu: STM32F407VG
  arch: arm
  core: cortex-m4
  clock_hz: 168000000
  memory:
    flash: 1048576
    ram: 196608
  peripherals:
    - {name: USART1, type: uart, bus: apb2}
    - {name: SPI1,   type: spi,  bus: apb2}
    - {name: CAN1,   type: can,  bus: apb1}
  features: [fpu, dsp, mpu, ethernet, can, usb, dma]
  toolchain: arm-none-eabi
```

`boards/` also holds linker scripts (`stm32f407vg.ld`, `lm3s6965evb.ld`, `mps2_an505.ld`) and a startup file for the STM32F407.

[ADR-016](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-016-devicetree-and-kconfig.md) proposes making devicetree source the board description format and turning `boards/*.yaml` into a generated artifact.

## Toolchain files

`toolchains/` has seven CMake toolchain files.

| File | Target | Status |
|---|---|---|
| `arm-cortex-m4.cmake` | Arm Cortex-M4, bare metal | Cross-built by CI on every push and pull request |
| `arm-none-eabi-stm32f4.cmake` | STM32F4 | Clean build recorded |
| `arm-none-eabi-r5.cmake` | Arm Cortex-R5 | Clean build recorded |
| `xtensa-esp32.cmake` | ESP32 (Xtensa LX6) | Builds the ESP32 image; runs in QEMU and on a board |
| `aarch64-linux-gnu.cmake` | AArch64 Linux | Cross-built nightly and weekly |
| `arm-linux-gnueabihf.cmake` | ARM hard-float Linux | Cross-built nightly and weekly |
| `riscv64-linux-gnu.cmake` | RISC-V 64 Linux | Cross-built nightly and weekly |

"Cross-built" means the libraries compile. It says nothing about running.

## Cross-compiling

```bash
sudo apt install gcc-arm-none-eabi ninja-build

cmake -B build/arm -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=toolchains/arm-cortex-m4.cmake \
  -DEOS_BUILD_TESTS=OFF
cmake --build build/arm --parallel
```

Notes:

- The `eos` CLI is not built when cross-compiling.
- `EOS_PLATFORM` still defaults to `linux` in a cross build. Pass `-DEOS_PLATFORM=rtos` to compile the RTOS HAL backend.
- Add `-DEOS_PRODUCT=<profile>` to choose the modules in the image. See [Product Profiles](Product-Profiles).
- The kernel's architecture port (`kernel/src/arch/…`) is compiled by the `sim/` targets, not by the root build.

### ESP32

The root `CMakeLists.txt` is not an ESP32 build. The image comes from `sim/qemu_esp32/CMakeLists.txt`:

```bash
cmake -S sim/qemu_esp32 -B build/esp32 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/toolchains/xtensa-esp32.cmake \
  -DEOS_ESP32_APP_SOURCES=sim/qemu_esp32/scheduler_test.c
cmake --build build/esp32
```

## Footprint

The full library set built with `arm-cortex-m4.cmake`, measured with `arm-none-eabi-size -t` and recorded in `STATUS.md` on 29 Aug 2026:

| Flash | RAM |
|---|---|
| **15.8 KB** | **26.0 KB** |

This is the only published size figure. It is reproducible with the command given. No boot-time, latency or power figure exists.

## Adding a board

1. Add a descriptor under `boards/`.
2. Implement and register a HAL backend for the MCU ([HAL and Drivers](HAL-and-Drivers#writing-a-backend)).
3. If the architecture is new, write a kernel port against `kernel/include/eos/arch.h`.
4. Provide a linker script and startup code.
5. Add a `sim/` target or a board test, and record what you observed.

[`docs/adding-hardware.md`](https://github.com/embeddedos-org/eos/blob/master/docs/adding-hardware.md) has the long version. [ADR-015](https://github.com/embeddedos-org/eos/blob/master/docs/adr/ADR-015-vendor-hal-adapter-policy.md) covers the policy for wrapping vendor HALs.
