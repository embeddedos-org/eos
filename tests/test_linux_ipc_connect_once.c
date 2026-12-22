// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_connect() on a socket that is already connected, or that is
 * listening, is refused, as connect(2) does (EISCONN / EINVAL). The
 * emulation queued the socket on the listener again: a second connect gave
 * the server a second connection to the same client, and accepting it
 * re-pointed the client at the new end, leaving the first accepted end
 * talking to a client that no longer answered it.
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

    CHECK(bind_table[0].fd == server);
    eos_queue_handle_t backlog = bind_table[0].accept_queue;

    CHECK(eos_unix_connect(client, &a) == 0);
    CHECK(eos_queue_count(backlog) == 1);

    /* Already connected: refused, nothing more queued. */
    CHECK(eos_unix_connect(client, &a) == -1);
    CHECK(eos_queue_count(backlog) == 1);

    /* A listening socket cannot connect, not even to itself. */
    CHECK(eos_unix_connect(server, &a) == -1);
    CHECK(eos_queue_count(backlog) == 1);

    /* Once accepted, still connected: refused again. */
    int conn = eos_unix_accept(server, NULL);
    CHECK(conn >= 0);
    CHECK(eos_unix_connect(client, &a) == -1);
    CHECK(eos_queue_count(backlog) == 0);
    CHECK(fd_table[client].peer_fd == conn);

    CHECK(eos_unix_close(conn) == 0);
    CHECK(eos_unix_close(client) == 0);
    CHECK(eos_unix_close(server) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_connect_once: all checks passed\n");
    return 0;
}
