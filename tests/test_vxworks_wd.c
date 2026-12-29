// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * services/vxworks/src/vxworks_wd.c compiled and exercised on the host.
 *
 * wdStart() has to replace the kernel timer to change its period. When the
 * new timer could not be created, the watchdog itself was dropped: its ID
 * stopped working, although the caller had not called wdDelete().
 *
 * vxworks_wd.c is #included and the kernel timer calls are stubbed with a
 * small timer table whose create can be made to fail.
 */

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>
#include "../services/vxworks/src/vxworks_wd.c"

/* ---- Stubs ---- */

#define STUB_TIMERS 4

static struct {
    bool                   in_use;
    bool                   active;
    uint32_t               period;
    eos_swtimer_callback_t cb;
    void                  *ctx;
} stub_timer[STUB_TIMERS];

static bool stub_fail_create;

int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                       uint32_t period_ms, bool auto_reload,
                       eos_swtimer_callback_t callback, void *ctx) {
    (void)name; (void)auto_reload;
    if (stub_fail_create) return EOS_KERN_NO_MEMORY;
    for (int i = 0; i < STUB_TIMERS; i++) {
        if (!stub_timer[i].in_use) {
            stub_timer[i].in_use = true;
            stub_timer[i].active = false;
            stub_timer[i].period = period_ms;
            stub_timer[i].cb = callback;
            stub_timer[i].ctx = ctx;
            *out = (eos_swtimer_handle_t)i;
            return EOS_KERN_OK;
        }
    }
    return EOS_KERN_NO_MEMORY;
}
int eos_swtimer_start(eos_swtimer_handle_t h) {
    if (h >= STUB_TIMERS || !stub_timer[h].in_use) return EOS_KERN_INVALID;
    stub_timer[h].active = true;
    return EOS_KERN_OK;
}
int eos_swtimer_stop(eos_swtimer_handle_t h) {
    if (h >= STUB_TIMERS || !stub_timer[h].in_use) return EOS_KERN_INVALID;
    stub_timer[h].active = false;
    return EOS_KERN_OK;
}
int eos_swtimer_delete(eos_swtimer_handle_t h) {
    if (h >= STUB_TIMERS || !stub_timer[h].in_use) return EOS_KERN_INVALID;
    stub_timer[h].in_use = false;
    return EOS_KERN_OK;
}

static int stub_timers_in_use(void) {
    int n = 0;
    for (int i = 0; i < STUB_TIMERS; i++) n += stub_timer[i].in_use ? 1 : 0;
    return n;
}

/* ---- Cases ---- */

static int failed;
#define CHECK(cond) do { \
    if (!(cond)) { printf("[FAIL] line %d: %s\n", __LINE__, #cond); failed++; } \
} while (0)

static int fired_with;
static void on_fire(int parameter) { fired_with = parameter; }

static void test_start_and_restart(void) {
    WDOG_ID wd = wdCreate();
    CHECK(wd != WDOG_ID_NULL);
    CHECK(wdStart(wd, 5, on_fire, 41) == OK);
    CHECK(wdStart(wd, 7, on_fire, 42) == OK);
    CHECK(stub_timers_in_use() == 1);
    CHECK(stub_timer[0].active);
    CHECK(stub_timer[0].period == 7u * EOS_VXWORKS_TICK_PERIOD_MS);
    stub_timer[0].cb(0, stub_timer[0].ctx);
    CHECK(fired_with == 42);
    CHECK(wdCancel(wd) == OK);
    CHECK(!stub_timer[0].active);
    CHECK(wdDelete(wd) == OK);
    CHECK(wdCancel(wd) == ERROR);
    CHECK(stub_timers_in_use() == 0);
}

static void test_failed_start_keeps_the_watchdog(void) {
    WDOG_ID wd = wdCreate();
    CHECK(wd != WDOG_ID_NULL);

    stub_fail_create = true;
    CHECK(wdStart(wd, 5, on_fire, 1) == ERROR);
    stub_fail_create = false;

    /* Another user takes the timer slot the watchdog had. */
    eos_swtimer_handle_t other;
    CHECK(eos_swtimer_create(&other, "other", 9, true, NULL, NULL) == EOS_KERN_OK);
    CHECK(eos_swtimer_start(other) == EOS_KERN_OK);

    /* The ID is still good, and acting on it leaves that timer alone. */
    CHECK(wdCancel(wd) == OK);
    CHECK(stub_timer[other].active);
    CHECK(wdStart(wd, 5, on_fire, 2) == OK);
    CHECK(stub_timer[other].in_use && stub_timer[other].active);
    CHECK(stub_timers_in_use() == 2);

    /* And it can be deleted while it has no timer. */
    stub_fail_create = true;
    CHECK(wdStart(wd, 5, on_fire, 3) == ERROR);
    stub_fail_create = false;
    CHECK(wdDelete(wd) == OK);
    CHECK(stub_timer[other].in_use);
    CHECK(stub_timers_in_use() == 1);
    CHECK(wdStart(wd, 5, on_fire, 4) == ERROR);
}

int main(void) {
    printf("=== EoS VxWorks watchdog tests ===\n");
    test_start_and_restart();
    test_failed_start_keeps_the_watchdog();
    printf("%s\n", failed ? "=== FAILED ===" : "=== ALL PASSED ===");
    return failed ? 1 : 0;
}
