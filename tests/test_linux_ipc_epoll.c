// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * Closing a descriptor removes it from every epoll set, and a descriptor can
 * be added only once. A closed descriptor stayed registered, so when its
 * number was reused eos_epoll_wait() reported the new owner's events with the
 * old registration's data -- often a pointer to an object freed with the old
 * descriptor.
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

    int p[2], q[2];
    eos_epoll_event_t ev, got[4];
    memset(&ev, 0, sizeof(ev));

    int other = eos_epoll_create(1);
    int ep = eos_epoll_create(1);
    assert(other >= 0 && ep >= 0);
    assert(eos_pipe(p) == 0);

    ev.events = EOS_EPOLLOUT;
    ev.data.u32 = 111;
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, p[1], &ev) == 0);
    assert(eos_epoll_ctl(other, EOS_EPOLL_CTL_ADD, p[1], &ev) == 0);
    /* A second ADD is refused: one event, not two. */
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, p[1], &ev) == -1);
    assert(eos_epoll_wait(ep, got, 4, 0) == 1);
    assert(got[0].data.u32 == 111);

    /* Close it; the next pipe gets the same number back. */
    int old = p[1];
    if (p[0] != p[1]) assert(eos_unix_close(p[0]) == 0);
    assert(eos_unix_close(old) == 0);
    assert(eos_pipe(q) == 0);
    assert(q[1] == old);
    assert(eos_epoll_wait(ep, got, 4, 0) == 0);
    assert(eos_epoll_wait(other, got, 4, 0) == 0);

    /* The new owner can register, with its own data, and be removed. */
    ev.data.u32 = 222;
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, q[1], &ev) == 0);
    assert(eos_epoll_wait(ep, got, 4, 0) == 1);
    assert(got[0].data.u32 == 222);
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_DEL, q[1], NULL) == 0);
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_DEL, q[1], NULL) == -1);
    assert(eos_epoll_wait(ep, got, 4, 0) == 0);

    eos_linux_ipc_deinit();
    printf("test_linux_ipc_epoll: all checks passed\n");
    return 0;
}
