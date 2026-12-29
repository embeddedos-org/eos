// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file hal_win32.c
 * @brief EoS HAL backend for hosted Windows builds.
 *
 * Windows has a host clock but no POSIX GPIO/sysfs implementation. Peripheral
 * operations remain explicit no-op stubs, matching the generic host contract.
 */

#include <eos/hal.h>
#include <eos/eos_windows.h>

#if defined(_WIN32)

static bool hal_initialized;
static ULONGLONG host_start_tick;

/* Shared no-op stubs for operations whose signature is the same across
 * peripherals. Each one ignores its arguments and reports success where the
 * operation has a result, exactly as a per-operation stub would. */
static void win32_noop(void) {}
static void win32_pin_noop(uint16_t pin) { (void)pin; }
static void win32_id_noop(uint8_t id) { (void)id; }
static int win32_id_ok(uint8_t id) { (void)id; return 0; }

static int win32_gpio_init(const eos_gpio_config_t *cfg) { (void)cfg; return 0; }
static void win32_gpio_write(uint16_t pin, bool value) { (void)pin; (void)value; }
static bool win32_gpio_read(uint16_t pin) { (void)pin; return false; }
static int win32_gpio_set_irq(uint16_t pin, eos_gpio_edge_t edge,
                              eos_gpio_callback_t cb, void *ctx) {
    (void)pin; (void)edge; (void)cb; (void)ctx; return 0;
}

static int win32_uart_init(const eos_uart_config_t *cfg) { (void)cfg; return 0; }
static int win32_uart_write(uint8_t port, const uint8_t *data, size_t len) {
    (void)port; (void)data; (void)len; return 0;
}
static int win32_uart_read(uint8_t port, uint8_t *data, size_t len, uint32_t timeout_ms) {
    (void)port; (void)data; (void)len; (void)timeout_ms; return 0;
}

static int win32_spi_init(const eos_spi_config_t *cfg) { (void)cfg; return 0; }
static int win32_spi_transfer(uint8_t port, const uint8_t *tx, uint8_t *rx, size_t len) {
    (void)port; (void)tx; (void)rx; (void)len; return 0;
}

static int win32_i2c_init(const eos_i2c_config_t *cfg) { (void)cfg; return 0; }
static int win32_i2c_write(uint8_t port, uint16_t addr, const uint8_t *data, size_t len) {
    (void)port; (void)addr; (void)data; (void)len; return 0;
}
static int win32_i2c_read(uint8_t port, uint16_t addr, uint8_t *data, size_t len) {
    (void)port; (void)addr; (void)data; (void)len; return 0;
}

static int win32_timer_init(const eos_timer_config_t *cfg) { (void)cfg; return 0; }

static void win32_delay_ms(uint32_t ms) { Sleep(ms); }

static uint32_t win32_get_tick_ms(void) {
    return hal_initialized ? (uint32_t)(GetTickCount64() - host_start_tick) : 0;
}

static int win32_hal_init(void) {
    host_start_tick = GetTickCount64();
    hal_initialized = true;
    return 0;
}

static void win32_hal_deinit(void) { hal_initialized = false; }

static const eos_hal_backend_t win32_backend = {
    .name = "win32",
    .init = win32_hal_init, .deinit = win32_hal_deinit,
    .delay_ms = win32_delay_ms, .get_tick_ms = win32_get_tick_ms,
    .gpio_init = win32_gpio_init, .gpio_deinit = win32_pin_noop,
    .gpio_write = win32_gpio_write, .gpio_read = win32_gpio_read,
    .gpio_toggle = win32_pin_noop, .gpio_set_irq = win32_gpio_set_irq,
    .uart_init = win32_uart_init, .uart_deinit = win32_id_noop,
    .uart_write = win32_uart_write, .uart_read = win32_uart_read,
    .spi_init = win32_spi_init, .spi_deinit = win32_id_noop,
    .spi_transfer = win32_spi_transfer,
    .i2c_init = win32_i2c_init, .i2c_deinit = win32_id_noop,
    .i2c_write = win32_i2c_write, .i2c_read = win32_i2c_read,
    .timer_init = win32_timer_init, .timer_deinit = win32_id_noop,
    .timer_start = win32_id_ok, .timer_stop = win32_id_ok,
    .irq_disable = win32_noop, .irq_enable = win32_noop,
};

void eos_hal_win32_register(void) { eos_hal_register_backend(&win32_backend); }

#endif /* _WIN32 */
