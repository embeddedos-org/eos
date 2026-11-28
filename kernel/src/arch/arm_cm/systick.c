// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file systick.c
 * @brief ARM Cortex-M SysTick handler for EoS kernel
 *
 * Increments the system tick counter, checks for tasks to wake,
 * processes software timers, and triggers PendSV for rescheduling.
 */

#include "eos/kernel.h"
#include "eos/arch.h"

/* ICSR register for pending PendSV */
#define ICSR        (*(volatile uint32_t *)0xE000ED04)
#define PENDSVSET   (1U << 28)

/* The 64-bit tick counter lives in task.c; this file reads it only
 * through eos_tick_get64() (kernel.h), never directly. */

/* Scheduler needs-reschedule flag */
extern volatile uint8_t g_needs_reschedule;

/* Software timer tick processing (implemented in task.c) */
extern void eos_swtimer_tick(uint64_t current_tick);

/* Task wake check (implemented in task.c) */
extern void eos_task_wake_check(uint64_t current_tick);

/**
 * @brief SysTick interrupt handler.
 *
 * Called every tick (typically 1 ms). Increments tick counter,
 * wakes blocked tasks whose wake_tick has elapsed, processes
 * software timers, and requests a context switch if needed.
 */
void SysTick_Handler(void)
{
    eos_kernel_tick();  /* Increments g_tick64 */

    /* Wake any tasks whose delay has expired. The tick is read through
     * the guarded accessor: SysTick runs at the lowest priority, so no
     * reader can preempt the increment, and the accessor masks
     * interrupts around the 64-bit load in any case. */
    eos_task_wake_check(eos_tick_get64());

    /* Process software timers */
    eos_swtimer_tick(eos_tick_get64());

    /* Request context switch — PendSV will fire at tail-chain priority */
    ICSR = PENDSVSET;
}
