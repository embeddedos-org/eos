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
#ifdef _WIN32
#include <direct.h>
#define TEST_MKDIR(d) _mkdir(d)
#else
#include <sys/stat.h>
#define TEST_MKDIR(d) mkdir(d, 0755)
#endif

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

/* Count CR bytes in a file read back in binary mode; -1 if it cannot be
 * opened or holds no newline at all. */
static int count_cr(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    int c, cr = 0, lf = 0;
    while ((c = fgetc(fp)) != EOF) {
        if (c == '\r') cr++;
        if (c == '\n') lf++;
    }
    fclose(fp);
    return lf ? cr : -1;
}

/* These files are read by the target's kernel and Linux userland, which take
 * '\r' literally: "#!/bin/busybox sh\r" asks busybox for an applet called
 * "sh\r", and "SELINUX=enforcing\r" is not a mode. Installed from a Windows
 * host they must still end their lines with '\n' alone. */
static void test_rootfs_files_have_lf_line_endings(void) {
    TEST_MKDIR("test_lsec_lf");
    TEST_MKDIR("test_lsec_lf/etc");

    EosSelinux se;
    eos_selinux_init(&se, EOS_SELINUX_ENFORCING);
    CHECK(eos_selinux_install_to_rootfs(&se, "test_lsec_lf") == 0);
    CHECK(count_cr("test_lsec_lf/etc/selinux/config") == 0);

    EosIma ima;
    eos_ima_init(&ima, EOS_IMA_MEASURE);
    ima.measure_files = 1;
    CHECK(eos_ima_install_to_rootfs(&ima, "test_lsec_lf") == 0);
    CHECK(count_cr("test_lsec_lf/etc/ima/policy") == 0);

    EosKaudit ka;
    eos_kaudit_init(&ka, EOS_KAUDIT_ENABLED);
    CHECK(eos_kaudit_generate_rules_file(&ka, "test_lsec_lf/etc/audit.rules") == 0);
    CHECK(count_cr("test_lsec_lf/etc/audit.rules") == 0);

    EosBusybox bb;
    eos_busybox_init(&bb);
    CHECK(eos_busybox_install_to_rootfs(&bb, "test_lsec_lf") == 0);
    CHECK(count_cr("test_lsec_lf/init") == 0);

    remove("test_lsec_lf/etc/selinux/config");
    remove("test_lsec_lf/etc/ima/policy");
    remove("test_lsec_lf/etc/audit.rules");
    remove("test_lsec_lf/init");
}

int main(void) {
    printf("test_linux_security_fit\n");
    test_selinux_policy_that_does_not_fit_is_refused();
    test_selinux_policy_that_fits_is_stored();
    test_ima_paths_that_do_not_fit_are_refused();
    test_rootfs_files_have_lf_line_endings();
    if (failures) {
        printf("test_linux_security_fit: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_linux_security_fit: all checks passed\n");
    return 0;
}
