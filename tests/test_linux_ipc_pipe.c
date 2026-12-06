// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_linux_ipc_pipe.c
 * @brief eos_pipe2() emulation hands out two distinct descriptors.
 *
 * alloc_fd() returns the first free slot without claiming it, and pipe2()
 * called it twice before marking either slot used, so pipefd[0] and
 * pipefd[1] were the same descriptor: closing one end closed the other.
 */

#include "eos/linux_ipc.h"
#include "eos/kernel.h"

#include <stdio.h>
#include <stdlib.h>

/* Host port: no interrupts, no scheduler. */
uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
void eos_port_yield(void) {}
void eos_port_start_first_task(void) {}
uint32_t *eos_port_init_stack(uint32_t *s, void (*e)(void *), void *a)
{
    (void)e; (void)a;
    return s - 17;
}

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

int main(void)
{
    int a[2] = { -1, -1 };
    int b[2] = { -1, -1 };

    ASSERT(eos_kernel_init() == EOS_KERN_OK);

    ASSERT(eos_pipe(a) == 0);
    ASSERT(a[0] >= 0 && a[1] >= 0);
    ASSERT(a[0] != a[1]);

    /* A second pipe takes two more slots, overlapping neither end. */
    ASSERT(eos_pipe2(b, 0) == 0);
    ASSERT(b[0] >= 0 && b[1] >= 0);
    ASSERT(b[0] != b[1]);
    ASSERT(b[0] != a[0] && b[0] != a[1] && b[1] != a[0] && b[1] != a[1]);

    printf("[PASS] eos_pipe2 returns distinct descriptors\n");
    return 0;
}
