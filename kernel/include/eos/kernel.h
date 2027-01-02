// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file kernel.h
 * @brief EoS Lightweight RTOS Kernel API
 *
 * Provides task management, synchronization primitives (mutex, semaphore),
 * inter-process communication (message queues, mailboxes), and software timers
 * for resource-constrained embedded systems.
 */

#ifndef EOS_KERNEL_H
#define EOS_KERNEL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Kernel Configuration
 * ============================================================ */

#ifndef EOS_MAX_TASKS
#define EOS_MAX_TASKS       16
#endif

/* Smallest stack eos_task_create() accepts, in bytes: the port's initial
 * context frame (17 words on Cortex-M), 8-byte alignment slack and the
 * canary word, with headroom. A smaller stack had its initial frame written
 * over the previous task's stack. */
/*
 * CPUs the scheduler runs tasks on. 1 (the default) is the single-CPU
 * kernel, unchanged. More needs a port that implements the SMP hooks in
 * eos/arch.h (the Xtensa LX6 port does, for the ESP32's two cores): each
 * CPU gets an idle task (handles 0 .. EOS_SMP_CORES-1), the kernel's
 * critical section becomes a lock shared by all CPUs, and a task may be
 * limited to some CPUs with eos_task_set_core_mask().
 */
#ifndef EOS_SMP_CORES
#define EOS_SMP_CORES 1
#endif

#ifndef EOS_MIN_STACK_SIZE
#define EOS_MIN_STACK_SIZE  128
#endif

#ifndef EOS_MAX_MUTEXES
#define EOS_MAX_MUTEXES     8
#endif

#ifndef EOS_MAX_SEMAPHORES
#define EOS_MAX_SEMAPHORES  8
#endif

#ifndef EOS_MAX_QUEUES
#define EOS_MAX_QUEUES      8
#endif

#ifndef EOS_MAX_TIMERS
#define EOS_MAX_TIMERS      8
#endif

#define EOS_WAIT_FOREVER    0xFFFFFFFFU
#define EOS_NO_WAIT         0U

/* ============================================================
 * Kernel Return Codes
 * ============================================================ */

#define EOS_KERN_OK          0
#define EOS_KERN_ERR        -1
#define EOS_KERN_TIMEOUT    -2
#define EOS_KERN_FULL       -3
#define EOS_KERN_EMPTY      -4
#define EOS_KERN_INVALID    -5
#define EOS_KERN_NO_MEMORY  -6

/* ============================================================
 * Task Management
 * ============================================================ */

typedef enum {
    EOS_TASK_READY     = 0,
    EOS_TASK_RUNNING   = 1,
    EOS_TASK_BLOCKED   = 2,
    EOS_TASK_SUSPENDED = 3,
    EOS_TASK_DELETED   = 4,
} eos_task_state_t;

typedef void (*eos_task_func_t)(void *arg);

typedef struct {
    uint8_t id;
    const char *name;
    eos_task_state_t state;
    uint8_t priority;
    uint8_t base_priority;
    uint32_t stack_size;
    eos_task_func_t entry;
    void *arg;
    uint32_t *stack_base;
    uint32_t *stack_ptr;
    uint64_t wake_tick;   /* 64-bit tick deadline (T64 slice 2); 0 when disarmed */
    uint8_t  wake_armed;   /* 1 when wake_tick holds a real deadline */
    uint32_t run_count;
#if EOS_SMP_CORES > 1
    uint32_t core_mask;    /* CPUs the task may run on: bit n is CPU n */
#endif
} eos_task_t;

typedef uint8_t eos_task_handle_t;

int  eos_kernel_init(void);
void eos_kernel_start(void);
bool eos_kernel_is_running(void);

/* stack_size 0 selects 1024 bytes; any other value below
 * EOS_MIN_STACK_SIZE returns EOS_KERN_INVALID. */
int eos_task_create(const char *name, eos_task_func_t entry, void *arg,
                     uint8_t priority, uint32_t stack_size);

/**
 * @brief Delete a task; its slot becomes available to eos_task_create().
 * @param handle  Task handle (slot index) returned by eos_task_create().
 * @return EOS_KERN_OK on success; EOS_KERN_INVALID for an idle task's
 *         handle, an out-of-range handle, or a slot that holds no task.
 *
 * Handle 0 is the idle task (handles 0 .. EOS_SMP_CORES-1 on SMP, one per
 * CPU), and it is permanent: it is the task the scheduler falls back to
 * when nothing else is runnable, so it can be neither deleted nor
 * suspended.
 */
int  eos_task_delete(eos_task_handle_t handle);

/**
 * @brief Suspend a task until eos_task_resume() is called on it.
 * @param handle  Task handle (slot index) returned by eos_task_create().
 * @return EOS_KERN_OK on success; EOS_KERN_INVALID for an idle task's
 *         handle, an out-of-range handle, or a slot whose entry is NULL
 *         (never created, or deleted through eos_task_delete()).
 *
 * The idle task(s) are permanent; see eos_task_delete().
 */
int  eos_task_suspend(eos_task_handle_t handle);
int  eos_task_resume(eos_task_handle_t handle);
void eos_task_yield(void);
void eos_task_delay_ms(uint32_t ms);
eos_task_handle_t eos_task_get_current(void);

#if EOS_SMP_CORES > 1
/**
 * @brief Limit a task to some CPUs (bit n = CPU n). A running task moves at
 *        its next reschedule. The idle tasks keep one CPU each.
 * @return EOS_KERN_OK; EOS_KERN_INVALID for an idle task, a handle with no
 *         task, or a mask naming no existing CPU.
 */
int eos_task_set_core_mask(eos_task_handle_t handle, uint32_t mask);
/** @brief The CPU running @p handle now, or -1 if no CPU is. */
int eos_task_get_cpu(eos_task_handle_t handle);
/** @brief The CPU executing the caller. */
uint32_t eos_kernel_cpu_id(void);
/** @brief Run the scheduler on a secondary CPU (called by the port on CPUs
 *         1 .. EOS_SMP_CORES-1 once eos_kernel_start() has started them);
 *         does not return. */
void eos_kernel_start_secondary(void);
#endif
eos_task_state_t  eos_task_get_state(eos_task_handle_t handle);
const char       *eos_task_get_name(eos_task_handle_t handle);

/* ============================================================
 * Task Runtime Statistics
 * ============================================================ */

/**
 * @brief Per-task runtime statistics snapshot.
 *
 * Populated by eos_task_get_stats() / eos_task_get_all_stats().
 * Useful for debugging stack usage and CPU utilization on
 * resource-constrained targets.
 */
typedef struct {
    uint8_t          id;          /**< Task slot index */
    const char      *name;       /**< Task name (may be NULL) */
    uint8_t          priority;   /**< Current priority (0 = highest) */
    eos_task_state_t state;      /**< Current task state */
    uint32_t         run_count;  /**< Number of times the task was scheduled */
    uint32_t         stack_used; /**< Estimated stack bytes consumed */
    uint32_t         stack_size; /**< Total stack allocation in bytes */
} eos_task_stats_t;

/**
 * @brief Get runtime statistics for a single task.
 * @param handle  Task handle (slot index).
 * @param out     Pointer to stats structure to fill.
 * @return EOS_KERN_OK on success.
 */
int eos_task_get_stats(eos_task_handle_t handle, eos_task_stats_t *out);

/**
 * @brief Get runtime statistics for all active tasks.
 * @param out         Array to fill with stats entries.
 * @param max_entries Maximum number of entries in @p out.
 * @param count       Output: actual number of entries written.
 * @return EOS_KERN_OK on success.
 */
int eos_task_get_all_stats(eos_task_stats_t *out, int max_entries, int *count);

/* ============================================================
 * Mutex
 * ============================================================ */

typedef uint8_t eos_mutex_handle_t;

int eos_mutex_create(eos_mutex_handle_t *out);
int eos_mutex_lock(eos_mutex_handle_t handle, uint32_t timeout_ms);
int eos_mutex_unlock(eos_mutex_handle_t handle);
int eos_mutex_delete(eos_mutex_handle_t handle);

/* ============================================================
 * Semaphore
 * ============================================================ */

typedef uint8_t eos_sem_handle_t;

int eos_sem_create(eos_sem_handle_t *out, uint32_t initial, uint32_t max);
int eos_sem_wait(eos_sem_handle_t handle, uint32_t timeout_ms);
int eos_sem_post(eos_sem_handle_t handle);
int eos_sem_delete(eos_sem_handle_t handle);
uint32_t eos_sem_get_count(eos_sem_handle_t handle);

/* ============================================================
 * Message Queue
 * ============================================================ */

typedef uint8_t eos_queue_handle_t;

int eos_queue_create(eos_queue_handle_t *out, size_t item_size, uint32_t capacity);
int eos_queue_send(eos_queue_handle_t handle, const void *item, uint32_t timeout_ms);
/**
 * Send a message shorter than the queue's item size.
 *
 * Reads exactly @p len bytes from @p item and zero-fills the rest of the
 * slot, so the receiver never sees bytes from past the end of the sender's
 * buffer. eos_queue_send() always reads the full item size; use this when
 * the sender's buffer may be smaller.
 *
 * @param handle     Queue from eos_queue_create().
 * @param item       Message bytes; must not be NULL.
 * @param len        Bytes to read from @p item; at most the item size.
 * @param timeout_ms As for eos_queue_send().
 * @return EOS_KERN_OK, or EOS_KERN_INVALID (bad handle, NULL item,
 *         len > item size, or the queue was deleted while this task was
 *         blocked on it), EOS_KERN_FULL, EOS_KERN_TIMEOUT,
 *         EOS_KERN_NO_MEMORY as for eos_queue_send().
 *
 * Example:
 * @code
 *   eos_queue_handle_t q;
 *   eos_queue_create(&q, 16, 4);
 *   eos_queue_send_len(q, "hi", 3, EOS_NO_WAIT);  // slot = "hi\0" + 13 zeros
 * @endcode
 */
int eos_queue_send_len(eos_queue_handle_t handle, const void *item, size_t len,
                       uint32_t timeout_ms);
int eos_queue_receive(eos_queue_handle_t handle, void *item, uint32_t timeout_ms);
int eos_queue_peek(eos_queue_handle_t handle, void *item);
int eos_queue_delete(eos_queue_handle_t handle);
uint32_t eos_queue_count(eos_queue_handle_t handle);
bool eos_queue_is_full(eos_queue_handle_t handle);
bool eos_queue_is_empty(eos_queue_handle_t handle);

/* ============================================================
 * Software Timer
 * ============================================================ */

typedef uint8_t eos_swtimer_handle_t;
typedef void (*eos_swtimer_callback_t)(eos_swtimer_handle_t handle, void *ctx);

int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                        uint32_t period_ms, bool auto_reload,
                        eos_swtimer_callback_t callback, void *ctx);
int eos_swtimer_start(eos_swtimer_handle_t handle);
int eos_swtimer_stop(eos_swtimer_handle_t handle);
int eos_swtimer_reset(eos_swtimer_handle_t handle);
int eos_swtimer_delete(eos_swtimer_handle_t handle);

/* ============================================================
 * Kernel Tick (called from ISR)
 * ============================================================ */

void eos_kernel_tick(void);

/**
 * @brief Low 32 bits of the free-running kernel tick counter (1 ms).
 *
 * The full counter is 64-bit (see eos_tick_get64()); this returns its
 * low word, so it wraps every ~49.7 days. Use it only for short
 * intervals and bounded timeouts, where 32-bit wrap arithmetic stays
 * correct (deadlines less than 2^31 ticks ahead) — that is what the
 * sync/IPC wait paths do. Anything that must survive the 49.7-day
 * boundary must use eos_tick_get64().
 */
uint32_t eos_tick_get(void);

/**
 * @brief Current value of the free-running 64-bit kernel tick counter.
 *
 * Defined in kernel/src/task.c. Masks interrupts around the 64-bit load
 * (eos_port_enter_critical()/eos_port_exit_critical()), so the value is
 * never torn on a 32-bit MCU even when read from a higher-priority ISR;
 * see the g_tick64 declaration in kernel_internal.h. The tick is read on
 * wake-check and timer paths, not in a cycle-counted inner loop, so the
 * few cycles of bounded IRQ latency per read are affordable. No 64-bit
 * division anywhere in the tick path.
 */
uint64_t eos_tick_get64(void);

#ifdef __cplusplus
}
#endif

#endif /* EOS_KERNEL_H */
