// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/* Which records eos_log_module() lets through: a module's own level when it
 * has one, the global level otherwise, and what happens to a module name
 * that is too long or a module added after the table is full. */

#include "eos/log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int g_lines;

static void count_uart(const char *buf, int len)
{
    (void)buf;
    assert(len > 0);
    g_lines++;
}

/* 1 if this one call reached the output, 0 if it was filtered. */
static int passes(EosLogLevel level, const char *module)
{
    int before = g_lines;
    eos_log_module(level, module, "probe");
    return g_lines - before;
}

int main(void)
{
    char name[48];

    eos_log_set_color(0);
    eos_log_set_level(EOS_LOG_INFO);
    eos_log_set_uart(count_uart);
    eos_log_set_output(EOS_LOG_OUTPUT_UART);

    /* No module, or a module with no level of its own: the global level. */
    assert(passes(EOS_LOG_INFO, NULL) == 1);
    assert(passes(EOS_LOG_DEBUG, NULL) == 0);
    assert(passes(EOS_LOG_INFO, "other") == 1);
    assert(passes(EOS_LOG_DEBUG, "other") == 0);

    /* A module's own level wins in both directions. */
    eos_log_set_module_level("net", EOS_LOG_DEBUG);
    eos_log_set_module_level("quiet", EOS_LOG_ERROR);
    assert(passes(EOS_LOG_DEBUG, "net") == 1);
    assert(passes(EOS_LOG_TRACE, "net") == 0);
    assert(passes(EOS_LOG_WARN, "quiet") == 0);
    assert(passes(EOS_LOG_ERROR, "quiet") == 1);

    /* Setting it again replaces it rather than adding a second entry. */
    eos_log_set_module_level("net", EOS_LOG_WARN);
    assert(passes(EOS_LOG_INFO, "net") == 0);
    assert(passes(EOS_LOG_WARN, "net") == 1);

    /* The global level does not reach a module that has its own. */
    eos_log_set_level(EOS_LOG_TRACE);
    assert(passes(EOS_LOG_INFO, "net") == 0);
    assert(passes(EOS_LOG_TRACE, "other") == 1);
    eos_log_set_level(EOS_LOG_INFO);

    /* A name is kept to 31 characters, so the full name never matches it
     * and falls back to the global level; the cut name does match. */
    memset(name, 'm', 40);
    name[40] = '\0';
    eos_log_set_module_level(name, EOS_LOG_ERROR);
    assert(passes(EOS_LOG_INFO, name) == 1);
    name[31] = '\0';
    assert(passes(EOS_LOG_INFO, name) == 0);

    /* 3 entries so far (net, quiet, the cut name); fill the table to 16. */
    for (int i = 3; i < 16; i++) {
        snprintf(name, sizeof(name), "mod%d", i);
        eos_log_set_module_level(name, EOS_LOG_ERROR);
        assert(passes(EOS_LOG_WARN, name) == 0);
    }
    /* The 17th is dropped: it keeps using the global level. */
    eos_log_set_module_level("late", EOS_LOG_ERROR);
    assert(passes(EOS_LOG_WARN, "late") == 1);
    /* Existing entries can still be changed when the table is full. */
    eos_log_set_module_level("quiet", EOS_LOG_TRACE);
    assert(passes(EOS_LOG_TRACE, "quiet") == 1);

    printf("test_log_module_level: all passed\n");
    return 0;
}
