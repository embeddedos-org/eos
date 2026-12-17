// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_esp32_i2s.c
 * @brief ESP32 I2S audio (hal/src/hal_esp32/hal_esp32_i2s.c) on fake registers
 *
 * eos_audio_play() gives up when the transmit FIFO stops draining, after
 * twice the buffer's playing time plus 10 ms. It measured that as
 * `ccount - t0 > limit` with the limit clamped to UINT32_MAX cycles: for a
 * buffer of more than about 9 s (17.9 s of CCOUNT at 240 MHz, halved), the
 * 32-bit difference can never exceed the clamped limit, so a stalled I2S
 * hung the caller forever instead of returning -1.
 *
 * The fake INT_RAW never reports TX_PUT_DATA, as on a stalled transmitter.
 * Register accesses are counted and the suite aborts after far more of them
 * than a bounded wait makes, so the old behaviour fails instead of hanging.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 0x3FF4F000 .. 0x3FF4FFFF covers I2S0. */
static uint32_t fake_i2s[0x1000 / 4];
static uint32_t fake_unmodelled_reg;
static unsigned long fake_accesses;

static uint32_t *fake_reg(uint32_t addr)
{
    if (++fake_accesses > 50000000UL) {
        printf("[FAIL] register polled without end (timeout never fired)\n");
        exit(1);
    }
    uint32_t i = (addr - 0x3FF4F000U) / 4U;
    return i < sizeof fake_i2s / sizeof fake_i2s[0] ? &fake_i2s[i]
                                                    : &fake_unmodelled_reg;
}

#undef EOS_ENABLE_AUDIO
#define EOS_ENABLE_AUDIO 1
#define ESP32_REG32(addr) (*fake_reg(addr))
#define EOS_ESP32_CPU_MHZ 240U
#include "../hal/src/hal_esp32/hal_esp32_i2s.c"

/* ---- Stubs for the backend and board calls hal_esp32_i2s.c makes ---- */

static uint32_t fake_ccount;
static uint32_t ccount_step;

uint32_t eos_esp32_ccount(void) { return fake_ccount += ccount_step; }
int esp32_pin_route_output(uint16_t pin, uint32_t signal) { (void)pin; (void)signal; return 0; }
int esp32_pin_route_input(uint16_t pin, uint32_t signal) { (void)pin; (void)signal; return 0; }

static int tests_passed = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void start(void)
{
    static const eos_audio_config_t cfg = {
        .id = 0, .sample_rate = 8000U, .channels = 2U, .format = EOS_AUDIO_FMT_PCM_16,
    };
    memset(fake_i2s, 0, sizeof fake_i2s);
    fake_accesses = 0;
    fake_ccount = 0;
    CHECK(eos_audio_init(&cfg) == 0);
}

/* Play @p seconds of 8 kHz stereo into a transmitter that never drains. */
static int play_stalled(uint32_t seconds)
{
    size_t len = (size_t)seconds * 8000U * 2U * 2U;   /* frames * 2 ch * 2 bytes */
    uint8_t *buf = calloc(len, 1);
    CHECK(buf != NULL);
    int rc = eos_audio_play(0, buf, len);
    free(buf);
    return rc;
}

static void test_short_buffer_stall_times_out(void)
{
    start();
    ccount_step = 1000000U;            /* ~4 ms of CCOUNT per poll */
    CHECK(play_stalled(1) == -1);
    printf("[PASS] stalled play of a 1 s buffer times out\n");
    tests_passed++;
}

static void test_long_buffer_stall_times_out(void)
{
    start();
    ccount_step = 0x10000000U;         /* ~1.1 s of CCOUNT per poll */
    CHECK(play_stalled(20) == -1);
    /* The limit is about 40 s; it must not fire much before that either. */
    CHECK(fake_accesses > 2U * 30U);
    printf("[PASS] stalled play of a 20 s buffer times out\n");
    tests_passed++;
}

int main(void)
{
    printf("=== EoS ESP32 I2S Tests ===\n");
    test_short_buffer_stall_times_out();
    test_long_buffer_stall_times_out();
    printf("=== ALL ESP32 I2S TESTS PASSED (%d/2) ===\n", tests_passed);
    return 0;
}
