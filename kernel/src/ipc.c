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

typedef struct {
    uint8_t  in_use;
    uint8_t  *buf;
    uint8_t  _storage[16 * 64];
    size_t   item_size;
    uint32_t capacity, head, tail, count;
    /* Send waiters (blocked because queue is full) */
    uint8_t  send_waiters[Q_MAX_WAITERS];
    uint8_t  send_waiter_count;
    /* Receive waiters (blocked because queue is empty) */
    uint8_t  recv_waiters[Q_MAX_WAITERS];
    uint8_t  recv_waiter_count;
    /* Bumped by every create and delete of this slot, and kept across the
     * memset in create. A task that blocks on the queue compares it on
     * waking: a handle is only a slot index, so the queue it blocked on may
     * have been deleted and the slot re-created -- with another item_size --
     * before it runs again. */
    uint32_t gen;
} queue_t;

static queue_t g_q[EOS_MAX_QUEUES];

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
    if (capacity > sizeof(g_q[0]._storage) / item_size) return EOS_KERN_NO_MEMORY;

    uint32_t crit = eos_port_enter_critical();
    for (int i = 0; i < EOS_MAX_QUEUES; i++) {
        if (!g_q[i].in_use) {
            uint32_t gen = g_q[i].gen;
            memset(&g_q[i], 0, sizeof(queue_t));
            g_q[i].gen = gen + 1;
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
    if (h >= EOS_MAX_QUEUES || !item) return EOS_KERN_INVALID;

    uint32_t crit = eos_port_enter_critical();
    if (!g_q[h].in_use) {
        eos_port_exit_critical(crit);
        return EOS_KERN_INVALID;
    }
    /* The caller's item is sized for this queue; see queue_t.gen. */
    const uint32_t gen = g_q[h].gen;

    /* Try to enqueue */
    if (g_q[h].count < g_q[h].capacity) {
        memcpy(g_q[h].buf + g_q[h].head * g_q[h].item_size, item, g_q[h].item_size);
        g_q[h].head = (g_q[h].head + 1) % g_q[h].capacity;
        g_q[h].count++;

        /* Wake a receiver if any are waiting */
        if (g_q[h].recv_waiter_count > 0) {
            uint8_t waker = g_q[h].recv_waiters[0];
            for (int j = 0; j < g_q[h].recv_waiter_count - 1; j++)
                g_q[h].recv_waiters[j] = g_q[h].recv_waiters[j + 1];
            g_q[h].recv_waiter_count--;
            eos_task_unblock(waker);
        }

        eos_port_exit_critical(crit);
        return EOS_KERN_OK;
    }

    /* Queue full — block or fail */
    if (timeout_ms == EOS_NO_WAIT) {
        eos_port_exit_critical(crit);
        return EOS_KERN_FULL;
    }

    if (g_q[h].send_waiter_count >= Q_MAX_WAITERS) {
        eos_port_exit_critical(crit);
        return EOS_KERN_NO_MEMORY;
    }

    uint8_t caller = (uint8_t)eos_task_get_current();
    uint32_t deadline = eos_tick_get() + timeout_ms;   /* ticks are ms */
    uint32_t remaining = timeout_ms;

    /* A receiver dequeues and readies one sender but does not reserve the
     * free slot for it; see q_wait_again(). */
    for (;;) {
        g_q[h].send_waiters[g_q[h].send_waiter_count++] = caller;
        eos_task_block_with_timeout(caller, remaining);
        eos_port_exit_critical(crit);
        eos_port_yield();

        crit = eos_port_enter_critical();
        /* Deleted while this task was blocked, and perhaps re-created with
         * a larger item_size: storing the caller's item would copy that many
         * bytes from a buffer sized for the old queue, and post it into a
         * queue the caller never sent to. The waiter list went with the old
         * queue. */
        if (!g_q[h].in_use || g_q[h].gen != gen) {
            eos_port_exit_critical(crit);
            return EOS_KERN_INVALID;
        }
        int still_queued = q_remove_waiter(g_q[h].send_waiters,
                                           &g_q[h].send_waiter_count, caller);
        if (g_q[h].count < g_q[h].capacity) {
            memcpy(g_q[h].buf + g_q[h].head * g_q[h].item_size, item, g_q[h].item_size);
            g_q[h].head = (g_q[h].head + 1) % g_q[h].capacity;
            g_q[h].count++;
            eos_port_exit_critical(crit);
            return EOS_KERN_OK;
        }
        if (!q_wait_again(still_queued, timeout_ms, deadline, &remaining,
                          g_q[h].send_waiter_count))
            break;
    }
    eos_port_exit_critical(crit);
    return EOS_KERN_TIMEOUT;
}

int eos_queue_receive(eos_queue_handle_t h, void *item, uint32_t timeout_ms)
{
    if (h >= EOS_MAX_QUEUES || !g_q[h].in_use || !item) return EOS_KERN_INVALID;

    uint32_t crit = eos_port_enter_critical();

    if (g_q[h].count > 0) {
        memcpy(item, g_q[h].buf + g_q[h].tail * g_q[h].item_size, g_q[h].item_size);
        g_q[h].tail = (g_q[h].tail + 1) % g_q[h].capacity;
        g_q[h].count--;

        /* Wake a sender if any are waiting */
        if (g_q[h].send_waiter_count > 0) {
            uint8_t waker = g_q[h].send_waiters[0];
            for (int j = 0; j < g_q[h].send_waiter_count - 1; j++)
                g_q[h].send_waiters[j] = g_q[h].send_waiters[j + 1];
            g_q[h].send_waiter_count--;
            eos_task_unblock(waker);
        }

        eos_port_exit_critical(crit);
        return EOS_KERN_OK;
    }

    /* Queue empty — block or fail */
    if (timeout_ms == EOS_NO_WAIT) {
        eos_port_exit_critical(crit);
        return EOS_KERN_EMPTY;
    }

    if (g_q[h].recv_waiter_count >= Q_MAX_WAITERS) {
        eos_port_exit_critical(crit);
        return EOS_KERN_NO_MEMORY;
    }

    uint8_t caller = (uint8_t)eos_task_get_current();
    uint32_t deadline = eos_tick_get() + timeout_ms;   /* ticks are ms */
    uint32_t remaining = timeout_ms;

    /* A sender dequeues and readies one receiver but does not reserve the
     * item for it; see q_wait_again(). */
    for (;;) {
        g_q[h].recv_waiters[g_q[h].recv_waiter_count++] = caller;
        eos_task_block_with_timeout(caller, remaining);
        eos_port_exit_critical(crit);
        eos_port_yield();

        crit = eos_port_enter_critical();
        int still_queued = q_remove_waiter(g_q[h].recv_waiters,
                                           &g_q[h].recv_waiter_count, caller);
        if (g_q[h].count > 0) {
            memcpy(item, g_q[h].buf + g_q[h].tail * g_q[h].item_size, g_q[h].item_size);
            g_q[h].tail = (g_q[h].tail + 1) % g_q[h].capacity;
            g_q[h].count--;
            eos_port_exit_critical(crit);
            return EOS_KERN_OK;
        }
        if (!q_wait_again(still_queued, timeout_ms, deadline, &remaining,
                          g_q[h].recv_waiter_count))
            break;
    }
    eos_port_exit_critical(crit);
    return EOS_KERN_TIMEOUT;
}

int eos_queue_peek(eos_queue_handle_t h, void *item)
{
    if (h >= EOS_MAX_QUEUES || !g_q[h].in_use || !item) return EOS_KERN_INVALID;
    uint32_t crit = eos_port_enter_critical();
    if (g_q[h].count == 0) {
        eos_port_exit_critical(crit);
        return EOS_KERN_EMPTY;
    }
    memcpy(item, g_q[h].buf + g_q[h].tail * g_q[h].item_size, g_q[h].item_size);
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
    if (h >= EOS_MAX_QUEUES || !g_q[h].in_use) return EOS_KERN_INVALID;
    uint32_t crit = eos_port_enter_critical();
    /* Wake all waiters */
    for (int i = 0; i < g_q[h].send_waiter_count; i++)
        eos_task_unblock(g_q[h].send_waiters[i]);
    for (int i = 0; i < g_q[h].recv_waiter_count; i++)
        eos_task_unblock(g_q[h].recv_waiters[i]);
    g_q[h].in_use = 0;
    g_q[h].gen++;
    eos_port_exit_critical(crit);
    return EOS_KERN_OK;
}

uint32_t eos_queue_count(eos_queue_handle_t h)
{
    if (h >= EOS_MAX_QUEUES || !g_q[h].in_use) return 0;
    return g_q[h].count;
}

bool eos_queue_is_full(eos_queue_handle_t h)
{
    if (h >= EOS_MAX_QUEUES || !g_q[h].in_use) return false;
    return g_q[h].count >= g_q[h].capacity;
}

bool eos_queue_is_empty(eos_queue_handle_t h)
{
    if (h >= EOS_MAX_QUEUES || !g_q[h].in_use) return true;
    return g_q[h].count == 0;
}
