// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_linux_dmverity_table.c
 * @brief The dm-verity table line and the dm-mod.create= kernel parameter.
 *
 * Both are formatted from an EosDmVerity without running any tool, so this
 * suite is portable. It pins the exact text, including how a buffer that is
 * too small cuts it.
 */

#include "eos/linux_security.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

static void make_dv(EosDmVerity *dv) {
    eos_dmverity_init(dv);
    strcpy(dv->data_device, "/dev/sda1");
    strcpy(dv->hash_device, "/dev/sda2");
    strcpy(dv->root_hash, "0123abcd");
    dv->data_blocks = 1000;
}

static void test_defaults(void) {
    EosDmVerity dv;
    printf("  test_defaults\n");
    eos_dmverity_init(&dv);
    CHECK(dv.data_block_size == 4096);
    CHECK(dv.hash_block_size == 4096);
    CHECK(strcmp(dv.hash_algo, "sha256") == 0);
}

static void test_table(void) {
    EosDmVerity dv;
    char buf[512];
    printf("  test_table\n");

    make_dv(&dv);
    CHECK(eos_dmverity_generate_table(&dv, buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "0 8000 verity 1 /dev/sda1 /dev/sda2 4096 4096 1000 0 "
                      "sha256 0123abcd -") == 0);

    strcpy(dv.salt, "5a17");
    dv.data_block_size = 1024;
    dv.hash_block_size = 512;
    CHECK(eos_dmverity_generate_table(&dv, buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "0 2000 verity 1 /dev/sda1 /dev/sda2 1024 512 1000 0 "
                      "sha256 0123abcd 5a17") == 0);

    /* A short buffer keeps the leading part of the line. */
    make_dv(&dv);
    CHECK(eos_dmverity_generate_table(&dv, buf, 12) == 0);
    CHECK(strcmp(buf, "0 8000 veri") == 0);
}

static void test_kernel_params(void) {
    EosDmVerity dv;
    char buf[512];
    printf("  test_kernel_params\n");

    make_dv(&dv);
    CHECK(eos_dmverity_generate_kernel_params(&dv, buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "dm-mod.create=\"verity,,,ro,0 8000 verity 1 /dev/sda1 "
                      "/dev/sda2 4096 4096 1000 0 sha256 0123abcd -\"") == 0);

    CHECK(eos_dmverity_generate_kernel_params(&dv, buf, 20) == 0);
    CHECK(strcmp(buf, "dm-mod.create=\"veri") == 0);

    /* Cut one byte before the closing quote. */
    size_t full = strlen("dm-mod.create=\"verity,,,ro,0 8000 verity 1 /dev/sda1 "
                         "/dev/sda2 4096 4096 1000 0 sha256 0123abcd -\"");
    CHECK(eos_dmverity_generate_kernel_params(&dv, buf, full) == 0);
    CHECK(strlen(buf) == full - 1);
    CHECK(buf[full - 2] == '-');
}

int main(void) {
    printf("test_linux_dmverity_table\n");
    test_defaults();
    test_table();
    test_kernel_params();
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
