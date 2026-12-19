// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_os_sha256_hex_case.c
 * @brief A SHA-256 written in uppercase hex is the same digest.
 *
 * eos_integrity_check_sha256() and eos_ota_update_verify() compared the
 * expected digest with strcmp() against the lowercase hex that
 * eos_sha256_file() produces, so a digest written in uppercase -- the form
 * PowerShell's Get-FileHash and many release pages print -- was reported
 * as a mismatch for a file whose bytes were exactly right: the integrity
 * check said MISMATCH and the OTA update failed.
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

#define FIXTURE "eos_sha256_hex_case.bin"

/* SHA-256("abc"), both cases */
#define ABC_LOWER \
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
#define ABC_UPPER \
    "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"
/* SHA-256("abd"), uppercase: a different digest must still not match */
#define ABD_UPPER \
    "A52D159F262B2C6DDB724A61840BEFC36EB30C88877A4030B65CBE86298449C9"

int main(void)
{
    static EosIntegrityResult r;
    EosOtaUpdate ota;
    FILE *f;

    printf("=== SHA-256 hex digests compare without regard to case ===\n");
    f = fopen(FIXTURE, "wb");
    ASSERT(f != NULL);
    ASSERT(fwrite("abc", 1, 3, f) == 3);
    fclose(f);

    ASSERT(eos_integrity_check_sha256(FIXTURE, ABC_LOWER, &r) == 0);
    ASSERT(r.sha256_ok == 1);
    ASSERT(eos_integrity_check_sha256(FIXTURE, ABC_UPPER, &r) == 0);
    ASSERT(r.sha256_ok == 1);
    ASSERT(eos_integrity_check_sha256(FIXTURE, ABD_UPPER, &r) == -1);
    ASSERT(r.sha256_ok == 0);
    printf("[PASS] eos_integrity_check_sha256 accepts an uppercase digest\n");

    eos_ota_update_init(&ota);
    ASSERT(eos_ota_set_source(&ota, "https://example.invalid/fw.bin",
                              ABC_UPPER) == 0);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", FIXTURE);
    ASSERT(eos_ota_update_verify(&ota) == 0);
    ASSERT(ota.state != EOS_OTA_FAILED);

    eos_ota_update_init(&ota);
    ASSERT(eos_ota_set_source(&ota, "https://example.invalid/fw.bin",
                              ABD_UPPER) == 0);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", FIXTURE);
    ASSERT(eos_ota_update_verify(&ota) == -1);
    ASSERT(ota.state == EOS_OTA_FAILED);
    printf("[PASS] eos_ota_update_verify accepts an uppercase digest\n");

    remove(FIXTURE);
    return 0;
}
