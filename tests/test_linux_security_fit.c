// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_linux_security_fit.c
 * @brief SELinux and IMA paths must be stored whole or not at all.
 *
 * The setters run no shell, so this suite is portable, unlike
 * test_linux_security_paths.c.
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

/* A path of n characters: "/" followed by n - 1 'p's. */
static void make_path(char *buf, size_t n) {
    buf[0] = '/';
    memset(buf + 1, 'p', n - 1);
    buf[n] = '\0';
}

/* eos_selinux_set_policy() checked the policy file under the directory and
 * name it was given, but stored them cut to fit. Install then copied the
 * policy from the shorter, different directory, and wrote the cut name as
 * SELINUXTYPE. */
static void test_selinux_policy_that_does_not_fit_is_refused(void) {
    EosSelinux se;
    char dir[sizeof(se.policy_dir) + 1];
    char name[sizeof(se.policy_name) + 1];

    printf("  test_selinux_policy_that_does_not_fit_is_refused\n");
    make_path(dir, sizeof(se.policy_dir));
    memset(name, 'n', sizeof(se.policy_name));
    name[sizeof(se.policy_name)] = '\0';

    eos_selinux_init(&se, EOS_SELINUX_ENFORCING);
    CHECK(eos_selinux_set_policy(&se, dir, "targeted") == -1);
    CHECK(se.policy_dir[0] == '\0');
    CHECK(se.policy_name[0] == '\0');
    CHECK(se.policy_loaded == 0);

    eos_selinux_init(&se, EOS_SELINUX_ENFORCING);
    CHECK(eos_selinux_set_policy(&se, "/etc/selinux", name) == -1);
    CHECK(se.policy_dir[0] == '\0');
    CHECK(se.policy_name[0] == '\0');
    CHECK(se.policy_loaded == 0);
}

/* Values that fit are still stored, whether or not the policy file exists. */
static void test_selinux_policy_that_fits_is_stored(void) {
    EosSelinux se;
    char dir[sizeof(se.policy_dir)];

    printf("  test_selinux_policy_that_fits_is_stored\n");
    make_path(dir, sizeof(se.policy_dir) - 1);
    eos_selinux_init(&se, EOS_SELINUX_ENFORCING);
    (void)eos_selinux_set_policy(&se, dir, "targeted");
    CHECK(strcmp(se.policy_dir, dir) == 0);
    CHECK(strcmp(se.policy_name, "targeted") == 0);
}

/* eos_ima_set_policy() and eos_ima_set_key() stored a cut path and returned
 * 0, so install read a different policy file, and signing used a different
 * key, from the one the caller named. */
static void test_ima_paths_that_do_not_fit_are_refused(void) {
    EosIma ima;
    char path[sizeof(ima.key_file) + 1];

    printf("  test_ima_paths_that_do_not_fit_are_refused\n");
    eos_ima_init(&ima, EOS_IMA_ENFORCE);

    make_path(path, sizeof(ima.policy_file));
    CHECK(eos_ima_set_policy(&ima, path) == -1);
    CHECK(ima.policy_file[0] == '\0');

    make_path(path, sizeof(ima.key_file));
    CHECK(eos_ima_set_key(&ima, path) == -1);
    CHECK(ima.key_file[0] == '\0');

    /* The longest paths that fit are accepted whole. */
    make_path(path, sizeof(ima.policy_file) - 1);
    CHECK(eos_ima_set_policy(&ima, path) == 0);
    CHECK(strcmp(ima.policy_file, path) == 0);

    make_path(path, sizeof(ima.key_file) - 1);
    CHECK(eos_ima_set_key(&ima, path) == 0);
    CHECK(strcmp(ima.key_file, path) == 0);
}

/* eos_dmverity_create() reported success when root_hash was not empty, and did
 * not clear it first: creating a second image that could not be formatted
 * returned 0 with the first image's hash. These images do not exist, so the
 * format fails with or without veritysetup. */
static void test_dmverity_create_does_not_reuse_a_root_hash(void) {
    EosDmVerity dv;
    char path[sizeof(dv.data_device) + 1];

    printf("  test_dmverity_create_does_not_reuse_a_root_hash\n");
    eos_dmverity_init(&dv);
    strcpy(dv.root_hash, "0123456789abcdef");
    dv.verified = 1;
    CHECK(eos_dmverity_create(&dv, "no-such-dir/image", "no-such-dir/hash") == -1);
    CHECK(dv.root_hash[0] == '\0');
    CHECK(dv.verified == 0);

    /* Paths that do not fit are refused, not cut. */
    make_path(path, sizeof(dv.data_device));
    eos_dmverity_init(&dv);
    CHECK(eos_dmverity_create(&dv, path, "hash") == -1);
    CHECK(dv.data_device[0] == '\0');
    CHECK(eos_dmverity_create(&dv, "image", path) == -1);
    CHECK(dv.hash_device[0] == '\0');
}

int main(void) {
    printf("test_linux_security_fit\n");
    test_selinux_policy_that_does_not_fit_is_refused();
    test_selinux_policy_that_fits_is_stored();
    test_ima_paths_that_do_not_fit_are_refused();
    test_dmverity_create_does_not_reuse_a_root_hash();
    if (failures) {
        printf("test_linux_security_fit: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_linux_security_fit: all checks passed\n");
    return 0;
}
