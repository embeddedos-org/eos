// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_recv() returns the number of bytes the peer sent. It returned the
 * caller's buffer size (up to 256) for any message, so a 5-byte message read
 * into a 64-byte buffer was reported as 64 bytes, 59 of them padding.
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
    int client = open_socket();
    assert(eos_unix_bind(server, &a) == 0);
    assert(eos_unix_listen(server, 1) == 0);
    assert(eos_unix_connect(client, &a) == 0);
    int conn = eos_unix_accept(server, NULL);
    assert(conn >= 0);

    char buf[300];

    /* A short message reports its own length and writes nothing past it. */
    memset(buf, 0x5A, sizeof(buf));
    assert(eos_unix_send(client, "hello", 5, 0) == 5);
    assert(eos_unix_recv(conn, buf, 64, 0) == 5);
    assert(memcmp(buf, "hello", 5) == 0);
    assert(buf[5] == 0x5A);

    /* A buffer shorter than the message gets what fits. */
    assert(eos_unix_send(client, "hello", 5, 0) == 5);
    assert(eos_unix_recv(conn, buf, 3, 0) == 3);
    assert(memcmp(buf, "hel", 3) == 0);

    /* The largest message arrives whole, in the other direction too. */
    char big[EOS_UNIX_SOCKET_MSG_SIZE];
    memset(big, 'B', sizeof(big));
    assert(eos_unix_send(conn, big, sizeof(big), 0) == (int)sizeof(big));
    assert(eos_unix_recv(client, buf, sizeof(buf), 0) == (int)sizeof(big));
    assert(memcmp(buf, big, sizeof(big)) == 0);

    eos_linux_ipc_deinit();
    printf("test_linux_ipc_recv_len: all checks passed\n");
    return 0;
}
