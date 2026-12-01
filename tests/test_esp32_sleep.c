// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * ESP32 sleep failure paths (hal/src/hal_esp32/hal_esp32_sleep.c), on the
 * host against fake RTC_CNTL/UART0 registers.
 *
 * eos_esp32_deep_sleep_us() masked interrupts, discarded the saved state,
 * and returned -1 without restoring it when the timer could not be armed or
 * the sleep was rejected; a rejected sleep also left the CPU on the 40 MHz
 * crystal. Every failure is a return to the caller, so each must leave the
 * interrupt state and the clock as it found them, as light sleep does.
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* 0x3FF40000 .. 0x3FF4FFFF covers UART0 and RTC_CNTL. */
static uint32_t fake_regs[0x10000 / 4];
static uint32_t fake_unmodelled_reg;

static uint32_t *fake_reg(uint32_t addr)
{
    uint32_t i = (addr - 0x3FF40000U) / 4U;
    return i < sizeof fake_regs / sizeof fake_regs[0] ? &fake_regs[i]
                                                      : &fake_unmodelled_reg;
}

#define ESP32_REG32(addr) (*fake_reg(addr))
#define EOS_ESP32_CPU_MHZ 240U
#include "board_esp32.h"
/* Plain statics on the host: no .rtc.noinit section here. */
#undef EOS_ESP32_RTC_NOINIT
#define EOS_ESP32_RTC_NOINIT
#include "../hal/src/hal_esp32/hal_esp32_sleep.c"

/* ---- Stubs for the board calls hal_esp32_sleep.c needs ---- */

static int irq_masked = 0;
static int on_pll = 1;
static uint32_t fake_ccount = 0;

uint32_t eos_esp32_irq_save(void) { int was = irq_masked; irq_masked = 1; return (uint32_t)was; }
void eos_esp32_irq_restore(uint32_t ps) { irq_masked = (int)ps; }
uint32_t eos_esp32_ccount(void) { return fake_ccount += 1000U; }
void esp32_clock_to_pll(uint32_t cpu_mhz) { assert(cpu_mhz == EOS_ESP32_CPU_MHZ); on_pll = 1; }
void esp32_clock_to_xtal(void) { on_pll = 0; }

static void reset_fakes(void)
{
    memset(fake_regs, 0, sizeof fake_regs);
    irq_masked = 0;
    on_pll = 1;
    /* A measured slow clock, so arm_timer() has a rate to use. */
    s_slow_hz = 150000U;
    s_slow_hz_check = s_slow_hz ^ SLOW_HZ_TAG;
}

static void test_deep_sleep_unarmable_timer_restores_interrupts(void)
{
    reset_fakes();
    assert(eos_esp32_deep_sleep_us(0) == -1);   /* arm_timer() refuses 0 us */
    assert(irq_masked == 0);
    assert(on_pll == 1);
    printf("[PASS] deep sleep: unarmable timer returns with interrupts restored\n");
}

static void test_deep_sleep_rejected_restores_interrupts_and_pll(void)
{
    reset_fakes();
    REG32(RTC_CNTL_INT_RAW) = SLP_REJECT_INT;   /* the sleep machine refuses */
    assert(eos_esp32_deep_sleep_us(1000000U) == -1);
    assert(irq_masked == 0);
    assert(on_pll == 1);
    printf("[PASS] deep sleep: rejected sleep restores interrupts and the PLL\n");
}

/* A caller that already had interrupts masked keeps them masked. */
static void test_deep_sleep_failure_preserves_masked_caller(void)
{
    reset_fakes();
    irq_masked = 1;
    assert(eos_esp32_deep_sleep_us(0) == -1);
    assert(irq_masked == 1);
    printf("[PASS] deep sleep: failure keeps a masked caller masked\n");
}

int main(void)
{
    printf("=== EoS ESP32 Sleep Tests ===\n");
    test_deep_sleep_unarmable_timer_restores_interrupts();
    test_deep_sleep_rejected_restores_interrupts_and_pll();
    test_deep_sleep_failure_preserves_masked_caller();
    printf("=== ALL ESP32 SLEEP TESTS PASSED (3/3) ===\n");
    return 0;
}
