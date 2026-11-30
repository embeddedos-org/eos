// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * POSIX signal layer (services/posix/src/posix_signals.c).
 *
 * posix_signals.c defines signal/sigaction/raise/kill/alarm, which would
 * replace the host C library's own in a test executable. It is #included
 * here with those names renamed, the way test_posix_threads.c reaches
 * posix_threads.c, and the kernel/HAL calls it needs are stubbed below.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

#define signal     eos_test_signal
#define sigaction  eos_test_sigaction
#define raise      eos_test_raise
#define kill       eos_test_kill
#define alarm      eos_test_alarm
#include "../services/posix/src/posix_signals.c"

/* ---- Stubs for the kernel/HAL calls posix_signals.c needs ---- */

static eos_task_handle_t stub_current = 0;
static int stub_deletes = 0;

eos_task_handle_t eos_task_get_current(void) { return stub_current; }
int eos_task_delete(eos_task_handle_t handle) { (void)handle; stub_deletes++; return EOS_KERN_OK; }
void eos_irq_disable(void) { }
void eos_irq_enable(void) { }

int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                       uint32_t period_ms, bool auto_reload,
                       eos_swtimer_callback_t callback, void *ctx) {
    (void)name; (void)period_ms; (void)auto_reload; (void)callback; (void)ctx;
    if (out) *out = 0;
    return EOS_KERN_OK;
}
int eos_swtimer_start(eos_swtimer_handle_t h)  { (void)h; return EOS_KERN_OK; }
int eos_swtimer_stop(eos_swtimer_handle_t h)   { (void)h; return EOS_KERN_OK; }
int eos_swtimer_delete(eos_swtimer_handle_t h) { (void)h; return EOS_KERN_OK; }

/* ---- Tests ---- */

static int handler_calls = 0;
static void count_handler(int sig) { (void)sig; handler_calls++; }

/* With no current task eos_task_get_current() answers 0xFF. raise() used
 * that as an index into the per-task table without a bound check, reading
 * far past its end and calling whatever it found as the handler. */
static void test_raise_without_current_task_is_refused(void) {
    eos_posix_signals_init();
    stub_current = 0xFF;
    stub_deletes = 0;
    assert(raise(SIGUSR1) == -1);
    assert(raise(SIGTERM) == -1);
    assert(stub_deletes == 0);
    printf("[PASS] raise with no current task is refused\n");
}

/* A task that has a current slot still gets its handler. */
static void test_raise_delivers_to_current_task(void) {
    eos_posix_signals_init();
    stub_current = 2;
    handler_calls = 0;
    assert(signal(SIGUSR1, count_handler) == SIG_DFL);
    assert(raise(SIGUSR1) == 0);
    assert(handler_calls == 1);
    printf("[PASS] raise delivers to the current task's handler\n");
}

int main(void) {
    printf("=== EoS POSIX Signal Tests ===\n");
    test_raise_without_current_task_is_refused();
    test_raise_delivers_to_current_task();
    printf("=== ALL POSIX SIGNAL TESTS PASSED (2/2) ===\n");
    return 0;
}
