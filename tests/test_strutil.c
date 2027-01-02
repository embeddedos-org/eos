// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/* Unit tests for the shared text-loader string helpers in eos/strutil.h. */

#include <stdio.h>
#include <string.h>
#include "eos/strutil.h"

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg)                                         \
    do {                                                          \
        tests_run++;                                              \
        if (!(expr)) {                                            \
            printf("  FAIL: %s (line %d)\n", msg, __LINE__);     \
        } else {                                                  \
            tests_passed++;                                       \
            printf("  PASS: %s\n", msg);                         \
        }                                                         \
    } while (0)

static void test_trim(void) {
    printf("test_trim:\n");
    char a[] = "  \t name: eos \t\n";
    char *t = eos_str_trim(a);
    ASSERT(strcmp(t, "name: eos") == 0, "both ends trimmed, inner space kept");
    ASSERT(t == a + 4, "returns a pointer into the input");

    char b[] = "plain";
    ASSERT(eos_str_trim(b) == b && strcmp(b, "plain") == 0, "nothing to trim");

    char c[] = "";
    ASSERT(eos_str_trim(c) == c && c[0] == '\0', "empty string");

    char d[] = " \t\r\n ";
    t = eos_str_trim(d);
    ASSERT(t[0] == '\0' && t == d + strlen(d), "all whitespace trims to empty");

    char e[] = "x";
    ASSERT(strcmp(eos_str_trim(e), "x") == 0, "single character");

    char f[] = "  x";
    ASSERT(strcmp(eos_str_trim(f), "x") == 0, "leading only");

    char g[] = "x  ";
    ASSERT(strcmp(eos_str_trim(g), "x") == 0 && g[1] == '\0', "trailing only, cut in place");

    char h[] = "\xc3\xa9t\xc3\xa9 ";
    ASSERT(strcmp(eos_str_trim(h), "\xc3\xa9t\xc3\xa9") == 0, "non-ASCII bytes are not whitespace");
}

static void test_strip_eol(void) {
    printf("test_strip_eol:\n");
    char lf[] = "key: v\n";
    eos_str_strip_eol(lf);
    ASSERT(strcmp(lf, "key: v") == 0, "LF");

    char crlf[] = "key: v\r\n";
    eos_str_strip_eol(crlf);
    ASSERT(strcmp(crlf, "key: v") == 0, "CRLF");

    char cr[] = "key: v\r";
    eos_str_strip_eol(cr);
    ASSERT(strcmp(cr, "key: v") == 0, "bare CR");

    char mid[] = "a\rb\nc";
    eos_str_strip_eol(mid);
    ASSERT(strcmp(mid, "a") == 0, "cuts at the first CR or LF");

    char none[] = "no ending";
    eos_str_strip_eol(none);
    ASSERT(strcmp(none, "no ending") == 0, "no line ending");

    char empty[] = "";
    eos_str_strip_eol(empty);
    ASSERT(empty[0] == '\0', "empty string");

    char only[] = "\n";
    eos_str_strip_eol(only);
    ASSERT(only[0] == '\0', "line ending only");
}

static void test_copy(void) {
    printf("test_copy:\n");
    char dst[8];

    memset(dst, 'Z', sizeof(dst));
    eos_str_copy(dst, sizeof(dst), "abc");
    ASSERT(strcmp(dst, "abc") == 0, "short copy");
    ASSERT(dst[3] == '\0' && dst[6] == '\0' && dst[7] == '\0', "rest zero-filled like strncpy");

    memset(dst, 'Z', sizeof(dst));
    eos_str_copy(dst, sizeof(dst), "1234567");
    ASSERT(strcmp(dst, "1234567") == 0, "exact fit (size - 1 chars)");

    memset(dst, 'Z', sizeof(dst));
    eos_str_copy(dst, sizeof(dst), "toolchain");
    ASSERT(strcmp(dst, "toolcha") == 0, "over-long source truncated to size - 1");
    ASSERT(dst[7] == '\0', "truncated copy terminated even on a dirty buffer");

    memset(dst, 'Z', sizeof(dst));
    eos_str_copy(dst, sizeof(dst), "");
    ASSERT(dst[0] == '\0', "empty source");

    memset(dst, 'Z', sizeof(dst));
    eos_str_copy(dst, 1, "abc");
    ASSERT(dst[0] == '\0' && dst[1] == 'Z', "size 1 holds only the terminator");

    memset(dst, 'Z', sizeof(dst));
    eos_str_copy(dst, 0, "abc");
    ASSERT(dst[0] == 'Z', "size 0 writes nothing");

    struct { char name[5]; char guard; } s;
    s.guard = 'G';
    EOS_STR_COPY(s.name, "abcdefgh");
    ASSERT(strcmp(s.name, "abcd") == 0, "EOS_STR_COPY sizes from the array");
    ASSERT(s.guard == 'G', "EOS_STR_COPY does not write past the field");
}

int main(void) {
    printf("=== EoS strutil Tests ===\n\n");

    test_trim();
    test_strip_eol();
    test_copy();

    printf("\n=== Results: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
