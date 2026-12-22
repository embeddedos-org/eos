// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_accept() that cannot set up the new socket leaves the pending
 * connection queued, as accept(2) does on EMFILE/ENOMEM. The emulation took
 * the client off the accept queue first and only then allocated a descriptor
 * and a kernel queue for the accepted end; when either failed it returned -1
 * with the client already dequeued, so that connection could never be
 * accepted and the client stayed "connected" to nothing.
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

    /* Use up the kernel queues, so the accepted end cannot get one. */
    int spare[EOS_MAX_QUEUES];
    int nspare = 0;
    for (;;) {
        int s = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
        if (s < 0) break;
        CHECK(nspare < EOS_MAX_QUEUES);
        spare[nspare++] = s;
    }
    CHECK(nspare > 0);

    CHECK(bind_table[0].fd == server);
    eos_queue_handle_t backlog = bind_table[0].accept_queue;
    CHECK(eos_queue_count(backlog) == 1);

    /* accept fails for want of a queue, and the connection stays pending. */
    CHECK(eos_unix_accept(server, NULL) == -1);
    CHECK(eos_queue_count(backlog) == 1);

    /* With a queue free again, the same connection is accepted. */
    CHECK(eos_unix_close(spare[--nspare]) == 0);
    int conn = eos_unix_accept(server, NULL);
    CHECK(conn >= 0);
    CHECK(fd_table[conn].peer_fd == client);
    CHECK(fd_table[client].peer_fd == conn);
    CHECK(eos_unix_send(client, "hi", 2, 0) == 2);
    char buf[8] = { 0 };
    CHECK(eos_unix_recv(conn, buf, sizeof(buf), 0) == 2);
    CHECK(memcmp(buf, "hi", 2) == 0);

    while (nspare > 0) CHECK(eos_unix_close(spare[--nspare]) == 0);
    CHECK(eos_unix_close(conn) == 0);
    CHECK(eos_unix_close(client) == 0);
    CHECK(eos_unix_close(server) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_accept_retry: all checks passed\n");
    return 0;
}
