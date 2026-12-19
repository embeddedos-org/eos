// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_pkg_fetch.c
 * @brief Unit tests for eos_fetch_source()
 *
 * eos_fetch_source() is public API in pkg/include/eos/package.h and had no
 * tests. Its checksum comparison ran only `if (expected_hash &&
 * expected_hash[0])`, so calling it without a digest downloaded an archive
 * and extracted it having compared it against nothing -- and returned
 * EOS_OK, which is what a verified fetch also returns.
 *
 * These cases are offline by construction: every one of them must return
 * before the network is touched, which is the property under test.
 */

#include "eos/package.h"
#include "eos/error.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define test_getcwd(b, n) _getcwd((b), (int)(n))
#define test_mkdir(d) _mkdir(d)
#define rmdir_best_effort(d) ((void)_rmdir(d))
#define TEST_SEP "\\"
#else
#include <unistd.h>
#define test_getcwd(b, n) getcwd((b), (n))
#define test_mkdir(d) mkdir((d), 0755)
#define rmdir_best_effort(d) ((void)rmdir(d))
#define TEST_SEP "/"
#endif

static int tests_passed = 0;

#define ASSERT(cond)                                                          \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

/* Created only if an injected shell command runs; relative to the test's
 * working directory (the build tree under ctest). */
#define MARKER "eos_fetch_injected_marker"

static int marker_exists(void)
{
    FILE *f = fopen(MARKER, "r");
    if (!f) return 0;
    fclose(f);
    remove(MARKER);
    return 1;
}

/* ---- fake download tools ------------------------------------------------
 *
 * The cases above all stop before the network. To reach the digest
 * comparison offline, the download and extract commands eos_fetch_source()
 * runs (curl on Windows, wget elsewhere, then tar) are replaced by scripts
 * in a directory put first on PATH: the downloader copies a local fixture to
 * the archive path, tar succeeds without doing anything, and git fails. Each
 * script leaves a "<tool>.ran" marker so a case can tell which one ran. */
#ifdef _WIN32
#define DOWNLOADER "curl"
#else
#define DOWNLOADER "wget"
#endif
#define FAKE_BIN     "eos_fetch_fake_bin"
#define FAKE_DEST    "eos_fetch_fake_dest"
#define FAKE_ARCHIVE "abc.tar.gz"
/* SHA-256("abc"), FIPS 180-2 appendix B.1. */
#define ABC_SHA256 "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"

static char fake_bin[1024];
static char *saved_path;

static int write_text(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fputs(text, f);
    return fclose(f);
}

static int fake_tool(const char *tool, const char *body_fmt, const char *arg)
{
    char path[1200];
    char body[4096];
#ifdef _WIN32
    snprintf(path, sizeof(path), "%s\\%s.cmd", fake_bin, tool);
    snprintf(body, sizeof(body), "@echo off\r\ntype nul > \"%s\\%s.ran\"\r\n",
             fake_bin, tool);
#else
    snprintf(path, sizeof(path), "%s/%s", fake_bin, tool);
    snprintf(body, sizeof(body), "#!/bin/sh\n: > \"%s/%s.ran\"\n", fake_bin, tool);
#endif
    snprintf(body + strlen(body), sizeof(body) - strlen(body), body_fmt, arg);
    if (write_text(path, body) != 0) return -1;
#ifndef _WIN32
    if (chmod(path, 0755) != 0) return -1;
#endif
    return 0;
}

static int set_path(const char *value)
{
#ifdef _WIN32
    return _putenv_s("PATH", value) == 0 ? 0 : -1;
#else
    return setenv("PATH", value, 1);
#endif
}

static int fake_ran(const char *tool)
{
    char path[1200];
    FILE *f;
    snprintf(path, sizeof(path), "%s" TEST_SEP "%s.ran", fake_bin, tool);
    f = fopen(path, "r");
    if (!f) return 0;
    fclose(f);
    remove(path);
    return 1;
}

static void fake_tools_clear_markers(void)
{
    (void)fake_ran("curl");
    (void)fake_ran("wget");
    (void)fake_ran("tar");
    (void)fake_ran("git");
}

static int fake_tools_install(void)
{
    char cwd[512];
    char fixture[1200];
    const char *old_path = getenv("PATH");
    size_t len;

    if (!test_getcwd(cwd, sizeof(cwd))) return -1;
    snprintf(fake_bin, sizeof(fake_bin), "%s" TEST_SEP "%s", cwd, FAKE_BIN);
    (void)test_mkdir(fake_bin);
    snprintf(fixture, sizeof(fixture), "%s" TEST_SEP "fixture.bin", fake_bin);
    if (write_text(fixture, "abc") != 0) return -1;

#ifdef _WIN32
    /* curl -fSL -o "<archive>" "<url>" */
    if (fake_tool("curl", "type \"%s\" > %%3\r\n", fixture) != 0) return -1;
    if (fake_tool("tar", "%sexit /b 0\r\n", "") != 0) return -1;
    if (fake_tool("git", "%sexit /b 1\r\n", "") != 0) return -1;
#else
    /* wget -q -O "<archive>" "<url>" */
    if (fake_tool("wget", "cp \"%s\" \"$3\"\n", fixture) != 0) return -1;
    if (fake_tool("tar", "%sexit 0\n", "") != 0) return -1;
    if (fake_tool("git", "%sexit 1\n", "") != 0) return -1;
#endif
    fake_tools_clear_markers();

    if (old_path) {
        len = strlen(old_path) + 1;
        saved_path = (char *)malloc(len);
        if (!saved_path) return -1;
        memcpy(saved_path, old_path, len);
    }
    {
        size_t n = strlen(fake_bin) + 2 + (old_path ? strlen(old_path) : 0);
        char *path = (char *)malloc(n);
        int rc;
        if (!path) return -1;
#ifdef _WIN32
        snprintf(path, n, "%s;%s", fake_bin, old_path ? old_path : "");
#else
        snprintf(path, n, "%s:%s", fake_bin, old_path ? old_path : "");
#endif
        rc = set_path(path);
        free(path);
        if (rc != 0) return -1;
    }
    return 0;
}

static void fake_tools_remove(void)
{
    char p[1200];
    static const char *tools[] = { "curl", "wget", "tar", "git" };
    if (saved_path) {
        (void)set_path(saved_path);
        free(saved_path);
        saved_path = NULL;
    }
    fake_tools_clear_markers();
    for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); i++) {
#ifdef _WIN32
        snprintf(p, sizeof(p), "%s\\%s.cmd", fake_bin, tools[i]);
#else
        snprintf(p, sizeof(p), "%s/%s", fake_bin, tools[i]);
#endif
        remove(p);
    }
    snprintf(p, sizeof(p), "%s" TEST_SEP "fixture.bin", fake_bin);
    remove(p);
    rmdir_best_effort(fake_bin);
    remove(FAKE_DEST "/" FAKE_ARCHIVE);
    rmdir_best_effort(FAKE_DEST);
}

#define PASS(name) do { printf("[PASS] %s\n", name); tests_passed++; } while (0)

int main(void)
{
    printf("=== EoS Package Fetch Tests ===\n");

    /* A tarball URL with no digest must be refused, not downloaded. */
    ASSERT(eos_fetch_source("https://example.invalid/src.tar.gz", "/tmp/eos_t",
                            NULL) == EOS_ERR_CHECKSUM);
    PASS("a tarball with no expected hash is refused");

    ASSERT(eos_fetch_source("https://example.invalid/src.tar.gz", "/tmp/eos_t",
                            "") == EOS_ERR_CHECKSUM);
    PASS("an empty expected hash is refused, not treated as absent");

    ASSERT(eos_fetch_source("https://example.invalid/src.tar.xz", "/tmp/eos_t",
                            NULL) == EOS_ERR_CHECKSUM);
    ASSERT(eos_fetch_source("https://example.invalid/src.tgz", "/tmp/eos_t",
                            NULL) == EOS_ERR_CHECKSUM);
    ASSERT(eos_fetch_source("https://example.invalid/src.zip", "/tmp/eos_t",
                            NULL) == EOS_ERR_CHECKSUM);
    PASS(".tar.gz, .tar.xz, .tgz and .zip are all refused without a digest");

    /* The defect this PR was reported as leaving open: a git URL took the
     * git branch, which ignored expected_hash entirely and returned EOS_OK.
     * Both shapes are refused before the network now -- no digest, and (in
     * the guard's eyes) a digest that fetch_git will actually compare. */
    ASSERT(eos_fetch_source("https://example.invalid/proj.git", "/tmp/eos_t",
                            NULL) == EOS_ERR_CHECKSUM);
    ASSERT(eos_fetch_source("git://example.invalid/proj", "/tmp/eos_t",
                            "") == EOS_ERR_CHECKSUM);
    ASSERT(eos_fetch_source("git@example.invalid:proj", "/tmp/eos_t",
                            NULL) == EOS_ERR_CHECKSUM);
    PASS("a git source with no pinned commit is refused, not silently cloned");

    /* is_git_url() was strstr(url, ".git"), so any host under *.github.io --
     * including this organisation's own pages -- and any archive whose path
     * contained ".git" took the git branch and skipped the digest check.
     * These are tarballs and must be treated as tarballs. */
    ASSERT(eos_fetch_source("https://embeddedos-org.github.io/x/src.tar.gz",
                            "/tmp/eos_t", NULL) == EOS_ERR_CHECKSUM);
    ASSERT(eos_fetch_source("https://example.invalid/.github/rel.tar.gz",
                            "/tmp/eos_t", NULL) == EOS_ERR_CHECKSUM);
    PASS("a URL merely containing \".git\" is not mistaken for a git repository");

    /* The refusal must not have widened into rejecting everything: an unsafe
     * URL keeps its own error, and a shell metacharacter is still caught. */
    ASSERT(eos_fetch_source("https://example.invalid/a;rm -rf .tar.gz",
                            "/tmp/eos_t", "deadbeef") == EOS_ERR_FETCH);
    PASS("an unsafe URL still fails as unsafe, not as a checksum error");

    /* An empty URL is a package with nothing to fetch, not a failure. */
    ASSERT(eos_fetch_source("", "/tmp/eos_t", NULL) == EOS_OK);
    ASSERT(eos_fetch_source(NULL, "/tmp/eos_t", NULL) == EOS_OK);
    PASS("no URL is still a no-op rather than an error");

    /* The URL is interpolated inside double quotes into a system() command.
     * '"' was not on the deny-list, so a URL could close the quote and run
     * its own command before any digest was compared. The return code alone
     * cannot show this -- the injected command runs and the fetch still
     * fails -- so each case checks that the injected command did not run.
     * The payload is newline-separated so the shell would run it in the
     * foreground, making the marker's absence a deterministic check. */
    remove(MARKER);
    ASSERT(eos_fetch_source("https://example.invalid/x\"\ntouch " MARKER
                            "\n\"y.tar.gz", "/tmp/eos_t", "deadbeef")
           == EOS_ERR_FETCH);
    ASSERT(!marker_exists());
    ASSERT(eos_fetch_source("https://example.invalid/r\"\ntouch " MARKER
                            "\n\".git", "/tmp/eos_t", "deadbeef")
           == EOS_ERR_FETCH);
    ASSERT(!marker_exists());
    ASSERT(eos_fetch_source("https://example.invalid/x\\y.tar.gz",
                            "/tmp/eos_t", "deadbeef") == EOS_ERR_FETCH);
    ASSERT(eos_fetch_source("--upload-pack=touch " MARKER ".git",
                            "/tmp/eos_t", "deadbeef") == EOS_ERR_FETCH);
    ASSERT(!marker_exists());
    PASS("a URL that can break out of the shell quoting is refused");

    /* dest_dir goes into the same commands and was never checked. */
    ASSERT(eos_fetch_source("https://example.invalid/src.tar.gz",
                            "/tmp/eos_t\"\ntouch " MARKER "\n\"",
                            "deadbeef") == EOS_ERR_FETCH);
    ASSERT(!marker_exists());
    ASSERT(eos_fetch_source("https://example.invalid/src.tar.gz",
                            "-rf", "deadbeef") == EOS_ERR_FETCH);
    ASSERT(eos_fetch_source("https://example.invalid/src.tar.gz",
                            NULL, "deadbeef") == EOS_ERR_FETCH);
    PASS("an unsafe or missing destination directory is refused");

    /* A URL that is neither git nor a known archive used to fall through to
     * a download-and-extract path that compared no digest. */
    ASSERT(eos_fetch_source("https://example.invalid/download/v1",
                            "/tmp/eos_t", "deadbeef") == EOS_ERR_INVALID);
    PASS("an unrecognised URL is refused rather than fetched unverified");

    /* The digest comparison was a case-sensitive strcmp() against the
     * lowercase hex this file computes, so a correct digest written in
     * uppercase -- as PowerShell's Get-FileHash and many release pages print
     * it -- was reported as a checksum mismatch and the fetch refused. A hex
     * digest names the same bytes in either case (the git branch already
     * compares its commit case-insensitively); a different digest must still
     * be refused. */
    ASSERT(fake_tools_install() == 0);
    ASSERT(eos_fetch_source("https://example.invalid/" FAKE_ARCHIVE, FAKE_DEST,
                            ABC_SHA256) == EOS_OK);
    ASSERT(fake_ran(DOWNLOADER) && fake_ran("tar"));
    {
        char upper[] = ABC_SHA256;
        for (char *c = upper; *c; c++)
            if (*c >= 'a' && *c <= 'f') *c = (char)(*c - 'a' + 'A');
        ASSERT(eos_fetch_source("https://example.invalid/" FAKE_ARCHIVE,
                                FAKE_DEST, upper) == EOS_OK);
        ASSERT(fake_ran(DOWNLOADER) && fake_ran("tar"));

        upper[0] = 'C';   /* now a different digest */
        ASSERT(eos_fetch_source("https://example.invalid/" FAKE_ARCHIVE,
                                FAKE_DEST, upper) == EOS_ERR_CHECKSUM);
        ASSERT(fake_ran(DOWNLOADER) && !fake_ran("tar"));
    }
    fake_tools_remove();
    PASS("a correct SHA-256 in uppercase hex is accepted, a wrong one is not");

    printf("\n%d/11 tests passed\n", tests_passed);
    return tests_passed == 11 ? 0 : 1;
}
