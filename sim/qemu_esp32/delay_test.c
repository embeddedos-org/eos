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
 * delay that compared the two would end early. The task times itself with the
 * RTC timer, which both CPUs share.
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
#define MIN_ROUNDS     10U   /* rounds that saw the task on CPU 1 */

static eos_task_handle_t s_delayer;
static volatile bool s_skewed, s_go, s_started, s_done;
static volatile bool s_seen_on_0;
static volatile uint32_t s_rtc_ticks;   /* what the moved delay took */
static uint32_t s_rtc_want;             /* MOVED_DELAY_MS in RTC ticks */
static bool s_ok;

/* The RTC timer and this CPU's counter at the same moment, to 0.1 ms: a pair
 * that a host stall pulled apart is read again. */
static uint64_t read_both(uint32_t *ccount)
{
    uint64_t rtc;
    do {
        *ccount = eos_esp32_ccount();
        rtc = eos_esp32_rtc_time();
    } while (eos_esp32_ccount() - *ccount > CYCLES_PER_MS / 10U);
    return rtc;
}

/* The RTC clock is an RC oscillator, so its rate is measured. Before the
 * kernel starts, on CPU 0. How long the wait in between is does not matter. */
static void measure_rtc_rate(void)
{
    uint32_t c0, c1;
    uint64_t r0 = read_both(&c0);
    eos_delay_ms(250);
    uint64_t r1 = read_both(&c1);
    s_rtc_want = (uint32_t)((r1 - r0) * MOVED_DELAY_MS * CYCLES_PER_MS / (c1 - c0));
}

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

/* eos_esp32_rtc_time() gives up after 1 ms on this CPU's counter and then
 * returns an old value, which a move to the other counter would look like. */
static uint64_t rtc_time_unmoved(void)
{
    uint32_t ps = eos_esp32_irq_save();
    uint64_t rtc = eos_esp32_rtc_time();
    eos_esp32_irq_restore(ps);
    return rtc;
}

static void delay_task(void *arg)
{
    (void)arg;
    while (!s_go) {
    }
    s_started = true;
    uint64_t t0 = rtc_time_unmoved();
    eos_delay_ms(MOVED_DELAY_MS);
    s_rtc_ticks = (uint32_t)(rtc_time_unmoved() - t0);
    s_done = true;
    for (;;) eos_task_delay_ms(1000);
}

/* The delay starts on CPU 0. Once it has been seen there, each round moves it
 * to CPU 1, waits until it runs there, and moves it back for the rest of the
 * tick. The two moves are unevenly spaced: with one a tick, a delay that a
 * move cuts short starts its next millisecond in step with the tick and
 * loses almost nothing. A delay that never ends hangs here, and run.sh's
 * timeout fails the run. */
static void mover_task(void *arg)
{
    (void)arg;
    bool ok = s_ok;
    uint32_t rounds = 0;
    while (!s_skewed) eos_task_delay_ms(1);

    s_go = true;
    while (!s_seen_on_0 && !s_done) eos_task_delay_ms(1);
    while (!s_done) {
        ok = eos_task_set_core_mask(s_delayer, 2U) == EOS_KERN_OK && ok;
        bool on_1 = false;
        while (!on_1 && !s_done) on_1 = eos_task_get_cpu(s_delayer) == 1;
        if (on_1) rounds++;
        ok = eos_task_set_core_mask(s_delayer, 1U) == EOS_KERN_OK && ok;
        eos_task_delay_ms(1);
    }
    /* 1 % for the measured rate. */
    ok = ok && s_seen_on_0 && rounds >= MIN_ROUNDS && s_rtc_ticks >= s_rtc_want - s_rtc_want / 100U;
    eos_esp32_console_puts("CHECK eos_delay_ms(");
    eos_esp32_console_put_u32(MOVED_DELAY_MS);
    eos_esp32_console_puts(") ran on CPU 1 in rounds ");
    eos_esp32_console_put_u32(rounds);
    eos_esp32_console_puts(s_seen_on_0 ? "" : ", NOT seen on CPU 0");
    eos_esp32_console_puts(", took RTC ticks ");
    eos_esp32_console_put_u32(s_rtc_ticks);
    eos_esp32_console_puts(" of ");
    eos_esp32_console_put_u32(s_rtc_want);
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
    measure_rtc_rate();
    ok = start_moved_delay(ok);   /* returns only if the kernel did not start */
#endif
    eos_esp32_console_puts(ok ? "DELAY TEST PASSED\n" : "DELAY TEST FAILED\n");
    for (;;) {
    }
}
