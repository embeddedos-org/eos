// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_msgsnd() refuses a message whose mtype is not positive, as msgsnd(2)
 * does with EINVAL. A type of 0 or below was queued; msgrcv() with a
 * positive type can never select it, and type 0 is the "any type" request
 * in msgrcv(), so the message could only be read by accident.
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

    int q = eos_msgget(42, EOS_IPC_CREAT);
    CHECK(q >= 0);
    struct { long mtype; char text[8]; } out, in;
    memset(&out, 0, sizeof(out));
    strcpy(out.text, "x");

    out.mtype = 0;
    CHECK(eos_msgsnd(q, &out, sizeof(out.text), EOS_IPC_NOWAIT) == -1);
    out.mtype = -5;
    CHECK(eos_msgsnd(q, &out, sizeof(out.text), EOS_IPC_NOWAIT) == -1);

    eos_msqid_ds_t ds;
    CHECK(eos_msgctl(q, EOS_IPC_STAT, &ds) == 0);
    CHECK(ds.msg_qnum == 0);   /* nothing was queued */

    out.mtype = 1;
    CHECK(eos_msgsnd(q, &out, sizeof(out.text), EOS_IPC_NOWAIT) == 0);
    memset(&in, 0, sizeof(in));
    CHECK(eos_msgrcv(q, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) >= 0);
    CHECK(in.mtype == 1 && strcmp(in.text, "x") == 0);
    CHECK(eos_msgctl(q, EOS_IPC_RMID, NULL) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_msgsnd_mtype: all checks passed\n");
    return 0;
}
