// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_recv() on a stream socket whose peer has closed returns 0 (end of
 * file) once the data the peer sent has been read, as recv(2) does. It
 * returned -1 on a non-blocking socket and blocked forever on a blocking one,
 * so a server could not tell that its client had gone, and epoll never
 * reported the socket as readable.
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

static eos_sockaddr_un_t address(const char *name)
{
    eos_sockaddr_un_t a;
    memset(&a, 0, sizeof(a));
    a.sun_family = EOS_AF_UNIX;
    strncpy(a.sun_path, name, sizeof(a.sun_path) - 1);
    return a;
}

static int open_socket(void)
{
    int fd = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    assert(fd >= 0);
    return fd;
}

int main(void)
{
    assert(eos_kernel_init() == EOS_KERN_OK);
    assert(eos_linux_ipc_init() == EOS_KERN_OK);

    eos_sockaddr_un_t a = address("/srv");
    int server = open_socket();
    int client = open_socket();
    assert(eos_unix_bind(server, &a) == 0);
    assert(eos_unix_listen(server, 1) == 0);
    assert(eos_unix_connect(client, &a) == 0);
    int conn = eos_unix_accept(server, NULL);
    assert(conn >= 0);

    /* The API has no fcntl(); set O_NONBLOCK on the entry directly, so the
     * unfixed code fails this test instead of blocking it forever. */
    fd_table[conn].flags |= EOS_O_NONBLOCK;

    /* While the peer is open, an empty socket has nothing to read. */
    char buf[16];
    assert(eos_unix_recv(conn, buf, sizeof(buf), 0) == -1);

    /* Data sent before the close is still delivered. */
    assert(eos_unix_send(client, "bye", 3, 0) == 3);
    assert(eos_unix_close(client) == 0);

    int ep = eos_epoll_create(1);
    assert(ep >= 0);
    eos_epoll_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = EOS_EPOLLIN;
    ev.data.fd = conn;
    assert(eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, conn, &ev) == 0);

    assert(eos_unix_recv(conn, buf, sizeof(buf), 0) == 3);
    assert(memcmp(buf, "bye", 3) == 0);

    /* Then end of file, every time it is asked. */
    int rc = eos_unix_recv(conn, buf, sizeof(buf), 0);
    printf("recv after the peer closed: %d (expected 0)\n", rc);
    fflush(stdout);
    assert(rc == 0);
    assert(eos_unix_recv(conn, buf, sizeof(buf), 0) == 0);

    /* epoll reports the end of file as readable, so a server waiting in
     * epoll_wait() gets to the recv() that returns 0. */
    eos_epoll_event_t out[2];
    assert(eos_epoll_wait(ep, out, 2, 0) == 1);
    assert(out[0].data.fd == conn && (out[0].events & EOS_EPOLLIN));

    /* Sending to the closed peer still fails. */
    assert(eos_unix_send(conn, "x", 1, 0) == -1);

    /* A blocking socket returns the end of file at once too, rather than
     * waiting for data that cannot come. */
    fd_table[conn].flags &= ~EOS_O_NONBLOCK;
    assert(eos_unix_recv(conn, buf, sizeof(buf), 0) == 0);

    eos_linux_ipc_deinit();
    printf("test_linux_ipc_peer_close: all checks passed\n");
    return 0;
}
