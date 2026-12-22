// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * alarm() return value.
 *
 * services/posix/include/eos/posix_signals.h documents alarm() as returning
 * "previous alarm time remaining, or 0", which is also what POSIX requires:
 * the number of seconds until the previous alarm would have fired.
 *
 * posix_signals.c defines signal/raise/kill/alarm, which would collide with
 * the host C library's, so it is #included with those names renamed (the
 * way test_posix_time.c does). The kernel calls it needs are stubbed below,
 * so the tick and the current task are under test control and eos_posix
 * (EOS_ENABLE_POSIX, off by default) is not needed.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>

#define signal     eos_test_signal
#define sigaction  eos_test_sigaction
#define raise      eos_test_raise
#define kill       eos_test_kill
#define alarm      eos_test_alarm
#define sighandler_t eos_test_sighandler_t
#include "../services/posix/src/posix_signals.c"

/* ---- Stubs for the kernel/HAL calls posix_signals.c needs ---- */

static uint64_t stub_tick = 0;               /* 1 tick = 1 ms */
static bool     stub_timer_used[EOS_MAX_TIMERS];
static uint32_t stub_timer_period[EOS_MAX_TIMERS];

uint64_t eos_tick_get64(void) { return stub_tick; }
uint32_t eos_tick_get(void) { return (uint32_t)stub_tick; }
eos_task_handle_t eos_task_get_current(void) { return 1; }
int eos_task_delete(eos_task_handle_t h) { (void)h; return EOS_KERN_OK; }
void eos_irq_disable(void) {}
void eos_irq_enable(void) {}

int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                       uint32_t period_ms, bool auto_reload,
                       eos_swtimer_callback_t callback, void *ctx) {
    (void)name; (void)auto_reload; (void)callback; (void)ctx;
    for (int i = 0; i < EOS_MAX_TIMERS; i++) {
        if (!stub_timer_used[i]) {
            stub_timer_used[i] = true;
            stub_timer_period[i] = period_ms;
            *out = (eos_swtimer_handle_t)i;
            return EOS_KERN_OK;
        }
    }
    return EOS_KERN_NO_MEMORY;
}
int eos_swtimer_start(eos_swtimer_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_swtimer_stop(eos_swtimer_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_swtimer_delete(eos_swtimer_handle_t h) {
    stub_timer_used[h] = false;
    return EOS_KERN_OK;
}

static int failures = 0;

#define CHECK(cond, what)                                                    \
    do {                                                                     \
        if (cond) {                                                          \
            printf("  [PASS] %s\n", (what));                                 \
        } else {                                                             \
            printf("  [FAIL] %s (%s:%d)\n", (what), __FILE__, __LINE__);     \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static void setup(void) {
    memset(stub_timer_used, 0, sizeof(stub_timer_used));
    stub_tick = 1000000;
    eos_posix_signals_init();
}

static void test_no_previous_alarm_returns_zero(void) {
    setup();
    CHECK(alarm(10) == 0, "first alarm() returns 0");
    CHECK(alarm(0) == 10, "cancelling at once returns the full 10 s");
    CHECK(alarm(0) == 0, "cancelling again returns 0");
}

static void test_returns_seconds_left(void) {
    setup();
    alarm(10);
    stub_tick += 3000;                       /* 7 s left */
    CHECK(alarm(5) == 7, "re-arming after 3 s returns 7");
    stub_tick += 1000;                       /* 4 s left on the new one */
    CHECK(alarm(0) == 4, "cancelling the 5 s alarm after 1 s returns 4");
}

/* A partial second counts as one: 0 would read as "no alarm was set". */
static void test_partial_second_rounds_up(void) {
    setup();
    alarm(10);
    stub_tick += 9500;                       /* 0.5 s left */
    CHECK(alarm(0) == 1, "0.5 s left returns 1, not 0");
    alarm(3);
    stub_tick += 1200;                       /* 1.8 s left */
    CHECK(alarm(0) == 2, "1.8 s left returns 2");
}

/* Once the alarm has fired there is nothing left to report. */
static void test_fired_alarm_returns_zero(void) {
    setup();
    alarm(2);
    stub_tick += 2000;
    alarm_callback(alarm_timers[1], (void *)(uintptr_t)1);   /* it fires */
    CHECK(alarm(0) == 0, "after the alarm fired, alarm(0) returns 0");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== POSIX alarm() return value ===\n");
    test_no_previous_alarm_returns_zero();
    test_returns_seconds_left();
    test_partial_second_rounds_up();
    test_fired_alarm_returns_zero();
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
