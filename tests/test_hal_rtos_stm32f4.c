// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_hal_rtos_stm32f4.c
 * @brief The STM32F4 register paths of hal/src/hal_rtos.c, on the host
 *
 * hal_rtos.c writes the STM32F4's registers at their real addresses
 * (0x40000000-0x40023FFF) through a macro the file defines itself. To run it
 * here, this test maps ordinary read-write memory at those addresses and
 * includes the source, compiled as the Cortex-M4 firmware compiles it
 * (EOS_MCU_STM32F4, not hosted). Where the window cannot be mapped (an OS
 * that keeps the low 4 GiB unmapped, as macOS does), the test says so and
 * passes without checking anything.
 */

/* mmap's MAP_ANONYMOUS, whatever -std the build picks. */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>

#include <eos/hal.h>

/* Compile hal_rtos.c's body, as the firmware build does. hal.h, already
 * included above, decided this from the host; the include guard keeps the
 * second inclusion inside hal_rtos.c from changing it back. */
#undef EOS_HAL_HOSTED
#define EOS_HAL_HOSTED 0
#define EOS_MCU_STM32F4 1

#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#endif

/* hal_rtos.c's registrar hands its table to hal_common.c, not linked here. */
void eos_hal_register_backend(const eos_hal_backend_t *backend) { (void)backend; }

#include "../hal/src/hal_rtos.c"

#ifdef _WIN32
#include <eos/eos_windows.h>
#else
#include <sys/mman.h>
#endif

#define PERIPH_BASE 0x40000000UL
#define PERIPH_SIZE 0x24000UL      /* TIM2 .. RCC and FLASH, 0x40023FFF */

static int passed = 0;
#define PASS(name) do { printf("  [PASS] %s\n", name); passed++; } while (0)

static volatile uint32_t *reg(uint32_t addr)
{
    return (volatile uint32_t *)(uintptr_t)addr;
}

static int map_peripherals(void)
{
#ifdef _WIN32
    void *p = VirtualAlloc((void *)PERIPH_BASE, PERIPH_SIZE,
                           MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    return p == (void *)PERIPH_BASE;
#else
    void *p = mmap((void *)PERIPH_BASE, PERIPH_SIZE, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return 0;
    if (p != (void *)PERIPH_BASE) {
        munmap(p, PERIPH_SIZE);   /* the hint was not honoured */
        return 0;
    }
    return 1;
#endif
}

#define GPIOA_BSRR 0x40020018U
#define GPIOE_BSRR 0x40021018U
#define GPIOA_MODER 0x40020000U
#define GPIOE_MODER 0x40021000U

/* PE3 is the Discovery board's accelerometer chip select (board header:
 * SPI1_CS_ACCEL = PIN(4, 3)). Driving it through the HAL must touch port E,
 * not PA3, which is the debug USART's RX pin. */
static void test_port_e_pin_drives_gpioe(void)
{
    *reg(GPIOA_MODER) = 0;
    *reg(GPIOE_MODER) = 0;
    *reg(GPIOA_BSRR) = 0;
    *reg(GPIOE_BSRR) = 0;

    eos_gpio_config_t cfg = { .pin = (4U << 8) | 3U, .mode = EOS_GPIO_OUTPUT };
    assert(rtos_gpio_init(&cfg) == 0);
    rtos_gpio_write(cfg.pin, false);

    assert(*reg(GPIOE_MODER) == (1U << 6));        /* PE3 output */
    assert(*reg(GPIOE_BSRR) == (1U << (3 + 16)));  /* PE3 reset */
    assert(*reg(GPIOA_MODER) == 0);
    assert(*reg(GPIOA_BSRR) == 0);
    PASS("a port E pin drives GPIOE, not GPIOA");
}

int main(void)
{
    printf("=== EoS: hal_rtos STM32F4 register paths ===\n");
    if (!map_peripherals()) {
        printf("  [SKIP] cannot map 0x%08lX on this host\n", PERIPH_BASE);
        return 0;
    }
    test_port_e_pin_drives_gpioe();
    printf("=== %d passed ===\n", passed);
    return 0;
}
