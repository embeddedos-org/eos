// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_send() on a datagram socket refuses a datagram longer than one
 * message can carry, as send(2) does with EMSGSIZE. The emulation sent the
 * first EOS_UNIX_SOCKET_MSG_SIZE bytes and returned that count; a datagram
 * is all or nothing, so the receiver got a cut message it could not tell
 * from a whole one, and the rest was gone.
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
    strcpy(a.sun_path, "/dg");

    int server = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_DGRAM, 0);
    CHECK(server >= 0);
    CHECK(eos_unix_bind(server, &a) == 0);
    CHECK(eos_unix_listen(server, 2) == 0);
    int client = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_DGRAM, 0);
    CHECK(client >= 0);
    CHECK(eos_unix_connect(client, &a) == 0);
    int conn = eos_unix_accept(server, NULL);
    CHECK(conn >= 0);

    static uint8_t big[EOS_UNIX_SOCKET_MSG_SIZE + 1];
    memset(big, 'b', sizeof(big));
    CHECK(eos_unix_send(client, big, sizeof(big), 0) == -1);
    CHECK(eos_queue_count(fd_table[conn].queue) == 0);   /* nothing sent */

    /* The largest datagram that fits still goes through whole. */
    CHECK(eos_unix_send(client, big, EOS_UNIX_SOCKET_MSG_SIZE, 0) ==
          EOS_UNIX_SOCKET_MSG_SIZE);
    static uint8_t in[EOS_UNIX_SOCKET_MSG_SIZE];
    CHECK(eos_unix_recv(conn, in, sizeof(in), 0) == EOS_UNIX_SOCKET_MSG_SIZE);

    /* A stream may still take part of a long send. */
    int sserver = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    eos_sockaddr_un_t sa = a;
    strcpy(sa.sun_path, "/st");
    CHECK(sserver >= 0);
    CHECK(eos_unix_bind(sserver, &sa) == 0);
    CHECK(eos_unix_listen(sserver, 2) == 0);
    int sclient = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    CHECK(sclient >= 0);
    CHECK(eos_unix_connect(sclient, &sa) == 0);
    int sconn = eos_unix_accept(sserver, NULL);
    CHECK(sconn >= 0);
    CHECK(eos_unix_send(sclient, big, sizeof(big), 0) == EOS_UNIX_SOCKET_MSG_SIZE);

    CHECK(eos_unix_close(sconn) == 0);
    CHECK(eos_unix_close(sclient) == 0);
    CHECK(eos_unix_close(sserver) == 0);
    CHECK(eos_unix_close(conn) == 0);
    CHECK(eos_unix_close(client) == 0);
    CHECK(eos_unix_close(server) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_dgram_size: all checks passed\n");
    return 0;
}
