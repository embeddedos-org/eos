// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_hal_esp32_sleep_timer.c
 * @brief ESP32 sleep wake-up timer arming (hal/src/hal_esp32/hal_esp32_sleep.c)
 *
 * arm_timer() converts the requested sleep in microseconds to RTC slow-clock
 * ticks and refuses a target past the RTC timer's 48 bits. The conversion
 * multiplied the microseconds by the clock rate in 64 bits, which wraps for
 * a sleep longer than about 3.9 years at 150 kHz: a 3.9-year sleep was armed
 * for 2 ticks, and UINT64_MAX or 200 years for a wrapped, shorter time
 * instead of being refused.
 *
 * Runs on the host against fake RTC registers, as test_esp32_adc_cal.c does.
 */

#include <stdint.h>
#include <stdio.h>

static uint32_t fake_rtc[0x100 / 4];
static uint32_t fake_unmodelled_reg;

static uint32_t *fake_reg(uint32_t addr)
{
    uint32_t i = (addr - 0x3FF48000U) / 4U;
    return i < sizeof fake_rtc / sizeof fake_rtc[0] ? &fake_rtc[i]
                                                    : &fake_unmodelled_reg;
}

#define ESP32_REG32(addr) (*fake_reg(addr))

/* RTC slow memory is a linker section of the ESP32 image; on the host it is
 * ordinary memory. Including the board header first lets its include guard
 * keep this definition when the source includes it again. */
#include "board_esp32.h"
#undef EOS_ESP32_RTC_NOINIT
#define EOS_ESP32_RTC_NOINIT

#include "../hal/src/hal_esp32/hal_esp32_sleep.c"

/* The board functions the sleep source calls. CCOUNT advances on every read
 * so the RTC timer's bounded wait for TIME_VALID ends. */
static uint32_t s_ccount;
uint32_t eos_esp32_ccount(void) { return s_ccount += 1000U; }
uint32_t eos_esp32_irq_save(void) { return 0; }
void eos_esp32_irq_restore(uint32_t ps) { (void)ps; }
void esp32_clock_to_pll(uint32_t cpu_mhz) { (void)cpu_mhz; }
void esp32_clock_to_xtal(void) {}

#define SLOW_HZ 150000U
#define RTC_NOW 1000U

static void reset(void)
{
    for (size_t i = 0; i < sizeof fake_rtc / sizeof fake_rtc[0]; i++) fake_rtc[i] = 0;
    fake_rtc[(RTC_CNTL_TIME0 - 0x3FF48000U) / 4U] = RTC_NOW;
    /* A measured slow clock, as RTC memory keeps it across deep sleep. */
    s_slow_hz = SLOW_HZ;
    s_slow_hz_check = s_slow_hz ^ SLOW_HZ_TAG;
}

static uint64_t armed_target(void)
{
    return ((uint64_t)fake_rtc[(RTC_CNTL_SLP_TIMER1 - 0x3FF48000U) / 4U] << 32) |
           fake_rtc[(RTC_CNTL_SLP_TIMER0 - 0x3FF48000U) / 4U];
}

int main(void)
{
    int bad = 0;

    /* One second is SLOW_HZ ticks from now. */
    reset();
    if (arm_timer(1000000U) != 0 || armed_target() != RTC_NOW + SLOW_HZ) {
        printf("FAIL 1 s: rc or target %llu\n", (unsigned long long)armed_target());
        bad++;
    }

    /* A sleep whose us * hz passes 2^64 (just over 3.9 years) still fits
     * the timer and is armed for its real length. */
    uint64_t wrap_us = UINT64_MAX / SLOW_HZ + 1U;
    reset();
    if (arm_timer(wrap_us) != 0 ||
        armed_target() != RTC_NOW + wrap_us / 1000000U * SLOW_HZ +
                          wrap_us % 1000000U * SLOW_HZ / 1000000U) {
        printf("FAIL %llu us: armed for %llu ticks\n", (unsigned long long)wrap_us,
               (unsigned long long)(armed_target() - RTC_NOW));
        bad++;
    }

    /* The longest sleep the 48-bit timer holds is armed... */
    uint64_t max_ticks = ((uint64_t)1 << 48) - 1U - RTC_NOW;
    uint64_t max_us = max_ticks / SLOW_HZ * 1000000U;
    reset();
    if (arm_timer(max_us) != 0) {
        printf("FAIL %llu us (fits 48 bits) refused\n", (unsigned long long)max_us);
        bad++;
    }

    /* ...and anything longer is refused, however long. */
    const uint64_t too_long[] = {
        max_us + 1000000U,
        200ULL * 365U * 24U * 3600U * 1000000U, /* 200 years */
        UINT64_MAX,
    };
    for (size_t i = 0; i < sizeof too_long / sizeof too_long[0]; i++) {
        reset();
        int rc = arm_timer(too_long[i]);
        if (rc != -1) {
            printf("FAIL %llu us: rc %d, armed for %llu ticks\n",
                   (unsigned long long)too_long[i], rc,
                   (unsigned long long)(armed_target() - RTC_NOW));
            bad++;
        }
    }

    printf("%s: %d failures\n", bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
