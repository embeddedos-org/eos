// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_hal_no_driver.c
 * @brief The RTOS backend on an MCU it has no drivers for.
 *
 * hal_rtos.c has peripheral drivers for the STM32F4 only. On any other MCU
 * every peripheral call must fail, so that a program that checks finds out;
 * the parts that need no driver keep working. CMake compiles hal_rtos.c into
 * this test as for such an MCU (no EOS_MCU_STM32F4, not hosted).
 */

#include <assert.h>
#include <stdio.h>
#include <eos/hal.h>

void eos_hal_systick_handler(void);

static void isr(uint16_t pin, void *ctx) { (void)pin; (void)ctx; }

static void test_peripherals_report_failure(void)
{
    eos_gpio_config_t gpio = { .pin = 1, .mode = EOS_GPIO_OUTPUT };
    eos_uart_config_t uart = { .port = 0, .baudrate = 115200, .data_bits = 8 };
    eos_spi_config_t spi = { .port = 0, .clock_hz = 1000000, .bits_per_word = 8 };
    eos_i2c_config_t i2c = { .port = 0, .clock_hz = 100000 };
    eos_timer_config_t timer = { .timer_id = 0, .period_us = 1000 };
    uint8_t buf[2] = { 0x55, 0xAA };

    assert(eos_gpio_init(&gpio) < 0);
    assert(eos_gpio_set_irq(1, EOS_GPIO_EDGE_RISING, isr, NULL) < 0);
    assert(eos_uart_init(&uart) < 0);
    assert(eos_uart_write(0, buf, sizeof buf) < 0);
    assert(eos_uart_read(0, buf, sizeof buf, 0) < 0);
    assert(eos_spi_init(&spi) < 0);
    assert(eos_spi_transfer(0, buf, buf, sizeof buf) < 0);
    assert(eos_i2c_init(&i2c) < 0);
    assert(eos_i2c_write(0, 0x50, buf, sizeof buf) < 0);
    assert(eos_i2c_read(0, 0x50, buf, sizeof buf) < 0);
    assert(eos_timer_init(&timer) < 0);
    assert(eos_timer_start(0) < 0);
    assert(eos_timer_stop(0) < 0);
    printf("  [PASS] peripheral calls report failure\n");
}

static void test_void_calls_are_safe(void)
{
    eos_gpio_write(1, true);
    eos_gpio_toggle(1);
    assert(!eos_gpio_read(1));
    eos_gpio_deinit(1);
    eos_uart_deinit(0);
    eos_spi_deinit(0);
    eos_i2c_deinit(0);
    eos_timer_deinit(0);
    printf("  [PASS] calls that cannot report are safe\n");
}

static void test_tick_still_works(void)
{
    uint32_t t0 = eos_get_tick_ms();
    eos_hal_systick_handler();
    eos_hal_systick_handler();
    assert(eos_get_tick_ms() == t0 + 2U);
    eos_delay_ms(0);
    printf("  [PASS] the tick needs no driver\n");
}

int main(void)
{
    printf("test_hal_no_driver:\n");
    eos_hal_rtos_register();
    assert(eos_hal_init() == 0);
    test_peripherals_report_failure();
    test_void_calls_are_safe();
    test_tick_still_works();
    eos_hal_deinit();
    printf("all passed\n");
    return 0;
}
