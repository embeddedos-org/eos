// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_semget() checks nsems as semget(2) does (EINVAL): an existing set is
 * not returned for a request of more semaphores than it has, and a set is
 * not created with no semaphores. Both used to succeed, so a caller asking
 * for 4 semaphores could be given a set of 1 and have every semop on #1-#3
 * fail, and a zero-semaphore set took a table slot and could do nothing.
 */

#undef EOS_PLATFORM_LINUX   /* the kernel-backed emulation, on any host */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eos/kernel.h"
#include "eos/arch.h"
#include "../services/linux_ipc/src/linux_ipc.c"
#include "../services/linux_ipc/src/linux_sysv_ipc.c"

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

/* Not assert(): the checks must run in every build type. */
#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

int main(void)
{
    CHECK(eos_kernel_init() == EOS_KERN_OK);
    CHECK(eos_linux_ipc_init() == EOS_KERN_OK);
    CHECK(eos_sysv_ipc_init() == EOS_KERN_OK);

    /* Creating a set needs at least one semaphore. */
    CHECK(eos_semget(55, 0, EOS_IPC_CREAT) == -1);
    CHECK(eos_semget(EOS_IPC_PRIVATE, 0, 0) == -1);

    int id = eos_semget(55, 1, EOS_IPC_CREAT);
    CHECK(id >= 0);

    /* The existing set has 1 semaphore: asking for more is refused. */
    CHECK(eos_semget(55, 4, EOS_IPC_CREAT) == -1);
    CHECK(eos_semget(55, 4, 0) == -1);

    /* Asking for as many or fewer, or for 0 ("whatever it has"), finds it. */
    CHECK(eos_semget(55, 1, 0) == id);
    CHECK(eos_semget(55, 0, 0) == id);

    eos_semun_t arg;
    arg.val = 0;
    CHECK(eos_semctl(id, 0, EOS_IPC_RMID, arg) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_semget_nsems: all checks passed\n");
    return 0;
}
