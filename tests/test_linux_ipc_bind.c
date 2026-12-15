// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * eos_unix_bind() binds a socket once, to a name that is terminated within
 * sun_path. A second bind on one socket left an entry in the bind table after
 * the socket closed, so the name led to whichever socket got the descriptor
 * next. An unterminated name was read past the end of the address structure.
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

    eos_sockaddr_un_t auth = address("/auth"), tmp = address("/tmp1");
    eos_sockaddr_un_t empty = address("");

    /* The second name is refused and leaves no entry. */
    int fd = open_socket();
    assert(eos_unix_bind(fd, &tmp) == 0);
    assert(eos_unix_bind(fd, &auth) == -1);
    assert(eos_unix_close(fd) == 0);
    for (int i = 0; i < EOS_UNIX_BIND_TABLE_MAX; i++)
        assert(bind_table[i].fd == -1);

    /* Both names are free again for other sockets. */
    int a = open_socket(), b = open_socket();
    assert(eos_unix_bind(a, &auth) == 0);
    assert(eos_unix_bind(b, &auth) == -1);
    assert(eos_unix_bind(b, &tmp) == 0);
    assert(eos_unix_close(a) == 0);
    assert(eos_unix_close(b) == 0);

    /* No terminator in sun_path, and an empty name. */
    eos_sockaddr_un_t full = address("");
    memset(full.sun_path, 'n', sizeof(full.sun_path));
    fd = open_socket();
    assert(eos_unix_bind(fd, &full) == -1);
    assert(eos_unix_connect(fd, &full) == -1);
    assert(eos_unix_bind(fd, &empty) == -1);

    /* The longest name that fits still works. */
    full.sun_path[sizeof(full.sun_path) - 1] = '\0';
    assert(eos_unix_bind(fd, &full) == 0);

    eos_linux_ipc_deinit();
    printf("test_linux_ipc_bind: all checks passed\n");
    return 0;
}
