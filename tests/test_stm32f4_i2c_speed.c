// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * STM32F4 I2C: clock settings for standard and fast mode.
 *
 * The driver source is #included with the I2C1 registers in ordinary memory.
 * Status flags are set beforehand and the control bits are read afterwards.
 */

#include <stdint.h>
#include <stdio.h>

static uint32_t regs[16];
#define I2C1_BASE ((uintptr_t)regs)
#include "../hal/src/hal_stm32f4/hal_stm32f4_i2c.c"

void eos_stm32f4_rcc_enable_apb1(uint32_t periph_mask) { (void)periph_mask; }
uint32_t eos_stm32f4_rcc_get_apb1clk(void) { return 42000000U; }

static int failed;
#define CHECK(cond) do { \
    if (!(cond)) { printf("[FAIL] line %d: %s\n", __LINE__, #cond); failed++; } \
} while (0)

int main(void)
{
    /* Standard mode at 42 MHz: 42e6 / (2 * 100e3) = 210. */
    CHECK(eos_stm32f4_i2c_init(100000) == 0);
    CHECK(I2C1->CCR == 210U);
    CHECK(I2C1->TRISE == 43U);
    CHECK(I2C1->CR1 == I2C_CR1_PE);

    /* Fast mode: 42e6 / (3 * 400e3) = 35, F/S bit set, 300 ns rise time. */
    CHECK(eos_stm32f4_i2c_init(400000) == 0);
    CHECK(I2C1->CCR == (I2C_CCR_FS | 35U));
    CHECK(I2C1->TRISE == 13U);
    /* Clock low for 2 * CCR cycles: at least the 1300 ns fast mode needs. */
    CHECK(2U * (I2C1->CCR & I2C_CCR_MASK) * 1000U / 42U >= 1300U);

    /* Never faster than asked. */
    CHECK(eos_stm32f4_i2c_init(99000) == 0);
    CHECK(42000000U / (2U * I2C1->CCR) <= 99000U);

    /* Speeds the peripheral cannot do. 0 used to divide by zero. */
    CHECK(eos_stm32f4_i2c_init(0) == -1);
    CHECK(eos_stm32f4_i2c_init(1000000) == -1);
    CHECK(eos_stm32f4_i2c_init(1000) == -1);

    printf("%s\n", failed ? "=== FAILED ===" : "=== ALL PASSED ===");
    return failed ? 1 : 0;
}
