// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * semctl SETVAL with a negative value is refused and leaves the semaphore as
 * it was, as semctl(2) refuses it with ERANGE. The emulation deleted the
 * semaphore first and then asked the kernel for one with a count of
 * (uint32_t)-1, which it refuses, so the call failed and left the set with
 * no semaphore in that place: every later GETVAL and semop on it failed.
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

    int id = eos_semget(77, 1, EOS_IPC_CREAT);
    CHECK(id >= 0);
    eos_semun_t arg;
    arg.val = 3;
    CHECK(eos_semctl(id, 0, EOS_SETVAL, arg) == 0);

    arg.val = -1;
    CHECK(eos_semctl(id, 0, EOS_SETVAL, arg) == -1);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 3);
    eos_sembuf_t take = { 0, -1, EOS_IPC_NOWAIT };
    CHECK(eos_semop(id, &take, 1) == 0);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 2);

    arg.val = 0;
    CHECK(eos_semctl(id, 0, EOS_SETVAL, arg) == 0);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 0);
    CHECK(eos_semctl(id, 0, EOS_IPC_RMID, arg) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_setval_range: all checks passed\n");
    return 0;
}
