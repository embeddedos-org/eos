// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/* Pins how eos_toolchain_load() reads a toolchain YAML file: which keys fill
 * which field, how lines are trimmed and cut, truncation of long values, and
 * the architecture derived from the target triple. */

#include "eos/toolchain.h"
#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static const char *k_path = "test_toolchain_load.tmp.yaml";

/* Writes text verbatim (binary mode, so "\r\n" stays) and loads it. */
static EosResult load_text(EosToolchain *tc, const char *text) {
    FILE *fp = fopen(k_path, "wb");
    if (!fp) return EOS_ERR_IO;
    fputs(text, fp);
    fclose(fp);
    EosResult res = eos_toolchain_load(tc, k_path);
    remove(k_path);
    return res;
}

static void test_every_key(void) {
    EosToolchain tc;
    CHECK(load_text(&tc,
        "# a comment\n"
        "\n"
        "name: my-tc\n"
        "target: aarch64-linux-gnu\n"
        "cc: aarch64-linux-gnu-gcc\n"
        "cxx: aarch64-linux-gnu-g++\n"
        "ar: aarch64-linux-gnu-ar\n"
        "ld: aarch64-linux-gnu-ld\n"
        "sysroot: /opt/sysroot\n"
        "cflags: -O2 -g\n"
        "ldflags: -static\n") == EOS_OK);
    CHECK(strcmp(tc.name, "my-tc") == 0);
    CHECK(strcmp(tc.target_triple, "aarch64-linux-gnu") == 0);
    CHECK(strcmp(tc.cc, "aarch64-linux-gnu-gcc") == 0);
    CHECK(strcmp(tc.cxx, "aarch64-linux-gnu-g++") == 0);
    CHECK(strcmp(tc.ar, "aarch64-linux-gnu-ar") == 0);
    CHECK(strcmp(tc.ld, "aarch64-linux-gnu-ld") == 0);
    CHECK(strcmp(tc.sysroot, "/opt/sysroot") == 0);
    CHECK(strcmp(tc.cflags, "-O2 -g") == 0);
    CHECK(strcmp(tc.ldflags, "-static") == 0);
    CHECK(tc.arch == EOS_ARCH_ARM64);
}

static void test_line_handling(void) {
    EosToolchain tc;
    CHECK(load_text(&tc,
        "  name  :   spaced name  \r\n"   /* trimmed, CRLF cut */
        "cc: gcc\rtrailing\n"             /* cut at the first '\r' */
        "sysroot: C:/sdk:extra\n"         /* split at the first ':' only */
        "unknown: ignored\n"
        "no colon here\n"
        "  # indented comment: cc: wrong\n"
        "ar:\n"                           /* empty value */
        "ld: first\n"
        "ld: 2nd\n") == EOS_OK);          /* a later key wins */
    CHECK(strcmp(tc.name, "spaced name") == 0);
    CHECK(strcmp(tc.cc, "gcc") == 0);
    CHECK(strcmp(tc.sysroot, "C:/sdk:extra") == 0);
    CHECK(strcmp(tc.ar, "") == 0);
    CHECK(strcmp(tc.ld, "2nd") == 0);
    CHECK(tc.target_triple[0] == '\0');
    CHECK(tc.arch == EOS_ARCH_HOST);
}

static void test_long_values_truncate(void) {
    char text[1024];
    char longval[700];
    memset(longval, 'n', sizeof(longval) - 1);
    longval[sizeof(longval) - 1] = '\0';

    EosToolchain tc;
    snprintf(text, sizeof(text), "name: %.300s\n", longval);
    CHECK(load_text(&tc, text) == EOS_OK);
    CHECK(strlen(tc.name) == EOS_MAX_NAME - 1);

    snprintf(text, sizeof(text), "cflags: %s\n", longval);
    CHECK(load_text(&tc, text) == EOS_OK);
    CHECK(strlen(tc.cflags) == EOS_MAX_PATH - 1);
}

static void test_arch_from_target(void) {
    static const struct { const char *target; EosArch arch; } cases[] = {
        { "aarch64-none-elf",       EOS_ARCH_ARM64 },
        { "arm64-apple-darwin",     EOS_ARCH_ARM64 },
        { "x86_64-linux-gnu",       EOS_ARCH_X86_64 },
        { "x86-64-pc",              EOS_ARCH_X86_64 },
        { "riscv64-linux-gnu",      EOS_ARCH_RISCV64 },
        { "arm-none-eabi",          EOS_ARCH_ARM_CORTEX_M },
        { "arm-linux-gnueabihf",    EOS_ARCH_HOST },
        { "xtensa-esp32-elf",       EOS_ARCH_HOST },
        { "aarch64-x86_64-mix",     EOS_ARCH_ARM64 },   /* first rule wins */
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char text[256];
        EosToolchain tc;
        snprintf(text, sizeof(text), "target: %s\n", cases[i].target);
        CHECK(load_text(&tc, text) == EOS_OK);
        if (tc.arch != cases[i].arch)
            fprintf(stderr, "  target %s: arch %d\n", cases[i].target, (int)tc.arch);
        CHECK(tc.arch == cases[i].arch);
    }
}

static void test_missing_file(void) {
    EosToolchain tc;
    CHECK(eos_toolchain_load(&tc, "no/such/toolchain.yaml") == EOS_ERR_IO);
}

int main(void) {
    test_every_key();
    test_line_handling();
    test_long_values_truncate();
    test_arch_from_target();
    test_missing_file();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("test_toolchain_load: all checks passed\n");
    return 0;
}
