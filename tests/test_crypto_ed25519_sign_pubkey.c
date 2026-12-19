// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_crypto_ed25519_sign_pubkey.c
 * @brief ed25519_sign() signs under the key pair's own public key.
 *
 * ed25519_sign() takes the public key as a separate argument and hashed it
 * into the challenge, k = H(R || A || M), while the nonce r = H(prefix || M)
 * does not depend on it. Signing one message twice with the right private key
 * but two different public_key arguments therefore produced the same R and
 * two S values, S1 - S2 = (k1 - k2) * a (mod L), which hands anyone holding
 * both signatures the secret scalar a -- the "double public key" oracle.
 *
 * The private key is seed || public_key, so the signer already knows which A
 * it is signing for. A public_key argument that disagrees must not change the
 * signature.
 */

#include "ed25519.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, what) do {                                        \
    if (cond) { printf("  [PASS] %s\n", what); }                      \
    else { printf("  [FAIL] %s (%s:%d)\n", what, __FILE__, __LINE__); \
           failures++; }                                              \
} while (0)

/* RFC 8032 section 7.1, TEST 1 and TEST 2 secret keys. */
static const unsigned char seed_a[32] = {
    0x9d,0x61,0xb1,0x9d,0xef,0xfd,0x5a,0x60,0xba,0x84,0x4a,0xf4,0x92,0xec,0x2c,0xc4,
    0x44,0x49,0xc5,0x69,0x7b,0x32,0x69,0x19,0x70,0x3b,0xac,0x03,0x1c,0xae,0x7f,0x60
};
static const unsigned char seed_b[32] = {
    0x4c,0xcd,0x08,0x9b,0x28,0xff,0x96,0xda,0x9d,0xb6,0xc3,0x46,0xec,0x11,0x4e,0x0f,
    0x5b,0x8a,0x31,0x9f,0x35,0xab,0xa6,0x24,0xda,0x8c,0xf6,0xed,0x4f,0xb8,0xa6,0xfb
};

int main(void) {
    unsigned char pk_a[32], sk_a[64], pk_b[32], sk_b[64];
    unsigned char sig_good[64], sig_wrong[64];
    static const unsigned char msg[] = "firmware image v1.2.3";
    const size_t msg_len = sizeof(msg) - 1;

    printf("test_crypto_ed25519_sign_pubkey\n");

    ed25519_create_keypair(pk_a, sk_a, seed_a);
    ed25519_create_keypair(pk_b, sk_b, seed_b);

    ed25519_sign(sig_good, msg, msg_len, pk_a, sk_a);
    CHECK(ed25519_verify(sig_good, msg, msg_len, pk_a) == 1,
          "signature with the matching public key verifies");

    /* Same private key, someone else's public key passed alongside it. */
    ed25519_sign(sig_wrong, msg, msg_len, pk_b, sk_a);
    CHECK(memcmp(sig_wrong, sig_good, 64) == 0,
          "a mismatched public_key argument does not change the signature");
    CHECK(ed25519_verify(sig_wrong, msg, msg_len, pk_a) == 1,
          "signature made with a mismatched public_key verifies under the real key");

    /* The oracle needs the same R with a different S; that must not occur. */
    CHECK(!(memcmp(sig_wrong, sig_good, 32) == 0 &&
            memcmp(sig_wrong + 32, sig_good + 32, 32) != 0),
          "no two signatures share R with different S");

    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}
