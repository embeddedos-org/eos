// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file kernel_internal.h
 * @brief Internal kernel API shared between task.c, sync.c, and ipc.c
 *
 * NOT part of the public API. Only included by kernel source files.
 */

#ifndef EOS_KERNEL_INTERNAL_H
#define EOS_KERNEL_INTERNAL_H

#include "eos/kernel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Global tick counter — 64-bit milliseconds since boot (T64 slice 2),
 * incremented by SysTick or the platform timer. A 32-bit tick wrapped
 * every ~49.7 days; the 64-bit base does not wrap in practice (~584
 * million years at 1 ms). Read it only through eos_tick_get64(): on a
 * 32-bit MCU the load is two 32-bit ops, and the accessor masks
 * interrupts around it, so no torn value is ever observed. The ISR
 * increment is safe unmasked: SysTick runs at the lowest priority on
 * Cortex-M and the tick runs under the dispatch lock on Xtensa SMP.
 *
 * Tickless idle (SC1, open) must ADD elapsed ticks to g_tick64 from the
 * wake source when it re-arms the timer — never re-derive the count from
 * a 32-bit value. This slice names that constraint; it does not
 * implement tickless idle. */
extern volatile uint64_t g_tick64;

/* Task array — accessible to sync.c and ipc.c for priority inheritance */
extern eos_task_t g_tasks[EOS_MAX_TASKS];

/* Stack-pointer slots shared with the architecture context-switch handler.
 * With EOS_SMP_CORES > 1 each CPU has its own (g_cpu_sp[cpu]), and
 * g_current_sp names the calling CPU's. */
#if EOS_SMP_CORES > 1
extern uint32_t **g_cpu_sp[EOS_SMP_CORES];
#define g_current_sp (g_cpu_sp[eos_port_cpu_id()])
uint32_t eos_port_cpu_id(void);
#else
extern uint32_t **g_current_sp;
extern uint32_t **g_next_sp;
#endif

/**
 * @brief Select the next runnable task during a context switch.
 *
 * The port saves the outgoing CPU stack pointer through g_current_sp before
 * calling this function. On return, both stack-pointer slots identify the
 * newly running task so the port can restore it and save it on the next switch.
 */
void eos_schedule(void);

/**
 * @brief True once @p now has reached or passed @p deadline.
 *
 * Compares the signed 64-bit difference rather than the two values
 * directly, so the result stays correct for any deadline less than
 * 2^63 ticks ahead — effectively unbounded at 1 ms per tick. An
 * absolute `now >= deadline` test fires immediately as soon as the
 * deadline wraps, waking the task roughly 2^32 ticks early; the old
 * 32-bit form had the same failure at the 2^32 boundary (~49.7 days).
 *
 * Valid while the deadline is less than 2^63 ticks ahead.
 */
#define EOS_TICK_REACHED(now, deadline) ((int64_t)((uint64_t)(now) - (uint64_t)(deadline)) >= 0)

/**
 * @brief Get a task's current priority.
 */
uint8_t eos_task_get_priority_internal(eos_task_handle_t h);

/**
 * @brief Set a task's priority (used for priority inheritance).
 */
void eos_task_set_priority_internal(eos_task_handle_t h, uint8_t prio);

/**
 * @brief Make @p h the running task. Handles >= EOS_MAX_TASKS clear it.
 *
 * Used by host tests to exercise multi-task mutex/IPC paths without a
 * running context switcher. Not part of the public kernel API.
 */
void eos_task_set_current_internal(eos_task_handle_t h);

/**
 * @brief Block a task with a timeout.
 *
 * Sets the task state to BLOCKED and wake_tick to g_tick64 + timeout_ms,
 * marking the deadline live via wake_armed. If timeout_ms is
 * EOS_WAIT_FOREVER, wake_armed stays 0 and the task never auto-wakes.
 */
void eos_task_block_with_timeout(eos_task_handle_t h, uint32_t timeout_ms);

/**
 * @brief Unblock a task (set state to READY, disarm the wake deadline).
 */
void eos_task_unblock(eos_task_handle_t h);

/**
 * @brief Drop a task that is being deleted from every wait list.
 *
 * eos_sync_forget_task() covers mutex and semaphore waiters (sync.c) and
 * re-derives the priority of any mutex owner the task was boosting;
 * eos_ipc_forget_task() covers queue send/receive waiters (ipc.c).
 * Called by eos_task_delete() inside its critical section.
 */
void eos_sync_forget_task(eos_task_handle_t h);
void eos_ipc_forget_task(eos_task_handle_t h);

#ifdef __cplusplus
}
#endif

#endif /* EOS_KERNEL_INTERNAL_H */
