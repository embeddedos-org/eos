# Getting Started

This page takes you from a fresh clone to a passing test suite, a running example and your own first program, all on a development machine. No hardware is required.

## Prerequisites

| Tool | Version | Needed for |
|---|---|---|
| CMake | 3.16 or newer | Every build |
| C compiler | GCC or Clang with C11 (MSVC on Windows) | Every build |
| Git | any recent | Cloning |
| Python | 3.8 or newer | The Python test suites and tooling (optional) |
| `arm-none-eabi-gcc` | — | Cortex-M cross builds and QEMU targets (optional) |
| Doxygen | 1.9 or newer | API documentation (optional) |

```bash
# Ubuntu / Debian
sudo apt install cmake gcc git python3 python3-pip
sudo apt install gcc-arm-none-eabi qemu-system-arm     # optional: cross builds and QEMU

# macOS
brew install cmake git python3
```

## 1. Build

```bash
git clone https://github.com/embeddedos-org/eos.git
cd eos
cmake -B build/host -DCMAKE_BUILD_TYPE=Release
cmake --build build/host --parallel
```

This produces the static libraries (`libeos_kernel.a`, `libeos_hal.a`, `libeos_crypto.a` and so on) and the `eos` command-line tool at `build/host/cmd/eos/eos`.

### Build options

| Option | Default | Meaning |
|---|---|---|
| `EOS_BUILD_TESTS` | `OFF` | Build `tests/` and enable `ctest` |
| `EOS_PLATFORM` | `linux` | `linux` or `rtos`; selects the HAL backend |
| `EOS_PRODUCT` | *(empty)* | A profile from `products/`; decides which modules are compiled in |

> [!NOTE]
> Most module sources are wrapped in `#if EOS_ENABLE_<MODULE>`, and every flag defaults to `0`. A product profile is what turns modules on, so a build without `EOS_PRODUCT` compiles many of them to empty objects. See [Product Profiles](Product-Profiles).

## 2. Run the tests

```bash
cmake -B build/host -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure
```

`vbox_test` is the product profile meant for host-side testing. Expected result:

```
100% tests passed, 0 tests failed out of 74
```

| Host | Toolchain | Result | Date |
|---|---|---|---|
| Ubuntu 24.04 | GCC 13.3.0, CMake 3.28.3 | 74 / 74 pass | 12 Dec 2026 (run for this wiki) |
| macOS | Apple Clang 21, CMake 4.3 | 74 / 74 pass | 11 Dec 2026 (recorded in the README) |

The same configurations are available as CMake presets:

```bash
cmake --preset vbox              # EOS_BUILD_TESTS=ON + EOS_PRODUCT=vbox_test
cmake --preset host-tests        # tests without a product profile
cmake --preset coverage          # adds --coverage
cmake --preset static-analysis   # clang-tidy during compilation
cmake --preset dynamic-analysis  # AddressSanitizer + UBSan
```

The Python suites are separate:

```bash
pip install -r requirements-dev.txt     # pytest, pytest-cov
python run_all_tests.py
```

[Testing and CI](Testing-and-CI) explains what each suite covers.

## 3. Run an example

Examples are standalone CMake projects that pull the EoS tree in with `add_subdirectory`.

```bash
cmake -S examples/blink-gpio -B build/blink
cmake --build build/blink
./build/blink/blink-gpio
```

```
[blink] Starting LED blink on pin 13
[blink] LED ON
[blink] LED OFF
[blink] LED ON
```

On a host build the GPIO calls go to the host HAL backend rather than a real pin. Press `Ctrl-C` to stop. More samples are listed on [Examples](Examples).

## 4. Write your first application

Create a directory with two files.

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)
project(my-app LANGUAGES C)

set(EOS_ROOT "/path/to/eos")                      # your clone
add_subdirectory(${EOS_ROOT} ${CMAKE_BINARY_DIR}/eos)

add_executable(my-app main.c)
target_link_libraries(my-app PRIVATE eos_hal)
```

`main.c`:

```c
#include <eos/hal.h>
#include <stdio.h>

#define LED_PIN 13

int main(void)
{
    if (eos_hal_init() != 0) {
        fprintf(stderr, "HAL init failed\n");
        return 1;
    }

    eos_gpio_config_t led = {
        .pin = LED_PIN, .mode = EOS_GPIO_OUTPUT,
        .pull = EOS_GPIO_PULL_NONE, .speed = EOS_GPIO_SPEED_LOW,
    };
    eos_gpio_init(&led);

    for (int i = 0; i < 6; i++) {
        eos_gpio_toggle(LED_PIN);
        printf("t=%lu ms\n", (unsigned long)eos_get_tick_ms());
        eos_delay_ms(500);
    }

    eos_hal_deinit();
    return 0;
}
```

```bash
cmake -B build && cmake --build build && ./build/my-app
```

```
t=0 ms
t=500 ms
t=1000 ms
```

The same source cross-compiles for a target once a HAL backend for that target is registered. [HAL and Drivers](HAL-and-Drivers) documents the calls.

> [!WARNING]
> **The kernel does not run as a host program.** `eos_kernel` needs an architecture port (`eos_port_init_stack`, `eos_port_yield` and friends), and ports exist only for Arm Cortex-M and Xtensa LX6. Linking `eos_kernel` into a host executable fails with undefined `eos_port_*` symbols; the unit tests supply their own stubs. To run tasks, mutexes and queues for real, use a QEMU target from [Simulation](Simulation).

## 5. Go further

| Next step | Page |
|---|---|
| Cross-compile for a Cortex-M4 | [Boards and Toolchains](Boards-and-Toolchains) |
| Boot the kernel in QEMU, or on an ESP32 DevKit | [Simulation](Simulation) |
| Choose which modules go into the build | [Product Profiles](Product-Profiles) |
| Drive builds with `eos.yaml` and the `eos` tool | [Build Tool and CLI](Build-Tool-and-CLI) |
| Something failed | [FAQ](FAQ#troubleshooting) |

## A note on the in-repo guides

The repository also carries [`GETTING_STARTED.md`](https://github.com/embeddedos-org/eos/blob/master/GETTING_STARTED.md) and per-target quick starts under [`docs/`](https://github.com/embeddedos-org/eos/blob/master/docs) for nRF52, STM32 and Raspberry Pi 4. Those guides describe flashing flows for boards that have no recorded on-hardware run (see [Project Status](Project-Status)), so treat them as a starting point rather than a verified procedure. Everything on this page was run on a host.
