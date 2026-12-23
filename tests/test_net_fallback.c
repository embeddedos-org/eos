// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_net_fallback.c
 * @brief The freestanding socket fallback in net.c, built for the host.
 *
 * A UNIX host build replaces the fallback with net_posix.c, so no other suite
 * there reaches it. tests/CMakeLists.txt compiles net.c into this one without
 * EOS_NET_POSIX. With no IP stack, a call that needs one must fail.
 */

#include <stdio.h>
#include "eos/net.h"

static int failed = 0;
#define CHECK(cond) do { \
    if (!(cond)) { printf("[FAIL] line %d: %s\n", __LINE__, #cond); failed++; } \
    else { printf("[PASS] %s\n", #cond); } \
} while (0)

int main(void)
{
    eos_net_addr_t addr = { 0x0100007Fu, 80 };
    char buf[4] = { 0 };

    CHECK(eos_net_init() == 0);
    eos_socket_t s = eos_net_socket(EOS_NET_TCP);

    /* These two reported success, so a server looked up and running while
     * nothing listened. */
    CHECK(eos_net_bind(s, 8080) == -1);
    CHECK(eos_net_listen(s, 5) == -1);
    CHECK(eos_net_bind(EOS_SOCKET_INVALID, 8080) == -1);
    CHECK(eos_net_listen(EOS_SOCKET_INVALID, 5) == -1);

    CHECK(eos_net_accept(s, &addr) == EOS_SOCKET_INVALID);
    CHECK(eos_net_connect(s, &addr) == -1);
    CHECK(eos_net_send(s, buf, sizeof(buf)) == -1);
    CHECK(eos_net_recv(s, buf, sizeof(buf), 0) == -1);
    eos_net_deinit();
    return failed ? 1 : 0;
}
