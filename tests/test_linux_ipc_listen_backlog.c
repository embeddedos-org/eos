// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_listen() with a backlog larger than a kernel queue can hold
 * succeeds with the largest backlog that fits, as listen(2) silently caps
 * the backlog at somaxconn. The emulation asked for a kernel queue of
 * exactly that many entries and failed when it did not fit, so the usual
 * listen(fd, SOMAXCONN) or listen(fd, 1024) returned -1.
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
    CHECK(eos_unix_listen(server, 4096) == 0);

    int client = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    CHECK(client >= 0);
    CHECK(eos_unix_connect(client, &a) == 0);
    int conn = eos_unix_accept(server, NULL);
    CHECK(conn >= 0);
    CHECK(eos_unix_send(client, "ok", 2, 0) == 2);
    char buf[4] = { 0 };
    CHECK(eos_unix_recv(conn, buf, sizeof(buf), 0) == 2);

    CHECK(eos_unix_close(conn) == 0);
    CHECK(eos_unix_close(client) == 0);
    CHECK(eos_unix_close(server) == 0);

    /* INT_MAX, too. */
    server = eos_unix_socket(EOS_AF_UNIX, EOS_SOCK_STREAM, 0);
    CHECK(server >= 0);
    CHECK(eos_unix_bind(server, &a) == 0);
    CHECK(eos_unix_listen(server, 0x7fffffff) == 0);
    CHECK(eos_unix_close(server) == 0);

    eos_sysv_ipc_deinit();
    eos_linux_ipc_deinit();
    printf("test_linux_ipc_listen_backlog: all checks passed\n");
    return 0;
}
