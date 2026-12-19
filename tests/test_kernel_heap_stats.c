// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * eos_heap_stats().free must mean the same thing straight after
 * eos_heap_init() as it does after allocations come and go. Init set it to
 * the heap size minus one block header, while malloc and free set it to the
 * heap size minus the bytes in allocated blocks. Allocating a block and
 * freeing it again therefore made a heap with nothing allocated report one
 * header (16 bytes) more free memory than the freshly initialised heap did,
 * so a before/after leak check saw memory appear from nowhere.
 */

#include "eos/mem.h"

#include <stdint.h>
#include <stdio.h>

static uint8_t heap_area[1024];

static int check(int ok, const char *what)
{
    if (!ok) fprintf(stderr, "FAIL: %s\n", what);
    return ok ? 0 : 1;
}

int main(void)
{
    eos_heap_stats_t fresh, after;
    int failures = 0;

    if (eos_heap_init(heap_area, sizeof(heap_area)) != 0) {
        fprintf(stderr, "heap initialization failed\n");
        return 1;
    }
    eos_heap_stats(&fresh);

    failures += check(fresh.used == 0, "a fresh heap has nothing used");
    failures += check(fresh.free == fresh.total_size - fresh.used,
                      "free is total_size - used on a fresh heap");

    void *a = eos_malloc(40);
    void *b = eos_malloc(100);
    failures += check(a != NULL && b != NULL, "allocations succeed");
    eos_free(a);
    eos_free(b);

    eos_heap_stats(&after);
    printf("fresh: used=%lu free=%lu  after free-all: used=%lu free=%lu\n",
           (unsigned long)fresh.used, (unsigned long)fresh.free,
           (unsigned long)after.used, (unsigned long)after.free);

    failures += check(after.used == 0, "nothing is used after freeing all");
    failures += check(after.free == fresh.free,
                      "free after freeing everything equals free after init");
    failures += check(after.largest_free_block == fresh.largest_free_block,
                      "the heap coalesced back to one block");

    if (failures) return 1;
    printf("[PASS] heap free count is the same after init and after free-all\n");
    return 0;
}
