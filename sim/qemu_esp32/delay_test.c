// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/**
 * @file delay_test.c
 * @brief eos_delay_ms() waits on the ESP32, before any scheduler runs.
 *
 * Times the HAL call with the CPU cycle counter. The lower bound is the
 * contract; the upper bound is loose because a CI host can stall QEMU.
 * Prints "DELAY TEST PASSED" or "DELAY TEST FAILED".
 */
#include <stdbool.h>
#include <stdint.h>
#include "eos/hal.h"
#include "board_esp32.h"

#define CYCLES_PER_MS (EOS_ESP32_CPU_MHZ * 1000U)

static bool check_delay(uint32_t ms, uint32_t max_ms)
{
    uint32_t t0 = eos_esp32_ccount();
    eos_delay_ms(ms);
    uint32_t cycles = eos_esp32_ccount() - t0;
    bool ok = cycles >= ms * CYCLES_PER_MS && cycles <= max_ms * CYCLES_PER_MS;
    eos_esp32_console_puts("CHECK eos_delay_ms(");
    eos_esp32_console_put_u32(ms);
    eos_esp32_console_puts(") took us ");
    eos_esp32_console_put_u32(cycles / EOS_ESP32_CPU_MHZ);
    eos_esp32_console_puts(ok ? "  PASS\n" : "  FAIL\n");
    return ok;
}

int main(void)
{
    bool ok = eos_hal_init() == 0;
    ok = check_delay(0, 50) && ok;
    ok = check_delay(1, 200) && ok;
    ok = check_delay(250, 2000) && ok;
    eos_esp32_console_puts(ok ? "DELAY TEST PASSED\n" : "DELAY TEST FAILED\n");
    for (;;) {
    }
}
