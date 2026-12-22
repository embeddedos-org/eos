// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_semop() performs its operations as one: if any of them cannot be done,
 * none is, as semop(2) specifies. A decrement larger than the value under
 * IPC_NOWAIT took what was there and then failed, and an out-of-range
 * sem_num in a later operation failed after the earlier ones had been
 * applied, so a failed call still changed the set.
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

    int id = eos_semget(77, 2, EOS_IPC_CREAT);
    CHECK(id >= 0);
    eos_semun_t arg;
    arg.val = 1;
    CHECK(eos_semctl(id, 0, EOS_SETVAL, arg) == 0);

    /* Take 2 from a value of 1 without waiting: refused, value unchanged. */
    eos_sembuf_t take2 = { 0, -2, EOS_IPC_NOWAIT };
    CHECK(eos_semop(id, &take2, 1) == -1);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 1);

    /* Post to #0, then an operation on a semaphore the set does not have:
     * refused, and #0 keeps its value. */
    eos_sembuf_t bad_num[2] = { { 0, 1, 0 }, { 5, 1, 0 } };
    CHECK(eos_semop(id, bad_num, 2) == -1);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 1);

    /* Post to #1, then a decrement of #0 that cannot be done now: refused,
     * and #1 is not posted. */
    eos_sembuf_t post_then_block[2] = { { 1, 1, 0 }, { 0, -3, EOS_IPC_NOWAIT } };
    CHECK(eos_semop(id, post_then_block, 2) == -1);
    CHECK(eos_semctl(id, 1, EOS_GETVAL, arg) == 0);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 1);

    /* Wait-for-zero on a non-zero value without waiting, after a post:
     * refused, the post is not applied. */
    eos_sembuf_t post_then_zero[2] = { { 1, 2, 0 }, { 0, 0, EOS_IPC_NOWAIT } };
    CHECK(eos_semop(id, post_then_zero, 2) == -1);
    CHECK(eos_semctl(id, 1, EOS_GETVAL, arg) == 0);

    /* An operation list that can be done is: a decrement that a post earlier
     * in the same call makes possible goes through. */
    eos_sembuf_t post_then_take[2] = { { 0, 2, 0 }, { 0, -3, EOS_IPC_NOWAIT } };
    CHECK(eos_semop(id, post_then_take, 2) == 0);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 0);

    eos_sembuf_t take1 = { 0, -1, EOS_IPC_NOWAIT };
    CHECK(eos_semop(id, &take1, 1) == -1);
    eos_sembuf_t give1 = { 0, 1, 0 };
    CHECK(eos_semop(id, &give1, 1) == 0);
    CHECK(eos_semop(id, &take1, 1) == 0);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 0);

    CHECK(eos_semctl(id, 0, EOS_IPC_RMID, arg) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_semop_atomic: all checks passed\n");
    return 0;
}
