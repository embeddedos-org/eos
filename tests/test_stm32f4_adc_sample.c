// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * STM32F4 ADC: the internal channels are sampled long enough.
 *
 * The driver source is #included with the ADC registers in ordinary memory.
 */

#include <stdint.h>
#include <stdio.h>

static uint32_t adc_regs[32];
static uint32_t common_regs[4];
#define ADC1_BASE  ((uintptr_t)adc_regs)
#define ADC_COMMON ((uintptr_t)common_regs)
#include "../hal/src/hal_stm32f4/hal_stm32f4_adc.c"

void eos_stm32f4_rcc_enable_apb2(uint32_t periph_mask) { (void)periph_mask; }

static int failed;
#define CHECK(cond) do { \
    if (!(cond)) { printf("[FAIL] line %d: %s\n", __LINE__, #cond); failed++; } \
} while (0)

/* Clock cycles for each value of a sample time field. */
static const uint32_t cycles[8] = { 3, 15, 28, 56, 84, 112, 144, 480 };

static uint32_t sample_ns(uint8_t channel)
{
    eos_stm32f4_adc_init();
    ADC1->SMPR1 = 0;
    ADC1->SMPR2 = 0;
    ADC1->SR = ADC_SR_EOC;
    (void)eos_stm32f4_adc_read(channel);
    uint32_t field = channel < 10
        ? (ADC1->SMPR2 >> (channel * 3)) & 7U
        : (ADC1->SMPR1 >> ((channel - 10) * 3)) & 7U;
    return cycles[field] * 1000U / 21U;   /* 21 MHz, see eos_stm32f4_adc_init() */
}

int main(void)
{
    CHECK(sample_ns(16) >= 10000U);   /* temperature sensor */
    CHECK(sample_ns(17) >= 10000U);   /* internal reference */
    CHECK(sample_ns(18) >= 5000U);    /* battery */
    CHECK(sample_ns(0) == 4000U);     /* pins: unchanged */
    CHECK(sample_ns(9) == 4000U);
    CHECK(sample_ns(15) == 4000U);

    (void)eos_stm32f4_adc_read_temperature();
    CHECK((ADC1->SQR3 & 0x1FU) == 16U);

    printf("%s\n", failed ? "=== FAILED ===" : "=== ALL PASSED ===");
    return failed ? 1 : 0;
}
