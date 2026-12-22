// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eventfd objects and SysV semaphore sets can be created, and their counts
 * work. The emulation asked the kernel for semaphores with a maximum count of
 * UINT32_MAX, which eos_sem_create() refuses (the count is an int32_t), so
 * every eos_eventfd_create() and every eos_semget() with nsems > 0 failed.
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

    /* eventfd, counter mode: writes add up, a read returns and clears. */
    int efd = eos_eventfd_create(2, EOS_EFD_NONBLOCK);
    CHECK(efd >= 0);
    CHECK(eos_eventfd_write(efd, 3) == 0);
    uint64_t v = 0;
    CHECK(eos_eventfd_read(efd, &v) == 0);
    CHECK(v == 5);
    CHECK(eos_eventfd_read(efd, &v) == -1);   /* empty, non-blocking */
    CHECK(eos_eventfd_close(efd) == 0);

    /* eventfd, semaphore mode: each read takes one. */
    efd = eos_eventfd_create(2, EOS_EFD_NONBLOCK | EOS_EFD_SEMAPHORE);
    CHECK(efd >= 0);
    CHECK(eos_eventfd_read(efd, &v) == 0 && v == 1);
    CHECK(eos_eventfd_read(efd, &v) == 0 && v == 1);
    CHECK(eos_eventfd_read(efd, &v) == -1);
    CHECK(eos_eventfd_close(efd) == 0);

    /* SysV semaphore set: create, set, post and take. */
    int id = eos_semget(77, 2, EOS_IPC_CREAT);
    CHECK(id >= 0);
    eos_semun_t arg;
    arg.val = 1;
    CHECK(eos_semctl(id, 0, EOS_SETVAL, arg) == 0);
    CHECK(eos_semctl(id, 0, EOS_GETVAL, arg) == 1);
    eos_sembuf_t give = { 1, 2, 0 };
    CHECK(eos_semop(id, &give, 1) == 0);
    CHECK(eos_semctl(id, 1, EOS_GETVAL, arg) == 2);
    eos_sembuf_t take = { 0, -1, EOS_IPC_NOWAIT };
    CHECK(eos_semop(id, &take, 1) == 0);
    CHECK(eos_semop(id, &take, 1) == -1);
    uint16_t vals[2] = { 4, 6 };
    arg.array = vals;
    CHECK(eos_semctl(id, 0, EOS_SETALL, arg) == 0);
    arg.val = 0;
    CHECK(eos_semctl(id, 1, EOS_GETVAL, arg) == 6);
    CHECK(eos_semctl(id, 0, EOS_IPC_RMID, arg) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_sem_create: all checks passed\n");
    return 0;
}
