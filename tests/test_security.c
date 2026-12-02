// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_security.c
 * @brief Unit tests for EoS security services (keystore, ACL)
 */

#include "eos/security.h"
#include "eos/crypto.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-50s ", #name); \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

TEST(test_secureboot_init) {
    EosSecureBoot sb;
    eos_secureboot_init(&sb);
    ASSERT(sb.status == EOS_BOOT_UNVERIFIED);
    ASSERT(strcmp(sb.hash_algo, "sha256") == 0);
}

/* A NULL path must fail the boot, not crash it. eos_secureboot_verify_image()
 * already refused an absent public key near the end of the function, but the
 * three strncpy() calls at the top ran first, so the refusal was unreachable
 * and the call died with SIGSEGV instead. Without this case nothing in the
 * suite ever passes NULL, which is how it survived. */
TEST(test_secureboot_null_paths) {
    EosSecureBoot sb;

    eos_secureboot_init(&sb);
    ASSERT(eos_secureboot_verify_image(&sb, NULL, "sig", "key") == -1);
    ASSERT(sb.status == EOS_BOOT_FAILED);

    eos_secureboot_init(&sb);
    ASSERT(eos_secureboot_verify_image(&sb, "img", NULL, "key") == -1);
    ASSERT(sb.status == EOS_BOOT_FAILED);

    eos_secureboot_init(&sb);
    ASSERT(eos_secureboot_verify_image(&sb, "img", "sig", NULL) == -1);
    ASSERT(sb.status == EOS_BOOT_FAILED);

    ASSERT(eos_secureboot_verify_image(NULL, "img", "sig", "key") == -1);
}

TEST(test_secureboot_dump_null) {
    eos_secureboot_dump(NULL);
    ASSERT(1);
}

TEST(test_keystore_add_find) {
    EosKeyStore ks;
    eos_keystore_init(&ks, NULL);

    uint8_t key_data[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    ASSERT(eos_keystore_add(&ks, "test-key", EOS_KEY_AES128, key_data, 16) == 0);

    const EosKeyEntry *found = eos_keystore_find(&ks, "test-key");
    ASSERT(found != NULL);
    ASSERT(found->type == EOS_KEY_AES128);
    ASSERT(found->data_len == 16);
    ASSERT(memcmp(found->data, key_data, 16) == 0);
    ASSERT(found->active == 1);
}

TEST(test_keystore_rejects_overlong_id) {
    EosKeyStore ks;
    eos_keystore_init(&ks, NULL);
    uint8_t key_data[16] = {0};
    char id[EOS_KEY_MAX_ID + 1];
    memset(id, 'k', sizeof(id) - 1);
    id[sizeof(id) - 1] = '\0';

    ASSERT(eos_keystore_add(&ks, id, EOS_KEY_AES128, key_data,
                            sizeof(key_data)) == -1);
    ASSERT(ks.count == 0);
    ASSERT(eos_keystore_find(&ks, id) == NULL);
}

TEST(test_keystore_not_found) {
    EosKeyStore ks;
    eos_keystore_init(&ks, NULL);
    ASSERT(eos_keystore_find(&ks, "nope") == NULL);
}

TEST(test_keystore_multiple_keys) {
    EosKeyStore ks;
    eos_keystore_init(&ks, NULL);

    uint8_t k1[16] = {0}, k2[32] = {0};
    eos_keystore_add(&ks, "aes-key", EOS_KEY_AES128, k1, 16);
    eos_keystore_add(&ks, "aes256-key", EOS_KEY_AES256, k2, 32);

    ASSERT(ks.count == 2);
    ASSERT(eos_keystore_find(&ks, "aes-key") != NULL);
    ASSERT(eos_keystore_find(&ks, "aes256-key") != NULL);
    ASSERT(eos_keystore_find(&ks, "aes-key")->type == EOS_KEY_AES128);
    ASSERT(eos_keystore_find(&ks, "aes256-key")->type == EOS_KEY_AES256);
}

/* ---- Keystore persistence (EOS-7) ----
 *
 * save() used to write metadata only -- no key bytes -- and load() opened
 * the file, closed it, and returned success without parsing anything, so a
 * saved store reloaded as empty and a garbage file loaded "successfully".
 * Every test below fails against that implementation: the round-trip finds
 * no keys, and the rejection tests see a 0 return. */

/* Scratch file in the test's working directory -- NOT /tmp: there is no
 * /tmp on the Windows CI runner, and fopen() there fails, so save() (and
 * the round-trip test) failed on MSVC while passing on Linux. Each test
 * removes the file before and after using it. */
#define KS_TEST_PATH "eos_test_keystore.txt"

/* Write content to path, replacing it; the file must be readable back. */
static void write_test_file(const char *path, const char *content) {
    FILE *fp = fopen(path, "wb");
    ASSERT(fp != NULL);
    ASSERT(fwrite(content, 1, strlen(content), fp) == strlen(content));
    ASSERT(fclose(fp) == 0);
}

/* Does the file at path contain needle anywhere? */
static int file_contains(const char *path, const char *needle) {
    FILE *fp = fopen(path, "rb");
    ASSERT(fp != NULL);
    char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    return strstr(buf, needle) != NULL;
}

TEST(test_keystore_save_load_roundtrip) {
    EosKeyStore ks, loaded;
    uint8_t k1[16];
    uint8_t k2[256];
    uint8_t k3[32];
    for (int i = 0; i < 16; i++) k1[i] = (uint8_t)i;          /* 0x00..0x0f */
    for (int i = 0; i < 256; i++) k2[i] = (uint8_t)(255 - i); /* incl. 0xff */
    memset(k3, 0x5a, sizeof(k3));

    remove(KS_TEST_PATH);
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_add(&ks, "aes-key", EOS_KEY_AES128, k1, 16) == 0);
    ASSERT(eos_keystore_add(&ks, "rsa-key", EOS_KEY_RSA2048, k2, 256) == 0);
    ASSERT(eos_keystore_add(&ks, "ecc-key", EOS_KEY_ECC_P256, k3, 32) == 0);
    ks.keys[2].active = 0; /* an inactive key must round-trip as inactive */

    ASSERT(eos_keystore_save(&ks) == 0);

    /* The key bytes themselves must be in the file, not just the metadata:
     * this is the assertion the old save() -- metadata only -- fails. */
    ASSERT(file_contains(KS_TEST_PATH, "000102030405060708090a0b0c0d0e0f"));

    eos_keystore_init(&loaded, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&loaded) == 0);
    ASSERT(loaded.count == 3);

    const EosKeyEntry *e1 = eos_keystore_find(&loaded, "aes-key");
    ASSERT(e1 != NULL);
    ASSERT(e1->type == EOS_KEY_AES128);
    ASSERT(e1->data_len == 16);
    ASSERT(memcmp(e1->data, k1, 16) == 0);
    ASSERT(e1->active == 1);

    const EosKeyEntry *e2 = eos_keystore_find(&loaded, "rsa-key");
    ASSERT(e2 != NULL);
    ASSERT(e2->type == EOS_KEY_RSA2048);
    ASSERT(e2->data_len == 256);
    ASSERT(memcmp(e2->data, k2, 256) == 0);

    /* Inactive keys are stored but not findable -- check via the slot. */
    ASSERT(eos_keystore_find(&loaded, "ecc-key") == NULL);
    ASSERT(loaded.keys[2].active == 0);
    ASSERT(loaded.keys[2].type == EOS_KEY_ECC_P256);
    ASSERT(loaded.keys[2].data_len == 32);
    ASSERT(memcmp(loaded.keys[2].data, k3, 32) == 0);

    remove(KS_TEST_PATH);
}

TEST(test_keystore_save_load_empty) {
    EosKeyStore ks, loaded;

    remove(KS_TEST_PATH);
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_save(&ks) == 0);

    eos_keystore_init(&loaded, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&loaded) == 0);
    ASSERT(loaded.count == 0);
    ASSERT(eos_keystore_find(&loaded, "nope") == NULL);

    remove(KS_TEST_PATH);
}

/* A failed load must leave the store EMPTY, never half-loaded and never
 * holding keys from before the reload. */
TEST(test_keystore_load_rejects_garbage) {
    EosKeyStore ks;
    uint8_t k[16] = {0};

    remove(KS_TEST_PATH);
    write_test_file(KS_TEST_PATH, "this is not a keystore\n");
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_add(&ks, "before", EOS_KEY_AES128, k, 16) == 0);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);
    ASSERT(eos_keystore_find(&ks, "before") == NULL);

    remove(KS_TEST_PATH);
}

TEST(test_keystore_load_rejects_wrong_version) {
    EosKeyStore ks;

    remove(KS_TEST_PATH);
    write_test_file(KS_TEST_PATH, "# EoS KeyStore v2\ncount: 0\n");
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);

    remove(KS_TEST_PATH);
}

/* The old save() format -- metadata, no data: line -- must be rejected,
 * not silently accepted as an empty store. Same for a file cut off
 * mid-key. */
TEST(test_keystore_load_rejects_truncated) {
    EosKeyStore ks;

    remove(KS_TEST_PATH);
    write_test_file(KS_TEST_PATH,
        "# EoS KeyStore v1\n"
        "count: 1\n"
        "key:\n"
        "  id: aes-key\n"
        "  type: 0\n"
        "  len: 16\n"
        "  active: 1\n");
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);

    /* A valid save, cut off halfway through the data line. */
    EosKeyStore src;
    uint8_t k[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    eos_keystore_init(&src, KS_TEST_PATH);
    ASSERT(eos_keystore_add(&src, "aes-key", EOS_KEY_AES128, k, 16) == 0);
    ASSERT(eos_keystore_save(&src) == 0);
    FILE *fp = fopen(KS_TEST_PATH, "rb");
    ASSERT(fp != NULL);
    char cut[8192];
    size_t n = fread(cut, 1, sizeof(cut) - 1, fp);
    ASSERT(n > 10);
    ASSERT(fclose(fp) == 0);
    fp = fopen(KS_TEST_PATH, "wb");
    ASSERT(fp != NULL);
    ASSERT(fwrite(cut, 1, n - 10, fp) == n - 10);
    ASSERT(fclose(fp) == 0);
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);

    remove(KS_TEST_PATH);
}

TEST(test_keystore_load_rejects_tampered) {
    EosKeyStore ks, src;
    uint8_t k[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};

    remove(KS_TEST_PATH);
    eos_keystore_init(&src, KS_TEST_PATH);
    ASSERT(eos_keystore_add(&src, "aes-key", EOS_KEY_AES128, k, 16) == 0);
    ASSERT(eos_keystore_save(&src) == 0);

    /* One hex digit replaced with a non-hex character: the data line is
     * malformed and must be rejected. (A hex-valid edit would just change
     * the key value -- v1 has no integrity tag, so that is undetectable by
     * design; the parser's job is to reject malformed files, not to
     * authenticate them.) */
    ASSERT(file_contains(KS_TEST_PATH, "0102030405060708090a0b0c0d0e0f10"));
    FILE *fp = fopen(KS_TEST_PATH, "r+b");
    ASSERT(fp != NULL);
    char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[n] = '\0';
    char *p = strstr(buf, "0102030405060708090a0b0c0d0e0f10");
    ASSERT(p != NULL);
    p[0] = 'g'; /* 01 -> g1: not a hex digit */
    ASSERT(fseek(fp, 0L, SEEK_SET) == 0);
    ASSERT(fwrite(buf, 1, n, fp) == n);
    ASSERT(fclose(fp) == 0);
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);

    /* Declared len no longer matches the data line. */
    ASSERT(eos_keystore_save(&src) == 0);
    fp = fopen(KS_TEST_PATH, "r+b");
    ASSERT(fp != NULL);
    n = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[n] = '\0';
    p = strstr(buf, "len: 16");
    ASSERT(p != NULL);
    p[6] = '5'; /* len: 16 -> len: 15 */
    ASSERT(fseek(fp, 0L, SEEK_SET) == 0);
    ASSERT(fwrite(buf, 1, n, fp) == n);
    ASSERT(fclose(fp) == 0);
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);

    /* Declared count no longer matches the keys present. */
    ASSERT(eos_keystore_save(&src) == 0);
    fp = fopen(KS_TEST_PATH, "r+b");
    ASSERT(fp != NULL);
    n = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[n] = '\0';
    p = strstr(buf, "count: 1");
    ASSERT(p != NULL);
    p[7] = '2'; /* count: 1 -> count: 2 */
    ASSERT(fseek(fp, 0L, SEEK_SET) == 0);
    ASSERT(fwrite(buf, 1, n, fp) == n);
    ASSERT(fclose(fp) == 0);
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);

    remove(KS_TEST_PATH);
}

TEST(test_keystore_load_missing_file) {
    EosKeyStore ks;

    remove(KS_TEST_PATH);
    eos_keystore_init(&ks, KS_TEST_PATH);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(ks.count == 0);
}

TEST(test_keystore_save_load_null_path) {
    EosKeyStore ks;

    eos_keystore_init(&ks, NULL);
    ASSERT(eos_keystore_save(&ks) == -1);
    ASSERT(eos_keystore_load(&ks) == -1);
    ASSERT(eos_keystore_save(NULL) == -1);
    ASSERT(eos_keystore_load(NULL) == -1);
}

/* S-10 audit pin, in the security suite itself: the RSA/ECC sign/verify
 * routines are unimplemented stubs that must REFUSE unless a build defines
 * EOS_ALLOW_STUB_CRYPTO. No build target in this tree defines it (verified
 * 2026-12-02: the flag appears in no CMakeLists or workflow), so the
 * default build refuses -- and if any build ever flips the switch, this
 * test fails loudly instead of secure boot silently becoming forgeable.
 * The forgery below is the one that used to pass: a signature whose
 * trailing 32 bytes are the image's own hash, built with no private key. */
TEST(test_stub_crypto_refuses_by_default) {
    EosRsaKey key;
    EosEccKey ecc;
    uint8_t hash[32];
    uint8_t sig[256];
    uint8_t ecc_sig[64];

    memset(&key, 0, sizeof(key));
    key.key_bits = 2048;
    memset(hash, 0x5a, sizeof(hash));
    memset(sig, 0, sizeof(sig));
    memcpy(sig + sizeof(sig) - 32, hash, 32);

    ASSERT(eos_rsa_verify_sha256(&key, hash, sig, sizeof(sig)) != 0);

    memset(&ecc, 0, sizeof(ecc));
    memset(ecc_sig, 0xaa, sizeof(ecc_sig));
    ASSERT(eos_ecc_verify(&ecc, hash, sizeof(hash), ecc_sig,
                          sizeof(ecc_sig)) != 0);
}

TEST(test_acl_allow_deny) {
    EosAcl acl;
    eos_acl_init(&acl);

    eos_acl_add_rule(&acl, "admin", "*", "*", EOS_ACL_ALLOW);
    eos_acl_add_rule(&acl, "guest", "/etc/shadow", "read", EOS_ACL_DENY);
    eos_acl_add_rule(&acl, "guest", "/tmp", "*", EOS_ACL_ALLOW);

    ASSERT(eos_acl_check(&acl, "admin", "/etc/passwd", "read") == EOS_ACL_ALLOW);
    ASSERT(eos_acl_check(&acl, "guest", "/etc/shadow", "read") == EOS_ACL_DENY);
    ASSERT(eos_acl_check(&acl, "guest", "/tmp", "write") == EOS_ACL_ALLOW);
}

TEST(test_acl_default_deny) {
    EosAcl acl;
    eos_acl_init(&acl);
    /* No rules — should deny */
    ASSERT(eos_acl_check(&acl, "user", "/data", "read") == EOS_ACL_DENY);
}

TEST(test_acl_wildcard) {
    EosAcl acl;
    eos_acl_init(&acl);
    eos_acl_add_rule(&acl, "*", "*", "*", EOS_ACL_ALLOW);
    ASSERT(eos_acl_check(&acl, "anyone", "/anything", "execute") == EOS_ACL_ALLOW);
}

TEST(test_acl_last_match_wins) {
    EosAcl acl;
    eos_acl_init(&acl);
    eos_acl_add_rule(&acl, "user", "/data", "read", EOS_ACL_ALLOW);
    eos_acl_add_rule(&acl, "user", "/data", "read", EOS_ACL_DENY);
    /* Last matching rule wins */
    ASSERT(eos_acl_check(&acl, "user", "/data", "read") == EOS_ACL_DENY);
}

/* A rule field that does not fit used to be cut short by strncpy() and the
 * rule stored anyway. eos_acl_check() compares the whole string, so the stored
 * rule no longer named what the caller wrote: an overlong DENY never matched
 * (and the caller was told it was added), and an overlong ALLOW granted the
 * shorter resource its truncated copy happened to spell. */
TEST(test_acl_rejects_overlong_fields) {
    EosAcl acl;
    EosAclRule r;
    char subject[sizeof(r.subject) + 1];
    char resource[sizeof(r.resource) + 1];
    char permission[sizeof(r.permission) + 1];

    eos_acl_init(&acl);

    /* One byte too long for each field in turn. */
    memset(subject, 's', sizeof(r.subject));
    subject[sizeof(r.subject)] = '\0';
    memset(resource, 'r', sizeof(r.resource));
    resource[sizeof(r.resource)] = '\0';
    memset(permission, 'p', sizeof(r.permission));
    permission[sizeof(r.permission)] = '\0';

    ASSERT(eos_acl_add_rule(&acl, subject, "/data", "read", EOS_ACL_DENY) == -1);
    ASSERT(eos_acl_add_rule(&acl, "user", resource, "read", EOS_ACL_DENY) == -1);
    ASSERT(eos_acl_add_rule(&acl, "user", "/data", permission, EOS_ACL_DENY) == -1);
    ASSERT(acl.count == 0);

    /* The longest value that fits is still accepted and matched in full. */
    subject[sizeof(r.subject) - 1] = '\0';
    resource[sizeof(r.resource) - 1] = '\0';
    permission[sizeof(r.permission) - 1] = '\0';
    ASSERT(eos_acl_add_rule(&acl, subject, resource, permission, EOS_ACL_ALLOW) == 0);
    ASSERT(acl.count == 1);
    ASSERT(eos_acl_check(&acl, subject, resource, permission) == EOS_ACL_ALLOW);
}

TEST(test_acl_overlong_allow_does_not_grant_prefix) {
    EosAcl acl;
    EosAclRule r;
    char longer[sizeof(r.resource) + 1];
    char prefix[sizeof(r.resource)];

    memset(longer, 'r', sizeof(r.resource));
    longer[sizeof(r.resource)] = '\0';
    memcpy(prefix, longer, sizeof(prefix) - 1);
    prefix[sizeof(prefix) - 1] = '\0';

    eos_acl_init(&acl);
    eos_acl_add_rule(&acl, "user", longer, "read", EOS_ACL_ALLOW);

    /* Nothing allowed "user" to read the shorter resource. */
    ASSERT(eos_acl_check(&acl, "user", prefix, "read") == EOS_ACL_DENY);
}

int main(void) {
    printf("=== EoS: Security Services Unit Tests ===\n\n");
    run_test_secureboot_init();
    run_test_secureboot_null_paths();
    run_test_secureboot_dump_null();
    run_test_keystore_add_find();
    run_test_keystore_rejects_overlong_id();
    run_test_keystore_not_found();
    run_test_keystore_multiple_keys();
    run_test_keystore_save_load_roundtrip();
    run_test_keystore_save_load_empty();
    run_test_keystore_load_rejects_garbage();
    run_test_keystore_load_rejects_wrong_version();
    run_test_keystore_load_rejects_truncated();
    run_test_keystore_load_rejects_tampered();
    run_test_keystore_load_missing_file();
    run_test_keystore_save_load_null_path();
    run_test_stub_crypto_refuses_by_default();
    run_test_acl_allow_deny();
    run_test_acl_default_deny();
    run_test_acl_wildcard();
    run_test_acl_last_match_wins();
    run_test_acl_rejects_overlong_fields();
    run_test_acl_overlong_allow_does_not_grant_prefix();
    tests_run = 22;
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
