// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * STM32F4 I2C: a transfer that fails gives the bus back.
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
    uint8_t buf[4] = { 1, 2, 3, 4 };

    /* No device answers the address: START goes out, ADDR never comes. */
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB | I2C_SR1_AF;
    CHECK(eos_stm32f4_i2c_write(0x50, buf, 4) == -1);
    CHECK(I2C1->CR1 & I2C_CR1_STOP);
    CHECK(!(I2C1->SR1 & I2C_SR1_AF));
    CHECK(I2C1->CR1 & I2C_CR1_PE);

    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB | I2C_SR1_AF;
    CHECK(eos_stm32f4_i2c_read(0x50, buf, 4) == -1);
    CHECK(I2C1->CR1 & I2C_CR1_STOP);
    CHECK(!(I2C1->SR1 & I2C_SR1_AF));

    /* The device stops answering in the middle of the data. */
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB | I2C_SR1_ADDR;
    CHECK(eos_stm32f4_i2c_write(0x50, buf, 4) == -1);
    CHECK(I2C1->CR1 & I2C_CR1_STOP);
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB | I2C_SR1_ADDR;
    CHECK(eos_stm32f4_i2c_read(0x50, buf, 4) == -1);
    CHECK(I2C1->CR1 & I2C_CR1_STOP);

    /* The bus is held by someone else: no START, so no STOP either. */
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = 0;
    CHECK(eos_stm32f4_i2c_write(0x50, buf, 4) == -1);
    CHECK(!(I2C1->CR1 & (I2C_CR1_START | I2C_CR1_STOP)));

    /* A transfer that works still ends with one STOP. */
    I2C1->CR1 = I2C_CR1_PE;
    I2C1->SR1 = I2C_SR1_SB | I2C_SR1_ADDR | I2C_SR1_TXE | I2C_SR1_BTF;
    CHECK(eos_stm32f4_i2c_write(0x50, buf, 4) == 4);
    CHECK(I2C1->CR1 & I2C_CR1_STOP);

    printf("%s\n", failed ? "=== FAILED ===" : "=== ALL PASSED ===");
    return failed ? 1 : 0;
}
