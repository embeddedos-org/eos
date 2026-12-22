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
#include <string.h>
#ifdef _WIN32
#include <direct.h>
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

#define PASS(name) do { printf("[PASS] %s\n", name); tests_passed++; } while (0)

#ifdef _WIN32
/* A one-file ustar archive, byte for byte the same on every run (fixed
 * mtime, uid, gid), so its SHA-256 can be pinned: top/hello.txt = "hello\n". */
#define PLAIN_TAR      "eos_fetch_plain.tar"
#define PLAIN_TAR_DEST "eos_fetch_plain_out"
#define PLAIN_TAR_SHA256 \
    "6f5a4a23c7391c8f880440b83854a1188ed9ffd8930d460289d2c8152faee4ac"

static int write_plain_tar(void)
{
    unsigned char block[512];
    unsigned int sum = 0;
    const char body[] = "hello\n";
    FILE *f = fopen(PLAIN_TAR, "wb");
    if (!f) return -1;

    memset(block, 0, sizeof(block));
    memcpy(block, "top/hello.txt", 13);             /* name     */
    memcpy(block + 100, "0000644", 7);              /* mode     */
    memcpy(block + 108, "0000000", 7);              /* uid      */
    memcpy(block + 116, "0000000", 7);              /* gid      */
    memcpy(block + 124, "00000000006", 11);         /* size = 6 */
    memcpy(block + 136, "00000000000", 11);         /* mtime    */
    memset(block + 148, ' ', 8);                    /* chksum, as spaces */
    block[156] = '0';                               /* regular file */
    memcpy(block + 257, "ustar", 6);                /* magic + NUL */
    memcpy(block + 263, "00", 2);                   /* version  */
    for (size_t i = 0; i < sizeof(block); i++) sum += block[i];
    snprintf((char *)block + 148, 8, "%06o", sum);  /* 6 digits, NUL */
    block[155] = ' ';
    fwrite(block, 1, sizeof(block), f);

    memset(block, 0, sizeof(block));
    memcpy(block, body, sizeof(body) - 1);
    fwrite(block, 1, sizeof(block), f);

    memset(block, 0, sizeof(block));                /* end of archive */
    fwrite(block, 1, sizeof(block), f);
    fwrite(block, 1, sizeof(block), f);
    return fclose(f);
}
#endif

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
    /* A plain, uncompressed .tar is one of the archives this function
     * accepts, downloads and verifies -- and then refused to extract,
     * returning EOS_ERR_INVALID after the download. Offline: curl reads a
     * file:// URL. wget (the POSIX downloader) has no file:// support, so
     * this case runs on Windows only. */
    {
        char cwd[512], url[640], out[64] = {0};
        FILE *f;
        ASSERT(write_plain_tar() == 0);
        ASSERT(_getcwd(cwd, sizeof(cwd)) != NULL);
        for (char *c = cwd; *c; c++) if (*c == '\\') *c = '/';
        snprintf(url, sizeof(url), "file:///%s/" PLAIN_TAR, cwd);
        ASSERT(eos_fetch_source(url, PLAIN_TAR_DEST, PLAIN_TAR_SHA256) == EOS_OK);
        f = fopen(PLAIN_TAR_DEST "/hello.txt", "rb");
        ASSERT(f != NULL);
        ASSERT(fread(out, 1, sizeof(out) - 1, f) == 6);
        fclose(f);
        ASSERT(strcmp(out, "hello\n") == 0);
        remove(PLAIN_TAR_DEST "/hello.txt");
        remove(PLAIN_TAR_DEST "/" PLAIN_TAR);
        _rmdir(PLAIN_TAR_DEST);
        remove(PLAIN_TAR);
        PASS("a plain .tar is extracted after its digest matches");
    }
#define FETCH_TESTS 11
#else
#define FETCH_TESTS 10
#endif

    printf("\n%d/%d tests passed\n", tests_passed, FETCH_TESTS);
    return tests_passed == FETCH_TESTS ? 0 : 1;
}
