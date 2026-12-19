// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_os_ota_install_after_verify.c
 * @brief eos_ota_install() refuses an update that failed verification.
 *
 * eos_ota_update_verify() marks a digest mismatch EOS_OTA_FAILED, but
 * eos_ota_install() never looked at the state: it copied local_path to the
 * target and reported EOS_OTA_COMPLETE. A caller that did not check
 * verify's return value -- or one that installed after a failed download --
 * flashed an image whose digest did not match, and the updater said the
 * update had succeeded.
 */

#include "eos/os_services.h"
#include <stdio.h>
#include <string.h>

#define ASSERT(cond)                                                          \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define SOURCE "eos_ota_iav_source.bin"
#define TARGET "eos_ota_iav_target.bin"

/* SHA-256("abc") */
#define ABC_SHA256 \
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
/* SHA-256("abd"): a valid digest, of something else */
#define OTHER_SHA256 \
    "a52d159f262b2c6ddb724a61840befc36eb30c88877a4030b65cbe86298449c9"

static int file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

int main(void)
{
    EosOtaUpdate ota;
    FILE *f;

    printf("=== eos_ota_install after eos_ota_update_verify ===\n");
    remove(TARGET);
    f = fopen(SOURCE, "wb");
    ASSERT(f != NULL);
    ASSERT(fwrite("abc", 1, 3, f) == 3);
    fclose(f);

    /* The image does not match the expected digest. */
    eos_ota_update_init(&ota);
    ASSERT(eos_ota_set_source(&ota, "https://example.invalid/fw.bin",
                              OTHER_SHA256) == 0);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", SOURCE);
    ASSERT(eos_ota_update_verify(&ota) == -1);
    ASSERT(ota.state == EOS_OTA_FAILED);

    ASSERT(eos_ota_install(&ota, TARGET) == -1);
    ASSERT(ota.state == EOS_OTA_FAILED);
    ASSERT(!file_exists(TARGET));
    printf("[PASS] an image that failed verification is not installed\n");

    /* Verifying again against the right digest clears the failure. */
    ASSERT(eos_ota_set_source(&ota, "https://example.invalid/fw.bin",
                              ABC_SHA256) == 0);
    ASSERT(eos_ota_update_verify(&ota) == 0);
    ASSERT(eos_ota_install(&ota, TARGET) == 0);
    ASSERT(ota.state == EOS_OTA_COMPLETE);
    ASSERT(file_exists(TARGET));
    printf("[PASS] an image that passed verification is installed\n");

    remove(TARGET);
    remove(SOURCE);
    return 0;
}
