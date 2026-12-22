// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * services/vxworks/src/vxworks_task.c compiled and exercised on the host.
 *
 * In VxWorks a task ends when its entry point returns. An EoS task function
 * must never return: the ports set its return address to a fault (ARM
 * Cortex-M LR = 0xFFFFFFFE, Xtensa eos_xtensa_task_returned). So the
 * VxWorks wrapper has to end the task itself and free its table slot.
 *
 * vxworks_task.c is #included and the kernel calls it makes are stubbed.
 * The task body is run by calling the entry function eos_task_create() was
 * given. eos_task_delete() on the running task does not return on a real
 * kernel; the stub models that with longjmp() back into the test. A wrapper
 * that returns instead is reported as a failure.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>
#include "../services/vxworks/src/vxworks_task.c"

/* ---- Stubs ---- */

static eos_task_func_t   stub_entry;
static void             *stub_arg;
static const char       *stub_name;           /* name the kernel was given */
static int               stub_next_handle = 1;
static eos_task_handle_t stub_current;
static int               stub_deleted = -1;
static bool              stub_run_on_create;   /* models a preempting create */
static bool              stub_fail_create;     /* models a create that fails */
static jmp_buf           stub_task_end;
static bool              stub_in_task;

static void run_task(void) {
    stub_deleted = -1;
    stub_in_task = true;
    if (setjmp(stub_task_end) == 0) {
        stub_entry(stub_arg);
        stub_in_task = false;
        /* Reaching here means the wrapper returned to the kernel. */
        assert(!"task wrapper returned to the kernel instead of ending the task");
    }
    stub_in_task = false;
}

int eos_task_create(const char *name, eos_task_func_t entry, void *arg,
                    uint8_t priority, uint32_t stack_size) {
    (void)priority; (void)stack_size;
    if (stub_fail_create) return EOS_KERN_NO_MEMORY;
    stub_name = name;
    stub_entry = entry;
    stub_arg = arg;
    stub_current = (eos_task_handle_t)stub_next_handle++;
    if (stub_run_on_create) run_task();
    return (int)stub_current;
}
int eos_task_delete(eos_task_handle_t h) {
    stub_deleted = h;
    if (stub_in_task && h == stub_current) longjmp(stub_task_end, 1);
    return EOS_KERN_OK;
}
eos_task_handle_t eos_task_get_current(void) { return stub_current; }
void eos_task_yield(void) { }
int eos_task_suspend(eos_task_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_task_resume(eos_task_handle_t h) { (void)h; return EOS_KERN_OK; }
void eos_task_delay_ms(uint32_t ms) { (void)ms; }
const char *eos_task_get_name(eos_task_handle_t h) { (void)h; return "tVx"; }
void eos_irq_disable(void) { }
void eos_irq_enable(void) { }

/* ---- Cases ---- */

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

static int body_runs;
static int body(int a1, int a2, int a3, int a4, int a5,
                int a6, int a7, int a8, int a9, int a10) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6;
    (void)a7; (void)a8; (void)a9; (void)a10;
    body_runs += a1;
    return 0;
}

static void reset(void) {
    memset(s_task_table, 0, sizeof(s_task_table));
    stub_run_on_create = false;
    stub_fail_create = false;
    body_runs = 0;
}

static void test_returning_entry_ends_its_task(void) {
    reset();
    TASK_ID t = taskSpawn("tOne", 100, 0, 1024, body, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(t != TASK_ID_ERROR);
    eos_task_handle_t h = stub_current;
    run_task();
    assert(body_runs == 1);
    assert(stub_deleted == h);               /* the task deleted itself */
    assert(!s_task_table[t - 1].in_use);     /* and gave its slot back  */
    PASS("a task whose entry returns is deleted and frees its slot");
}

static void test_finished_tasks_do_not_use_up_the_table(void) {
    reset();
    for (int i = 0; i < 3 * EOS_VXWORKS_MAX_TASKS; i++) {
        TASK_ID t = taskSpawn("tShort", 100, 0, 1024, body, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0);
        assert(t != TASK_ID_ERROR);
        run_task();
    }
    assert(body_runs == 3 * EOS_VXWORKS_MAX_TASKS);
    PASS("spawning short-lived tasks keeps working past the table size");
}

static void test_task_that_ends_inside_create_frees_its_slot(void) {
    reset();
    stub_run_on_create = true;     /* higher priority: runs before taskSpawn returns */
    TASK_ID t = taskSpawn("tHigh", 0, 0, 1024, body, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(t != TASK_ID_ERROR);
    assert(body_runs == 1);
    assert(!s_task_table[t - 1].in_use);
    PASS("a task that runs and ends inside eos_task_create() frees its slot");
}

static void test_spawn_failure_releases_slot(void) {
    reset();
    TASK_ID t = taskSpawn("tBad", 100, 0, 0, body, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(t == TASK_ID_ERROR);
    for (int i = 0; i < EOS_VXWORKS_MAX_TASKS; i++) assert(!s_task_table[i].in_use);
    PASS("invalid spawn arguments leave the table empty");
}

static void test_failed_task_creation_releases_slot(void) {
    reset();
    stub_fail_create = true;       /* valid arguments, but the kernel refuses */
    for (int i = 0; i < 2 * EOS_VXWORKS_MAX_TASKS; i++) {
        TASK_ID t = taskSpawn("tNoMem", 100, 0, 1024, body, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
        assert(t == TASK_ID_ERROR);
    }
    for (int i = 0; i < EOS_VXWORKS_MAX_TASKS; i++) assert(!s_task_table[i].in_use);
    stub_fail_create = false;
    TASK_ID t = taskSpawn("tOk", 100, 0, 1024, body, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(t != TASK_ID_ERROR);
    PASS("a spawn whose task creation fails leaves the table empty");
}

/* VxWorks copies the name: a caller may build it in a buffer it reuses, as
 * in `sprintf(buf, "tWork%d", i); taskSpawn(buf, ...)` in a loop. The kernel
 * keeps the pointer it is given, so the layer must hand it a copy. */
static void test_spawn_keeps_its_own_copy_of_the_name(void) {
    reset();
    char buf[16];
    strcpy(buf, "tWork0");
    TASK_ID t = taskSpawn(buf, 100, 0, 1024, body, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(t != TASK_ID_ERROR);
    strcpy(buf, "tWork1");                   /* the caller reuses its buffer */
    assert(stub_name != buf);
    assert(strcmp(stub_name, "tWork0") == 0);
    PASS("a spawned task keeps its name after the caller's buffer changes");
}

static void test_spawn_refuses_a_name_too_long_to_copy(void) {
    reset();
    char name[EOS_VXWORKS_TASK_NAME_MAX + 2];  /* one character too many */
    memset(name, 'n', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    TASK_ID t = taskSpawn(name, 100, 0, 1024, body, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(t == TASK_ID_ERROR);
    for (int i = 0; i < EOS_VXWORKS_MAX_TASKS; i++) assert(!s_task_table[i].in_use);
    name[sizeof(name) - 2] = '\0';          /* the longest name that fits */
    t = taskSpawn(name, 100, 0, 1024, body, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    assert(t != TASK_ID_ERROR);
    assert(strcmp(stub_name, name) == 0);
    PASS("a name too long for the copy is refused, not truncated");
}

int main(void) {
    printf("=== vxworks_task ===\n");
    test_returning_entry_ends_its_task();
    test_finished_tasks_do_not_use_up_the_table();
    test_task_that_ends_inside_create_frees_its_slot();
    test_spawn_failure_releases_slot();
    test_failed_task_creation_releases_slot();
    test_spawn_keeps_its_own_copy_of_the_name();
    test_spawn_refuses_a_name_too_long_to_copy();
    printf("=== %d passed ===\n", passed);
    return 0;
}
