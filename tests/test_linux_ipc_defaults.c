// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * With the header's default sizes, AF_UNIX sockets and SysV message queues can
 * be created. 16 messages of 256 bytes never fitted a kernel queue's 1024-byte
 * storage, so every eos_unix_socket() and eos_msgget() returned -1.
 */

#undef EOS_PLATFORM_LINUX   /* the kernel-backed emulation, on any host */
#include <stdio.h>
#include <string.h>
#include <assert.h>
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

int main(void)
{
    assert(eos_kernel_init() == EOS_KERN_OK);
    assert(eos_linux_ipc_init() == EOS_KERN_OK);
    assert(eos_sysv_ipc_init() == EOS_KERN_OK);

    int fd = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    assert(fd >= 0);
    assert(eos_unix_close(fd) == 0);

    /* A pipe's two ends are two descriptors. eos_pipe2() allocated the
     * write end before marking the read end's slot used, so both ends came
     * back as the same descriptor. */
    int pfd[2] = { -1, -1 };
    assert(eos_pipe(pfd) == 0);
    assert(pfd[0] >= 0 && pfd[1] >= 0);
    assert(pfd[0] != pfd[1]);
    assert(fd_table[pfd[0]].type == FD_TYPE_PIPE_READ);
    assert(fd_table[pfd[1]].type == FD_TYPE_PIPE_WRITE);
    assert(fd_table[pfd[0]].pipe_partner == pfd[1]);
    assert(fd_table[pfd[1]].pipe_partner == pfd[0]);

    int q = eos_msgget(42, EOS_IPC_CREAT);
    assert(q >= 0);
    struct { long mtype; char text[8]; } out = { 7, "hello" }, in;
    memset(&in, 0, sizeof(in));
    for (int i = 0; i < EOS_SYSV_MSG_QUEUE_DEPTH; i++)
        assert(eos_msgsnd(q, &out, sizeof(out.text), EOS_IPC_NOWAIT) == 0);
    assert(eos_msgsnd(q, &out, sizeof(out.text), EOS_IPC_NOWAIT) == -1);
    assert(eos_msgrcv(q, &in, sizeof(in.text), 0, EOS_IPC_NOWAIT) >= 0);
    assert(in.mtype == 7 && strcmp(in.text, "hello") == 0);
    assert(eos_msgctl(q, EOS_IPC_RMID, NULL) == 0);

    eos_linux_ipc_deinit();
    eos_sysv_ipc_deinit();
    printf("test_linux_ipc_defaults: all checks passed\n");
    return 0;
}
