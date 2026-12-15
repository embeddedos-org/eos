// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * pthread_rwlock_unlock() from a task that does not hold the write lock is
 * refused. It posted every reader slot before releasing the writer mutex and
 * ignored the mutex's refusal, so readers got in while the writer was still
 * writing, and the call returned 0.
 *
 * posix_sync.c is #included with its POSIX names renamed, as
 * test_posix_threads.c does. The kernel calls are modelled below: one counting
 * semaphore and one mutex that only its owner can unlock.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>

#define pthread_mutex_init       eos_test_pthread_mutex_init
#define pthread_mutex_destroy    eos_test_pthread_mutex_destroy
#define pthread_mutex_lock       eos_test_pthread_mutex_lock
#define pthread_mutex_trylock    eos_test_pthread_mutex_trylock
#define pthread_mutex_unlock     eos_test_pthread_mutex_unlock
#define pthread_cond_init        eos_test_pthread_cond_init
#define pthread_cond_destroy     eos_test_pthread_cond_destroy
#define pthread_cond_wait        eos_test_pthread_cond_wait
#define pthread_cond_signal      eos_test_pthread_cond_signal
#define pthread_cond_broadcast   eos_test_pthread_cond_broadcast
#define pthread_rwlock_init      eos_test_pthread_rwlock_init
#define pthread_rwlock_destroy   eos_test_pthread_rwlock_destroy
#define pthread_rwlock_rdlock    eos_test_pthread_rwlock_rdlock
#define pthread_rwlock_wrlock    eos_test_pthread_rwlock_wrlock
#define pthread_rwlock_unlock    eos_test_pthread_rwlock_unlock
#define sem_init                 eos_test_sem_init
#define sem_destroy              eos_test_sem_destroy
#define sem_wait                 eos_test_sem_wait
#define sem_trywait              eos_test_sem_trywait
#define sem_post                 eos_test_sem_post
#define sem_getvalue             eos_test_sem_getvalue
#define pthread_mutex_t          eos_test_pthread_mutex_t
#define pthread_mutexattr_t      eos_test_pthread_mutexattr_t
#define pthread_cond_t           eos_test_pthread_cond_t
#define pthread_condattr_t       eos_test_pthread_condattr_t
#define pthread_rwlock_t         eos_test_pthread_rwlock_t
#define pthread_rwlockattr_t     eos_test_pthread_rwlockattr_t
#define sem_t                    eos_test_sem_t
#include "../services/posix/src/posix_sync.c"

/* ---- Kernel model ---- */

static int      current_task = 1;
static int      mutex_owner;         /* 0: unlocked */
static uint32_t slots, slots_max;
static int      sem_waits_left = -1; /* waits before one fails; -1: never */

int eos_sem_create(eos_sem_handle_t *out, uint32_t initial, uint32_t max)
{
    *out = 0; slots = initial; slots_max = max;
    return EOS_KERN_OK;
}
int eos_sem_wait(eos_sem_handle_t h, uint32_t timeout_ms)
{
    (void)h; (void)timeout_ms;
    if (sem_waits_left == 0) return EOS_KERN_INVALID;
    if (sem_waits_left > 0) sem_waits_left--;
    if (slots == 0) return EOS_KERN_TIMEOUT;   /* would block */
    slots--;
    return EOS_KERN_OK;
}
int eos_sem_post(eos_sem_handle_t h)
{
    (void)h;
    if (slots >= slots_max) return EOS_KERN_FULL;
    slots++;
    return EOS_KERN_OK;
}
int eos_sem_delete(eos_sem_handle_t h) { (void)h; return EOS_KERN_OK; }
uint32_t eos_sem_get_count(eos_sem_handle_t h) { (void)h; return slots; }

int eos_mutex_create(eos_mutex_handle_t *out)
{
    *out = 0; mutex_owner = 0;
    return EOS_KERN_OK;
}
int eos_mutex_lock(eos_mutex_handle_t h, uint32_t timeout_ms)
{
    (void)h; (void)timeout_ms;
    if (mutex_owner != 0) return EOS_KERN_TIMEOUT;   /* would block */
    mutex_owner = current_task;
    return EOS_KERN_OK;
}
int eos_mutex_unlock(eos_mutex_handle_t h)
{
    (void)h;
    if (mutex_owner != current_task) return EOS_KERN_INVALID;
    mutex_owner = 0;
    return EOS_KERN_OK;
}
int eos_mutex_delete(eos_mutex_handle_t h) { (void)h; return EOS_KERN_OK; }

void eos_irq_disable(void) {}
void eos_irq_enable(void) {}

int main(void)
{
    pthread_rwlock_t rw;
    assert(pthread_rwlock_init(&rw, NULL) == 0);

    /* Task 1 writes; task 2's unlock is refused and lets no reader in. */
    current_task = 1;
    assert(pthread_rwlock_wrlock(&rw) == 0);
    current_task = 2;
    assert(pthread_rwlock_unlock(&rw) == EPERM);
    assert(slots == 0);
    assert(pthread_rwlock_rdlock(&rw) != 0);

    /* The writer's own unlock opens the lock. */
    current_task = 1;
    assert(pthread_rwlock_unlock(&rw) == 0);
    assert(slots == EOS_POSIX_RWLOCK_MAX_READERS && mutex_owner == 0);

    /* Unlocking a lock nobody holds is refused as well. */
    assert(pthread_rwlock_unlock(&rw) == EPERM);

    /* Readers are unaffected. */
    assert(pthread_rwlock_rdlock(&rw) == 0);
    current_task = 2;
    assert(pthread_rwlock_rdlock(&rw) == 0);
    assert(pthread_rwlock_unlock(&rw) == 0);
    assert(pthread_rwlock_unlock(&rw) == 0);
    assert(slots == EOS_POSIX_RWLOCK_MAX_READERS);

    /* A write lock that fails part way returns the slots it took. */
    sem_waits_left = 3;
    assert(pthread_rwlock_wrlock(&rw) != 0);
    sem_waits_left = -1;
    assert(slots == EOS_POSIX_RWLOCK_MAX_READERS && mutex_owner == 0);
    assert(pthread_rwlock_wrlock(&rw) == 0);
    assert(pthread_rwlock_unlock(&rw) == 0);

    printf("test_posix_rwlock: all checks passed\n");
    return 0;
}
