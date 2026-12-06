// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * services/vxworks/src/vxworks_sem.c compiled and exercised on the host.
 *
 * vxworks_sem.c is #included and the kernel calls it makes are stubbed below
 * with a small model of the EoS semaphore (count and max_count, and
 * EOS_KERN_FULL when a post would exceed max_count, as kernel/src/sync.c
 * does), so eos_vxworks (off by default) and a kernel port are not needed.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>
#include "../services/vxworks/src/vxworks_sem.c"

/* ---- Stubs: a minimal counting-semaphore and mutex model ---- */

#define STUB_SEMS 32
static struct { bool used; uint32_t count, max; } stub_sem[STUB_SEMS];
static int stub_mtx_next = 0;

int eos_sem_create(eos_sem_handle_t *out, uint32_t initial, uint32_t max) {
    for (int i = 0; i < STUB_SEMS; i++) {
        if (!stub_sem[i].used) {
            stub_sem[i].used = true;
            stub_sem[i].count = initial;
            stub_sem[i].max = max;
            *out = (eos_sem_handle_t)i;
            return EOS_KERN_OK;
        }
    }
    return EOS_KERN_NO_MEMORY;
}
int eos_sem_wait(eos_sem_handle_t h, uint32_t timeout_ms) {
    (void)timeout_ms;
    if (stub_sem[h].count == 0) return EOS_KERN_TIMEOUT;
    stub_sem[h].count--;
    return EOS_KERN_OK;
}
int eos_sem_post(eos_sem_handle_t h) {
    if (stub_sem[h].count >= stub_sem[h].max) return EOS_KERN_FULL;
    stub_sem[h].count++;
    return EOS_KERN_OK;
}
int eos_sem_delete(eos_sem_handle_t h) { stub_sem[h].used = false; return EOS_KERN_OK; }

int eos_mutex_create(eos_mutex_handle_t *out) { *out = (eos_mutex_handle_t)stub_mtx_next++; return EOS_KERN_OK; }
int eos_mutex_lock(eos_mutex_handle_t h, uint32_t t) { (void)h; (void)t; return EOS_KERN_OK; }
int eos_mutex_unlock(eos_mutex_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_mutex_delete(eos_mutex_handle_t h) { (void)h; return EOS_KERN_OK; }

/* ---- Cases ---- */

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

/* VxWorks semBLib: giving a binary semaphore that is already full has no
 * effect, and semGive() returns OK. */
static void test_give_full_binary_is_ok_and_stays_binary(void) {
    SEM_ID s = semBCreate(SEM_Q_FIFO, SEM_FULL);
    assert(s != SEM_ID_NULL);
    assert(semGive(s) == OK);            /* already full: no effect, OK */
    assert(semGive(s) == OK);
    assert(semTake(s, NO_WAIT) == OK);   /* one take empties it ...     */
    assert(semTake(s, NO_WAIT) == ERROR);/* ... the extra gives did not count */
    assert(semDelete(s) == OK);
    PASS("semGive on a full binary semaphore returns OK and has no effect");
}

static void test_give_empty_binary(void) {
    SEM_ID s = semBCreate(SEM_Q_FIFO, SEM_EMPTY);
    assert(s != SEM_ID_NULL);
    assert(semTake(s, NO_WAIT) == ERROR);
    assert(semGive(s) == OK);
    assert(semTake(s, NO_WAIT) == OK);
    assert(semDelete(s) == OK);
    PASS("semGive on an empty binary semaphore makes one take succeed");
}

static void test_counting_and_invalid_ids_unchanged(void) {
    SEM_ID c = semCCreate(SEM_Q_FIFO, 0);
    assert(c != SEM_ID_NULL);
    assert(semGive(c) == OK);
    assert(semGive(c) == OK);
    assert(semTake(c, NO_WAIT) == OK);
    assert(semTake(c, NO_WAIT) == OK);
    assert(semTake(c, NO_WAIT) == ERROR);
    assert(semDelete(c) == OK);
    assert(semGive(SEM_ID_NULL) == ERROR);
    assert(semGive(c) == ERROR);         /* deleted */
    PASS("counting semaphores and invalid ids behave as before");
}

int main(void) {
    printf("=== vxworks_sem ===\n");
    test_give_full_binary_is_ok_and_stays_binary();
    test_give_empty_binary();
    test_counting_and_invalid_ids_unchanged();
    printf("=== %d passed ===\n", passed);
    return 0;
}
