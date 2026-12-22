// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_msgget(EOS_IPC_PRIVATE, ...) always creates a new queue, as msgget(2)
 * does. Private objects were given keys -1, -2, ... and then looked up by
 * that key like any other, so a caller that had used key -1 for a queue of
 * its own got that queue back from its first IPC_PRIVATE request, and the
 * two users shared one queue. The same held for semget and shmget.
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

    struct { long mtype; char text[8]; } out, in;
    memset(&out, 0, sizeof(out));
    out.mtype = 1;
    strcpy(out.text, "mine");

    /* A queue under key -1, holding one message. */
    int named = eos_msgget(-1, EOS_IPC_CREAT);
    CHECK(named >= 0);
    CHECK(eos_msgsnd(named, &out, sizeof(out.text), EOS_IPC_NOWAIT) == 0);

    /* Every IPC_PRIVATE request is a queue of its own. */
    int p1 = eos_msgget(EOS_IPC_PRIVATE, 0);
    CHECK(p1 >= 0);
    CHECK(p1 != named);
    int p2 = eos_msgget(EOS_IPC_PRIVATE, EOS_IPC_CREAT | EOS_IPC_EXCL);
    CHECK(p2 >= 0);
    CHECK(p2 != named && p2 != p1);

    /* The private queue is empty; the named one still has its message. */
    memset(&in, 0, sizeof(in));
    CHECK(eos_msgrcv(p1, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) == -1);
    CHECK(eos_msgrcv(named, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) >= 0);
    CHECK(strcmp(in.text, "mine") == 0);

    /* A private queue is not found by any key afterwards. */
    CHECK(eos_msgget(-2, 0) == -1);
    CHECK(eos_msgget(-3, 0) == -1);

    CHECK(eos_msgctl(p2, EOS_IPC_RMID, NULL) == 0);
    CHECK(eos_msgctl(p1, EOS_IPC_RMID, NULL) == 0);
    CHECK(eos_msgctl(named, EOS_IPC_RMID, NULL) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_private_key: all checks passed\n");
    return 0;
}
