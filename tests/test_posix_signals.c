// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_posix_signals.c
 * @brief raise() with no current task must not index past sig_state.
 *
 * eos_task_get_current() returns 0xFF when no task is running -- before
 * eos_kernel_start(), for instance -- and raise() used that as an index
 * into sig_state[EOS_MAX_TASKS], then called the pointer it found there as
 * the signal handler.
 *
 * posix_signals.c defines signal/sigaction/raise/kill/alarm, which would
 * replace the host C library's own in a test executable, so it is
 * #included with those names renamed, as test_posix_io.c does for
 * posix_io.c. The kernel calls it makes are stubbed here.
 */

/* Not <stdlib.h>: on macOS it pulls in <sys/signal.h>, whose SIGUSR1,
 * SIG_DFL and sigaction would collide with eos/posix_signals.h. */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#define signal    eos_test_signal
#define sigaction eos_test_sigaction
#define raise     eos_test_raise
#define kill      eos_test_kill
#define alarm     eos_test_alarm
#include "../services/posix/src/posix_signals.c"

static eos_task_handle_t g_current = 0xFF;
static int g_deleted = -1;

eos_task_handle_t eos_task_get_current(void) { return g_current; }
int eos_task_delete(eos_task_handle_t h) { g_deleted = h; return 0; }
void eos_irq_disable(void) {}
void eos_irq_enable(void) {}
int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                       uint32_t period_ms, bool auto_reload,
                       eos_swtimer_callback_t callback, void *ctx) {
    (void)name; (void)period_ms; (void)auto_reload; (void)callback; (void)ctx;
    *out = 0;
    return EOS_KERN_OK;
}
int eos_swtimer_start(eos_swtimer_handle_t h) { (void)h; return 0; }
int eos_swtimer_stop(eos_swtimer_handle_t h) { (void)h; return 0; }
int eos_swtimer_delete(eos_swtimer_handle_t h) { (void)h; return 0; }

static int g_failed;

#define CHECK(cond)                                                         \
    do {                                                                    \
        if (!(cond)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failed = 1;                                                   \
            return;                                                         \
        }                                                                   \
    } while (0)

static int g_handled;
static void on_usr1(int sig) { g_handled = sig; }

static void test_raise_with_no_current_task_is_refused(void) {
    eos_posix_signals_init();
    g_current = 0xFF;
    CHECK(eos_test_raise(SIGUSR1) == -1);
    CHECK(eos_test_raise(SIGTERM) == -1);
    CHECK(g_deleted == -1);
    printf("PASS: raise() with no current task refused\n");
}

static void test_raise_still_delivers_to_the_current_task(void) {
    eos_posix_signals_init();
    g_current = EOS_MAX_TASKS - 1;
    g_handled = 0;
    CHECK(eos_test_signal(SIGUSR1, on_usr1) == SIG_DFL);
    CHECK(eos_test_raise(SIGUSR1) == 0);
    CHECK(g_handled == SIGUSR1);

    g_deleted = -1;
    CHECK(eos_test_raise(SIGTERM) == 0);          /* default action */
    CHECK(g_deleted == EOS_MAX_TASKS - 1);
    printf("PASS: raise() delivers to the current task\n");
}

int main(void) {
    test_raise_with_no_current_task_is_refused();
    if (!g_failed) test_raise_still_delivers_to_the_current_task();
    if (g_failed) return 1;
    printf("All posix_signals tests passed\n");
    return 0;
}
