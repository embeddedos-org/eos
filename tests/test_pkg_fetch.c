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
#ifdef _WIN32
#include "eos/crypto.h"
#include <direct.h>
#include <stdlib.h>
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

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

#ifdef _WIN32
    /* The archive's file name was the URL's last path segment with its query
     * string still attached, e.g. "src.tar.gz?raw=true" for a GitHub blob
     * link. '?' cannot appear in a Windows file name, so the download failed
     * or landed under another name and the checksum step could not find it.
     * file:// so the test needs no network; curl ignores the query there. */
    {
        FILE *f;
        char cwd[1024], url[1200], hash[EOS_SHA256_HEX_SIZE];
        _mkdir("eos_fetch_q_src");
        _mkdir("eos_fetch_q_src/top");
        f = fopen("eos_fetch_q_src/top/hello.txt", "wb");
        ASSERT(f != NULL);
        fputs("hello\n", f);
        fclose(f);
        ASSERT(system("tar czf eos_fetch_q.tar.gz -C eos_fetch_q_src top") == 0);
        ASSERT(eos_sha256_file("eos_fetch_q.tar.gz", hash) == 0);
        ASSERT(_getcwd(cwd, sizeof(cwd)) != NULL);
        for (char *c = cwd; *c; c++) if (*c == '\\') *c = '/';
        snprintf(url, sizeof(url), "file:///%s/eos_fetch_q.tar.gz?raw=true", cwd);

        ASSERT(eos_fetch_source(url, "eos_fetch_q_out", hash) == EOS_OK);
        f = fopen("eos_fetch_q_out/hello.txt", "rb");
        ASSERT(f != NULL);
        fclose(f);
        remove("eos_fetch_q_out/hello.txt");
        remove("eos_fetch_q_out/eos_fetch_q.tar.gz");
        _rmdir("eos_fetch_q_out");
        remove("eos_fetch_q.tar.gz");
        remove("eos_fetch_q_src/top/hello.txt");
        _rmdir("eos_fetch_q_src/top");
        _rmdir("eos_fetch_q_src");
        PASS("an archive URL with a query string is saved under its file name");
    }
#define EXPECTED_PASSES 11
#else
#define EXPECTED_PASSES 10
#endif

    printf("\n%d/%d tests passed\n", tests_passed, EXPECTED_PASSES);
    return tests_passed == EXPECTED_PASSES ? 0 : 1;
}
