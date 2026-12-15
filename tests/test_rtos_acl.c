// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_rtos_acl.c
 * @brief The RTOS access-control list refuses fields it cannot store whole.
 *
 * eos_rtos_acl_add() copied the task and resource names with strncpy() and
 * stored the rule even when a name did not fit -- the defect #298 fixed in
 * services/security's eos_acl_add_rule(). eos_rtos_acl_check() compares
 * whole strings, so an ALLOW on a 64-character task granted access to its
 * 63-character prefix, and a DENY on it never matched. The resource type
 * and log level were also used unchecked to index name tables.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "eos/rtos_security.h"

#define CHECK(cond)                                                         \
    do {                                                                    \
        if (!(cond)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            exit(1);                                                        \
        }                                                                   \
    } while (0)

static EosRtosAcl acl;

static void test_overlong_task_is_refused_not_truncated(void) {
    char task[sizeof(acl.rules[0].task) + 1];
    memset(task, 't', sizeof(task) - 1);
    task[sizeof(task) - 1] = '\0';                  /* one byte too long */

    eos_rtos_acl_init(&acl, 1);
    CHECK(eos_rtos_acl_add(&acl, task, EOS_RTOS_RES_GPIO, "pin5",
                           EOS_MPU_READ, 1) == -1);
    CHECK(acl.count == 0);

    /* The prefix the truncated rule would have named gets nothing. */
    task[sizeof(task) - 2] = '\0';                  /* longest that fits */
    CHECK(eos_rtos_acl_check(&acl, task, EOS_RTOS_RES_GPIO, "pin5",
                             EOS_MPU_READ) == 0);

    /* The longest name that fits is stored whole and matched. */
    CHECK(eos_rtos_acl_add(&acl, task, EOS_RTOS_RES_GPIO, "pin5",
                           EOS_MPU_READ, 1) == 0);
    CHECK(eos_rtos_acl_check(&acl, task, EOS_RTOS_RES_GPIO, "pin5",
                             EOS_MPU_READ) == 1);
    printf("PASS: overlong task name refused\n");
}

static void test_overlong_resource_is_refused_not_truncated(void) {
    char res[sizeof(acl.rules[0].resource_id) + 1];
    memset(res, 'r', sizeof(res) - 1);
    res[sizeof(res) - 1] = '\0';

    /* A DENY that cannot be stored must say so, not report success while
     * matching nothing. */
    eos_rtos_acl_init(&acl, 0);
    CHECK(eos_rtos_acl_add(&acl, "*", EOS_RTOS_RES_MEMORY, res,
                           EOS_MPU_WRITE, 0) == -1);
    CHECK(acl.count == 0);

    res[sizeof(res) - 2] = '\0';
    CHECK(eos_rtos_acl_add(&acl, "*", EOS_RTOS_RES_MEMORY, res,
                           EOS_MPU_WRITE, 0) == 0);
    CHECK(eos_rtos_acl_check(&acl, "any", EOS_RTOS_RES_MEMORY, res,
                             EOS_MPU_WRITE) == 0);
    printf("PASS: overlong resource name refused\n");
}

static void test_bad_arguments_are_refused(void) {
    eos_rtos_acl_init(&acl, 1);
    CHECK(eos_rtos_acl_add(&acl, NULL, EOS_RTOS_RES_GPIO, "x", EOS_MPU_READ, 1) == -1);
    CHECK(eos_rtos_acl_add(&acl, "t", EOS_RTOS_RES_GPIO, NULL, EOS_MPU_READ, 1) == -1);
    CHECK(eos_rtos_acl_add(&acl, "t", (EosRtosResourceType)(EOS_RTOS_RES_MUTEX + 1),
                           "x", EOS_MPU_READ, 1) == -1);
    CHECK(eos_rtos_acl_add(&acl, "t", (EosRtosResourceType)-1,
                           "x", EOS_MPU_READ, 1) == -1);
    CHECK(acl.count == 0);
    printf("PASS: NULL and out-of-range arguments refused\n");
}

static void test_log_refuses_an_unknown_level(void) {
    static EosRtosLog log;
    eos_rtos_log_init(&log, EOS_RTOS_LOG_TRACE);
    CHECK(eos_rtos_log_record(&log, 1, 0, (EosRtosLogLevel)9, 1, "x") == -1);
    CHECK(log.count == 0);
    CHECK(eos_rtos_log_record(&log, 1, 0, EOS_RTOS_LOG_FAULT, 1, "x") == 0);
    CHECK(log.count == 1);
    /* An entry whose level is out of range -- record() now refuses one,
     * but a log restored from memory or built by other code can hold it --
     * is written as "?", not as whatever lies past the name table. */
    log.entries[0].level = 9;
    {
        const char *path = "test_rtos_acl_log.csv";
        char line[256] = {0};
        FILE *f;
        CHECK(eos_rtos_log_export(&log, path) == 0);
        f = fopen(path, "r");
        CHECK(f != NULL);
        CHECK(fgets(line, sizeof(line), f) != NULL);     /* header */
        CHECK(fgets(line, sizeof(line), f) != NULL);
        fclose(f);
        remove(path);
        CHECK(strncmp(line, "1,0,?,", 6) == 0);
    }
    /* An unchecked min_level from init no longer indexes past the table;
     * dump goes through the same lookup. */
    eos_rtos_log_init(&log, (EosRtosLogLevel)9);
    eos_rtos_log_dump(&log, 0);
    printf("PASS: unknown log level refused\n");
}

int main(void) {
    test_overlong_task_is_refused_not_truncated();
    test_overlong_resource_is_refused_not_truncated();
    test_bad_arguments_are_refused();
    test_log_refuses_an_unknown_level();
    printf("All rtos_acl tests passed\n");
    return 0;
}
