// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_semop() with sem_op = -32768 takes 32768 units. The emulation negated
 * the operation into an int16_t, where -(-32768) does not fit and comes back
 * as -32768, so the take loop ran zero times and the call returned success
 * without taking anything.
 */

#undef EOS_PLATFORM_LINUX   /* the kernel-backed emulation, on any host */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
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

    int id = eos_semget(66, 1, EOS_IPC_CREAT);
    CHECK(id >= 0);
    eos_semun_t arg;
    arg.val = 40000;
    CHECK(eos_semctl(id, 0, EOS_SETVAL, arg) == 0);

    eos_sembuf_t take_min = { 0, INT16_MIN, EOS_IPC_NOWAIT };
    CHECK(eos_semop(id, &take_min, 1) == 0);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 40000 - 32768);

    /* Not enough left for another: refused without waiting. */
    CHECK(eos_semop(id, &take_min, 1) == -1);

    arg.val = 0;
    CHECK(eos_semctl(id, 0, EOS_IPC_RMID, arg) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_semop_int16_min: all checks passed\n");
    return 0;
}
