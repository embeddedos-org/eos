// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_recv() on a stream socket with a buffer shorter than what was
 * sent returns what fits and keeps the rest for the next recv(), as
 * recv(2) does for SOCK_STREAM. The emulation copied what fitted and
 * dropped the rest of the message, so reading a stream in small pieces
 * silently lost data. A datagram socket still truncates to the buffer.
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

    eos_sockaddr_un_t a;
    memset(&a, 0, sizeof(a));
    a.sun_family = EOS_AF_UNIX;
    strcpy(a.sun_path, "/srv");

    int server = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    CHECK(server >= 0);
    CHECK(eos_unix_bind(server, &a) == 0);
    CHECK(eos_unix_listen(server, 2) == 0);
    int client = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    CHECK(client >= 0);
    CHECK(eos_unix_connect(client, &a) == 0);
    int conn = eos_unix_accept(server, NULL);
    CHECK(conn >= 0);

    int ep = eos_epoll_create(1);
    CHECK(ep >= 0);
    eos_epoll_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = EOS_EPOLLIN;
    CHECK(eos_epoll_ctl(ep, EOS_EPOLL_CTL_ADD, conn, &ev) == 0);

    CHECK(eos_unix_send(client, "hello", 5, 0) == 5);
    CHECK(eos_unix_send(client, "XY", 2, 0) == 2);

    /* Read the stream two bytes at a time: every byte, in order. */
    char got[16] = { 0 };
    size_t total = 0;
    char buf[2];
    while (total < 7) {
        int n = eos_unix_recv(conn, buf, sizeof(buf), 0);
        CHECK(n > 0);
        memcpy(got + total, buf, (size_t)n);
        total += (size_t)n;
        if (total == 1 || total == 3) {
            eos_epoll_event_t out;
            /* Bytes are still waiting: epoll says readable. */
            CHECK(eos_epoll_wait(ep, &out, 1, 0) == 1);
        }
    }
    CHECK(memcmp(got, "helloXY", 7) == 0);
    eos_epoll_event_t out;
    CHECK(eos_epoll_wait(ep, &out, 1, 0) == 0);

    CHECK(eos_epoll_close(ep) == 0);
    CHECK(eos_unix_close(conn) == 0);
    CHECK(eos_unix_close(client) == 0);
    CHECK(eos_unix_close(server) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_stream_recv: all checks passed\n");
    return 0;
}
