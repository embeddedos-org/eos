// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/* The STM32F4 GPIO driver must not touch a register for a port or pin that
 * does not exist. The driver is included with its register base pointed at an
 * array, which is longer than the nine ports so a stray write is seen. */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PORTS 9
#define WORDS_PER_PORT (0x400 / 4)
static uint32_t fake_gpio[256 * WORDS_PER_PORT];
static uint32_t enabled_ports;

void eos_stm32f4_rcc_enable_gpio(uint32_t port_mask);
void eos_stm32f4_rcc_enable_gpio(uint32_t port_mask) { enabled_ports |= port_mask; }

#define GPIOA_BASE ((uintptr_t)fake_gpio)
#include "../hal/src/hal_stm32f4/hal_stm32f4_gpio.c"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int untouched(void)
{
    for (size_t i = 0; i < sizeof fake_gpio / sizeof fake_gpio[0]; i++)
        if (fake_gpio[i] != 0) return 0;
    return enabled_ports == 0;
}

int main(void)
{
    static const uint8_t bad[][2] = { {9, 0}, {255, 0}, {0, 16}, {3, 255}, {8, 16} };

    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        uint8_t port = bad[i][0], pin = bad[i][1];
        memset(fake_gpio, 0, sizeof fake_gpio);
        enabled_ports = 0;
        CHECK(eos_stm32f4_gpio_init(port, pin, 1, 1, 3) == -1);
        eos_stm32f4_gpio_write(port, pin, 1);
        eos_stm32f4_gpio_write(port, pin, 0);
        eos_stm32f4_gpio_toggle(port, pin);
        eos_stm32f4_gpio_set_af(port, pin, 7);
        CHECK(untouched());

        memset(fake_gpio, 0xFF, sizeof fake_gpio);
        CHECK(eos_stm32f4_gpio_read(port, pin) == 0);
    }

    /* The last valid port and pin still work. */
    memset(fake_gpio, 0, sizeof fake_gpio);
    GPIO_TypeDef *last = GPIO_PORT(PORTS - 1);
    CHECK(eos_stm32f4_gpio_init(8, 15, 2, 1, 3) == 0);
    CHECK(last->MODER == (2U << 30));
    eos_stm32f4_gpio_write(8, 15, 1);
    CHECK(last->BSRR == (1U << 15));
    eos_stm32f4_gpio_write(8, 15, 0);
    CHECK(last->BSRR == (1U << 31));
    eos_stm32f4_gpio_toggle(8, 15);
    CHECK(last->ODR == (1U << 15));
    eos_stm32f4_gpio_set_af(8, 15, 7);
    CHECK(last->AFR[1] == (7U << 28));
    last->IDR = 1U << 15;
    CHECK(eos_stm32f4_gpio_read(8, 15) == 1);

    printf("%s\n", fails ? "FAILED" : "PASSED");
    return fails != 0;
}
