// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/crypto.h"
#include <string.h>
#include <stdio.h>

/* 16-entry reflected nibble tables keep .rodata small (192 bytes total) for
 * flash-constrained MCUs while eliminating bit-by-bit branches. */
static const uint32_t crc32_nibble_tbl[16] = {
    0x00000000U, 0x1DB71064U, 0x3B6E20C8U, 0x26D930ACU,
    0x76DC4190U, 0x6B6B51F4U, 0x4DB26158U, 0x5005713CU,
    0xEDB88320U, 0xF00F9344U, 0xD6D6A3E8U, 0xCB61B38CU,
    0x9B64C2B0U, 0x86D3D2D4U, 0xA00AE278U, 0xBDBDF21CU
};

static const uint64_t crc64_nibble_tbl[16] = {
    0x0000000000000000ULL, 0x7D9BA13851336649ULL,
    0xFB374270A266CC92ULL, 0x86ACE348F355AADBULL,
    0x64B62BCAEBC387A1ULL, 0x192D8AF2BAF0E1E8ULL,
    0x9F8169BA49A54B33ULL, 0xE21AC88218962D7AULL,
    0xC96C5795D7870F42ULL, 0xB4F7F6AD86B4690BULL,
    0x325B15E575E1C3D0ULL, 0x4FC0B4DD24D2A599ULL,
    0xADDA7C5F3C4488E3ULL, 0xD041DD676D77EEAAULL,
    0x56ED3E2F9E224471ULL, 0x2B769F17CF112238ULL
};

/* IEEE 802.3 CRC-32 with standard polynomial 0xEDB88320 */
uint32_t eos_crc32(uint32_t crc, const void *data, size_t len) {
    if (!data || len == 0) return crc;
    const uint8_t *p = (const uint8_t *)data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = p[i];
        crc = crc32_nibble_tbl[(crc ^ b) & 0x0FU] ^ (crc >> 4);
        crc = crc32_nibble_tbl[(crc ^ (b >> 4)) & 0x0FU] ^ (crc >> 4);
    }
    return ~crc;
}

int eos_crc32_file_ex(const char *path, uint32_t *out) {
    if (!path || !out) return -1;

    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;

    uint32_t crc = 0;
    uint8_t buf[4096];
    size_t n;

    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        crc = eos_crc32(crc, buf, n);
    }

    if (ferror(fp)) {
        fclose(fp);
        return -1;
    }

    fclose(fp);
    *out = crc;
    return 0;
}

/* Kept for callers that predate eos_crc32_file_ex(). The 0 it returns on a
 * failed read is indistinguishable from the CRC of an empty file, so new code
 * should use eos_crc32_file_ex(). */
uint32_t eos_crc32_file(const char *path) {
    uint32_t crc = 0;
    return (eos_crc32_file_ex(path, &crc) == 0) ? crc : 0;
}

/* CRC-64/XZ: the ECMA-182 polynomial 0x42F0E1EBA9EA3693 in reflected form
 * (0xC96C5795D7870F42), with an all-ones init and a final complement. Its
 * check value for "123456789" is 0x995DC9BBDF1939FA.
 *
 * This is not CRC-64/ECMA-182 itself, which is MSB-first with a zero init and
 * no final xor and checks to 0x6C40DF5F0B497347. Only the comment was wrong;
 * the implementation is unchanged, since anything already holding a CRC-64
 * computed it this way. */
uint64_t eos_crc64(uint64_t crc, const void *data, size_t len) {
    if (!data || len == 0) return crc;
    const uint8_t *p = (const uint8_t *)data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = p[i];
        crc = crc64_nibble_tbl[(crc ^ b) & 0x0FU] ^ (crc >> 4);
        crc = crc64_nibble_tbl[(crc ^ (b >> 4)) & 0x0FU] ^ (crc >> 4);
    }
    return ~crc;
}
