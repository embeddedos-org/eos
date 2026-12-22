// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * POSIX synchronisation objects set up with their static initializers.
 *
 * services/posix/include/eos/posix_sync.h defines PTHREAD_MUTEX_INITIALIZER,
 * PTHREAD_COND_INITIALIZER and PTHREAD_RWLOCK_INITIALIZER. POSIX says an
 * object so initialised is equivalent to one passed to the *_init() call
 * with default attributes, so it must be usable without that call.
 *
 * posix_sync.c defines the pthread_* and sem_* names, which would collide
 * with the host's, so it is #included with them renamed (the way
 * test_posix_threads.c does) and runs over the real kernel semaphores and
 * mutexes, with the port layer stubbed as test_kernel.c stubs it.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>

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

/* Host port layer for the kernel, as test_kernel.c provides it, and the
 * HAL interrupt mask posix_sync.c brackets its counters with. */
uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
void eos_port_yield(void) {}
void eos_port_start_scheduler(void) {}
uint32_t *eos_port_init_stack(uint32_t *s, void (*e)(void *), void *a) {
    (void)e; (void)a; return s - 17;
}
void eos_port_start_first_task(void) {}
void eos_irq_disable(void) {}
void eos_irq_enable(void) {}

static int failures = 0;

#define CHECK(cond, what)                                                    \
    do {                                                                     \
        if (cond) {                                                          \
            printf("  [PASS] %s\n", (what));                                 \
        } else {                                                             \
            printf("  [FAIL] %s (%s:%d)\n", (what), __FILE__, __LINE__);     \
            failures++;                                                      \
        }                                                                    \
    } while (0)

/* A statically initialised rwlock refused every call with EINVAL, so it
 * could never be locked at all. */
static void test_static_rwlock_is_usable(void) {
    eos_kernel_init();
    pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;

    CHECK(pthread_rwlock_rdlock(&rw) == 0, "rdlock on a static rwlock");
    CHECK(pthread_rwlock_rdlock(&rw) == 0, "a second reader shares it");
    CHECK(pthread_rwlock_unlock(&rw) == 0, "first reader unlocks");
    CHECK(pthread_rwlock_unlock(&rw) == 0, "second reader unlocks");

    pthread_rwlock_t rw2 = PTHREAD_RWLOCK_INITIALIZER;
    CHECK(pthread_rwlock_wrlock(&rw2) == 0, "wrlock on a static rwlock");
    CHECK(pthread_rwlock_unlock(&rw2) == 0, "writer unlocks");
    CHECK(pthread_rwlock_rdlock(&rw2) == 0, "and a reader gets it after");
    CHECK(pthread_rwlock_unlock(&rw2) == 0, "reader unlocks");
}

/* Signalling a statically initialised condition variable that nobody has
 * waited on yet returned EINVAL; with no waiter it has no effect. */
static void test_static_cond_signal_without_waiters(void) {
    eos_kernel_init();
    pthread_cond_t c = PTHREAD_COND_INITIALIZER;
    CHECK(pthread_cond_signal(&c) == 0, "signal on a static cond");
    CHECK(pthread_cond_broadcast(&c) == 0, "broadcast on a static cond");
}

/* NULL is still refused, and init'd objects behave as before. */
static void test_unchanged(void) {
    eos_kernel_init();
    CHECK(pthread_rwlock_rdlock(NULL) == EINVAL, "rdlock(NULL) is EINVAL");
    CHECK(pthread_rwlock_wrlock(NULL) == EINVAL, "wrlock(NULL) is EINVAL");
    CHECK(pthread_cond_signal(NULL) == EINVAL, "signal(NULL) is EINVAL");
    CHECK(pthread_cond_broadcast(NULL) == EINVAL, "broadcast(NULL) is EINVAL");

    pthread_rwlock_t rw;
    CHECK(pthread_rwlock_init(&rw, NULL) == 0, "rwlock_init");
    CHECK(pthread_rwlock_wrlock(&rw) == 0, "wrlock on an init'd rwlock");
    CHECK(pthread_rwlock_unlock(&rw) == 0, "and unlock");
    CHECK(pthread_rwlock_destroy(&rw) == 0, "rwlock_destroy");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== POSIX sync: static initializers ===\n");
    test_unchanged();
    test_static_cond_signal_without_waiters();
    test_static_rwlock_is_usable();
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
