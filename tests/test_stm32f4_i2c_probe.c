// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * STM32F4 I2C: an empty write reports whether a device answered.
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
    uint8_t buf[2] = { 1, 2 };

    /* The address was acknowledged. No data byte follows, so BTF stays 0. */
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB | I2C_SR1_ADDR | I2C_SR1_TXE;
    CHECK(eos_stm32f4_i2c_write(0x50, buf, 0) == 0);
    CHECK(I2C1->CR1 & I2C_CR1_STOP);
    CHECK(I2C1->DR == (0x50U << 1));

    /* Nobody there. */
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB;
    CHECK(eos_stm32f4_i2c_write(0x51, buf, 0) == -1);

    /* With data the driver still waits for the last byte to go out. */
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB | I2C_SR1_ADDR | I2C_SR1_TXE;
    CHECK(eos_stm32f4_i2c_write(0x50, buf, 2) == -1);
    I2C1->SR1 |= I2C_SR1_BTF;
    CHECK(eos_stm32f4_i2c_write(0x50, buf, 2) == 2);

    printf("%s\n", failed ? "=== FAILED ===" : "=== ALL PASSED ===");
    return failed ? 1 : 0;
}
