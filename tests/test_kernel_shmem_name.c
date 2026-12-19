// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * eos_shmem_open() finds a region by the name it was created with. The
 * framework kept only the caller's name pointer, so a name built in a
 * reused buffer -- the usual way to name a set of regions in a loop --
 * changed under it. Once the caller reused the buffer, neither "ring0"
 * nor "ring1" could be opened; left holding "ring1", open("ring1") would
 * return ring0's memory, the first match.
 */

#include <stdio.h>
#include <string.h>
#define EOS_ENABLE_MULTICORE 1
#include "eos/eos_config.h"
#include "eos/multicore.h"

static int check(int ok, const char *what)
{
    if (!ok) fprintf(stderr, "FAIL: %s\n", what);
    return ok ? 0 : 1;
}

int main(void)
{
    static char mem[2][64];
    char name[16];
    eos_shmem_region_t created[2], opened;
    int failures = 0;

    if (eos_multicore_init(EOS_MP_AMP) != 0) return 1;

    for (int i = 0; i < 2; i++) {
        snprintf(name, sizeof(name), "ring%d", i);
        eos_shmem_config_t cfg = { .name = name, .base = mem[i],
                                   .size = sizeof(mem[i]), .cached = false };
        failures += check(eos_shmem_create(&cfg, &created[i]) == 0,
                          "create succeeds");
    }
    /* The caller's buffer is its own again. */
    memset(name, 'x', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';

    failures += check(eos_shmem_open("ring0", &opened) == 0,
                      "ring0 can be opened by name");
    failures += check(opened.addr == mem[0], "ring0 is ring0's memory");
    failures += check(eos_shmem_open("ring1", &opened) == 0,
                      "ring1 can be opened by name");
    failures += check(opened.addr == mem[1], "ring1 is ring1's memory");

    /* A name that does not fit is refused, not truncated. */
    eos_shmem_config_t lng = { .name = "a-region-name-that-is-much-too-long-to-keep",
                               .base = mem[0], .size = 1, .cached = false };
    failures += check(eos_shmem_create(&lng, &opened) == -1,
                      "an over-long name is refused");

    eos_multicore_deinit();
    if (failures) return 1;
    printf("[PASS] a shared-memory region keeps the name it was created with\n");
    return 0;
}
