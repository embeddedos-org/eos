// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_msgrcv() returns the number of data bytes that were sent. It returned
 * the caller's msgsz (up to 256) for any message, so padding was processed as
 * message data.
 */

#undef EOS_PLATFORM_LINUX   /* the kernel-backed emulation, on any host */
#include <stdio.h>
#include <string.h>
#include <assert.h>
/* Three messages fit the kernel queue's 1024-byte storage; the default depth
 * of 16 does not, and eos_msgget() then fails. */
#define EOS_SYSV_MSG_QUEUE_DEPTH 3
#include "eos/kernel.h"
#include "eos/arch.h"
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

struct message { long mtype; char text[EOS_SYSV_MSG_SIZE_MAX]; };

int main(void)
{
    assert(eos_kernel_init() == EOS_KERN_OK);
    assert(eos_sysv_ipc_init() == EOS_KERN_OK);
    int q = eos_msgget(42, EOS_IPC_CREAT);
    assert(q >= 0);

    struct message out, in;
    memset(&out, 0, sizeof(out));

    /* A short message reports its own length and writes nothing past it. */
    out.mtype = 1;
    memcpy(out.text, "hello", 5);
    memset(&in, 0x5A, sizeof(in));
    assert(eos_msgsnd(q, &out, 5, EOS_IPC_NOWAIT) == 0);
    assert(eos_msgrcv(q, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) == 5);
    assert(in.mtype == 1 && memcmp(in.text, "hello", 5) == 0);
    assert(in.text[5] == 0x5A);

    /* Likewise when received by type, after another message was passed over
     * and put back, and for that message in turn. */
    out.mtype = 2;
    assert(eos_msgsnd(q, &out, 3, EOS_IPC_NOWAIT) == 0);
    out.mtype = 3;
    assert(eos_msgsnd(q, &out, 4, EOS_IPC_NOWAIT) == 0);
    assert(eos_msgrcv(q, &in, sizeof(in.text), 3, 0) == 4);
    assert(in.mtype == 3);
    assert(eos_msgrcv(q, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) == 3);
    assert(in.mtype == 2);

    /* An empty message, a short buffer, and the largest message. */
    assert(eos_msgsnd(q, &out, 0, EOS_IPC_NOWAIT) == 0);
    assert(eos_msgrcv(q, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) == 0);
    assert(eos_msgsnd(q, &out, 5, EOS_IPC_NOWAIT) == 0);
    assert(eos_msgrcv(q, &in, 2, 0, EOS_IPC_NOWAIT) == 2);
    memset(out.text, 'B', sizeof(out.text));
    assert(eos_msgsnd(q, &out, sizeof(out.text), EOS_IPC_NOWAIT) == 0);
    assert(eos_msgrcv(q, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) ==
           (int)sizeof(out.text));
    assert(memcmp(in.text, out.text, sizeof(out.text)) == 0);

    eos_sysv_ipc_deinit();
    printf("test_sysv_msgrcv_len: all checks passed\n");
    return 0;
}
