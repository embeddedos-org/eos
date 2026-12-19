// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * The log ring keeps its own copy of the module name. It stored the caller's
 * pointer, so eos_log_ring_get() and eos_log_ring_dump() read whatever was at
 * that address later: another string, or freed memory.
 */

#include "eos/log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    eos_log_set_level(EOS_LOG_INFO);
    eos_log_set_output(EOS_LOG_OUTPUT_RING);
    eos_log_ring_clear();

    char name[64];
    strcpy(name, "netstack");
    eos_log_module(EOS_LOG_ERROR, name, "first");
    strcpy(name, "other");
    eos_log_module(EOS_LOG_ERROR, name, "second");
    memset(name, '#', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    eos_log_module(EOS_LOG_ERROR, name, "third");
    eos_log(EOS_LOG_ERROR, "no module");
    memset(name, 'x', sizeof(name) - 1);

    assert(eos_log_ring_count() == 4);
    assert(strcmp(eos_log_ring_get(0)->module, "netstack") == 0);
    assert(strcmp(eos_log_ring_get(1)->module, "other") == 0);
    /* A long name is cut to the 31 characters module filters keep. */
    assert(strlen(eos_log_ring_get(2)->module) == 31);
    assert(strspn(eos_log_ring_get(2)->module, "#") == 31);
    assert(eos_log_ring_get(3)->module == NULL);

    /* Still each entry's own name once the ring has wrapped. */
    for (int i = 0; i < EOS_LOG_RING_SIZE + 5; i++) {
        snprintf(name, sizeof(name), "mod%d", i);
        eos_log_module(EOS_LOG_ERROR, name, "wrap");
    }
    assert(eos_log_ring_count() == EOS_LOG_RING_SIZE);
    assert(strcmp(eos_log_ring_get(0)->module, "mod5") == 0);
    snprintf(name, sizeof(name), "mod%d", EOS_LOG_RING_SIZE + 4);
    assert(strcmp(eos_log_ring_get(EOS_LOG_RING_SIZE - 1)->module, name) == 0);

    printf("test_log_ring: all checks passed\n");
    return 0;
}
