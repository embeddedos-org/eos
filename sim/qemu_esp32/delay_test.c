// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/**
 * @file delay_test.c
 * @brief eos_delay_ms() waits on the ESP32, before any scheduler runs.
 *
 * Times the HAL call with the CPU cycle counter. The lower bound is the
 * contract; the upper bound is loose because a CI host can stall QEMU. One
 * delay is longer than that counter's wrap; the RTC timer times it.
 *
 * Built with -DEOS_SMP_CORES=2 it then starts the kernel and moves a task
 * that sits in eos_delay_ms() between the CPUs about twice a tick. Each
 * CPU has its own cycle counter, so CPU 1's is first set far from CPU 0's: a
 * delay that compared the two would end early. CPU 0's counter times it.
 *
 * Prints "DELAY TEST PASSED" or "DELAY TEST FAILED".
 */
#include <stdbool.h>
#include <stdint.h>
#include "eos/hal.h"
#include "eos/kernel.h"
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

#if EOS_SMP_CORES > 1
#define MOVED_DELAY_MS 500U
#define CCOUNT_SKEW    0x40000000U

static eos_task_handle_t s_delayer;
static volatile bool s_skewed, s_go, s_started, s_done;
static volatile bool s_seen_on_0, s_seen_on_1;
static bool s_ok;

/* On CPU 1: moves its cycle counter and its tick deadline by the same
 * amount, so its tick goes on as before. Not close to the deadline: writing
 * CCOMPARE0 would clear a tick that is already pending. */
static void skew_task(void *arg)
{
    (void)arg;
    uint32_t cmp, cc, ps = eos_esp32_irq_save();
    for (;;) {
        __asm volatile ("rsr.ccompare0 %0" : "=a" (cmp));
        cc = eos_esp32_ccount();
        if ((int32_t)(cmp - cc) > (int32_t)(CYCLES_PER_MS / 10U)) break;
        eos_esp32_irq_restore(ps);
        ps = eos_esp32_irq_save();
    }
    cc += CCOUNT_SKEW;
    cmp += CCOUNT_SKEW;
    __asm volatile ("wsr.ccount %0\n\twsr.ccompare0 %1\n\tesync" :: "a" (cc), "a" (cmp));
    eos_esp32_irq_restore(ps);
    s_skewed = true;
    /* The mover keeps the delay off CPU 0 while it runs there, so only this
     * CPU can see it on that one. */
    while (!s_started) eos_task_delay_ms(1);
    while (!s_seen_on_0 && !s_done) s_seen_on_0 = eos_task_get_cpu(s_delayer) == 0;
    for (;;) eos_task_delay_ms(1000);
}

static void delay_task(void *arg)
{
    (void)arg;
    while (!s_go) {
    }
    s_started = true;
    eos_delay_ms(MOVED_DELAY_MS);
    s_done = true;
    for (;;) eos_task_delay_ms(1000);
}

/* On CPU 0, which it needs so that both its readings use one counter. The
 * delay starts on CPU 0. Once it has been seen there, each round moves it to
 * CPU 1, waits until it runs there, and moves it back for the rest of the
 * tick. The two moves are unevenly spaced: with one a tick, a delay that a
 * move cuts short starts its next millisecond in step with the tick and
 * loses almost nothing. */
static void mover_task(void *arg)
{
    (void)arg;
    bool ok = s_ok;
    uint32_t moves = 0;
    const uint32_t limit = 10000U * CYCLES_PER_MS;
    while (!s_skewed) eos_task_delay_ms(1);

    uint64_t rtc0 = eos_esp32_rtc_time();
    uint32_t t0 = eos_esp32_ccount();
    s_go = true;
    while (!s_seen_on_0 && !s_done && eos_esp32_ccount() - t0 < limit) eos_task_delay_ms(1);
    while (!s_done && eos_esp32_ccount() - t0 < limit) {
        ok = eos_task_set_core_mask(s_delayer, 2U) == EOS_KERN_OK && ok;
        bool on_1 = false;
        while (!on_1 && !s_done && eos_esp32_ccount() - t0 < limit) {
            on_1 = eos_task_get_cpu(s_delayer) == 1;
        }
        s_seen_on_1 = s_seen_on_1 || on_1;
        ok = eos_task_set_core_mask(s_delayer, 1U) == EOS_KERN_OK && ok;
        moves += 2U;
        eos_task_delay_ms(1);
    }
    uint32_t cycles = eos_esp32_ccount() - t0;
    /* QEMU can lose a tick when its host stalls; the next one then comes
     * after the counter's wrap, and cycles reads 17.9 s too little. 2000000
     * RTC ticks are over 10 s at any rate that clock can have. */
    if (eos_esp32_rtc_time() - rtc0 > 2000000U) cycles = UINT32_MAX;
    ok = ok && s_done && s_seen_on_0 && s_seen_on_1 && cycles >= MOVED_DELAY_MS * CYCLES_PER_MS;
    eos_esp32_console_puts("CHECK eos_delay_ms(");
    eos_esp32_console_put_u32(MOVED_DELAY_MS);
    eos_esp32_console_puts(") moved ");
    eos_esp32_console_put_u32(moves);
    eos_esp32_console_puts(" times");
    eos_esp32_console_puts(s_seen_on_0 && s_seen_on_1 ? ", ran on both CPUs" : ", NOT seen on both CPUs");
    eos_esp32_console_puts(", took us ");
    eos_esp32_console_put_u32(cycles / EOS_ESP32_CPU_MHZ);
    eos_esp32_console_puts(ok ? "  PASS\n" : "  FAIL\n");
    eos_esp32_console_puts(ok ? "DELAY TEST PASSED\n" : "DELAY TEST FAILED\n");
    for (;;) eos_task_delay_ms(1000);
}

static bool start_moved_delay(bool ok)
{
    s_ok = ok;
    if (eos_kernel_init() != EOS_KERN_OK) return false;
    /* 0 is the highest priority: the busy delay must not starve the others. */
    int skew = eos_task_create("skew", skew_task, NULL, 3, 1024);
    int mover = eos_task_create("mover", mover_task, NULL, 3, 2048);
    int delayer = eos_task_create("delay", delay_task, NULL, 5, 1024);
    if (skew < 0 || mover < 0 || delayer < 0) return false;
    s_delayer = (eos_task_handle_t)delayer;
    if (eos_task_set_core_mask((eos_task_handle_t)skew, 2U) != EOS_KERN_OK) return false;
    if (eos_task_set_core_mask(s_delayer, 1U) != EOS_KERN_OK) return false;
    if (eos_task_set_core_mask((eos_task_handle_t)mover, 1U) != EOS_KERN_OK) return false;
    eos_kernel_start();
    return false;   /* does not return */
}
#endif

#if EOS_SMP_CORES == 1
/* Longer than the cycle counter's wrap (17.9 s at 240 MHz), so the RTC timer
 * times it. That clock is an RC oscillator of about 150 kHz, and measuring it
 * here goes wrong when a CI host stalls QEMU. So the check is coarse: 18 s of
 * ticks at 100 kHz, 12 s at 150 kHz. A delay that loses the wrap ends after
 * 0.1 s; the checks above are the exact ones. */
static bool check_wrap(void)
{
    uint64_t t0 = eos_esp32_rtc_time();
    eos_delay_ms(18000U);
    uint32_t ticks = (uint32_t)(eos_esp32_rtc_time() - t0);
    bool ok = ticks >= 18000U * 100U;
    eos_esp32_console_puts("CHECK eos_delay_ms(18000) took RTC ticks ");
    eos_esp32_console_put_u32(ticks);
    eos_esp32_console_puts(ok ? "  PASS\n" : "  FAIL\n");
    return ok;
}
#endif

int main(void)
{
    bool ok = eos_hal_init() == 0;
    ok = check_delay(0, 50) && ok;
    ok = check_delay(1, 200) && ok;
    ok = check_delay(250, 2000) && ok;
#if EOS_SMP_CORES == 1
    ok = check_wrap() && ok;
#else
    ok = start_moved_delay(ok);   /* returns only if the kernel did not start */
#endif
    eos_esp32_console_puts(ok ? "DELAY TEST PASSED\n" : "DELAY TEST FAILED\n");
    for (;;) {
    }
}
