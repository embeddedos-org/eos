// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_linux_kaudit.c
 * @brief Linux audit rules must be stored whole or not at all.
 *
 * The rule builders run no shell, so this suite is portable, unlike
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

/* eos_kaudit_add_watch() formatted "-w <path> -p <perms>" into 256 bytes and
 * stored whatever fit. A long path lost the permission filter and the end of
 * the path, so auditd was told to watch a different, shorter path, and the
 * file the caller named went unaudited -- with 0 returned. */
static void test_watch_that_does_not_fit_is_refused(void) {
    EosKaudit ka;
    EosKauditRule r;
    char path[sizeof(r.rule) + 1];

    printf("  test_watch_that_does_not_fit_is_refused\n");
    eos_kaudit_init(&ka, EOS_KAUDIT_ENABLED);
    make_path(path, sizeof(r.rule) - 10);   /* rule needs path + 12 bytes */
    CHECK(eos_kaudit_add_watch(&ka, path, NULL, "k") == -1);
    CHECK(ka.rule_count == 0);

    /* A watch that fits is stored exactly as formatted. */
    CHECK(eos_kaudit_add_watch(&ka, "/etc/shadow", "wa", "shadow") == 0);
    CHECK(ka.rule_count == 1);
    CHECK(strcmp(ka.rules[0].rule, "-w /etc/shadow -p wa") == 0);
    CHECK(strcmp(ka.rules[0].key, "shadow") == 0);
}

/* A syscall rule cut short lost its "-F <filter>" part, widening the rule to
 * every call of that syscall. */
static void test_syscall_rule_that_does_not_fit_is_refused(void) {
    EosKaudit ka;
    EosKauditRule r;
    char filter[sizeof(r.rule)];

    printf("  test_syscall_rule_that_does_not_fit_is_refused\n");
    eos_kaudit_init(&ka, EOS_KAUDIT_ENABLED);
    memset(filter, 'f', sizeof(filter) - 1);
    filter[sizeof(filter) - 1] = '\0';
    CHECK(eos_kaudit_add_syscall(&ka, "openat", filter, NULL) == -1);
    CHECK(ka.rule_count == 0);

    CHECK(eos_kaudit_add_syscall(&ka, "openat", "auid>=1000", NULL) == 0);
    CHECK(strcmp(ka.rules[0].rule,
                 "-a always,exit -F arch=b64 -S openat -F auid>=1000") == 0);
}

static void test_add_rule_refuses_fields_that_do_not_fit(void) {
    EosKaudit ka;
    EosKauditRule r;
    char rule[sizeof(r.rule) + 1];
    char key[sizeof(r.key) + 1];

    printf("  test_add_rule_refuses_fields_that_do_not_fit\n");
    eos_kaudit_init(&ka, EOS_KAUDIT_ENABLED);
    memset(rule, 'r', sizeof(r.rule));
    rule[sizeof(r.rule)] = '\0';
    memset(key, 'k', sizeof(r.key));
    key[sizeof(r.key)] = '\0';

    CHECK(eos_kaudit_add_rule(&ka, rule, NULL) == -1);
    CHECK(eos_kaudit_add_rule(&ka, "-w /etc -p wa", key) == -1);
    CHECK(eos_kaudit_add_rule(&ka, NULL, NULL) == -1);
    CHECK(ka.rule_count == 0);

    /* The longest rule and key that fit are accepted whole. */
    rule[sizeof(r.rule) - 1] = '\0';
    key[sizeof(r.key) - 1] = '\0';
    CHECK(eos_kaudit_add_rule(&ka, rule, key) == 0);
    CHECK(ka.rule_count == 1);
    CHECK(strcmp(ka.rules[0].rule, rule) == 0);
    CHECK(strcmp(ka.rules[0].key, key) == 0);
}

int main(void) {
    printf("test_linux_kaudit\n");
    test_watch_that_does_not_fit_is_refused();
    test_syscall_rule_that_does_not_fit_is_refused();
    test_add_rule_refuses_fields_that_do_not_fit();
    if (failures) {
        printf("test_linux_kaudit: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_linux_kaudit: all checks passed\n");
    return 0;
}
