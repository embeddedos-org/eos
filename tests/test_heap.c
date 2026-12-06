// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "eos/mem.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef _WIN32
#include <pthread.h>
#endif

/* Port critical section for the host: the heap takes it around every call.
 * Here it is a recursive mutex, so host threads stand in for tasks on
 * separate CPUs and the contention test below exercises the real lock. */
#ifndef _WIN32
static pthread_mutex_t g_port_lock;
static __thread int g_port_depth;
static void port_lock_init(void) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g_port_lock, &a);
    pthread_mutexattr_destroy(&a);
}
uint32_t eos_port_enter_critical(void) {
    pthread_mutex_lock(&g_port_lock);
    return (uint32_t)g_port_depth++;
}
void eos_port_exit_critical(uint32_t state) {
    g_port_depth = (int)state;
    pthread_mutex_unlock(&g_port_lock);
}
#else
static void port_lock_init(void) {}
uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
#endif

static uint8_t heap_area[512];

#ifndef _WIN32
/* Four threads allocate, fill, check and free concurrently. Without the
 * lock the free list is relinked by two threads at once: blocks are handed
 * out twice (a thread finds another's fill pattern) or lost, and the final
 * stats no longer balance. */
enum { HC_THREADS = 4, HC_ITERS = 20000, HC_SLOTS = 8 };
static uint8_t contend_area[64 * 1024];
static int g_hc_errors;

static void *heap_contend(void *arg) {
    uint8_t tag = (uint8_t)(uintptr_t)arg;
    uint8_t *held[HC_SLOTS] = {0};
    size_t sizes[HC_SLOTS] = {0};
    unsigned seed = tag * 2654435761u + 1u;
    for (int i = 0; i < HC_ITERS; i++) {
        int k = (int)(seed % HC_SLOTS);
        seed = seed * 1103515245u + 12345u;
        if (held[k]) {
            for (size_t j = 0; j < sizes[k]; j++)
                if (held[k][j] != tag) { __atomic_add_fetch(&g_hc_errors, 1, __ATOMIC_RELAXED); break; }
            eos_free(held[k]);
            held[k] = NULL;
        } else {
            sizes[k] = 8 + (seed % 120);
            held[k] = (uint8_t *)eos_malloc(sizes[k]);
            if (held[k]) memset(held[k], tag, sizes[k]);
        }
    }
    for (int k = 0; k < HC_SLOTS; k++) eos_free(held[k]);
    return NULL;
}

static int test_heap_under_contention(void) {
    pthread_t t[HC_THREADS];
    eos_heap_stats_t st;
    if (eos_heap_init(contend_area, sizeof(contend_area)) != 0) return 1;
    g_hc_errors = 0;
    for (int i = 0; i < HC_THREADS; i++)
        if (pthread_create(&t[i], NULL, heap_contend, (void *)(uintptr_t)(i + 1)) != 0) return 1;
    for (int i = 0; i < HC_THREADS; i++) pthread_join(t[i], NULL);
    eos_heap_stats(&st);
    if (g_hc_errors != 0) {
        fprintf(stderr, "concurrent allocations overlapped (%d)\n", g_hc_errors);
        return 1;
    }
    if (st.used != 0) {
        fprintf(stderr, "heap leaked under contention: %zu used\n", st.used);
        return 1;
    }
    return 0;
}
#endif

/* Memory that never came from this heap. */
static uint8_t foreign[128];

int main(void)
{
    eos_heap_stats_t stats;

    port_lock_init();

    /* ---------------------------------------------------------
     * 1. Heap initialization
     * --------------------------------------------------------- */
    if (eos_heap_init(heap_area, sizeof(heap_area)) != 0) {
        fprintf(stderr, "heap initialization failed\n");
        return 1;
    }

    /* ---------------------------------------------------------
     * 2. Overflow protection
     * --------------------------------------------------------- */
    if (eos_malloc(SIZE_MAX) != NULL) {
        fprintf(stderr, "SIZE_MAX allocation must be rejected\n");
        return 1;
    }

    if (eos_malloc(SIZE_MAX - 3) != NULL) {
        fprintf(stderr, "alignment-overflow allocation must be rejected\n");
        return 1;
    }

    /* ---------------------------------------------------------
     * 3. Basic allocation and alignment
     * --------------------------------------------------------- */
    void *a = eos_malloc(32);

    if (a == NULL) {
        fprintf(stderr, "32-byte allocation failed\n");
        return 1;
    }

    if (((uintptr_t)a % 8) != 0) {
        fprintf(stderr, "allocation is not 8-byte aligned\n");
        return 1;
    }

    /* ---------------------------------------------------------
     * 4. Write/read allocated memory
     * --------------------------------------------------------- */
    memset(a, 0xAA, 32);

    uint8_t *bytes = (uint8_t *)a;

    for (int i = 0; i < 32; i++) {
        if (bytes[i] != 0xAA) {
            fprintf(stderr, "allocated memory read/write failed\n");
            return 1;
        }
    }

    /* ---------------------------------------------------------
     * 5. Multiple allocations
     * --------------------------------------------------------- */
    void *b = eos_malloc(64);
    void *c = eos_malloc(16);

    if (b == NULL || c == NULL) {
        fprintf(stderr, "multiple allocations failed\n");
        return 1;
    }

    if (a == b || a == c || b == c) {
        fprintf(stderr, "allocations overlap\n");
        return 1;
    }

    /* ---------------------------------------------------------
     * 6. Free one block and allocate again
     * --------------------------------------------------------- */
    eos_free(b);

    void *d = eos_malloc(48);

    if (d == NULL) {
        fprintf(stderr, "allocation after free failed\n");
        return 1;
    }

    /* ---------------------------------------------------------
     * 7. calloc
     * --------------------------------------------------------- */
    uint8_t *zero = (uint8_t *)eos_calloc(16, sizeof(uint8_t));

    if (zero == NULL) {
        fprintf(stderr, "calloc failed\n");
        return 1;
    }

    for (int i = 0; i < 16; i++) {
        if (zero[i] != 0) {
            fprintf(stderr, "calloc memory is not zeroed\n");
            return 1;
        }
    }

    /* ---------------------------------------------------------
     * 8. realloc data preservation
     * --------------------------------------------------------- */
    uint8_t *r = (uint8_t *)eos_malloc(16);

    if (r == NULL) {
        fprintf(stderr, "realloc setup allocation failed\n");
        return 1;
    }

    for (int i = 0; i < 16; i++) {
        r[i] = (uint8_t)i;
    }

    uint8_t *r2 = (uint8_t *)eos_realloc(r, 64);

    if (r2 == NULL) {
        fprintf(stderr, "realloc growth failed\n");
        return 1;
    }

    for (int i = 0; i < 16; i++) {
        if (r2[i] != (uint8_t)i) {
            fprintf(stderr, "realloc did not preserve data\n");
            return 1;
        }
    }

    /* ---------------------------------------------------------
     * 9. Invalid realloc inputs
     *
     * PR #77 added validation so realloc rejects pointers that
     * do not belong to the heap and malformed block headers.
     * --------------------------------------------------------- */

    /* A pointer that never came from this heap must be rejected. */
    memset(foreign, 0, sizeof(foreign));

    if (eos_realloc(foreign + 64, 16) != NULL) {
        fprintf(stderr, "realloc of a non-heap pointer must be rejected\n");
        return 1;
    }

    /*
     * A header smaller than HEADER_SIZE must be rejected rather than
     * allowing size arithmetic to underflow.
     */
    memset(foreign, 0, sizeof(foreign));
    ((size_t *)foreign)[0] = 8;

    if (eos_realloc(foreign + 16, 4096) != NULL) {
        fprintf(stderr, "realloc must reject a header smaller than itself\n");
        return 1;
    }

    /* Freeing foreign memory remains a safe no-op. */
    eos_free(foreign + 64);

    /* ---------------------------------------------------------
     * 10. Free everything and verify heap statistics
     * --------------------------------------------------------- */
    eos_free(a);
    eos_free(c);
    eos_free(d);
    eos_free(zero);
    eos_free(r2);

    eos_heap_stats(&stats);

    if (stats.used != 0) {
        fprintf(stderr, "heap still reports used memory: %zu\n",
                stats.used);
        return 1;
    }

    if (stats.free == 0) {
        fprintf(stderr, "heap reports no free memory\n");
        return 1;
    }

#ifndef _WIN32
    /* ---------------------------------------------------------
     * 11. Concurrent use from several threads
     * --------------------------------------------------------- */
    if (test_heap_under_contention() != 0) return 1;
#endif

    printf("heap tests passed\n");
    return 0;
}