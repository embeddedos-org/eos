# Examples

`examples/` holds 13 directories. Ten contain source (`main.c`, `CMakeLists.txt`, `README.md`, `eos.yaml`); three contain only a project file. Examples are standalone projects and are not part of the root build.

## Building one

```bash
cmake -S examples/blink-gpio -B build/blink
cmake --build build/blink
./build/blink/blink-gpio
```

## Catalogue and host build status

Host build results below were collected for this wiki on Ubuntu 24.04 with GCC 13.3.0 at commit `1213bb8`, using each example's documented configure command. "Fails" describes a native host build only.

| Example | Shows | Host build | Why, if it fails |
|---|---|---|---|
| [`blink-gpio`](https://github.com/embeddedos-org/eos/blob/master/examples/blink-gpio) | Simplest app: HAL init and a GPIO toggle | **Builds and runs** | |
| [`uart-echo`](https://github.com/embeddedos-org/eos/blob/master/examples/uart-echo) | UART read and write | **Builds** | |
| [`ble-sensor`](https://github.com/embeddedos-org/eos/blob/master/examples/ble-sensor) | Sensor reads reported over a BLE-shaped API | **Builds** | |
| [`multitask-rtos`](https://github.com/embeddedos-org/eos/blob/master/examples/multitask-rtos) | Three tasks, a queue and a mutex | Fails at link | Needs a kernel architecture port (`eos_port_*`) |
| [`secure-ota`](https://github.com/embeddedos-org/eos/blob/master/examples/secure-ota) | Check → download → verify → authenticate → apply | Fails at link | Uses the kernel; same missing port |
| [`multicore-amp`](https://github.com/embeddedos-org/eos/blob/master/examples/multicore-amp) | Spinlocks, shared memory, a second core | Fails to compile | `iot` profile does not enable multicore |
| [`posix-app`](https://github.com/embeddedos-org/eos/blob/master/examples/posix-app) | pthreads and POSIX I/O over EoS | Fails to compile | EoS POSIX types clash with the host's `pthread_t` |
| [`hmi-panel`](https://github.com/embeddedos-org/eos/blob/master/examples/hmi-panel) | Industrial button panel | Fails to compile | `eos/hal.h` not on the include path |
| [`watchface`](https://github.com/embeddedos-org/eos/blob/master/examples/watchface) | Smartwatch face | Fails to compile | `eos/hal.h` not on the include path |
| [`ui-touchscreen`](https://github.com/embeddedos-org/eos/blob/master/examples/ui-touchscreen) | LVGL touchscreen demo | Fails to compile | Needs LVGL, which is not vendored |
| `demo-linux` | `eos.yaml` only: zlib and BusyBox for QEMU ARM64 | — | No source |
| `industrial-gateway` | `eos.yaml` only: hybrid Linux + FreeRTOS on STM32MP1 | — | No source |
| `motor-controller` | `eos.yaml` only: RTOS firmware for STM32H743 | — | No source |

> [!NOTE]
> The kernel-based examples are written for a target with an architecture port. They are still the best reading material for the API. To watch equivalent code execute, use a QEMU target from [Simulation](Simulation).

## What to read for what

| If you want to learn… | Read |
|---|---|
| The minimum viable EoS program | `blink-gpio/main.c` |
| Serial I/O with timeouts | `uart-echo/main.c` |
| Tasks, queues, mutexes, delays | `multitask-rtos/main.c`, then [Kernel](Kernel) |
| The OTA state machine and where signature checks belong | `secure-ota/main.c` and its README, then [Services](Services#ota-updates) |
| Multicore primitives | `multicore-amp/main.c` |
| How a project file describes Linux, RTOS and hybrid systems | the three `eos.yaml`-only examples, then [Build Tool and CLI](Build-Tool-and-CLI) |

## Anatomy of an example

```cmake
cmake_minimum_required(VERSION 3.16)
project(blink-gpio LANGUAGES C)

get_filename_component(EOS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_subdirectory(${EOS_ROOT} ${CMAKE_BINARY_DIR}/eos)

add_executable(blink-gpio main.c)
target_link_libraries(blink-gpio PRIVATE eos_hal)
```

The example adds the whole EoS tree as a subdirectory and links the libraries it needs. Copy this pattern for your own project; [Getting Started](Getting-Started#4-write-your-first-application) has a tested version.

## Helping out

Getting the remaining examples to build on a host, or under a QEMU target in CI, is a well-scoped contribution. See [Development](Development).
