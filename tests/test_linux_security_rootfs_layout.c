// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_linux_security_rootfs_layout.c
 * @brief Where the SELinux, IMA and audit installers write in a rootfs.
 *
 * Each installer builds its /etc paths itself. This suite pins the files
 * they create and what goes in them, using only the branches that run no
 * shell, so it is portable, unlike test_linux_security_paths.c.
 */

#include "eos/linux_security.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(d)   _mkdir(d)
#define REMOVE_DIR(d) _rmdir(d)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MAKE_DIR(d)   mkdir(d, 0755)
#define REMOVE_DIR(d) rmdir(d)
#endif

#define ROOT "rootfs_layout_tmp"

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

/* Does the file at path hold exactly `want`? */
static int file_is(const char *path, const char *want) {
    char buf[1024];
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    return strcmp(buf, want) == 0;
}

static void clean(void) {
    remove(ROOT "/etc/selinux/config");
    REMOVE_DIR(ROOT "/etc/selinux");
    remove(ROOT "/etc/ima/policy");
    REMOVE_DIR(ROOT "/etc/ima");
    remove(ROOT "/etc/audit/rules.d/eos.rules");
    REMOVE_DIR(ROOT "/etc/audit/rules.d");
    REMOVE_DIR(ROOT "/etc/audit");
    REMOVE_DIR(ROOT "/etc");
    REMOVE_DIR(ROOT);
}

static void test_selinux_writes_etc_selinux_config(void) {
    EosSelinux se;
    printf("  test_selinux_writes_etc_selinux_config\n");

    eos_selinux_init(&se, EOS_SELINUX_ENFORCING);
    CHECK(eos_selinux_install_to_rootfs(&se, ROOT) == 0);
    CHECK(file_is(ROOT "/etc/selinux/config",
                  "SELINUX=enforcing\nSELINUXTYPE=targeted\n"));

    /* A policy name that is set replaces the "targeted" default. Not loaded,
     * so no policy copy is attempted. */
    eos_selinux_init(&se, EOS_SELINUX_PERMISSIVE);
    strcpy(se.policy_name, "mls");
    CHECK(eos_selinux_install_to_rootfs(&se, ROOT) == 0);
    CHECK(file_is(ROOT "/etc/selinux/config",
                  "SELINUX=permissive\nSELINUXTYPE=mls\n"));
}

static void test_ima_writes_etc_ima_policy(void) {
    EosIma ima;
    printf("  test_ima_writes_etc_ima_policy\n");

    eos_ima_init(&ima, EOS_IMA_ENFORCE);
    ima.appraise_modules = 1;
    CHECK(eos_ima_install_to_rootfs(&ima, ROOT) == 0);
    CHECK(file_is(ROOT "/etc/ima/policy",
                  "measure func=FILE_CHECK mask=MAY_EXEC\n"
                  "appraise func=MODULE_CHECK\n"));
}

static void test_kaudit_writes_etc_audit_rules_d(void) {
    EosKaudit ka;
    printf("  test_kaudit_writes_etc_audit_rules_d\n");

    eos_kaudit_init(&ka, EOS_KAUDIT_ENABLED);
    CHECK(eos_kaudit_add_watch(&ka, "/etc/hosts", "wa", "hosts") == 0);
    CHECK(eos_kaudit_install_to_rootfs(&ka, ROOT) == 0);
    CHECK(file_is(ROOT "/etc/audit/rules.d/eos.rules",
                  "# EoS Linux audit rules\n"
                  "# Generated automatically \xe2\x80\x94 do not edit\n\n"
                  "-D\n-b 8192\n"
                  "-w /etc/hosts -p wa -k hosts\n"
                  "\n-e 1\n"));
}

int main(void) {
    printf("test_linux_security_rootfs_layout\n");
    clean();
    CHECK(MAKE_DIR(ROOT) == 0);
    CHECK(MAKE_DIR(ROOT "/etc") == 0);

    test_selinux_writes_etc_selinux_config();
    test_ima_writes_etc_ima_policy();
    test_kaudit_writes_etc_audit_rules_d();

    clean();
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
