// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_systems_untrusted_config.c
 * @brief Configuration values must not become shell in the systems layer.
 *
 * Two defects, both found in review:
 *
 *  - systems/src/docs.c built `doxygen "%s"` and `mkdocs build -f "%s"`
 *    with snprintf() and handed them to system(). A docs.site_config of
 *    x"; touch SENTINEL; echo "  ran the touch. image.c, the backends and
 *    linux_security already went through EosShellCmd; docs.c did not.
 *
 *  - systems/src/rootfs.c wrote `hostname %s` into /etc/init.d/rcS, the
 *    script the target runs as root at every boot. A hostname of
 *    "eos; rm -rf /" would have run there.
 *
 * Each test below drives the public entry point with a hostile value and
 * checks, from the filesystem, that nothing ran and nothing was written.
 * The controls at the end show safe values still work.
 *
 * POSIX only: the injection probes rely on a POSIX shell running `touch`.
 */

#define _XOPEN_SOURCE 700   /* nftw(), mkdtemp() */

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "eos/config.h"
#include "eos/system.h"

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    do { \
        tests_run++; \
        printf("  TEST: %-58s ", #name); \
        fflush(stdout); \
        name(); \
        tests_passed++; \
        printf("PASS\n"); \
    } while (0)

/* Not assert(): it compiles to nothing under NDEBUG, and a Release test
 * build would then pass without checking anything. */
#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("FAIL\n    %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static char workdir[256];
static char sentinel[300];

static int rm_entry(const char *path, const struct stat *sb, int flag,
                    struct FTW *ftw) {
    (void)sb; (void)flag; (void)ftw;
    return remove(path);
}

static void fresh_workdir(void) {
    if (workdir[0]) nftw(workdir, rm_entry, 16, FTW_DEPTH | FTW_PHYS);
    snprintf(workdir, sizeof(workdir), "/tmp/eos_sys_cfg_XXXXXX");
    CHECK(mkdtemp(workdir) != NULL);
    snprintf(sentinel, sizeof(sentinel), "%s/SENTINEL", workdir);
}

static int exists(const char *p) { return access(p, F_OK) == 0; }

static void docs_config(EosDocsConfig *d, EosConfig *c) {
    memset(d, 0, sizeof(*d));
    memset(c, 0, sizeof(*c));
    d->enabled = 1;
    snprintf(d->api_tool, sizeof(d->api_tool), "doxygen");
    snprintf(d->site_tool, sizeof(d->site_tool), "mkdocs");
    snprintf(d->output_dir, sizeof(d->output_dir), "%s/docs", workdir);
    snprintf(c->project.name, sizeof(c->project.name), "EoS");
    snprintf(c->project.version, sizeof(c->project.version), "0.5.0");
    snprintf(c->workspace.build_dir, sizeof(c->workspace.build_dir),
             "%s/build", workdir);
}

/* ---- docs.c ---------------------------------------------------------- */

static void test_docs_site_config_cannot_inject_shell(void) {
    EosDocsConfig d; EosConfig c;
    fresh_workdir();
    docs_config(&d, &c);
    d.user_docs = 1;
    snprintf(d.site_config, sizeof(d.site_config),
             "x\"; touch \"%s\"; echo \"", sentinel);

    CHECK(eos_docs_build(&d, &c, 0) == EOS_ERR_INVALID);
    CHECK(!exists(sentinel));
}

static void test_docs_api_config_cannot_inject_shell(void) {
    EosDocsConfig d; EosConfig c;
    fresh_workdir();
    docs_config(&d, &c);
    d.api_docs = 1;
    snprintf(d.api_config, sizeof(d.api_config), "$(touch %s)", sentinel);

    CHECK(eos_docs_build(&d, &c, 0) == EOS_ERR_INVALID);
    CHECK(!exists(sentinel));
}

static void test_docs_output_dir_with_backtick_is_refused_in_dry_run(void) {
    EosDocsConfig d; EosConfig c;
    fresh_workdir();
    docs_config(&d, &c);
    d.user_docs = 1;
    snprintf(d.output_dir, sizeof(d.output_dir), "%s/`id`", workdir);

    /* Refused before anything would run, so a dry run reports it too. */
    CHECK(eos_docs_build(&d, &c, 1) == EOS_ERR_INVALID);
}

/* A line break in the title would start a new Doxyfile directive, and
 * INPUT_FILTER names a program for doxygen to run. */
static void test_docs_title_cannot_add_doxyfile_directives(void) {
    EosDocsConfig d; EosConfig c;
    fresh_workdir();
    docs_config(&d, &c);
    d.api_docs = 1;
    snprintf(d.title, sizeof(d.title), "x\nINPUT_FILTER = touch");

    CHECK(eos_docs_build(&d, &c, 0) == EOS_ERR_INVALID);
    char doxyfile[512];
    snprintf(doxyfile, sizeof(doxyfile), "%s/build/Doxyfile.auto", workdir);
    CHECK(!exists(doxyfile));
}

static void test_docs_safe_config_dry_run_succeeds(void) {
    EosDocsConfig d; EosConfig c;
    fresh_workdir();
    docs_config(&d, &c);
    d.api_docs = 1;
    d.user_docs = 1;
    snprintf(d.site_config, sizeof(d.site_config), "%s/mkdocs.yml", workdir);
    snprintf(d.title, sizeof(d.title), "Tom's EoS (dev)");

    CHECK(eos_docs_build(&d, &c, 1) == EOS_OK);

    snprintf(d.site_tool, sizeof(d.site_tool), "docusaurus");
    CHECK(eos_docs_build(&d, &c, 1) == EOS_OK);
}

/* ---- rootfs.c -------------------------------------------------------- */

static void test_hostname_validator(void) {
    static const char *good[] = {
        "eos", "eos-dev", "a", "node1.example.com", "EOS-01", "x.y.z",
        "a23456789012345678901234567890123456789012345678901234567890123",
    };
    static const char *bad[] = {
        "", "-eos", "eos-", "eos..dev", ".eos", "eos.", "eos dev",
        "eos;reboot", "$(id)", "`id`", "eos\n", "eos_dev", "eos/dev",
        "a234567890123456789012345678901234567890123456789012345678901234",
    };
    for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++)
        CHECK(eos_rootfs_hostname_is_valid(good[i]) == 1);
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(eos_rootfs_hostname_is_valid(bad[i]) == 0);
    CHECK(eos_rootfs_hostname_is_valid(NULL) == 0);
}

static void rootfs_system(EosSystem *sys, const char *hostname) {
    memset(sys, 0, sizeof(*sys));
    snprintf(sys->rootfs_dir, sizeof(sys->rootfs_dir), "%s/rootfs", workdir);
    snprintf(sys->hostname, sizeof(sys->hostname), "%s", hostname);
    sys->init_system = EOS_INIT_BUSYBOX;
}

static void test_rootfs_refuses_hostname_with_shell(void) {
    EosSystem sys;
    fresh_workdir();
    rootfs_system(&sys, "eos; touch /tmp/eos_should_not_exist");

    CHECK(eos_system_build_rootfs(&sys) == EOS_ERR_INVALID);

    char rcs[600];
    snprintf(rcs, sizeof(rcs), "%s/etc/init.d/rcS", sys.rootfs_dir);
    CHECK(!exists(rcs));
    CHECK(!exists(sys.rootfs_dir));
}

static void test_rootfs_writes_a_valid_hostname(void) {
    EosSystem sys;
    fresh_workdir();
    rootfs_system(&sys, "eos-dev.local");

    CHECK(eos_system_build_rootfs(&sys) == EOS_OK);

    char rcs[600], line[128];
    int found = 0;
    snprintf(rcs, sizeof(rcs), "%s/etc/init.d/rcS", sys.rootfs_dir);
    FILE *f = fopen(rcs, "r");
    CHECK(f != NULL);
    while (fgets(line, sizeof(line), f))
        if (strcmp(line, "hostname eos-dev.local\n") == 0) found = 1;
    fclose(f);
    CHECK(found);
}

int main(void) {
    printf("=== test_systems_untrusted_config ===\n");
    TEST(test_docs_site_config_cannot_inject_shell);
    TEST(test_docs_api_config_cannot_inject_shell);
    TEST(test_docs_output_dir_with_backtick_is_refused_in_dry_run);
    TEST(test_docs_title_cannot_add_doxyfile_directives);
    TEST(test_docs_safe_config_dry_run_succeeds);
    TEST(test_hostname_validator);
    TEST(test_rootfs_refuses_hostname_with_shell);
    TEST(test_rootfs_writes_a_valid_hostname);
    if (workdir[0]) nftw(workdir, rm_entry, 16, FTW_DEPTH | FTW_PHYS);
    printf("%d/%d tests passed\n", tests_passed, tests_run);
    return tests_passed == tests_run ? 0 : 1;
}
