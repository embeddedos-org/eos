// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_hal_esp32_i2s_rate.c
 * @brief ESP32 I2S sample-rate divider (hal/src/hal_esp32/hal_esp32_i2s.c)
 *
 * MCLK = 160 MHz / (N + b/a) with 0 <= b < a <= 63. clkm() picked b/a by
 * rounding the fraction left over after N for each a, and skipped any a for
 * which it rounded up to a whole step (b == a). When the fraction is within
 * 1/126 of 1 that is every a, so b/a stayed 0/1 and the divider was N where
 * N + 1 was meant: 44659 Hz asked gave 48077 Hz, 7.6% fast.
 *
 * Runs every whole rate from 8 kHz to 48 kHz through eos_audio_init() and
 * eos_esp32_i2s_get_rate() against fake registers, as test_esp32_adc_cal.c
 * does for the ADC calibration.
 */

#include <stdint.h>
#include <stdio.h>

static uint32_t fake_i2s[0x100 / 4];
static uint32_t fake_unmodelled_reg;

static uint32_t *fake_reg(uint32_t addr)
{
    uint32_t i = (addr - 0x3FF4F000U) / 4U;
    return i < sizeof fake_i2s / sizeof fake_i2s[0] ? &fake_i2s[i]
                                                    : &fake_unmodelled_reg;
}

#define ESP32_REG32(addr) (*fake_reg(addr))
#ifndef EOS_ENABLE_AUDIO
#define EOS_ENABLE_AUDIO 1
#endif

#include "../hal/src/hal_esp32/hal_esp32_i2s.c"

#if EOS_ENABLE_AUDIO

/* The board functions eos_audio_init() calls. */
int esp32_pin_route_output(uint16_t pin, uint32_t signal) { (void)pin; (void)signal; return 0; }
int esp32_pin_route_input(uint16_t pin, uint32_t signal) { (void)pin; (void)signal; return 0; }
uint32_t eos_esp32_ccount(void) { return 0; }

/* The fractional divider has 6-bit a and b: the nearest b/a to any
 * fraction is within 1/64 of it, which at the fastest rate (N = 13) is
 * 0.12% of the rate. */
#define MAX_ERR_PPM 1200U

int main(void)
{
    int bad = 0;
    for (uint32_t rate = I2S_MIN_RATE; rate <= I2S_MAX_RATE; rate++) {
        eos_audio_config_t cfg = { .id = 0, .format = EOS_AUDIO_FMT_PCM_16,
                                   .channels = 2, .sample_rate = rate };
        if (eos_audio_init(&cfg) != 0) {
            printf("FAIL %u Hz: init refused\n", rate);
            return 1;
        }
        uint32_t got = eos_esp32_i2s_get_rate();
        uint32_t diff = got > rate ? got - rate : rate - got;
        if ((uint64_t)diff * 1000000U > (uint64_t)rate * MAX_ERR_PPM) {
            if (bad < 5) printf("FAIL %u Hz asked, %u Hz set\n", rate, got);
            bad++;
        }
    }
    printf("%s: %d rates outside %u ppm\n", bad ? "FAIL" : "PASS", bad, MAX_ERR_PPM);
    return bad != 0;
}

#else

int main(void) { printf("SKIP: needs EOS_ENABLE_AUDIO\n"); return 0; }

#endif
