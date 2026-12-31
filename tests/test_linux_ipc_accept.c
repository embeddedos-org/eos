// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_accept() pairs with the client that connected, not with whatever
 * now has its descriptor number. A client that connected and closed before
 * accept() left its number in the accept queue; if it had been reused, accept()
 * took over the unrelated socket and received the data sent on it.
 */

#undef EOS_PLATFORM_LINUX   /* the kernel-backed emulation, on any host */
#include <stdio.h>
#include <string.h>
#include <assert.h>
/* Three messages fit the kernel queue's 1024-byte storage; the default
 * depth of 16 does not, and socket creation then fails. */
#define EOS_UNIX_SOCKET_QUEUE_DEPTH 3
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
    assert(eos_unix_bind(server, &a) == 0);
    assert(eos_unix_listen(server, 4) == 0);

    /* One client connects and goes away; an unrelated socket gets its number. */
    int gone = open_socket();
    assert(eos_unix_connect(gone, &a) == 0);
    assert(eos_unix_close(gone) == 0);
    int bystander = open_socket();
    assert(bystander == gone);

    int client = open_socket();
    assert(eos_unix_connect(client, &a) == 0);

    int conn = eos_unix_accept(server, NULL);
    assert(conn >= 0);
    assert(fd_table[bystander].peer_fd == -1);
    assert(fd_table[conn].peer_fd == client);
    assert(fd_table[client].peer_fd == conn);

    /* The reused number connects for itself and is accepted normally. */
    assert(eos_unix_connect(bystander, &a) == 0);
    int conn2 = eos_unix_accept(server, NULL);
    assert(conn2 >= 0);
    assert(fd_table[conn2].peer_fd == bystander);

    char buf[8] = {0};
    assert(eos_unix_send(client, "to-1", 4, 0) == 4);
    assert(eos_unix_send(bystander, "to-2", 4, 0) == 4);
    assert(eos_unix_recv(conn, buf, 4, 0) == 4);
    assert(memcmp(buf, "to-1", 4) == 0);
    assert(eos_unix_recv(conn2, buf, 4, 0) == 4);
    assert(memcmp(buf, "to-2", 4) == 0);

    eos_linux_ipc_deinit();
    printf("test_linux_ipc_accept: all checks passed\n");
    return 0;
}
