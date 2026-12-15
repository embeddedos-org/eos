// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * msgQReceive() returns the number of bytes msgQSend() was given. It returned
 * the queue's maximum message length for every message, so the receiver
 * processed padding as message data.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>

#include "eos/kernel.h"
#include "eos/arch.h"
#include "../services/vxworks/src/vxworks_msgq.c"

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

int main(void)
{
    assert(eos_kernel_init() == EOS_KERN_OK);
    MSG_Q_ID q = msgQCreate(4, 32, 0);
    assert(q != MSG_Q_ID_NULL);

    char buf[64];
    memset(buf, 0x5A, sizeof(buf));
    assert(msgQSend(q, "hello", 5, NO_WAIT, MSG_PRI_NORMAL) == OK);
    assert(msgQReceive(q, buf, sizeof(buf), NO_WAIT) == 5);
    assert(memcmp(buf, "hello", 5) == 0);
    assert(buf[5] == 0x5A);   /* nothing written past the message */

    /* A short buffer gets what fits; an empty message has length 0. */
    assert(msgQSend(q, "hello", 5, NO_WAIT, MSG_PRI_NORMAL) == OK);
    assert(msgQReceive(q, buf, 2, NO_WAIT) == 2);
    assert(msgQSend(q, "", 0, NO_WAIT, MSG_PRI_NORMAL) == OK);
    assert(msgQReceive(q, buf, sizeof(buf), NO_WAIT) == 0);

    /* Lengths stay with their messages; the limits are unchanged. */
    char big[33];
    memset(big, 'B', sizeof(big));
    assert(msgQSend(q, big, 32, NO_WAIT, MSG_PRI_NORMAL) == OK);
    assert(msgQSend(q, "xy", 2, NO_WAIT, MSG_PRI_NORMAL) == OK);
    assert(msgQSend(q, big, 33, NO_WAIT, MSG_PRI_NORMAL) == ERROR);
    assert(msgQNumMsgs(q) == 2);
    assert(msgQReceive(q, buf, sizeof(buf), NO_WAIT) == 32);
    assert(memcmp(buf, big, 32) == 0);
    assert(msgQReceive(q, buf, sizeof(buf), NO_WAIT) == 2);
    assert(msgQReceive(q, buf, sizeof(buf), NO_WAIT) == ERROR);
    assert(msgQDelete(q) == OK);

    printf("test_vxworks_msgq: all checks passed\n");
    return 0;
}
