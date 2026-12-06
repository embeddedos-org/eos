// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eos/kernel.h"
#include "eos/kernel_internal.h"

static int g_task_ran = 0;
static uint32_t g_critical_depth = 0;
static void (*g_stack_init_hook)(void) = NULL;
static void test_entry(void *arg) { g_task_ran = 1; (void)arg; }

static void schedule_during_stack_init(void) {
    assert(g_critical_depth > 0);
    eos_schedule();
}

static void test_kernel_init(void) {
    assert(eos_kernel_init() == EOS_KERN_OK);
    assert(!eos_kernel_is_running());
    printf("[PASS] kernel init\n");
}

static void test_task_create(void) {
    eos_kernel_init();
    int h = eos_task_create("t1", test_entry, NULL, 5, 1024);
    assert(h >= 0);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_READY);
    assert(strcmp(eos_task_get_name((eos_task_handle_t)h), "t1") == 0);
    printf("[PASS] task create\n");
}

static void test_task_create_invalid(void) {
    eos_kernel_init();
    assert(eos_task_create("t", NULL, NULL, 5, 1024) == EOS_KERN_INVALID);
    /* Too small for the port's initial frame: it was written over the
     * previous task's stack. */
    assert(eos_task_create("t", test_entry, NULL, 5, 16) == EOS_KERN_INVALID);
    assert(eos_task_create("t", test_entry, NULL, 5, EOS_MIN_STACK_SIZE - 1)
           == EOS_KERN_INVALID);
    assert(eos_task_create("t", test_entry, NULL, 5, EOS_MIN_STACK_SIZE) >= 0);
    printf("[PASS] task create invalid\n");
}

static void test_idle_task_is_permanent(void) {
    eos_kernel_init();

    assert(eos_task_get_state(0) == EOS_TASK_READY);
    assert(strcmp(eos_task_get_name(0), "idle") == 0);
    assert(eos_task_delete(0) == EOS_KERN_INVALID);
    assert(eos_task_suspend(0) == EOS_KERN_INVALID);
    assert(eos_task_get_state(0) == EOS_TASK_READY);
    assert(strcmp(eos_task_get_name(0), "idle") == 0);

    printf("[PASS] idle task cannot be deleted or suspended\n");
}

static void test_scheduler_selects_valid_task_and_tracks_stack(void) {
    eos_kernel_init();

    int first = eos_task_create("first", test_entry, NULL, 2, 512);
    assert(first >= 0);

    eos_task_set_current_internal((eos_task_handle_t)first);
    g_current_sp = &g_tasks[first].stack_ptr;
    g_next_sp = g_current_sp;
    uint32_t *first_sp = g_tasks[first].stack_ptr;

    /* Simulate a scheduling attempt during runtime task initialization. */
    g_stack_init_hook = schedule_during_stack_init;
    int second = eos_task_create("second", test_entry, NULL, 1, 512);
    g_stack_init_hook = NULL;
    assert(second >= 0);
    assert(eos_task_get_current() == (eos_task_handle_t)first);
    assert(eos_task_get_state((eos_task_handle_t)second) == EOS_TASK_READY);

    eos_schedule();
    assert(eos_task_get_state((eos_task_handle_t)first) == EOS_TASK_READY);
    assert(eos_task_get_state((eos_task_handle_t)second) == EOS_TASK_RUNNING);
    assert(g_current_sp == &g_tasks[second].stack_ptr);
    assert(g_next_sp == &g_tasks[second].stack_ptr);

    /* Simulate PendSV saving the current task's PSP before the next switch. */
    uint32_t *second_sp = g_tasks[second].stack_ptr - 1;
    *g_current_sp = second_sp;
    assert(g_tasks[second].stack_ptr == second_sp);
    assert(g_tasks[first].stack_ptr == first_sp);

    /* A tick must not displace the highest-priority runnable task. */
    eos_schedule();
    assert(eos_task_get_state((eos_task_handle_t)first) == EOS_TASK_READY);
    assert(eos_task_get_state((eos_task_handle_t)second) == EOS_TASK_RUNNING);
    assert(g_current_sp == &g_tasks[second].stack_ptr);
    assert(g_next_sp == &g_tasks[second].stack_ptr);

    assert(eos_task_suspend((eos_task_handle_t)second) == EOS_KERN_OK);
    eos_schedule();
    assert(eos_task_get_state((eos_task_handle_t)first) == EOS_TASK_RUNNING);
    assert(g_current_sp == &g_tasks[first].stack_ptr);
    assert(g_next_sp == &g_tasks[first].stack_ptr);

    /* Priority 255 is valid and must allow the idle fallback to run. */
    assert(eos_task_suspend((eos_task_handle_t)first) == EOS_KERN_OK);
    assert(eos_task_delete((eos_task_handle_t)second) == EOS_KERN_OK);
    eos_schedule();
    assert(eos_task_get_state(0) == EOS_TASK_RUNNING);
    assert(g_current_sp == &g_tasks[0].stack_ptr);
    assert(g_next_sp == &g_tasks[0].stack_ptr);

    printf("[PASS] scheduler selects valid task and tracks its stack\n");
}

static void test_task_delete(void) {
    eos_kernel_init();
    int h = eos_task_create("del", test_entry, NULL, 5, 1024);
    assert(strcmp(eos_task_get_name((eos_task_handle_t)h), "del") == 0);
    assert(eos_task_delete((eos_task_handle_t)h) == EOS_KERN_OK);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_DELETED);
    assert(strcmp(eos_task_get_name((eos_task_handle_t)h), "invalid") == 0);
    printf("[PASS] task delete\n");
}

static int stacks_overlap(int a, int b) {
    const uint32_t *as = g_tasks[a].stack_base;
    const uint32_t *ae = as + g_tasks[a].stack_size / sizeof(uint32_t);
    const uint32_t *bs = g_tasks[b].stack_base;
    const uint32_t *be = bs + g_tasks[b].stack_size / sizeof(uint32_t);
    return as < be && bs < ae;
}

/* The stack pool was a bump allocator that eos_task_delete() never gave
 * memory back to, so after EOS_MAX_TASKS create/delete cycles of default-size
 * stacks every eos_task_create() returned EOS_KERN_NO_MEMORY. */
static void test_task_delete_frees_stack(void) {
    eos_kernel_init();
    for (int i = 0; i < 4 * EOS_MAX_TASKS; i++) {
        int h = eos_task_create("cycle", test_entry, NULL, 5, 1024);
        assert(h > 0);
        assert(eos_task_delete((eos_task_handle_t)h) == EOS_KERN_OK);
    }

    /* A freed gap between live stacks is reused without overlapping them. */
    int a = eos_task_create("a", test_entry, NULL, 5, 1024);
    int b = eos_task_create("b", test_entry, NULL, 5, 2048);
    int c = eos_task_create("c", test_entry, NULL, 5, 1024);
    assert(a > 0 && b > 0 && c > 0);
    assert(eos_task_delete((eos_task_handle_t)b) == EOS_KERN_OK);
    int d = eos_task_create("d", test_entry, NULL, 5, 2048);
    assert(d > 0);
    assert(!stacks_overlap(d, a) && !stacks_overlap(d, c));

    /* A task that deletes itself is still running on its stack until the
     * switch away, so that region must not be handed out before then. */
    eos_task_set_current_internal((eos_task_handle_t)d);
    assert(eos_task_delete((eos_task_handle_t)d) == EOS_KERN_OK);
    const uint32_t *d_lo = g_tasks[d].stack_base;
    const uint32_t *d_hi = d_lo + g_tasks[d].stack_size / sizeof(uint32_t);
    int e = eos_task_create("e", test_entry, NULL, 5, 2048);
    assert(e > 0);
    assert(!stacks_overlap(e, a) && !stacks_overlap(e, c));
    const uint32_t *e_lo = g_tasks[e].stack_base;
    const uint32_t *e_hi = e_lo + g_tasks[e].stack_size / sizeof(uint32_t);
    assert(e_hi <= d_lo || d_hi <= e_lo);
    eos_task_set_current_internal(0);

    printf("[PASS] task delete frees its stack\n");
}

static void test_task_suspend_resume(void) {
    eos_kernel_init();
    int h = eos_task_create("sr", test_entry, NULL, 5, 1024);
    assert(eos_task_suspend((eos_task_handle_t)h) == EOS_KERN_OK);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_SUSPENDED);
    assert(eos_task_resume((eos_task_handle_t)h) == EOS_KERN_OK);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_READY);
    printf("[PASS] task suspend/resume\n");
}

static void test_mutex(void) {
    eos_kernel_init();
    eos_mutex_handle_t m;
    (void)m;
    assert(eos_mutex_create(&m) == EOS_KERN_OK);
    assert(eos_mutex_lock(m, 0) == EOS_KERN_OK);
    assert(eos_mutex_lock(m, 0) == EOS_KERN_OK);  /* recursive */
    assert(eos_mutex_unlock(m) == EOS_KERN_OK);
    assert(eos_mutex_unlock(m) == EOS_KERN_OK);
    assert(eos_mutex_delete(m) == EOS_KERN_OK);
    assert(eos_mutex_create(NULL) == EOS_KERN_INVALID);

    assert(eos_mutex_create(&m) == EOS_KERN_OK);
    for (int i = 0; i < 255; i++)
        assert(eos_mutex_lock(m, 0) == EOS_KERN_OK);
    assert(eos_mutex_lock(m, 0) == EOS_KERN_FULL);
    for (int i = 0; i < 255; i++)
        assert(eos_mutex_unlock(m) == EOS_KERN_OK);
    assert(eos_mutex_unlock(m) == EOS_KERN_INVALID);
    assert(eos_mutex_delete(m) == EOS_KERN_OK);
    printf("[PASS] mutex\n");
}

static void test_semaphore(void) {
    eos_kernel_init();
    eos_sem_handle_t s;
    (void)s;
    assert(eos_sem_create(&s, 3, 5) == EOS_KERN_OK);
    assert(eos_sem_get_count(s) == 3);
    assert(eos_sem_wait(s, 0) == EOS_KERN_OK);
    assert(eos_sem_get_count(s) == 2);
    assert(eos_sem_wait(s, 0) == EOS_KERN_OK);
    assert(eos_sem_wait(s, 0) == EOS_KERN_OK);
    assert(eos_sem_wait(s, 0) == EOS_KERN_TIMEOUT);  /* empty */
    assert(eos_sem_post(s) == EOS_KERN_OK);
    assert(eos_sem_get_count(s) == 1);
    assert(eos_sem_delete(s) == EOS_KERN_OK);
    assert(eos_sem_create(NULL, 1, 5) == EOS_KERN_INVALID);
    assert(eos_sem_create(&s, 0, 0) == EOS_KERN_INVALID);
    assert(eos_sem_create(&s, 10, 5) == EOS_KERN_INVALID);
    assert(eos_sem_create(&s, 1, 0x80000000u) == EOS_KERN_INVALID);
    printf("[PASS] semaphore\n");
}

static void test_queue(void) {
    eos_kernel_init();
    eos_queue_handle_t q;
    (void)q;
    assert(eos_queue_create(&q, sizeof(int), 4) == EOS_KERN_OK);
    assert(eos_queue_is_empty(q));
    int val = 42;
    assert(eos_queue_send(q, &val, 0) == EOS_KERN_OK);
    assert(eos_queue_count(q) == 1);
    assert(!eos_queue_is_empty(q));
    int out = 0;
    assert(eos_queue_receive(q, &out, 0) == EOS_KERN_OK);
    assert(out == 42);
    assert(eos_queue_is_empty(q));
    assert(eos_queue_receive(q, &out, 0) == EOS_KERN_EMPTY);
    assert(eos_queue_delete(q) == EOS_KERN_OK);
    assert(eos_queue_create(NULL, 4, 4) == EOS_KERN_INVALID);
    assert(eos_queue_create(&q, 0, 4) == EOS_KERN_INVALID);
    assert(eos_queue_create(&q, 64, 16) == EOS_KERN_OK);
    assert(eos_queue_delete(q) == EOS_KERN_OK);
    assert(eos_queue_create(&q, 64, 17) == EOS_KERN_NO_MEMORY);
    assert(eos_queue_create(&q, (size_t)0x10000000u, 16u) == EOS_KERN_NO_MEMORY);
    printf("[PASS] queue\n");
}

static void test_queue_full(void) {
    eos_kernel_init();
    eos_queue_handle_t q;
    (void)q;
    eos_queue_create(&q, sizeof(int), 2);
    int a = 1, b = 2, c = 3;
    assert(eos_queue_send(q, &a, 0) == EOS_KERN_OK);
    assert(eos_queue_send(q, &b, 0) == EOS_KERN_OK);
    assert(eos_queue_is_full(q));
    assert(eos_queue_send(q, &c, 0) == EOS_KERN_FULL);
    int out;
    eos_queue_peek(q, &out);
    assert(out == 1);
    eos_queue_delete(q);
    printf("[PASS] queue full/peek\n");
}

/* ---- Queue send waiter overflow ---- */

static eos_queue_handle_t q7_q;
static eos_task_handle_t q7_waiters[EOS_MAX_TASKS];
static int q7_next, q7_total, q7_overflow_reported, q7_enqueued;
static void (*q7_yield_hook)(void);

static void q7_hook(void)
{
    if (q7_next >= q7_total) return;
    eos_task_handle_t w = q7_waiters[q7_next++];
    eos_task_set_current_internal(w);
    int item = 0;
    int rc = eos_queue_send(q7_q, &item, EOS_WAIT_FOREVER);
    if (rc == EOS_KERN_NO_MEMORY) q7_overflow_reported = 1;
    else q7_enqueued++;
}

static void test_queue_send_waiter_overflow(void) {
    eos_kernel_init();
    assert(eos_queue_create(&q7_q, sizeof(int), 1) == EOS_KERN_OK);

    int filler = 42;
    assert(eos_queue_send(q7_q, &filler, EOS_NO_WAIT) == EOS_KERN_OK);

    q7_total = 0;
    for (int i = 0; i < EOS_MAX_TASKS - 2; i++) {
        char name[8];
        snprintf(name, sizeof(name), "qs%d", i);
        q7_waiters[q7_total++] = eos_task_create(name, test_entry, NULL, (uint8_t)(10 + i), 512);
        assert(q7_waiters[q7_total - 1] >= 0);
    }
    q7_next = 0;
    q7_enqueued = 0;
    q7_overflow_reported = 0;

    q7_yield_hook = q7_hook;
    eos_task_set_current_internal(q7_waiters[q7_next++]);
    int item = 1;
    int rc = eos_queue_send(q7_q, &item, EOS_WAIT_FOREVER);
    if (rc == EOS_KERN_NO_MEMORY) q7_overflow_reported = 1;
    q7_yield_hook = NULL;

    assert(q7_enqueued > 0);
    assert(q7_overflow_reported);
    assert(eos_queue_delete(q7_q) == EOS_KERN_OK);
    printf("[PASS] queue send waiter overflow\n");
}

/* ---- Stale send-waiter after a timeout/wakeup race ---- */

static eos_queue_handle_t q8_q;
static eos_task_handle_t q8_a, q8_b, q8_r;
static int q8_depth;

static void q8_hook(void)
{
    q8_depth++;
    if (q8_depth == 1) {
        /* A is blocked in send_waiters. B piles in behind it. */
        eos_task_set_current_internal(q8_b);
        int item = 2;
        assert(eos_queue_send(q8_q, &item, 10) == EOS_KERN_OK);
    } else if (q8_depth == 2) {
        /* Both A and B are queued as send waiters. A receiver drains one
         * item: that pops A (head of the wait list) and frees the slot,
         * which B's retry then consumes. B must leave the wait list on
         * that success path — otherwise a stale entry for B remains. */
        eos_task_set_current_internal(q8_r);
        int out = 0;
        assert(eos_queue_receive(q8_q, &out, EOS_NO_WAIT) == EOS_KERN_OK);
        assert(out == 42);
    }
}

static void test_queue_no_stale_send_waiter(void) {
    eos_kernel_init();
    assert(eos_queue_create(&q8_q, sizeof(int), 1) == EOS_KERN_OK);

    int filler = 42;
    assert(eos_queue_send(q8_q, &filler, EOS_NO_WAIT) == EOS_KERN_OK);

    q8_a = (eos_task_handle_t)eos_task_create("q8a", test_entry, NULL, 5, 512);
    q8_b = (eos_task_handle_t)eos_task_create("q8b", test_entry, NULL, 6, 512);
    q8_r = (eos_task_handle_t)eos_task_create("q8r", test_entry, NULL, 7, 512);
    q8_depth = 0;

    q7_yield_hook = q8_hook;
    eos_task_set_current_internal(q8_a);
    int item = 1;
    /* B stole the slot A was woken for, so A legitimately times out. */
    assert(eos_queue_send(q8_q, &item, 10) == EOS_KERN_TIMEOUT);
    q7_yield_hook = NULL;

    /* B's send already succeeded; it is now blocked on something else
     * entirely (here: a plain sleep). */
    eos_task_block_with_timeout(q8_b, 1000);
    assert(eos_task_get_state(q8_b) == EOS_TASK_BLOCKED);

    /* Drain B's item. If B's entry went stale in send_waiters, this
     * spuriously unblocks B from its unrelated sleep. */
    eos_task_set_current_internal(q8_r);
    int out = 0;
    assert(eos_queue_receive(q8_q, &out, EOS_NO_WAIT) == EOS_KERN_OK);
    assert(out == 2);
    assert(eos_task_get_state(q8_b) == EOS_TASK_BLOCKED);

    assert(eos_queue_delete(q8_q) == EOS_KERN_OK);
    printf("[PASS] queue send success clears wait-list entry\n");
}

static void test_task_stats(void) {
    eos_kernel_init();
    int h = eos_task_create("stats_task", test_entry, NULL, 3, 1024);
    assert(h >= 0);

    eos_task_stats_t stats;
    assert(eos_task_get_stats((eos_task_handle_t)h, &stats) == EOS_KERN_OK);
    assert(stats.id == (uint8_t)h);
    assert(strcmp(stats.name, "stats_task") == 0);
    assert(stats.priority == 3);
    assert(stats.state == EOS_TASK_READY);
    assert(stats.stack_size == 1024);

    eos_task_stats_t all_stats[EOS_MAX_TASKS];
    int count = 0;
    assert(eos_task_get_all_stats(all_stats, EOS_MAX_TASKS, &count) == EOS_KERN_OK);
    assert(count >= 2); // idle task (0) + stats_task
    assert(eos_task_get_stats(EOS_MAX_TASKS, &stats) == EOS_KERN_INVALID);
    assert(eos_task_get_stats(0, NULL) == EOS_KERN_INVALID);
    printf("[PASS] task runtime stats\n");
}

static int g_timer_fired = 0;
static void timer_cb(eos_swtimer_handle_t h, void *ctx) {
    (void)h;
    (void)ctx;
    g_timer_fired++;
}

extern void eos_task_wake_check(uint64_t current_tick);
extern void eos_swtimer_tick(uint64_t current_tick);
extern volatile uint64_t g_tick64;

static void test_tick_64bit_boundary(void) {
    eos_kernel_init();
    /* Counter just below the old 2^32 boundary — the 49.7-day wrap. */
    g_tick64 = 0xFFFFFFFFULL - 5;

    int h = eos_task_create("boundary_task", test_entry, NULL, 5, 1024);
    assert(h >= 0);

    /* Block 10 ticks: the deadline is 2^32 + 4, past the old wrap,
     * with no wrap in the 64-bit arithmetic. */
    eos_task_block_with_timeout((eos_task_handle_t)h, 10);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_BLOCKED);
    assert(g_tasks[h].wake_tick == 0x100000004ULL);

    /* Before the deadline: still blocked, on both sides of 2^32. */
    eos_task_wake_check(0xFFFFFFFFULL - 2);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_BLOCKED);
    eos_task_wake_check(0x100000003ULL);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_BLOCKED);

    /* Exact deadline: wakes. */
    eos_task_wake_check(0x100000004ULL);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_READY);

    /* Software timer across the same boundary. */
    eos_swtimer_handle_t tmr;
    g_timer_fired = 0;
    assert(eos_swtimer_create(&tmr, "tmr_boundary", 20, false, timer_cb, NULL) == EOS_KERN_OK);
    g_tick64 = 0xFFFFFFFFULL - 10;
    assert(eos_swtimer_start(tmr) == EOS_KERN_OK); /* deadline = 2^32 + 9 */

    /* Tick before the deadline: must not fire. */
    eos_swtimer_tick(0xFFFFFFFFULL - 5);
    assert(g_timer_fired == 0);

    /* Tick past the deadline: fires exactly once. */
    eos_swtimer_tick(0x10000000AULL);
    assert(g_timer_fired == 1);

    eos_swtimer_delete(tmr);
    printf("[PASS] tick crosses the 2^32 boundary\n");
}

static void test_wake_deadline_across_49d_boundary(void) {
    eos_kernel_init();

    /* A wake deadline 100 ms past the old 49.7-day wrap: the old 32-bit
     * code stored this deadline as 100 and woke the task immediately. */
    g_tick64 = 0xFFFFFFFFULL;
    int timed = eos_task_create("past49d", test_entry, NULL, 5, 1024);
    assert(timed >= 0);
    eos_task_block_with_timeout((eos_task_handle_t)timed, 100);
    assert(eos_task_get_state((eos_task_handle_t)timed) == EOS_TASK_BLOCKED);
    assert(g_tasks[timed].wake_tick == 0x100000063ULL);
    assert(g_tasks[timed].wake_armed == 1);

    /* One tick before the old wrap, and 99 ms past it: still blocked. */
    eos_task_wake_check(0xFFFFFFFFULL);
    assert(eos_task_get_state((eos_task_handle_t)timed) == EOS_TASK_BLOCKED);
    eos_task_wake_check(0x100000062ULL);
    assert(eos_task_get_state((eos_task_handle_t)timed) == EOS_TASK_BLOCKED);

    /* Exact deadline: wakes. */
    eos_task_wake_check(0x100000063ULL);
    assert(eos_task_get_state((eos_task_handle_t)timed) == EOS_TASK_READY);

    /* WAIT_FOREVER still arms no deadline, even at huge tick values. */
    int forever = eos_task_create("forever", test_entry, NULL, 5, 1024);
    assert(forever >= 0);
    eos_task_block_with_timeout((eos_task_handle_t)forever, EOS_WAIT_FOREVER);
    assert(eos_task_get_state((eos_task_handle_t)forever) == EOS_TASK_BLOCKED);
    assert(g_tasks[forever].wake_tick == 0);
    assert(g_tasks[forever].wake_armed == 0);

    eos_task_wake_check(0x100000063ULL);
    assert(eos_task_get_state((eos_task_handle_t)forever) == EOS_TASK_BLOCKED);
    eos_task_wake_check(0x200000000ULL);
    assert(eos_task_get_state((eos_task_handle_t)forever) == EOS_TASK_BLOCKED);

    printf("[PASS] wake deadline across the 49.7-day boundary\n");
}

static void test_wake_tick_zero_deadline(void) {
    eos_kernel_init();

    /* Deadline 0 is a real deadline, not "no deadline": block at tick 0
     * with timeout 0 and the task must wake at tick 0. */
    int h = eos_task_create("zero", test_entry, NULL, 5, 1024);
    assert(h >= 0);
    eos_task_block_with_timeout((eos_task_handle_t)h, 0);
    assert(g_tasks[h].wake_tick == 0);
    assert(g_tasks[h].wake_armed == 1);
    eos_task_wake_check(0);
    assert(eos_task_get_state((eos_task_handle_t)h) == EOS_TASK_READY);

    printf("[PASS] wake_tick zero is a real deadline\n");
}

static void test_tick_get64_storm(void) {
    eos_kernel_init();

    /* Storm the accessor across the old 2^32 boundary: every read must
     * match the counter exactly. A torn read would show up as a jump
     * backwards or a low/high word mix. On the host a 64-bit load is a
     * single instruction, so this pins the accessor contract and the
     * boundary behaviour; the torn-read protection itself is the IRQ
     * mask inside eos_tick_get64(). */
    g_tick64 = 0xFFFFFFFFULL - 1000;
    uint64_t expect = g_tick64;
    for (int i = 0; i < 5000; i++) {
        eos_kernel_tick();
        expect++;
        assert(eos_tick_get64() == expect);
        /* The low-word accessor stays consistent with the full one. */
        assert(eos_tick_get() == (uint32_t)expect);
    }
    assert(eos_tick_get64() == 0x100000000ULL + 3999);

    printf("[PASS] tick_get64 under SysTick storm across 2^32\n");
}

static void test_tick_reached_64bit(void) {
    /* Exact deadline, and just before / after it. */
    assert(EOS_TICK_REACHED(0x100000004ULL, 0x100000004ULL));
    assert(!EOS_TICK_REACHED(0x100000003ULL, 0x100000004ULL));
    assert(EOS_TICK_REACHED(0x100000005ULL, 0x100000004ULL));
    /* The old 32-bit form woke ~2^32 ticks early here: now=4 is far
     * before the 2^32+4 deadline and must NOT read as reached. */
    assert(!EOS_TICK_REACHED(4ULL, 0x100000004ULL));
    /* Far-future deadlines stay unreached; just-past ones read reached. */
    assert(!EOS_TICK_REACHED(0ULL, (1ULL << 62)));
    assert(EOS_TICK_REACHED((1ULL << 62) + 1, (1ULL << 62)));

    printf("[PASS] EOS_TICK_REACHED 64-bit semantics\n");
}

/* ---- A woken waiter whose resource was taken first keeps waiting ---- */

/* Post/send dequeues and readies a waiter but does not reserve the count or
 * item for it, so a task that runs first can take it. The woken waiter used
 * to return EOS_KERN_TIMEOUT even under EOS_WAIT_FOREVER. Here the "other
 * task" runs from the yield hook: on the first yield it gives and then takes
 * back; on the second it gives for real. */
static eos_sem_handle_t   st_sem;
static eos_queue_handle_t st_q;
static eos_task_handle_t  st_waiter, st_thief;
static int st_yields;

static void st_sem_hook(void)
{
    st_yields++;
    eos_task_set_current_internal(st_thief);
    assert(eos_sem_post(st_sem) == EOS_KERN_OK);
    if (st_yields == 1)
        assert(eos_sem_wait(st_sem, EOS_NO_WAIT) == EOS_KERN_OK);
    eos_task_set_current_internal(st_waiter);
}

static void st_recv_hook(void)
{
    int v = 7, got;
    st_yields++;
    eos_task_set_current_internal(st_thief);
    assert(eos_queue_send(st_q, &v, EOS_NO_WAIT) == EOS_KERN_OK);
    if (st_yields == 1)
        assert(eos_queue_receive(st_q, &got, EOS_NO_WAIT) == EOS_KERN_OK);
    eos_task_set_current_internal(st_waiter);
}

static void st_send_hook(void)
{
    int got, v = 9;
    st_yields++;
    eos_task_set_current_internal(st_thief);
    assert(eos_queue_receive(st_q, &got, EOS_NO_WAIT) == EOS_KERN_OK);
    if (st_yields == 1)
        assert(eos_queue_send(st_q, &v, EOS_NO_WAIT) == EOS_KERN_OK);
    eos_task_set_current_internal(st_waiter);
}

static void test_wait_forever_survives_a_stolen_wakeup(void) {
    eos_kernel_init();
    st_waiter = (eos_task_handle_t)eos_task_create("w", test_entry, NULL, 5, 512);
    st_thief  = (eos_task_handle_t)eos_task_create("t", test_entry, NULL, 1, 512);

    assert(eos_sem_create(&st_sem, 0, 1) == EOS_KERN_OK);
    eos_task_set_current_internal(st_waiter);
    st_yields = 0;
    q7_yield_hook = st_sem_hook;
    assert(eos_sem_wait(st_sem, EOS_WAIT_FOREVER) == EOS_KERN_OK);
    q7_yield_hook = NULL;
    assert(st_yields == 2);
    assert(eos_sem_get_count(st_sem) == 0);
    assert(eos_sem_delete(st_sem) == EOS_KERN_OK);

    int out = 0;
    assert(eos_queue_create(&st_q, sizeof(int), 1) == EOS_KERN_OK);
    st_yields = 0;
    q7_yield_hook = st_recv_hook;
    assert(eos_queue_receive(st_q, &out, EOS_WAIT_FOREVER) == EOS_KERN_OK);
    q7_yield_hook = NULL;
    assert(st_yields == 2 && out == 7);

    int full = 1, mine = 2;
    assert(eos_queue_send(st_q, &full, EOS_NO_WAIT) == EOS_KERN_OK);
    st_yields = 0;
    q7_yield_hook = st_send_hook;
    assert(eos_queue_send(st_q, &mine, EOS_WAIT_FOREVER) == EOS_KERN_OK);
    q7_yield_hook = NULL;
    assert(st_yields == 2);
    assert(eos_queue_receive(st_q, &out, EOS_NO_WAIT) == EOS_KERN_OK && out == mine);
    assert(eos_queue_delete(st_q) == EOS_KERN_OK);

    /* A real timeout still times out: nobody posts, the waiter stays queued. */
    assert(eos_sem_create(&st_sem, 0, 1) == EOS_KERN_OK);
    assert(eos_sem_wait(st_sem, 10) == EOS_KERN_TIMEOUT);
    assert(eos_sem_delete(st_sem) == EOS_KERN_OK);
    printf("[PASS] wait forever survives a stolen wakeup\n");
}

/* ---- A one-shot timer may restart itself from its own callback ---- */

static int rs_fired;
static void restart_once_cb(eos_swtimer_handle_t h, void *ctx) {
    (void)ctx;
    if (++rs_fired == 1)
        assert(eos_swtimer_start(h) == EOS_KERN_OK);
}

static void test_swtimer_one_shot_restart_from_callback(void) {
    eos_kernel_init();
    eos_swtimer_handle_t t;
    rs_fired = 0;
    assert(eos_swtimer_create(&t, "rs", 5, false, restart_once_cb, NULL) == EOS_KERN_OK);
    g_tick64 = 100;
    assert(eos_swtimer_start(t) == EOS_KERN_OK);      /* due at 105 */

    g_tick64 = 105;
    eos_swtimer_tick(105);                            /* fires, restarts: due at 110 */
    assert(rs_fired == 1);

    g_tick64 = 110;
    eos_swtimer_tick(110);                            /* the restart must stand */
    assert(rs_fired == 2);

    eos_swtimer_tick(200);                            /* one-shot, not restarted again */
    assert(rs_fired == 2);
    assert(eos_swtimer_delete(t) == EOS_KERN_OK);
    printf("[PASS] one-shot timer restarted from its callback\n");
}

/* ---- Deleting a blocked task removes it from the wait list ----
 * On target a deleted task never runs again. On the host the yield hook
 * returns into the deleted task's wait call, which then times out; the
 * tests ignore that return and check what the live tasks see. */

static int dw_low, dw_high, dw_other;
static eos_mutex_handle_t dw_m;
static eos_sem_handle_t dw_sem;
static eos_queue_handle_t dw_q;

static void dw_mutex_hook(void) {
    q7_yield_hook = NULL;
    eos_task_set_current_internal((eos_task_handle_t)dw_low);
    assert(eos_task_get_priority_internal((eos_task_handle_t)dw_low) == 1);
    assert(eos_task_delete((eos_task_handle_t)dw_high) == EOS_KERN_OK);
    /* The boost the dead waiter caused is gone... */
    assert(eos_task_get_priority_internal((eos_task_handle_t)dw_low) == 10);
    /* ...and the unlock frees the mutex instead of granting it to it. */
    assert(eos_mutex_unlock(dw_m) == EOS_KERN_OK);
    eos_task_set_current_internal((eos_task_handle_t)dw_other);
    assert(eos_mutex_lock(dw_m, EOS_NO_WAIT) == EOS_KERN_OK);
    assert(eos_mutex_unlock(dw_m) == EOS_KERN_OK);
}

static void dw_sem_post_hook(void) {
    q7_yield_hook = NULL;
    eos_task_set_current_internal((eos_task_handle_t)dw_low);
    assert(eos_sem_post(dw_sem) == EOS_KERN_OK);
    /* The deleted task had the better priority; the live one must wake. */
    assert(eos_task_get_state((eos_task_handle_t)dw_other) == EOS_TASK_READY);
}

static void dw_sem_hook(void) {
    eos_task_set_current_internal((eos_task_handle_t)dw_low);
    assert(eos_task_delete((eos_task_handle_t)dw_high) == EOS_KERN_OK);
    q7_yield_hook = dw_sem_post_hook;
    eos_task_set_current_internal((eos_task_handle_t)dw_other);
    assert(eos_sem_wait(dw_sem, EOS_WAIT_FOREVER) == EOS_KERN_OK);
}

static void dw_queue_send_hook(void) {
    q7_yield_hook = NULL;
    eos_task_set_current_internal((eos_task_handle_t)dw_low);
    int item = 7;
    assert(eos_queue_send(dw_q, &item, EOS_NO_WAIT) == EOS_KERN_OK);
    assert(eos_task_get_state((eos_task_handle_t)dw_other) == EOS_TASK_READY);
}

static void dw_queue_hook(void) {
    eos_task_set_current_internal((eos_task_handle_t)dw_low);
    assert(eos_task_delete((eos_task_handle_t)dw_high) == EOS_KERN_OK);
    q7_yield_hook = dw_queue_send_hook;
    eos_task_set_current_internal((eos_task_handle_t)dw_other);
    int got = 0;
    assert(eos_queue_receive(dw_q, &got, EOS_WAIT_FOREVER) == EOS_KERN_OK);
    assert(got == 7);
}

static void dw_setup(void) {
    eos_kernel_init();
    dw_low = eos_task_create("dw_low", test_entry, NULL, 10, 512);
    dw_high = eos_task_create("dw_high", test_entry, NULL, 1, 512);
    dw_other = eos_task_create("dw_other", test_entry, NULL, 5, 512);
    assert(dw_low > 0 && dw_high > 0 && dw_other > 0);
}

static void test_delete_blocked_task_leaves_wait_lists(void) {
    /* Mutex: high waits on a mutex low owns, then is deleted. */
    dw_setup();
    assert(eos_mutex_create(&dw_m) == EOS_KERN_OK);
    eos_task_set_current_internal((eos_task_handle_t)dw_low);
    assert(eos_mutex_lock(dw_m, EOS_NO_WAIT) == EOS_KERN_OK);
    q7_yield_hook = dw_mutex_hook;
    eos_task_set_current_internal((eos_task_handle_t)dw_high);
    (void)eos_mutex_lock(dw_m, EOS_WAIT_FOREVER);
    q7_yield_hook = NULL;
    assert(eos_mutex_delete(dw_m) == EOS_KERN_OK);

    /* Semaphore: high waits, is deleted, other waits behind it. */
    dw_setup();
    assert(eos_sem_create(&dw_sem, 0, 1) == EOS_KERN_OK);
    q7_yield_hook = dw_sem_hook;
    eos_task_set_current_internal((eos_task_handle_t)dw_high);
    (void)eos_sem_wait(dw_sem, EOS_WAIT_FOREVER);
    q7_yield_hook = NULL;
    assert(eos_sem_delete(dw_sem) == EOS_KERN_OK);

    /* Queue: the same with a receiver on an empty queue. */
    dw_setup();
    assert(eos_queue_create(&dw_q, sizeof(int), 1) == EOS_KERN_OK);
    q7_yield_hook = dw_queue_hook;
    eos_task_set_current_internal((eos_task_handle_t)dw_high);
    int unused;
    (void)eos_queue_receive(dw_q, &unused, EOS_WAIT_FOREVER);
    q7_yield_hook = NULL;
    assert(eos_queue_delete(dw_q) == EOS_KERN_OK);

    printf("[PASS] deleting a blocked task leaves the wait lists\n");
}

/* A task deleted while it owns a mutex: the mutex used to stay locked by
 * the dead handle, so its waiters slept forever and a task created in the
 * same slot could unlock it without ever locking it. */
static int mo_owner, mo_waiter, mo_other;
static eos_mutex_handle_t mo_m;

static void mo_delete_owner_hook(void) {
    q7_yield_hook = NULL;
    eos_task_set_current_internal((eos_task_handle_t)mo_other);
    assert(eos_task_delete((eos_task_handle_t)mo_owner) == EOS_KERN_OK);
    eos_task_set_current_internal((eos_task_handle_t)mo_waiter);
}

static void test_delete_mutex_owner_releases_the_mutex(void) {
    /* No waiters: the mutex is freed, and the slot's next task does not
     * inherit it. */
    eos_kernel_init();
    assert(eos_mutex_create(&mo_m) == EOS_KERN_OK);
    mo_owner = eos_task_create("mo_owner", test_entry, NULL, 5, 512);
    mo_other = eos_task_create("mo_other", test_entry, NULL, 5, 512);
    assert(mo_owner > 0 && mo_other > 0);
    eos_task_set_current_internal((eos_task_handle_t)mo_owner);
    assert(eos_mutex_lock(mo_m, EOS_NO_WAIT) == EOS_KERN_OK);
    assert(eos_mutex_lock(mo_m, EOS_NO_WAIT) == EOS_KERN_OK);   /* recursive */
    eos_task_set_current_internal((eos_task_handle_t)mo_other);
    assert(eos_task_delete((eos_task_handle_t)mo_owner) == EOS_KERN_OK);

    int reused = eos_task_create("mo_reuse", test_entry, NULL, 5, 512);
    assert(reused == mo_owner);                 /* same slot, same handle */
    eos_task_set_current_internal((eos_task_handle_t)reused);
    assert(eos_mutex_unlock(mo_m) == EOS_KERN_INVALID);
    eos_task_set_current_internal((eos_task_handle_t)mo_other);
    assert(eos_mutex_lock(mo_m, EOS_NO_WAIT) == EOS_KERN_OK);
    assert(eos_mutex_unlock(mo_m) == EOS_KERN_OK);
    assert(eos_mutex_delete(mo_m) == EOS_KERN_OK);

    /* A waiter: it is handed the mutex and its wait succeeds. */
    eos_kernel_init();
    assert(eos_mutex_create(&mo_m) == EOS_KERN_OK);
    mo_owner = eos_task_create("mo_owner", test_entry, NULL, 5, 512);
    mo_waiter = eos_task_create("mo_waiter", test_entry, NULL, 3, 512);
    mo_other = eos_task_create("mo_other", test_entry, NULL, 5, 512);
    assert(mo_owner > 0 && mo_waiter > 0 && mo_other > 0);
    eos_task_set_current_internal((eos_task_handle_t)mo_owner);
    assert(eos_mutex_lock(mo_m, EOS_NO_WAIT) == EOS_KERN_OK);
    q7_yield_hook = mo_delete_owner_hook;
    eos_task_set_current_internal((eos_task_handle_t)mo_waiter);
    assert(eos_mutex_lock(mo_m, EOS_WAIT_FOREVER) == EOS_KERN_OK);
    assert(q7_yield_hook == NULL);              /* the hook did run */
    assert(eos_task_get_state((eos_task_handle_t)mo_waiter) != EOS_TASK_BLOCKED);
    assert(eos_mutex_unlock(mo_m) == EOS_KERN_OK);
    assert(eos_mutex_delete(mo_m) == EOS_KERN_OK);

    printf("[PASS] deleting a mutex owner releases the mutex\n");
}

/* eos_task_unblock() made any task READY, so a post to a semaphore a
 * suspended (or overflow-killed) task was waiting on ran it anyway. */
static int ub_task, ub_other;
static eos_sem_handle_t ub_sem;

static void ub_suspend_and_post_hook(void) {
    q7_yield_hook = NULL;
    eos_task_set_current_internal((eos_task_handle_t)ub_other);
    assert(eos_task_suspend((eos_task_handle_t)ub_task) == EOS_KERN_OK);
    assert(eos_sem_post(ub_sem) == EOS_KERN_OK);
    assert(eos_task_get_state((eos_task_handle_t)ub_task) == EOS_TASK_SUSPENDED);
    assert(eos_task_resume((eos_task_handle_t)ub_task) == EOS_KERN_OK);
    eos_task_set_current_internal((eos_task_handle_t)ub_task);
}

static void ub_overflow_and_post_hook(void) {
    q7_yield_hook = NULL;
    /* The task overflowed its stack before it was switched out. */
    g_tasks[ub_task].stack_base[0] = 0;
    eos_task_set_current_internal((eos_task_handle_t)ub_task);
    eos_schedule();
    assert(eos_task_get_state((eos_task_handle_t)ub_task) == EOS_TASK_DELETED);
    eos_task_set_current_internal((eos_task_handle_t)ub_other);
    assert(eos_sem_post(ub_sem) == EOS_KERN_OK);
    assert(eos_task_get_state((eos_task_handle_t)ub_task) == EOS_TASK_DELETED);
    /* The post was not spent on the dead waiter: a live task gets it. */
    assert(eos_sem_wait(ub_sem, EOS_NO_WAIT) == EOS_KERN_OK);
}

static void ub_setup(void) {
    eos_kernel_init();
    ub_task = eos_task_create("ub_task", test_entry, NULL, 5, 512);
    ub_other = eos_task_create("ub_other", test_entry, NULL, 6, 512);
    assert(ub_task > 0 && ub_other > 0);
    assert(eos_sem_create(&ub_sem, 0, 1) == EOS_KERN_OK);
}

static void test_unblock_wakes_only_blocked_tasks(void) {
    ub_setup();
    q7_yield_hook = ub_suspend_and_post_hook;
    eos_task_set_current_internal((eos_task_handle_t)ub_task);
    (void)eos_sem_wait(ub_sem, EOS_WAIT_FOREVER);
    assert(q7_yield_hook == NULL);
    assert(eos_sem_delete(ub_sem) == EOS_KERN_OK);

    /* An overflowed task is retired: off the wait list, slot freed. */
    ub_setup();
    q7_yield_hook = ub_overflow_and_post_hook;
    eos_task_set_current_internal((eos_task_handle_t)ub_task);
    (void)eos_sem_wait(ub_sem, EOS_WAIT_FOREVER);
    assert(q7_yield_hook == NULL);
    eos_task_set_current_internal((eos_task_handle_t)ub_other);
    int reused = eos_task_create("ub_reuse", test_entry, NULL, 5, 512);
    assert(reused == ub_task);            /* the slot was freed */
    assert(eos_sem_delete(ub_sem) == EOS_KERN_OK);

    printf("[PASS] unblock wakes only blocked tasks; overflow retires the task\n");
}

/* Mock port functions for host-based simulation/testing */
uint32_t eos_port_enter_critical(void) {
    uint32_t previous = g_critical_depth;
    g_critical_depth++;
    return previous;
}
void eos_port_exit_critical(uint32_t state) {
    assert(g_critical_depth > 0);
    g_critical_depth = state;
}

/* Captures owner priority at yield so tests can observe PI boost mid-lock. */
static int g_yield_owner = -1;
static uint8_t g_yield_prio = 255;
void eos_port_yield(void)
{
    if (g_yield_owner >= 0)
        g_yield_prio = eos_task_get_priority_internal((eos_task_handle_t)g_yield_owner);
    if (q7_yield_hook) q7_yield_hook();
}
void eos_port_start_scheduler(void) {}
uint32_t *eos_port_init_stack(uint32_t *s, void (*e)(void*), void *a) {
    (void)e;
    (void)a;
    if (g_stack_init_hook) g_stack_init_hook();
    return s - 17;
}
void eos_port_start_first_task(void) {}

static void test_mutex_pi_timeout_restores_priority(void) {
    eos_kernel_init();
    eos_mutex_handle_t m;
    assert(eos_mutex_create(&m) == EOS_KERN_OK);

    int low = eos_task_create("low", test_entry, NULL, 10, 512);
    int high = eos_task_create("high", test_entry, NULL, 1, 512);
    assert(low >= 0 && high >= 0);

    eos_task_set_current_internal((eos_task_handle_t)low);
    assert(eos_mutex_lock(m, EOS_NO_WAIT) == EOS_KERN_OK);
    assert(eos_task_get_priority_internal((eos_task_handle_t)low) == 10);

    g_yield_owner = low;
    g_yield_prio = 255;
    eos_task_set_current_internal((eos_task_handle_t)high);
    assert(eos_mutex_lock(m, 10) == EOS_KERN_TIMEOUT);

    /* During the wait, the owner must have been boosted to the waiter's prio. */
    assert(g_yield_prio == 1);
    /* After timeout, the boost must not stick — that starves other work. */
    assert(eos_task_get_priority_internal((eos_task_handle_t)low) == 10);

    eos_task_set_current_internal((eos_task_handle_t)low);
    assert(eos_mutex_unlock(m) == EOS_KERN_OK);
    g_yield_owner = -1;
    printf("[PASS] mutex PI timeout restores owner priority\n");
}

static int kernel_tests_run = 0;
#define RUN(fn) do { fn(); kernel_tests_run++; } while (0)

int main(void) {
    printf("=== EoS Kernel Tests ===\n");
    RUN(test_kernel_init);
    RUN(test_idle_task_is_permanent);
    RUN(test_scheduler_selects_valid_task_and_tracks_stack);
    RUN(test_task_create);
    RUN(test_task_create_invalid);
    RUN(test_task_delete);
    RUN(test_task_delete_frees_stack);
    RUN(test_task_suspend_resume);
    RUN(test_mutex);
    RUN(test_mutex_pi_timeout_restores_priority);
    RUN(test_semaphore);
    RUN(test_queue);
    RUN(test_queue_full);
    RUN(test_queue_send_waiter_overflow);
    RUN(test_queue_no_stale_send_waiter);
    RUN(test_wait_forever_survives_a_stolen_wakeup);
    RUN(test_task_stats);
    RUN(test_tick_64bit_boundary);
    RUN(test_wake_deadline_across_49d_boundary);
    RUN(test_wake_tick_zero_deadline);
    RUN(test_tick_get64_storm);
    RUN(test_tick_reached_64bit);
    RUN(test_swtimer_one_shot_restart_from_callback);
    RUN(test_delete_blocked_task_leaves_wait_lists);
    RUN(test_delete_mutex_owner_releases_the_mutex);
    RUN(test_unblock_wakes_only_blocked_tasks);
    /* Counted rather than written out: the literal said 12/12 while a
     * thirteenth test sat in this file uncalled, so the number agreed
     * with the omission instead of exposing it. */
    printf("=== ALL KERNEL TESTS PASSED (%d/%d) ===\n",
           kernel_tests_run, kernel_tests_run);
    return 0;
}
