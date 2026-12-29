// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_kernel_wake_order.c
 * @brief Which waiter a semaphore post or a mutex unlock picks.
 *
 * Three tasks are parked on one object, in arrival order A (priority 5),
 * B (2) and C (2). A post or unlock must pick B: the most urgent priority
 * (lower value), and of the two at that priority, the one that came first.
 *
 * eos_port_yield() is a stub, so a blocked call returns as soon as the yield
 * does. Each yield runs the next step from a hook: park the next waiter (the
 * hooks nest), and from the innermost one post or unlock and check states
 * while all three are still parked.
 */

#include "eos/kernel.h"
#include "eos/kernel_internal.h"
#include <stdio.h>
#include <assert.h>

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

static void noop_task(void *arg) { (void)arg; }

static eos_task_handle_t mk_task(const char *name, uint8_t prio)
{
    int h = eos_task_create(name, noop_task, NULL, prio, 256);
    assert(h >= 0);
    return (eos_task_handle_t)h;
}

#define N_WAITERS 3

static eos_task_handle_t g_waiter[N_WAITERS];
static int g_result[N_WAITERS];
static int g_depth;
static void (*g_park)(int i);    /* blocks waiter i */
static void (*g_release)(void);  /* posts or unlocks once */
static int g_checked;

void eos_port_yield(void)
{
    if (!g_park) return;
    if (g_depth < N_WAITERS) {
        int i = g_depth++;
        g_park(i);
        return;
    }
    if (g_checked) return;
    g_checked = 1;
    g_release();
    assert(eos_task_get_state(g_waiter[0]) == EOS_TASK_BLOCKED);
    assert(eos_task_get_state(g_waiter[1]) == EOS_TASK_READY);
    assert(eos_task_get_state(g_waiter[2]) == EOS_TASK_BLOCKED);
}

static void setup_waiters(void)
{
    g_waiter[0] = mk_task("A", 5);
    g_waiter[1] = mk_task("B", 2);
    g_waiter[2] = mk_task("C", 2);
    g_depth = 0;
    g_checked = 0;
}

/* ---- Semaphore post ---- */

static eos_sem_handle_t g_sem;

static void sem_park(int i)
{
    eos_task_set_current_internal(g_waiter[i]);
    g_result[i] = eos_sem_wait(g_sem, 10);
}

static void sem_release(void)
{
    assert(eos_sem_post(g_sem) == EOS_KERN_OK);
}

static void test_sem_post_wakes_most_urgent_first_come(void)
{
    eos_kernel_init();
    assert(eos_sem_create(&g_sem, 0, 4) == EOS_KERN_OK);
    setup_waiters();
    g_park = sem_park;
    g_release = sem_release;

    eos_port_yield();   /* parks A, B, C, then posts */
    g_park = NULL;

    /* No result check: a post does not reserve the count for the task it
     * wakes, so which parked call ends up with it depends on unwind order. */
    assert(g_checked);
    assert(eos_sem_get_count(g_sem) == 0);
    assert(eos_sem_delete(g_sem) == EOS_KERN_OK);
    PASS("sem post wakes the most urgent waiter, first come among equals");
}

/* ---- Mutex unlock ---- */

static eos_mutex_handle_t g_mtx;
static eos_task_handle_t g_owner;

static void mtx_park(int i)
{
    eos_task_set_current_internal(g_waiter[i]);
    g_result[i] = eos_mutex_lock(g_mtx, 10);
}

static void mtx_release(void)
{
    eos_task_set_current_internal(g_owner);
    assert(eos_mutex_unlock(g_mtx) == EOS_KERN_OK);
}

static void test_mutex_unlock_grants_most_urgent_first_come(void)
{
    eos_kernel_init();
    assert(eos_mutex_create(&g_mtx) == EOS_KERN_OK);
    g_owner = mk_task("owner", 9);
    eos_task_set_current_internal(g_owner);
    assert(eos_mutex_lock(g_mtx, EOS_NO_WAIT) == EOS_KERN_OK);
    setup_waiters();
    g_park = mtx_park;
    g_release = mtx_release;

    eos_port_yield();   /* parks A, B, C, then unlocks */
    g_park = NULL;

    assert(g_checked);
    assert(g_result[0] == EOS_KERN_TIMEOUT);
    assert(g_result[1] == EOS_KERN_OK);
    assert(g_result[2] == EOS_KERN_TIMEOUT);

    /* B owns it now: the old owner cannot unlock, B can. */
    eos_task_set_current_internal(g_owner);
    assert(eos_mutex_unlock(g_mtx) == EOS_KERN_INVALID);
    eos_task_set_current_internal(g_waiter[1]);
    assert(eos_mutex_unlock(g_mtx) == EOS_KERN_OK);
    assert(eos_mutex_delete(g_mtx) == EOS_KERN_OK);
    PASS("mutex unlock grants the most urgent waiter, first come among equals");
}

/* ---- Port stubs ---- */

uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
void eos_port_start_scheduler(void) {}
uint32_t *eos_port_init_stack(uint32_t *s, void (*e)(void*), void *a) { (void)e; (void)a; return s - 17; }
void eos_port_start_first_task(void) {}

int main(void)
{
    printf("=== EoS Kernel Wake Order Tests ===\n");
    test_sem_post_wakes_most_urgent_first_come();
    test_mutex_unlock_grants_most_urgent_first_come();
    printf("=== %d passed ===\n", passed);
    return 0;
}
