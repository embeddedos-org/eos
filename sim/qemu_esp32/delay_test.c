// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/**
 * @file delay_test.c
 * @brief eos_delay_ms() waits on the ESP32, before any scheduler runs.
 *
 * Times the HAL call with the CPU cycle counter. The lower bound is the
 * contract; the upper bound is loose because a CI host can stall QEMU.
 *
 * Built with -DEOS_SMP_CORES=2 it then starts the kernel and moves a task
 * that sits in eos_delay_ms() between the CPUs twice a tick. Each CPU has
 * its own cycle counter, so CPU 1's is first set far from CPU 0's: a delay
 * that compared the two would end early. CPU 0's counter times it.
 *
 * Prints "DELAY TEST PASSED" or "DELAY TEST FAILED".
 */
#include <stdbool.h>
#include <stdint.h>
#include "eos/hal.h"
#include "board_esp32.h"
#if EOS_SMP_CORES > 1
#include "eos/kernel.h"
#endif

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
#define MOVED_DELAY_MS 200U
#define CCOUNT_SKEW    0x40000000U

static eos_task_handle_t s_delayer;
static volatile bool s_skewed, s_go, s_done;
static volatile bool s_seen_on_0, s_seen_on_1;
static bool s_ok;

/* On CPU 1: moves its cycle counter and its tick deadline by the same
 * amount, so its tick goes on as before. */
static void skew_task(void *arg)
{
    (void)arg;
    uint32_t cmp;
    uint32_t ps = eos_esp32_irq_save();
    __asm volatile ("rsr.ccompare0 %0" : "=a" (cmp));
    uint32_t cc = eos_esp32_ccount() + CCOUNT_SKEW;
    cmp += CCOUNT_SKEW;
    __asm volatile ("wsr.ccount %0\n\twsr.ccompare0 %1\n\tesync" :: "a" (cc), "a" (cmp));
    eos_esp32_irq_restore(ps);
    s_skewed = true;
    /* The mover keeps the delay off CPU 0 while it runs there, so only this
     * CPU can see it on that one. */
    for (;;) {
        s_seen_on_0 = s_seen_on_0 || eos_task_get_cpu(s_delayer) == 0;
        eos_task_delay_ms(1);
    }
}

static void delay_task(void *arg)
{
    (void)arg;
    while (!s_go) {
    }
    eos_delay_ms(MOVED_DELAY_MS);
    s_done = true;
    for (;;) eos_task_delay_ms(1000);
}

/* On CPU 0, which it needs so that both its readings use one counter. Two
 * moves a tick, unevenly spaced: with one, a delay that a move cuts short
 * starts its next millisecond in step with the tick and loses almost nothing. */
static void mover_task(void *arg)
{
    (void)arg;
    bool ok = s_ok;
    uint32_t moves = 0;
    while (!s_skewed) eos_task_delay_ms(1);

    uint32_t t0 = eos_esp32_ccount();
    s_go = true;
    while (!s_done && eos_esp32_ccount() - t0 < 5000U * CYCLES_PER_MS) {
        ok = eos_task_set_core_mask(s_delayer, 2U) == EOS_KERN_OK && ok;
        uint32_t t = eos_esp32_ccount();
        while (eos_esp32_ccount() - t < CYCLES_PER_MS / 4U) {
        }
        s_seen_on_1 = s_seen_on_1 || eos_task_get_cpu(s_delayer) == 1;
        ok = eos_task_set_core_mask(s_delayer, 1U) == EOS_KERN_OK && ok;
        moves += 2U;
        eos_task_delay_ms(1);
    }
    uint32_t cycles = eos_esp32_ccount() - t0;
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
    if (eos_task_set_core_mask((eos_task_handle_t)mover, 1U) != EOS_KERN_OK) return false;
    eos_kernel_start();
    return false;   /* does not return */
}
#endif

int main(void)
{
    bool ok = eos_hal_init() == 0;
    ok = check_delay(0, 50) && ok;
    ok = check_delay(1, 200) && ok;
    ok = check_delay(250, 2000) && ok;
#if EOS_SMP_CORES > 1
    ok = start_moved_delay(ok);   /* returns only if the kernel did not start */
#endif
    eos_esp32_console_puts(ok ? "DELAY TEST PASSED\n" : "DELAY TEST FAILED\n");
    for (;;) {
    }
}
