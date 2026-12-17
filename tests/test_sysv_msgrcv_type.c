// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_msgrcv() with a non-zero msgtyp on the RTOS emulation path.
 *
 * It must return the first message of the requested type wherever it sits in
 * the queue, and leave the order of the other messages alone. It used to pop
 * the head, push it back on the tail if the type did not match, and with
 * EOS_IPC_NOWAIT give up after that one look: a matching message behind a
 * non-matching one was reported as absent, and the skipped message had been
 * moved behind the ones that were sent after it.
 */

#undef EOS_PLATFORM_LINUX   /* the kernel-backed emulation, on any host */
#include <stdio.h>
#include <string.h>
#include <assert.h>
/* A few messages fit the kernel queue's storage; the default depth does not. */
#define EOS_SYSV_MSG_QUEUE_DEPTH 3
#include "eos/kernel.h"
#include "../services/linux_ipc/src/linux_sysv_ipc.c"

/* The kernel's port layer, as the other host suites stub it: nothing here
 * ever blocks, so no task switch is needed. */
void eos_port_start_first_task(void) {}
void eos_port_start_scheduler(void) {}
void eos_port_yield(void) {}
uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
uint32_t *eos_port_init_stack(uint32_t *top, void (*entry)(void *), void *arg)
{
    (void)entry; (void)arg;
    return top;
}

struct message { long mtype; char text[EOS_SYSV_MSG_SIZE_MAX]; };

static void send(int q, long type, const char *text)
{
    struct message m;
    memset(&m, 0, sizeof(m));
    m.mtype = type;
    strcpy(m.text, text);
    assert(eos_msgsnd(q, &m, strlen(text) + 1, EOS_IPC_NOWAIT) == 0);
}

static void expect(int q, long msgtyp, long type, const char *text)
{
    struct message m;
    memset(&m, 0, sizeof(m));
    assert(eos_msgrcv(q, &m, sizeof(m.text), msgtyp, EOS_IPC_NOWAIT) >= 0);
    assert(m.mtype == type);
    assert(strcmp(m.text, text) == 0);
}

int main(void)
{
    assert(eos_kernel_init() == EOS_KERN_OK);
    assert(eos_sysv_ipc_init() == EOS_KERN_OK);
    int q = eos_msgget(42, EOS_IPC_CREAT);
    assert(q >= 0);

    /* A match behind a non-matching head is found, and the others keep
     * their order. */
    send(q, 1, "a");
    send(q, 2, "b");
    send(q, 1, "c");
    expect(q, 2, 2, "b");
    expect(q, 0, 1, "a");
    expect(q, 0, 1, "c");
    printf("[PASS] msgrcv(type) finds a later match and keeps FIFO order\n");

    /* No match: -1, and nothing is lost or reordered. */
    send(q, 1, "x");
    send(q, 3, "y");
    struct message m;
    assert(eos_msgrcv(q, &m, sizeof(m.text), 2, EOS_IPC_NOWAIT) == -1);
    expect(q, 0, 1, "x");
    expect(q, 0, 3, "y");
    printf("[PASS] msgrcv(type) with no match leaves the queue as it was\n");

    /* Negative msgtyp: the lowest type not above |msgtyp|. */
    send(q, 3, "three");
    send(q, 2, "two");
    send(q, 1, "one");
    expect(q, -2, 1, "one");
    expect(q, -2, 2, "two");
    assert(eos_msgrcv(q, &m, sizeof(m.text), -2, EOS_IPC_NOWAIT) == -1);
    expect(q, 0, 3, "three");
    printf("[PASS] msgrcv(-type) takes the lowest type first\n");

    printf("=== sysv msgrcv type: all passed ===\n");
    return 0;
}
