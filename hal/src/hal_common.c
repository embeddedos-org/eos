// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file hal_common.c
 * @brief EoS HAL — Common dispatch layer
 *
 * Dispatches HAL API calls to the registered platform backend.
 */

#include <eos/hal.h>
#include <string.h>

static const eos_hal_backend_t *active_backend = NULL;

/* Distinguishes "no backend has ever been chosen" from "a backend was chosen
 * and it was NULL". eos_hal_init() fills the first case with the platform
 * default; the second is a deliberate act by the application and is left
 * alone, because a HAL that re-arms itself after being disarmed is worse than
 * one that never armed. */
static int backend_chosen = 0;

/* True when a backend is registered and implements `op`. Every dispatcher
 * below checks this before calling through, and falls back to the same
 * "not supported" answer (-1, 0 or false) when it is not. */
#define HAL_HAS(op) (active_backend != NULL && active_backend->op != NULL)

void eos_hal_register_backend(const eos_hal_backend_t *backend)
{
    active_backend = backend;
    backend_chosen = 1;
}

/* EOS_HAL_BACKEND_* is set by CMake next to the target_sources() call that
 * picks the backend file, so this cannot select a register function whose
 * definition was not compiled. Testing __linux__ here did exactly that on
 * every non-Linux host build. */
static void hal_register_platform_default(void)
{
#if defined(EOS_HAL_BACKEND_HOST)
    eos_hal_linux_register();
#elif defined(EOS_HAL_BACKEND_WIN32)
    eos_hal_win32_register();
#elif defined(EOS_HAL_BACKEND_ESP32)
    eos_hal_esp32_register();
#else
    eos_hal_rtos_register();
#endif
}

int eos_hal_init(void)
{
    /* hal.h promises initialisation "for the current platform". Until now this
     * returned -1 unless the application had already called
     * eos_hal_register_backend() itself, which nothing in the tree, none of
     * the examples, and none of the scaffolded templates did — so every HAL
     * call on a host build silently did nothing and the generated hello-world
     * produced no output.
     *
     * An application that registers its own backend before calling init keeps
     * it, and so does one that deliberately registers NULL: the default only
     * fills a slot nobody has set. */
    if (!active_backend && !backend_chosen) {
        hal_register_platform_default();
    }

    if (!HAL_HAS(init)) return -1;
    return active_backend->init();
}

void eos_hal_deinit(void)
{
    if (HAL_HAS(deinit)) {
        active_backend->deinit();
    }
}

void eos_delay_ms(uint32_t ms)
{
    if (HAL_HAS(delay_ms)) {
        active_backend->delay_ms(ms);
    }
}

uint32_t eos_get_tick_ms(void)
{
    if (HAL_HAS(get_tick_ms)) {
        return active_backend->get_tick_ms();
    }
    return 0;
}

/* ---- GPIO ---- */

int eos_gpio_init(const eos_gpio_config_t *cfg)
{
    if (!HAL_HAS(gpio_init)) return -1;
    return active_backend->gpio_init(cfg);
}

void eos_gpio_deinit(uint16_t pin)
{
    if (HAL_HAS(gpio_deinit)) {
        active_backend->gpio_deinit(pin);
    }
}

void eos_gpio_write(uint16_t pin, bool value)
{
    if (HAL_HAS(gpio_write)) {
        active_backend->gpio_write(pin, value);
    }
}

bool eos_gpio_read(uint16_t pin)
{
    if (HAL_HAS(gpio_read)) {
        return active_backend->gpio_read(pin);
    }
    return false;
}

void eos_gpio_toggle(uint16_t pin)
{
    if (HAL_HAS(gpio_toggle)) {
        active_backend->gpio_toggle(pin);
    }
}

int eos_gpio_set_irq(uint16_t pin, eos_gpio_edge_t edge,
                      eos_gpio_callback_t cb, void *ctx)
{
    if (!HAL_HAS(gpio_set_irq)) return -1;
    return active_backend->gpio_set_irq(pin, edge, cb, ctx);
}

/* ---- UART ---- */

int eos_uart_init(const eos_uart_config_t *cfg)
{
    if (!HAL_HAS(uart_init)) return -1;
    return active_backend->uart_init(cfg);
}

void eos_uart_deinit(uint8_t port)
{
    if (HAL_HAS(uart_deinit)) {
        active_backend->uart_deinit(port);
    }
}

int eos_uart_write(uint8_t port, const uint8_t *data, size_t len)
{
    if (!HAL_HAS(uart_write)) return -1;
    return active_backend->uart_write(port, data, len);
}

int eos_uart_read(uint8_t port, uint8_t *data, size_t len, uint32_t timeout_ms)
{
    if (!HAL_HAS(uart_read)) return -1;
    return active_backend->uart_read(port, data, len, timeout_ms);
}

int eos_uart_set_rx_callback(uint8_t port, eos_uart_rx_callback_t cb, void *ctx)
{
    (void)port; (void)cb; (void)ctx;
    return -1;
}

/* ---- SPI ---- */

int eos_spi_init(const eos_spi_config_t *cfg)
{
    if (!HAL_HAS(spi_init)) return -1;
    return active_backend->spi_init(cfg);
}

void eos_spi_deinit(uint8_t port)
{
    if (HAL_HAS(spi_deinit)) {
        active_backend->spi_deinit(port);
    }
}

int eos_spi_transfer(uint8_t port, const uint8_t *tx, uint8_t *rx, size_t len)
{
    if (!HAL_HAS(spi_transfer)) return -1;
    return active_backend->spi_transfer(port, tx, rx, len);
}

int eos_spi_write(uint8_t port, const uint8_t *data, size_t len)
{
    return eos_spi_transfer(port, data, NULL, len);
}

int eos_spi_read(uint8_t port, uint8_t *data, size_t len)
{
    return eos_spi_transfer(port, NULL, data, len);
}

/* ---- I2C ---- */

int eos_i2c_init(const eos_i2c_config_t *cfg)
{
    if (!HAL_HAS(i2c_init)) return -1;
    return active_backend->i2c_init(cfg);
}

void eos_i2c_deinit(uint8_t port)
{
    if (HAL_HAS(i2c_deinit)) {
        active_backend->i2c_deinit(port);
    }
}

int eos_i2c_write(uint8_t port, uint16_t addr, const uint8_t *data, size_t len)
{
    if (!HAL_HAS(i2c_write)) return -1;
    return active_backend->i2c_write(port, addr, data, len);
}

int eos_i2c_read(uint8_t port, uint16_t addr, uint8_t *data, size_t len)
{
    if (!HAL_HAS(i2c_read)) return -1;
    return active_backend->i2c_read(port, addr, data, len);
}

int eos_i2c_write_reg(uint8_t port, uint16_t addr, uint8_t reg,
                       const uint8_t *data, size_t len)
{
    (void)port; (void)addr; (void)reg; (void)data; (void)len;
    return -1;
}

int eos_i2c_read_reg(uint8_t port, uint16_t addr, uint8_t reg,
                      uint8_t *data, size_t len)
{
    (void)port; (void)addr; (void)reg; (void)data; (void)len;
    return -1;
}

/* ---- Timer ---- */

int eos_timer_init(const eos_timer_config_t *cfg)
{
    if (!HAL_HAS(timer_init)) return -1;
    return active_backend->timer_init(cfg);
}

void eos_timer_deinit(uint8_t timer_id)
{
    if (HAL_HAS(timer_deinit)) {
        active_backend->timer_deinit(timer_id);
    }
}

int eos_timer_start(uint8_t timer_id)
{
    if (!HAL_HAS(timer_start)) return -1;
    return active_backend->timer_start(timer_id);
}

int eos_timer_stop(uint8_t timer_id)
{
    if (!HAL_HAS(timer_stop)) return -1;
    return active_backend->timer_stop(timer_id);
}

uint32_t eos_timer_get_count(uint8_t timer_id)
{
    (void)timer_id;
    return 0;
}

/* ---- Interrupt ---- */

void eos_irq_disable(void)
{
    if (HAL_HAS(irq_disable)) {
        active_backend->irq_disable();
    }
}

void eos_irq_enable(void)
{
    if (HAL_HAS(irq_enable)) {
        active_backend->irq_enable();
    }
}

int eos_irq_register(uint16_t irq_num, void (*handler)(void), uint8_t priority)
{
    (void)irq_num; (void)handler; (void)priority;
    return -1;
}

void eos_irq_unregister(uint16_t irq_num)
{
    (void)irq_num;
}

void eos_irq_set_priority(uint16_t irq_num, uint8_t priority)
{
    (void)irq_num; (void)priority;
}
