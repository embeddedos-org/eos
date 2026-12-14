// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_rtos_log_record.c
 * @brief eos_rtos_log_record() with no message must not keep a stale one
 *
 * Once the log wraps, a new entry reuses the slot of the oldest. The message
 * was only written when the caller passed one, so an entry recorded with a
 * NULL message reported the text of whatever entry used the slot before.
 */

#include "eos/rtos_security.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static EosRtosLog g_log;

static void test_a_new_entry_without_a_message_has_none(void)
{
    eos_rtos_log_init(&g_log, EOS_RTOS_LOG_TRACE);
    CHECK(eos_rtos_log_record(&g_log, 1, 1, EOS_RTOS_LOG_INFO, 7, NULL) == 0);
    CHECK(g_log.entries[0].message[0] == '\0');
    PASS("log: an entry recorded without a message has an empty one");
}

static void test_a_reused_slot_does_not_keep_the_old_message(void)
{
    eos_rtos_log_init(&g_log, EOS_RTOS_LOG_TRACE);
    for (int i = 0; i < EOS_RTOS_LOG_MAX_ENTRIES; i++)
        CHECK(eos_rtos_log_record(&g_log, (uint32_t)i, 1, EOS_RTOS_LOG_INFO,
                                  1, "old event") == 0);
    /* The log is full; this entry overwrites the oldest, in slot 0. */
    CHECK(eos_rtos_log_record(&g_log, 999, 2, EOS_RTOS_LOG_WARN, 2, NULL) == 0);
    CHECK(g_log.entries[0].tick == 999);
    CHECK(g_log.entries[0].code == 2);
    CHECK(strcmp(g_log.entries[0].message, "") == 0);
    PASS("log: a reused slot does not keep the previous entry's message");
}

static void test_a_message_is_still_recorded(void)
{
    eos_rtos_log_init(&g_log, EOS_RTOS_LOG_TRACE);
    CHECK(eos_rtos_log_record(&g_log, 1, 1, EOS_RTOS_LOG_INFO, 7, "hello") == 0);
    CHECK(strcmp(g_log.entries[0].message, "hello") == 0);
    PASS("log: a message passed in is recorded");
}

int main(void)
{
    printf("=== EoS RTOS Log Record Tests ===\n");
    test_a_new_entry_without_a_message_has_none();
    test_a_reused_slot_does_not_keep_the_old_message();
    test_a_message_is_still_recorded();
    printf("=== ALL %d RTOS LOG RECORD TESTS PASSED ===\n", passed);
    return 0;
}
