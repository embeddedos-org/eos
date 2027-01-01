# HAL and Drivers

## How the HAL works

Every public HAL call goes through one dispatch layer, `hal/src/hal_common.c`, to a registered backend: a table of function pointers of type `eos_hal_backend_t`.

```mermaid
flowchart LR
  APP["eos_gpio_write(13, true)"] --> DISP["hal_common.c<br/>dispatch"]
  DISP --> VT{"registered<br/>eos_hal_backend_t"}
  VT --> L["hal_linux.c<br/>host / POSIX"]
  VT --> W["hal_win32.c<br/>Windows"]
  VT --> R["hal_rtos.c<br/>generic bare metal"]
  VT --> E["hal_esp32/<br/>ESP32"]
  VT --> S["hal_stm32f4/<br/>STM32F4 registers"]
```

`eos_hal_init()` registers the platform default if the application has not registered a backend of its own. CMake chooses the backend source file and the default registrar in the same place, so the two cannot disagree:

| Condition | Backend compiled | Definition |
|---|---|---|
| Unix-like target, and not cross-compiling or `EOS_PLATFORM=linux` | `hal_linux.c` | `EOS_HAL_BACKEND_HOST` |
| Windows | `hal_win32.c` | `EOS_HAL_BACKEND_WIN32` |
| Otherwise (pass `-DEOS_PLATFORM=rtos` in a cross build) | `hal_rtos.c` | `EOS_HAL_BACKEND_RTOS` |
| ESP32 image built from `sim/qemu_esp32` | `hal_esp32/` | `EOS_HAL_BACKEND_ESP32` |

`hal_rtos.c` has peripheral drivers for the STM32F4 only, compiled when `EOS_MCU_STM32F4` is defined. On any other MCU its GPIO, UART, SPI, I²C and timer calls that return an `int` result return -1. The others cannot report it: `void` calls such as `eos_gpio_write()` do nothing, and `eos_gpio_read()` returns `false`. So check what the `_init()` call returns before you use a peripheral, or register a backend of your own. The tick and the delay still work, and so does the interrupt mask on 32-bit ARM; on other architectures `eos_irq_disable()` does nothing.

## Core HAL API ([`hal.h`](https://github.com/embeddedos-org/eos/blob/master/hal/include/eos/hal.h))

**Maturity: Experimental.** `test_hal` and `test_drivers` pass on the host.

| Area | Functions |
|---|---|
| Lifecycle | `eos_hal_init`, `eos_hal_deinit`, `eos_hal_register_backend` |
| Time | `eos_delay_ms`, `eos_get_tick_ms` |
| GPIO | `eos_gpio_init`, `eos_gpio_deinit`, `eos_gpio_write`, `eos_gpio_read`, `eos_gpio_toggle`, `eos_gpio_set_irq` |
| UART | `eos_uart_init`, `eos_uart_deinit`, `eos_uart_write`, `eos_uart_read`, `eos_uart_set_rx_callback` |
| SPI | `eos_spi_init`, `eos_spi_deinit`, `eos_spi_transfer`, `eos_spi_write`, `eos_spi_read` |
| I²C | `eos_i2c_init`, `eos_i2c_deinit`, `eos_i2c_write`, `eos_i2c_read`, `eos_i2c_write_reg`, `eos_i2c_read_reg` |
| Timer | `eos_timer_init`, `eos_timer_deinit`, `eos_timer_start`, `eos_timer_stop`, `eos_timer_get_count` |
| Interrupts | `eos_irq_disable`, `eos_irq_enable`, `eos_irq_register`, `eos_irq_unregister`, `eos_irq_set_priority` |

### GPIO and UART in practice

```c
#include <eos/hal.h>

eos_hal_init();

eos_gpio_config_t led = {
    .pin = 13, .mode = EOS_GPIO_OUTPUT,
    .pull = EOS_GPIO_PULL_NONE, .speed = EOS_GPIO_SPEED_LOW,
};
eos_gpio_init(&led);
eos_gpio_write(13, true);

eos_uart_config_t uart = {
    .port = 0, .baudrate = 115200, .data_bits = 8,
    .parity = EOS_UART_PARITY_NONE, .stop_bits = EOS_UART_STOP_1,
};
eos_uart_init(&uart);
eos_uart_write(0, (const uint8_t *)"hello\r\n", 7);

uint8_t byte;
if (eos_uart_read(0, &byte, 1, 100) == 1) {   /* 100 ms timeout */
    eos_uart_write(0, &byte, 1);
}
```

GPIO modes are `INPUT`, `OUTPUT`, `AF` and `ANALOG`; pulls are `NONE`, `UP` and `DOWN`; interrupt edges are `RISING`, `FALLING` and `BOTH`.

## Extended peripherals ([`hal_extended.h`](https://github.com/embeddedos-org/eos/blob/master/hal/include/eos/hal_extended.h))

**Maturity: Planned.** The header declares 28 feature-gated peripheral families:

`ADC` · `DAC` · `PWM` · `CAN` · `USB` · `ETHERNET` · `WIFI` · `BLE` · `CELLULAR` · `NFC` · `IR` · `CAMERA` · `AUDIO` · `DISPLAY` · `TOUCH` · `GPU` · `HDMI` · `HAPTICS` · `MOTOR` · `IMU` · `GNSS` · `RADAR` · `RTC` · `WDT` · `DMA` · `FLASH` · `SDIO` · `PCIE`

> [!WARNING]
> In the root build these calls resolve to `hal/src/hal_extended_stubs.c`, which returns `-1` unless a platform backend provides the function. The API exists; for most targets the peripherals do not. The ESP32 and STM32F4 backends implement a subset. Always check the return value.

| Backend | Extended peripherals with code in the tree |
|---|---|
| ESP32 (`hal/src/hal_esp32/`) | ADC with eFuse calibration, DAC and PWM (`analog`), I²C, I²S, SPI, touch pads, light and deep sleep |
| STM32F4 (`hal/src/hal_stm32f4/`) | ADC, GPIO, I²C, RCC clocks, SPI, timers, UART at register level |
| Linux desktop (`hal/src/backends/`) | Framebuffer and SDL2 display, SDL2 input, evdev touch |

Wi-Fi and Bluetooth on ESP32 are not implemented.

## Writing a backend

Fill in an `eos_hal_backend_t` and register it before `eos_hal_init()`:

```c
static int my_gpio_init(const eos_gpio_config_t *cfg) { /* touch registers */ return 0; }
/* ... */

static const eos_hal_backend_t my_backend = {
    .name       = "my-board",
    .init       = my_init,
    .delay_ms   = my_delay_ms,
    .get_tick_ms = my_tick_ms,
    .gpio_init  = my_gpio_init,
    .gpio_write = my_gpio_write,
    /* uart_*, spi_*, i2c_*, timer_*, irq_* as available */
};

void board_init(void)
{
    eos_hal_register_backend(&my_backend);
    eos_hal_init();
}
```

An application that registers its own backend keeps it; the platform default applies only when nothing was registered. [`docs/adding-hardware.md`](https://github.com/embeddedos-org/eos/blob/master/docs/adding-hardware.md) walks through adding a board, a product profile, a driver and a whole new peripheral type.

## Drivers

| Component | Target | Notes |
|---|---|---|
| Driver framework | `eos_drivers` (`drivers/src/driver_framework.c`) | Registration framework declared in `drivers/include/eos/drivers.h`. `test_drivers` and `test_driver_recovery` pass |
| Devicetree parser | `eos_devicetree` (`drivers/devicetree/`) | Flattened-devicetree parser, bounds-checked against untrusted input, with a fuzz target (`tests/fuzz/fuzz_devicetree.c`). Rejects blobs with more than one root node |
| GPS NMEA (GGA) | built into `eos_drivers` | `eos_gps_parse_gga()`; any talker, checksum required; shares `eos_gps_data_t` with the GPS service through `include/eos/gps_data.h` |

A second driver framework (`drivers/src/driver.c`, PascalCase `EosDrv*` types) exists in the tree but is not compiled by the root build. Per-driver maturity has not been assessed.

## Power management ([`power.h`](https://github.com/embeddedos-org/eos/blob/master/power/include/eos/power.h))

**Maturity: Experimental.** `test_power` passes. Like the HAL, it dispatches to a registered backend (`eos_power_register_backend`).

| Area | Functions |
|---|---|
| Modes | `eos_power_init`, `eos_power_enter_mode`, `eos_power_get_mode` |
| Wake | `eos_power_set_wake_sources`, `eos_power_get_wake_source` |
| Battery | `eos_power_get_battery_mv`, `eos_power_get_battery_pct`, `eos_power_get_battery_info` |
| Peripheral gating | `eos_power_enable_peripheral`, `eos_power_disable_peripheral`, `eos_power_is_peripheral_enabled` |
| Clocking | `eos_power_set_cpu_freq`, `eos_power_get_cpu_freq` |

No power figure is published for any target.
