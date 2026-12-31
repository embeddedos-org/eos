// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * services/vxworks/src/vxworks_int.c compiled and exercised on the host.
 *
 * intConnect() bridges a VxWorks ISR, which takes an int, to an EoS IRQ
 * handler, which takes nothing, through one generated trampoline per vector.
 * A wrong entry in that hand-written table would run another vector's ISR, so
 * every vector is connected and fired here.
 *
 * vxworks_int.c is #included and the three HAL interrupt calls it makes are
 * stubbed. eos_irq_register() records the handler it is given, and an
 * interrupt is modelled by calling that handler.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

#include "../services/vxworks/src/vxworks_int.c"

/* ---- Stubs ---- */

static void  (*stub_handler[EOS_VXWORKS_MAX_VECTORS])(void);
static uint8_t stub_priority[EOS_VXWORKS_MAX_VECTORS];
static int     stub_register_calls;
static bool    stub_fail_register;     /* models a HAL that refuses the IRQ */
static bool    stub_fire_on_register;  /* models an IRQ already pending     */
static bool    stub_irqs_on;

int eos_irq_register(uint16_t irq_num, void (*handler)(void), uint8_t priority) {
    stub_register_calls++;
    if (stub_fail_register) return -1;
    assert(irq_num < EOS_VXWORKS_MAX_VECTORS);
    stub_handler[irq_num] = handler;
    stub_priority[irq_num] = priority;
    if (stub_fire_on_register) handler();
    return 0;
}
void eos_irq_disable(void) { stub_irqs_on = false; }
void eos_irq_enable(void) { stub_irqs_on = true; }

/* ---- Cases ---- */

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

static int isr_a_calls, isr_a_param;
static int isr_b_calls, isr_b_param;
static void isr_a(int parameter) { isr_a_calls++; isr_a_param = parameter; }
static void isr_b(int parameter) { isr_b_calls++; isr_b_param = parameter; }

static void reset(void) {
    memset(s_isr_table, 0, sizeof(s_isr_table));
    s_int_lock_depth = 0;
    memset(stub_handler, 0, sizeof(stub_handler));
    memset(stub_priority, 0, sizeof(stub_priority));
    stub_register_calls = 0;
    stub_fail_register = false;
    stub_fire_on_register = false;
    stub_irqs_on = true;
    isr_a_calls = isr_a_param = 0;
    isr_b_calls = isr_b_param = 0;
}

static void test_every_vector_runs_its_own_isr(void) {
    reset();
    for (int v = 0; v < EOS_VXWORKS_MAX_VECTORS; v++) {
        assert(intConnect(v, isr_a, 1000 + v) == OK);
        assert(stub_priority[v] == EOS_VXWORKS_DEFAULT_IRQ_PRIO);
    }
    /* Fired only once all are connected, so a shared slot would show. */
    for (int v = 0; v < EOS_VXWORKS_MAX_VECTORS; v++) {
        stub_handler[v]();
        assert(isr_a_calls == v + 1);
        assert(isr_a_param == 1000 + v);
    }
    PASS("every vector runs its own ISR with its own parameter");
}

static void test_invalid_arguments_are_refused(void) {
    reset();
    assert(intConnect(-1, isr_a, 0) == ERROR);
    assert(intConnect(EOS_VXWORKS_MAX_VECTORS, isr_a, 0) == ERROR);
    assert(intConnect(0, NULL, 0) == ERROR);
    assert(stub_register_calls == 0);
    PASS("a bad vector or NULL routine is refused before the HAL is called");
}

static void test_reconnect_replaces_the_isr(void) {
    reset();
    assert(intConnect(5, isr_a, 1) == OK);
    assert(intConnect(5, isr_b, 2) == OK);
    stub_handler[5]();
    assert(isr_a_calls == 0);
    assert(isr_b_calls == 1 && isr_b_param == 2);
    PASS("connecting a vector again replaces its ISR");
}

static void test_pending_interrupt_is_not_lost(void) {
    reset();
    stub_fire_on_register = true;
    assert(intConnect(3, isr_a, 42) == OK);
    assert(isr_a_calls == 1 && isr_a_param == 42);
    PASS("an interrupt that fires during registration reaches the new ISR");
}

static void test_failed_connect_keeps_the_previous_isr(void) {
    reset();
    assert(intConnect(7, isr_a, 11) == OK);
    stub_fail_register = true;
    assert(intConnect(7, isr_b, 22) == ERROR);
    stub_handler[7]();             /* the HAL still holds this vector */
    assert(isr_b_calls == 0);
    assert(isr_a_calls == 1 && isr_a_param == 11);
    PASS("a refused intConnect() leaves the ISR already connected in place");
}

static void test_failed_first_connect_leaves_vector_unconnected(void) {
    reset();
    stub_fail_register = true;
    assert(intConnect(9, isr_a, 1) == ERROR);
    assert(s_isr_table[9].routine == NULL);
    assert(!s_isr_table[9].connected);
    PASS("a refused first intConnect() leaves the vector unconnected");
}

static void test_nested_locks_enable_only_at_the_outermost_unlock(void) {
    reset();
    int outer = intLock();
    assert(!stub_irqs_on);
    int inner = intLock();
    assert(!stub_irqs_on);
    intUnlock(inner);
    assert(!stub_irqs_on);
    intUnlock(outer);
    assert(stub_irqs_on);

    /* The nesting count is back to zero, so a second round behaves alike. */
    int key = intLock();
    assert(!stub_irqs_on);
    intUnlock(key);
    assert(stub_irqs_on);
    PASS("nested intLock() keeps interrupts off until the outermost intUnlock()");
}

int main(void) {
    printf("=== vxworks_int ===\n");
    test_every_vector_runs_its_own_isr();
    test_invalid_arguments_are_refused();
    test_reconnect_replaces_the_isr();
    test_pending_interrupt_is_not_lost();
    test_nested_locks_enable_only_at_the_outermost_unlock();
    test_failed_connect_keeps_the_previous_isr();
    test_failed_first_connect_leaves_vector_unconnected();
    printf("=== %d passed ===\n", passed);
    return 0;
}
