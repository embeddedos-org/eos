// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file ipc.c
 * @brief Message queues with timeout-capable blocking
 */

#include "eos/kernel.h"
#include "eos/kernel_internal.h"
#include "eos/arch.h"
#include <string.h>

#define Q_MAX_WAITERS 8

/* Bytes of item storage in each queue: item_size * capacity must fit. */
#define Q_STORAGE_BYTES (16 * 64)

typedef struct {
    uint8_t  in_use;
    uint8_t  *buf;
    uint8_t  _storage[Q_STORAGE_BYTES];
    size_t   item_size;
    uint32_t capacity, head, tail, count;
    /* Send waiters (blocked because queue is full) */
    uint8_t  send_waiters[Q_MAX_WAITERS];
    uint8_t  send_waiter_count;
    /* Receive waiters (blocked because queue is empty) */
    uint8_t  recv_waiters[Q_MAX_WAITERS];
    uint8_t  recv_waiter_count;
} queue_t;

static queue_t g_q[EOS_MAX_QUEUES];

static inline int q_valid(eos_queue_handle_t h)
{
    return h < EOS_MAX_QUEUES && g_q[h].in_use;
}

/* Copy @p item in at the head. The caller has checked there is room. */
static void q_put(queue_t *q, const void *item)
{
    memcpy(q->buf + q->head * q->item_size, item, q->item_size);
    q->head = (q->head + 1) % q->capacity;
    q->count++;
}

/* Copy the item at the tail out, leaving it queued. */
static void q_peek_tail(const queue_t *q, void *item)
{
    memcpy(item, q->buf + q->tail * q->item_size, q->item_size);
}

/* Copy the item at the tail out and drop it. The queue is not empty. */
static void q_get(queue_t *q, void *item)
{
    q_peek_tail(q, item);
    q->tail = (q->tail + 1) % q->capacity;
    q->count--;
}

static int q_remove_waiter(uint8_t *waiters, uint8_t *count, uint8_t task)
{
    for (int i = 0; i < *count; i++) {
        if (waiters[i] != task) continue;
        for (int j = i; j < *count - 1; j++)
            waiters[j] = waiters[j + 1];
        (*count)--;
        return 1;
    }
    return 0;
}

/* Dequeue and ready the longest-waiting task on a wait list, if any. */
static void q_wake_first(uint8_t *waiters, uint8_t *count)
{
    if (*count == 0) return;
    uint8_t waker = waiters[0];
    q_remove_waiter(waiters, count, waker);
    eos_task_unblock(waker);
}

/* A blocked sender/receiver that wakes to find nothing for it either timed
 * out (it is still on the wait list) or was woken by the other side and then
 * lost the slot/item to a task that ran first. The second case used to
 * return EOS_KERN_TIMEOUT even under EOS_WAIT_FOREVER; it now waits again
 * for whatever time remains. */
static int q_wait_again(int still_queued, uint32_t timeout_ms,
                        uint32_t deadline, uint32_t *remaining,
                        uint8_t waiter_count)
{
    if (still_queued) return 0;
    if (timeout_ms != EOS_WAIT_FOREVER) {
        int32_t left = (int32_t)(deadline - eos_tick_get());
        if (left <= 0) return 0;
        *remaining = (uint32_t)left;
    }
    return waiter_count < Q_MAX_WAITERS;
}

int eos_queue_create(eos_queue_handle_t *out, size_t item_size, uint32_t capacity)
{
    if (!out || item_size == 0 || capacity == 0) return EOS_KERN_INVALID;
    /* Compare via division so item_size * capacity cannot wrap size_t
     * (e.g. item_size=0x10000000, capacity=16 on 32-bit targets). */
    if (capacity > Q_STORAGE_BYTES / item_size) return EOS_KERN_NO_MEMORY;

    uint32_t crit = eos_port_enter_critical();
    for (int i = 0; i < EOS_MAX_QUEUES; i++) {
        if (!g_q[i].in_use) {
            memset(&g_q[i], 0, sizeof(queue_t));
            g_q[i].in_use = 1;
            g_q[i].item_size = item_size;
            g_q[i].capacity = capacity;
            g_q[i].buf = g_q[i]._storage;
            *out = (uint8_t)i;
            eos_port_exit_critical(crit);
            return EOS_KERN_OK;
        }
    }
    eos_port_exit_critical(crit);
    return EOS_KERN_NO_MEMORY;
}

int eos_queue_send(eos_queue_handle_t h, const void *item, uint32_t timeout_ms)
{
    if (!q_valid(h) || !item) return EOS_KERN_INVALID;
    queue_t *q = &g_q[h];

    uint32_t crit = eos_port_enter_critical();

    /* Try to enqueue, then wake a receiver if any are waiting */
    if (q->count < q->capacity) {
        q_put(q, item);
        q_wake_first(q->recv_waiters, &q->recv_waiter_count);
        eos_port_exit_critical(crit);
        return EOS_KERN_OK;
    }

    /* Queue full — block or fail */
    if (timeout_ms == EOS_NO_WAIT) {
        eos_port_exit_critical(crit);
        return EOS_KERN_FULL;
    }

    if (q->send_waiter_count >= Q_MAX_WAITERS) {
        eos_port_exit_critical(crit);
        return EOS_KERN_NO_MEMORY;
    }

    uint8_t caller = (uint8_t)eos_task_get_current();
    uint32_t deadline = eos_tick_get() + timeout_ms;   /* ticks are ms */
    uint32_t remaining = timeout_ms;

    /* A receiver dequeues and readies one sender but does not reserve the
     * free slot for it; see q_wait_again(). */
    for (;;) {
        q->send_waiters[q->send_waiter_count++] = caller;
        eos_task_block_with_timeout(caller, remaining);
        eos_port_exit_critical(crit);
        eos_port_yield();

        crit = eos_port_enter_critical();
        int still_queued = q_remove_waiter(q->send_waiters,
                                           &q->send_waiter_count, caller);
        if (q->count < q->capacity) {
            q_put(q, item);
            eos_port_exit_critical(crit);
            return EOS_KERN_OK;
        }
        if (!q_wait_again(still_queued, timeout_ms, deadline, &remaining,
                          q->send_waiter_count))
            break;
    }
    eos_port_exit_critical(crit);
    return EOS_KERN_TIMEOUT;
}

int eos_queue_receive(eos_queue_handle_t h, void *item, uint32_t timeout_ms)
{
    if (!q_valid(h) || !item) return EOS_KERN_INVALID;
    queue_t *q = &g_q[h];

    uint32_t crit = eos_port_enter_critical();

    /* Try to dequeue, then wake a sender if any are waiting */
    if (q->count > 0) {
        q_get(q, item);
        q_wake_first(q->send_waiters, &q->send_waiter_count);
        eos_port_exit_critical(crit);
        return EOS_KERN_OK;
    }

    /* Queue empty — block or fail */
    if (timeout_ms == EOS_NO_WAIT) {
        eos_port_exit_critical(crit);
        return EOS_KERN_EMPTY;
    }

    if (q->recv_waiter_count >= Q_MAX_WAITERS) {
        eos_port_exit_critical(crit);
        return EOS_KERN_NO_MEMORY;
    }

    uint8_t caller = (uint8_t)eos_task_get_current();
    uint32_t deadline = eos_tick_get() + timeout_ms;   /* ticks are ms */
    uint32_t remaining = timeout_ms;

    /* A sender dequeues and readies one receiver but does not reserve the
     * item for it; see q_wait_again(). */
    for (;;) {
        q->recv_waiters[q->recv_waiter_count++] = caller;
        eos_task_block_with_timeout(caller, remaining);
        eos_port_exit_critical(crit);
        eos_port_yield();

        crit = eos_port_enter_critical();
        int still_queued = q_remove_waiter(q->recv_waiters,
                                           &q->recv_waiter_count, caller);
        if (q->count > 0) {
            q_get(q, item);
            eos_port_exit_critical(crit);
            return EOS_KERN_OK;
        }
        if (!q_wait_again(still_queued, timeout_ms, deadline, &remaining,
                          q->recv_waiter_count))
            break;
    }
    eos_port_exit_critical(crit);
    return EOS_KERN_TIMEOUT;
}

int eos_queue_peek(eos_queue_handle_t h, void *item)
{
    if (!q_valid(h) || !item) return EOS_KERN_INVALID;
    uint32_t crit = eos_port_enter_critical();
    if (g_q[h].count == 0) {
        eos_port_exit_critical(crit);
        return EOS_KERN_EMPTY;
    }
    q_peek_tail(&g_q[h], item);
    eos_port_exit_critical(crit);
    return EOS_KERN_OK;
}

void eos_ipc_forget_task(eos_task_handle_t h)
{
    for (int i = 0; i < EOS_MAX_QUEUES; i++) {
        if (!g_q[i].in_use) continue;
        q_remove_waiter(g_q[i].send_waiters, &g_q[i].send_waiter_count, h);
        q_remove_waiter(g_q[i].recv_waiters, &g_q[i].recv_waiter_count, h);
    }
}

int eos_queue_delete(eos_queue_handle_t h)
{
    if (!q_valid(h)) return EOS_KERN_INVALID;
    uint32_t crit = eos_port_enter_critical();
    /* Wake all waiters */
    for (int i = 0; i < g_q[h].send_waiter_count; i++)
        eos_task_unblock(g_q[h].send_waiters[i]);
    for (int i = 0; i < g_q[h].recv_waiter_count; i++)
        eos_task_unblock(g_q[h].recv_waiters[i]);
    g_q[h].in_use = 0;
    eos_port_exit_critical(crit);
    return EOS_KERN_OK;
}

uint32_t eos_queue_count(eos_queue_handle_t h)
{
    if (!q_valid(h)) return 0;
    return g_q[h].count;
}

bool eos_queue_is_full(eos_queue_handle_t h)
{
    if (!q_valid(h)) return false;
    return g_q[h].count >= g_q[h].capacity;
}

bool eos_queue_is_empty(eos_queue_handle_t h)
{
    if (!q_valid(h)) return true;
    return g_q[h].count == 0;
}
