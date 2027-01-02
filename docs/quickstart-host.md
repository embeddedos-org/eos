# Quickstart: Host Build (No Hardware Required)

Build and test EoS on your development machine — Linux, macOS, or Windows. No MCU needed.

---

## Why host build?

- **Explore the API** without buying hardware
- **Run unit tests** to verify EoS kernel and services
- **Develop application logic** before targeting real hardware
- **CI/CD** — run automated tests on any build server

The host build uses the HAL backend for your operating system. Delays and the tick counter work. There is no simulated board: after `eos_hal_init()`, UART, SPI and I2C reads, writes and transfers return 0 but move no data. The exceptions are `eos_uart_set_rx_callback()`, `eos_i2c_read_reg()` and `eos_i2c_write_reg()`, which always return -1 (see [How the host build works](#how-the-host-build-works)).

## Prerequisites

```bash
# Ubuntu/Debian
sudo apt install cmake gcc g++ git

# macOS
brew install cmake

# Windows (with Visual Studio or MinGW)
winget install CMake.CMake
```

---

## Step 1: Build an example

```bash
git clone https://github.com/embeddedos-org/eos.git
cd eos/examples/blink-gpio

cmake -B build -DEOS_PRODUCT=iot
cmake --build build
```

## Step 2: Run it

```bash
./build/blink-gpio
```

Output:
```
[blink] Starting LED blink on pin 13
[blink] LED ON
[blink] LED OFF
[blink] LED ON
...
```

Press `Ctrl+C` to stop.

## Step 3: Run the full test suite

From `examples/blink-gpio`, go back to the `eos` folder first:

```bash
cd ../..
cmake -B build -DEOS_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

---

## Try the other examples

These examples build on a host. Run this from the `eos` folder:

```bash
for example in blink-gpio uart-echo ble-sensor; do
  echo "=== Building $example ==="
  cmake -S examples/$example -B examples/$example/build
  cmake --build examples/$example/build
done
```

- `blink-gpio` runs as shown in Step 2.
- `uart-echo` starts and waits for input, but never prints an `Echoed` line, because the host has no UART. Press `Ctrl+C` to stop.
- `ble-sensor` is only compiled. It needs the kernel, which has no host port, so there is no program to run.

Not every example builds on a host: `multitask-rtos` and `posix-app`, for instance, do not. The [example list](wiki/Examples.md) gives the status of each, and the reason if it fails.

## How the host build works

| HAL Function | Linux and macOS | Windows |
|-------------|--------------|--------------|
| `eos_gpio_write(pin, val)` | Writes to `/sys/class/gpio` if `eos_gpio_init()` could open the pin there, else does nothing | Does nothing |
| `eos_gpio_read(pin)` | Reads from `/sys/class/gpio` if `eos_gpio_init()` could open the pin there, else returns `false` | Returns `false` |
| `eos_uart_write(port, data, len)` | Returns 0, sends nothing | Same |
| `eos_uart_read(port, buf, len, timeout)` | Returns 0 at once, reads nothing | Same |
| `eos_delay_ms(ms)` | Calls `nanosleep()` | Calls `Sleep()` |
| `eos_get_tick_ms()` | Uses `clock_gettime()` | Uses `GetTickCount64()` |

The lines that `blink-gpio` prints come from `printf()` in its `main.c`, not from the HAL.

## Moving to real hardware

When you're ready to target an MCU:

1. Install the cross-compiler (`arm-none-eabi-gcc`)
2. Add `-DCMAKE_TOOLCHAIN_FILE=../../toolchains/arm-cortex-m4.cmake` to your cmake command
3. Flash the resulting binary to your board

Your application code stays the same — only the build command changes.

## Next steps

- Pick a board: [nRF52](quickstart-nrf52.md), [STM32](quickstart-stm32.md), [RPi4](quickstart-rpi4.md)
- Create a project: `ebuild new my-app --template bare-metal --board generic`
- Read the [API Reference](api-reference.md)
