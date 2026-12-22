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

/* The table must describe the hash device `veritysetup format` built: its
 * data block count, the random salt it chose, and a hash tree that starts
 * after the one-block superblock. The table said 0 blocks, salt "-" and
 * hash start 0, so the kernel mapped nothing and every hash mismatched. */
static void test_dmverity_table_matches_format_output(void) {
    static const char out[] =
        "VERITY header information for hash.img\n"
        "UUID:            \t3f0c5a8e-1111-2222-3333-444455556666\n"
        "Hash type:       \t1\n"
        "Data blocks:     \t256\n"
        "Data block size: \t4096\n"
        "Hash block size: \t4096\n"
        "Hash algorithm:  \tsha256\n"
        "Salt:            \t6f1c0a2b3c4d5e6f\n"
        "Root hash:      \tabcdef0123456789\n";
    EosDmVerity dv;
    char table[1024];

    eos_dmverity_init(&dv);
    strcpy(dv.data_device, "/dev/sda1");
    strcpy(dv.hash_device, "/dev/sda2");
    CHECK(eos_dmverity_parse_format_output(&dv, out) == 0);
    CHECK(dv.data_blocks == 256);
    CHECK(strcmp(dv.salt, "6f1c0a2b3c4d5e6f") == 0);
    CHECK(strcmp(dv.root_hash, "abcdef0123456789") == 0);

    CHECK(eos_dmverity_generate_table(&dv, table, sizeof(table)) == 0);
    CHECK(strcmp(table, "0 2048 verity 1 /dev/sda1 /dev/sda2 4096 4096 256 1 "
                        "sha256 abcdef0123456789 6f1c0a2b3c4d5e6f") == 0);

    /* Output without a root hash is a failed format. */
    eos_dmverity_init(&dv);
    CHECK(eos_dmverity_parse_format_output(&dv, "Data blocks: 8\n") == -1);
    CHECK(dv.root_hash[0] == '\0');
}

int main(void) {
    printf("test_linux_security_fit\n");
    test_selinux_policy_that_does_not_fit_is_refused();
    test_selinux_policy_that_fits_is_stored();
    test_ima_paths_that_do_not_fit_are_refused();
    test_dmverity_table_matches_format_output();
    if (failures) {
        printf("test_linux_security_fit: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_linux_security_fit: all checks passed\n");
    return 0;
}
