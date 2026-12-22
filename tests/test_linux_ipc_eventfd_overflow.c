// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_eventfd_write() refuses a value the counter cannot take, at once and
 * without changing the counter. 0xffffffffffffffff is invalid for eventfd(2)
 * (EINVAL), and a value past the largest count cannot be added. The
 * emulation posted the kernel semaphore once per unit, so such a write spun
 * for about 2^31 posts before failing, and left the semaphore raised by all
 * of them while the counter a read reports was not updated.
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

    int efd = eos_eventfd_create(5, EOS_EFD_NONBLOCK);
    CHECK(efd >= 0);

    CHECK(eos_eventfd_write(efd, UINT64_MAX) == -1);
    CHECK(eos_eventfd_write(efd, (uint64_t)INT32_MAX) == -1);  /* 5 + this overflows */
    CHECK(eos_sem_get_count(fd_table[efd].sem) == 5);

    /* The counter is as it was: a read returns 5 and empties it. */
    uint64_t v = 0;
    CHECK(eos_eventfd_read(efd, &v) == 0);
    CHECK(v == 5);
    CHECK(eos_eventfd_read(efd, &v) == -1);

    /* An ordinary write still adds up. */
    CHECK(eos_eventfd_write(efd, 7) == 0);
    CHECK(eos_eventfd_read(efd, &v) == 0);
    CHECK(v == 7);
    CHECK(eos_eventfd_close(efd) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_eventfd_overflow: all checks passed\n");
    return 0;
}
