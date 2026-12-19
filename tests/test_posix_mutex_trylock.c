// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * pthread_mutex_trylock() on a mutex the calling thread already holds
 * returns EBUSY. POSIX says trylock returns at once if the mutex is locked
 * "by any thread, including the current thread"; only a
 * PTHREAD_MUTEX_RECURSIVE mutex may be taken again, and this layer's
 * mutexes are the default type (pthread_mutexattr_t carries no type). The
 * kernel mutex underneath is recursive, so trylock by the owner returned 0
 * and took a second level: the owner's one unlock then left the mutex held,
 * and every other thread waited on it forever.
 *
 * posix_sync.c is #included with its POSIX names renamed (it defines the
 * pthread_mutex_* family and the types, which would otherwise collide with
 * the host libc's), the way test_posix_io.c does, and runs on the real
 * kernel mutexes.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eos/kernel.h"
#include "eos/arch.h"

#define pthread_mutex_t          eos_test_pthread_mutex_t
#define pthread_mutexattr_t      eos_test_pthread_mutexattr_t
#define pthread_cond_t           eos_test_pthread_cond_t
#define pthread_condattr_t       eos_test_pthread_condattr_t
#define pthread_rwlock_t         eos_test_pthread_rwlock_t
#define pthread_rwlockattr_t     eos_test_pthread_rwlockattr_t
#define sem_t                    eos_test_sem_t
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
#include "../services/posix/src/posix_sync.c"

/* The kernel's port layer, as the other host suites stub it: nothing here
 * ever blocks, so no task switch is needed. */
void eos_port_start_first_task(void) {}
void eos_port_yield(void) {}
uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
uint32_t *eos_port_init_stack(uint32_t *top, void (*entry)(void *), void *arg)
{
    (void)entry; (void)arg;
    return top;
}

int main(void)
{
    assert(eos_kernel_init() == EOS_KERN_OK);

    pthread_mutex_t m;
    memset(&m, 0, sizeof(m));
    assert(pthread_mutex_init(&m, NULL) == 0);

    /* A free mutex is taken. */
    assert(pthread_mutex_trylock(&m) == 0);

    /* Held by this thread: EBUSY, and no second level is taken. */
    int rc = pthread_mutex_trylock(&m);
    printf("trylock by the owner: %d (expected EBUSY, %d)\n", rc, EBUSY);
    fflush(stdout);
    assert(rc == EBUSY);

    /* So one unlock frees it: a second unlock finds it not locked. */
    assert(pthread_mutex_unlock(&m) == 0);
    assert(pthread_mutex_unlock(&m) == EPERM);

    /* The same after a lock() rather than a trylock(). */
    assert(pthread_mutex_lock(&m) == 0);
    assert(pthread_mutex_trylock(&m) == EBUSY);
    assert(pthread_mutex_unlock(&m) == 0);
    assert(pthread_mutex_unlock(&m) == EPERM);

    /* And a free mutex can be taken by trylock again afterwards. */
    assert(pthread_mutex_trylock(&m) == 0);
    assert(pthread_mutex_unlock(&m) == 0);
    assert(pthread_mutex_destroy(&m) == 0);

    printf("test_posix_mutex_trylock: all checks passed\n");
    return 0;
}
