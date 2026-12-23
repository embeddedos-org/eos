// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_swtimer_api.c
 * @brief Software timer API: handle checks, start/stop/reset/delete, reload.
 *
 * The tick is advanced by hand: eos_kernel_tick() then eos_swtimer_tick(),
 * as SysTick_Handler does. 1 tick = 1 ms.
 */

#include "eos/kernel.h"
#include "eos/kernel_internal.h"
#include <stdio.h>
#include <assert.h>

/* Called by SysTick_Handler; not in a header. */
extern void eos_swtimer_tick(uint64_t current_tick);

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

static int g_fired;
static eos_swtimer_handle_t g_last;
static int g_ctx_ok;
static int g_ctx_tag;

static void count_cb(eos_swtimer_handle_t h, void *ctx)
{
    g_fired++;
    g_last = h;
    g_ctx_ok = (ctx == &g_ctx_tag);
}

static void tick(int n)
{
    for (int i = 0; i < n; i++) {
        eos_kernel_tick();
        eos_swtimer_tick(eos_tick_get64());
    }
}

static void test_create_rejects_bad_arguments(void)
{
    eos_swtimer_handle_t t;
    eos_kernel_init();
    assert(eos_swtimer_create(NULL, "t", 5, false, count_cb, NULL) == EOS_KERN_INVALID);
    assert(eos_swtimer_create(&t, "t", 5, false, NULL, NULL) == EOS_KERN_INVALID);
    assert(eos_swtimer_create(&t, "t", 0, false, count_cb, NULL) == EOS_KERN_INVALID);
    PASS("create rejects bad arguments");
}

static void test_create_until_full(void)
{
    eos_swtimer_handle_t t[EOS_MAX_TIMERS], extra;
    eos_kernel_init();
    for (int i = 0; i < EOS_MAX_TIMERS; i++) {
        assert(eos_swtimer_create(&t[i], "t", 5, false, count_cb, NULL) == EOS_KERN_OK);
        assert(t[i] == (eos_swtimer_handle_t)i);
    }
    assert(eos_swtimer_create(&extra, "t", 5, false, count_cb, NULL) == EOS_KERN_NO_MEMORY);
    /* A deleted slot is reused. */
    assert(eos_swtimer_delete(t[3]) == EOS_KERN_OK);
    assert(eos_swtimer_create(&extra, "t", 5, false, count_cb, NULL) == EOS_KERN_OK);
    assert(extra == 3);
    PASS("create fills every slot, then reuses a deleted one");
}

static void test_bad_handles(void)
{
    eos_swtimer_handle_t t;
    eos_kernel_init();
    const eos_swtimer_handle_t out_of_range = EOS_MAX_TIMERS;
    assert(eos_swtimer_start(out_of_range) == EOS_KERN_INVALID);
    assert(eos_swtimer_stop(out_of_range) == EOS_KERN_INVALID);
    assert(eos_swtimer_reset(out_of_range) == EOS_KERN_INVALID);
    assert(eos_swtimer_delete(out_of_range) == EOS_KERN_INVALID);
    /* In range but never created. */
    assert(eos_swtimer_start(0) == EOS_KERN_INVALID);
    assert(eos_swtimer_stop(0) == EOS_KERN_INVALID);
    assert(eos_swtimer_reset(0) == EOS_KERN_INVALID);
    assert(eos_swtimer_delete(0) == EOS_KERN_INVALID);
    /* Deleted. */
    assert(eos_swtimer_create(&t, "t", 5, false, count_cb, NULL) == EOS_KERN_OK);
    assert(eos_swtimer_delete(t) == EOS_KERN_OK);
    assert(eos_swtimer_start(t) == EOS_KERN_INVALID);
    assert(eos_swtimer_stop(t) == EOS_KERN_INVALID);
    assert(eos_swtimer_reset(t) == EOS_KERN_INVALID);
    assert(eos_swtimer_delete(t) == EOS_KERN_INVALID);
    PASS("start/stop/reset/delete reject bad handles");
}

static void test_one_shot_and_reset(void)
{
    eos_swtimer_handle_t t;
    eos_kernel_init();
    g_fired = 0;
    assert(eos_swtimer_create(&t, "t", 5, false, count_cb, &g_ctx_tag) == EOS_KERN_OK);

    /* Created but not started: never fires. */
    tick(10);
    assert(g_fired == 0);

    /* Started at tick 10: due at 15. A reset at 13 moves it to 18. */
    assert(eos_swtimer_start(t) == EOS_KERN_OK);
    tick(3);
    assert(eos_swtimer_reset(t) == EOS_KERN_OK);
    tick(4);
    assert(g_fired == 0);
    tick(1);
    assert(g_fired == 1 && g_last == t && g_ctx_ok);

    /* One-shot: retired after firing; reset does not restart it. */
    tick(10);
    assert(g_fired == 1);
    assert(eos_swtimer_reset(t) == EOS_KERN_OK);
    tick(10);
    assert(g_fired == 1);
    PASS("one-shot fires once; reset moves the deadline but does not start");
}

static void test_auto_reload_and_stop(void)
{
    eos_swtimer_handle_t t;
    eos_kernel_init();
    g_fired = 0;
    assert(eos_swtimer_create(&t, "t", 4, true, count_cb, NULL) == EOS_KERN_OK);
    assert(eos_swtimer_start(t) == EOS_KERN_OK);
    tick(12);
    assert(g_fired == 3);
    assert(eos_swtimer_stop(t) == EOS_KERN_OK);
    tick(12);
    assert(g_fired == 3);
    /* Restart: a full period from now. */
    assert(eos_swtimer_start(t) == EOS_KERN_OK);
    tick(3);
    assert(g_fired == 3);
    tick(1);
    assert(g_fired == 4);
    PASS("auto-reload fires every period until stopped");
}

/* ---- Port stubs ---- */

uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
void eos_port_yield(void) {}
void eos_port_start_scheduler(void) {}
uint32_t *eos_port_init_stack(uint32_t *s, void (*e)(void*), void *a) { (void)e; (void)a; return s - 17; }
void eos_port_start_first_task(void) {}

int main(void)
{
    printf("=== EoS Software Timer API Tests ===\n");
    test_create_rejects_bad_arguments();
    test_create_until_full();
    test_bad_handles();
    test_one_shot_and_reset();
    test_auto_reload_and_stop();
    printf("=== %d passed ===\n", passed);
    return 0;
}
