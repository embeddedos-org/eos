// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_crypto_stub_rsa.c
 * @brief Bounds of the stub RSA routines built with EOS_ALLOW_STUB_CRYPTO.
 *
 * test_crypto_failclosed.c covers the default build, where the stubs refuse.
 * A build that opts in to the stubs (tests, simulators) runs the placeholder
 * bodies instead, and those sized everything from key->key_bits without a
 * lower bound: sign wrote len - 35 bytes and verify read sig + len - 32, both
 * of which wrap around for a key shorter than the fixed 35/32-byte layout.
 *
 * rsa_ecc_sha512.c is #included with the opt-in defined, so this one
 * executable sees the stub bodies without changing how eos_crypto is built.
 */

#define EOS_ALLOW_STUB_CRYPTO 1
#include "../services/crypto/src/rsa_ecc_sha512.c"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, what)                                                    \
    do {                                                                     \
        if (cond) {                                                          \
            printf("  [PASS] %s\n", (what));                                 \
        } else {                                                             \
            printf("  [FAIL] %s (%s:%d)\n", (what), __FILE__, __LINE__);     \
            failures++;                                                      \
        }                                                                    \
    } while (0)

/* A 128-bit key gives len = 16, so memset(sig + 2, 0xff, len - 35) asked
 * for SIZE_MAX - 18 bytes and ran off the end of any buffer. */
static void test_sign_refuses_key_shorter_than_layout(void)
{
    EosRsaKey key;
    uint8_t hash[32];
    uint8_t sig[512];
    size_t sig_len = 0;

    memset(&key, 0, sizeof(key));
    key.has_private = 1;
    key.key_bits = 128;
    memset(hash, 0x5A, sizeof(hash));
    memset(sig, 0xC3, sizeof(sig));

    CHECK(eos_rsa_sign_sha256(&key, hash, sig, &sig_len) != 0,
          "sign refuses a 128-bit key");

    int untouched = 1;
    for (size_t i = 0; i < sizeof(sig); i++)
        if (sig[i] != 0xC3) { untouched = 0; break; }
    CHECK(untouched, "sign leaves the buffer untouched for a short key");
}

/* key_bits < 0 cast to size_t gave a length near SIZE_MAX. */
static void test_sign_refuses_negative_key_bits(void)
{
    EosRsaKey key;
    uint8_t hash[32];
    uint8_t sig[512];
    size_t sig_len = 0;

    memset(&key, 0, sizeof(key));
    key.has_private = 1;
    key.key_bits = -2048;
    memset(hash, 0x5A, sizeof(hash));

    CHECK(eos_rsa_sign_sha256(&key, hash, sig, &sig_len) != 0,
          "sign refuses a negative key size");
}

/* With len = 16, verify compared sig + 16 - 32, i.e. the 16 bytes *before*
 * the caller's signature. Lay the hash out across those bytes and the
 * signature so the out-of-bounds comparison would match. */
static void test_verify_refuses_key_shorter_than_hash(void)
{
    struct {
        uint8_t before[16];
        uint8_t sig[16];
    } mem;
    EosRsaKey key;
    uint8_t hash[32];

    memset(&key, 0, sizeof(key));
    key.key_bits = 128;
    for (int i = 0; i < 32; i++) hash[i] = (uint8_t)(i + 1);
    memcpy(mem.before, hash, 16);
    memcpy(mem.sig, hash + 16, 16);

    CHECK(eos_rsa_verify_sha256(&key, hash, mem.sig, sizeof(mem.sig)) != 0,
          "verify refuses a 128-bit key instead of reading before sig");

    key.key_bits = -2048;
    CHECK(eos_rsa_verify_sha256(&key, hash, mem.sig, sizeof(mem.sig)) != 0,
          "verify refuses a negative key size");
}

/* The smallest layout still round-trips, and the default size is unchanged. */
static void test_valid_sizes_still_round_trip(void)
{
    EosRsaKey key;
    uint8_t hash[32];
    uint8_t sig[512];
    size_t sig_len = 0;

    memset(&key, 0, sizeof(key));
    key.has_private = 1;
    memset(hash, 0x11, sizeof(hash));

    key.key_bits = 2048;
    CHECK(eos_rsa_sign_sha256(&key, hash, sig, &sig_len) == 0 && sig_len == 256,
          "2048-bit sign gives 256 bytes");
    CHECK(eos_rsa_verify_sha256(&key, hash, sig, sig_len) == 0,
          "2048-bit verify accepts the stub signature");

    key.key_bits = 0;
    CHECK(eos_rsa_sign_sha256(&key, hash, sig, &sig_len) == 0 && sig_len == 256,
          "key_bits 0 still defaults to 256 bytes");

    key.key_bits = 35 * 8;
    CHECK(eos_rsa_sign_sha256(&key, hash, sig, &sig_len) == 0 && sig_len == 35,
          "smallest layout (35 bytes) signs");
    CHECK(eos_rsa_verify_sha256(&key, hash, sig, sig_len) == 0,
          "smallest layout (35 bytes) verifies");
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);   /* keep lines printed before a crash */
    printf("=== stub RSA bounds (EOS_ALLOW_STUB_CRYPTO) ===\n");
    test_valid_sizes_still_round_trip();
    test_verify_refuses_key_shorter_than_hash();
    test_sign_refuses_negative_key_bits();
    test_sign_refuses_key_shorter_than_layout();
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
