// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * eos_rproc_start() and eos_rproc_stop() refuse a remote processor that
 * eos_rproc_init() has not configured. eos_rproc_set_rx_callback() did
 * not: it stored the callback and returned 0, and the eos_rproc_init()
 * that has to follow cleared it again. The caller was told its receive
 * callback was registered when it was about to be thrown away.
 */

#include <stdio.h>
#define EOS_ENABLE_MULTICORE 1
#include "eos/eos_config.h"
#include "eos/multicore.h"

static void rx(uint8_t id, const void *data, size_t len, void *ctx)
{
    (void)id; (void)data; (void)len; (void)ctx;
}

static int check(int ok, const char *what)
{
    if (!ok) fprintf(stderr, "FAIL: %s\n", what);
    return ok ? 0 : 1;
}

int main(void)
{
    int failures = 0;
    if (eos_multicore_init(EOS_MP_AMP) != 0) return 1;

    /* Never configured: refused, like start and stop. */
    failures += check(eos_rproc_start(1) == -1, "start refuses rproc 1");
    failures += check(eos_rproc_set_rx_callback(1, rx, NULL) == -1,
                      "set_rx_callback refuses an rproc init has not configured");

    /* Configured: accepted. */
    eos_rproc_config_t cfg = { .id = 1, .name = "m4", .firmware_addr = 0,
                               .firmware_size = 0 };
    failures += check(eos_rproc_init(&cfg) == 0, "init configures rproc 1");
    failures += check(eos_rproc_set_rx_callback(1, rx, NULL) == 0,
                      "set_rx_callback accepts a configured rproc");

    eos_multicore_deinit();
    if (failures) return 1;
    printf("[PASS] an rx callback is accepted only for a configured rproc\n");
    return 0;
}
