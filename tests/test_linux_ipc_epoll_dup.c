// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * EOS_EPOLL_CTL_ADD refuses a descriptor that is already in the set, as
 * epoll_ctl(2) does (EEXIST). It added a second entry instead: epoll_wait()
 * then reported the descriptor twice, and one EOS_EPOLL_CTL_DEL left it
 * watched while reporting success.
 */

#undef EOS_PLATFORM_LINUX   /* the kernel-backed emulation, on any host */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eos/kernel.h"
#include "eos/arch.h"
#include "../services/linux_ipc/src/linux_ipc.c"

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

    /* A pipe's write end is always writable while its queue has room. */
    int p[2];
    assert(eos_pipe(p) == 0);
    int w = p[1];

    int ep = eos_epoll_create(1);
    assert(ep >= 0);

    eos_epoll_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = EOS_EPOLLOUT;
    ev.data.u32 = 1;
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, w, &ev) == 0);

    /* Adding it again is refused and changes nothing. */
    ev.data.u32 = 2;
    int rc = eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, w, &ev);
    printf("second ADD of the same fd: %d (expected -1)\n", rc);
    fflush(stdout);
    assert(rc == -1);

    eos_epoll_event_t out[4];
    memset(out, 0, sizeof(out));
    assert(eos_epoll_wait(ep, out, 4, 0) == 1);
    assert(out[0].data.u32 == 1 && (out[0].events & EOS_EPOLLOUT));

    /* One DEL removes it; the set is then empty. */
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_DEL, w, NULL) == 0);
    assert(eos_epoll_wait(ep, out, 4, 0) == 0);
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_DEL, w, NULL) == -1);

    /* And it can be added again after the DEL. */
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, w, &ev) == 0);
    assert(eos_epoll_wait(ep, out, 4, 0) == 1);
    assert(out[0].data.u32 == 2);

    eos_linux_ipc_deinit();
    printf("test_linux_ipc_epoll_dup: all checks passed\n");
    return 0;
}
