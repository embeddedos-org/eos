// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_security_firmware_hash.c
 * @brief eos_firmware_sign() hashes the firmware before it signs.
 *
 * Signing refuses in a default build (the RSA stub is fail-closed), but the
 * SHA-256 of the firmware is recorded first. This pins that digest and the
 * missing-file path.
 */

#include "eos/security.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

#define FW_FILE  "security_fw_hash.bin"
#define SIG_FILE "security_fw_hash.sig"

static void write_file(const char *path, const void *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    CHECK(fp != NULL);
    if (!fp) return;
    fwrite(data, 1, len, fp);
    fclose(fp);
}

static void test_hash_of_small_file(void) {
    EosSignedFirmware sf;
    printf("  test_hash_of_small_file\n");

    write_file(FW_FILE, "abc", 3);
    remove(SIG_FILE);
    CHECK(eos_firmware_sign(&sf, FW_FILE, "unused.key", SIG_FILE) == -1);
    CHECK(strcmp(sf.hash, "ba7816bf8f01cfea414140de5dae2223"
                          "b00361a396177a9cb410ff61f20015ad") == 0);
    CHECK(sf.signed_ok == 0);
}

/* Larger than one 4096-byte read, so the digest spans several updates. */
static void test_hash_of_multi_block_file(void) {
    static unsigned char data[10000];
    EosSignedFirmware sf;
    printf("  test_hash_of_multi_block_file\n");

    memset(data, 'a', sizeof(data));
    write_file(FW_FILE, data, sizeof(data));
    CHECK(eos_firmware_sign(&sf, FW_FILE, "unused.key", SIG_FILE) == -1);
    CHECK(strcmp(sf.hash, "27dd1f61b867b6a0f6e9d8a41c43231d"
                          "e52107e53ae424de8f847b821db4b711") == 0);
}

static void test_missing_firmware(void) {
    EosSignedFirmware sf;
    printf("  test_missing_firmware\n");

    remove(FW_FILE);
    CHECK(eos_firmware_sign(&sf, FW_FILE, "unused.key", SIG_FILE) == -1);
    CHECK(sf.hash[0] == '\0');
    CHECK(sf.signed_ok == 0);
    CHECK(strcmp(sf.input_path, FW_FILE) == 0);
}

int main(void) {
    printf("test_security_firmware_hash\n");
    test_hash_of_small_file();
    test_hash_of_multi_block_file();
    test_missing_firmware();
    remove(FW_FILE);
    remove(SIG_FILE);
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
