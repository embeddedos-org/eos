// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * Characterization tests for the three line-oriented text loaders:
 * eos_config_load(), eos_lockfile_load()/save() and eos_toolchain_load().
 *
 * They pin the observable parsing contract the loaders share -- CR/LF
 * stripping, whitespace trimming, comment skipping, and silent truncation
 * of an over-long value to its field's size minus one -- so that the shared
 * string helpers in eos/strutil.h can be swapped in underneath without any
 * caller-visible change. Each test was first run against the loaders as
 * they were before that refactor.
 */

#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#include "eos/config.h"
#include "eos/lockfile.h"
#include "eos/log.h"
#include "eos/toolchain.h"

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

/* Same fixture convention as test_config.c: owner-only (0600) on POSIX so
 * CodeQL cpp/world-writable-file-creation does not fire. Opened in binary
 * mode so "\r\n" in a fixture reaches the loader byte for byte on Windows. */
static FILE *create_fixture(const char *path) {
#ifdef _WIN32
    return fopen(path, "wb");
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    if (fd < 0) return NULL;
    if (fchmod(fd, S_IRUSR | S_IWUSR) != 0) {
        close(fd);
        return NULL;
    }
    FILE *fp = fdopen(fd, "wb");
    if (!fp) close(fd);
    return fp;
#endif
}

static int write_fixture(const char *path, const char *text) {
    FILE *fp = create_fixture(path);
    if (!fp) return -1;
    fputs(text, fp);
    fclose(fp);
    return 0;
}

/* Fill buf with n copies of c and terminate it. */
static void fill(char *buf, char c, size_t n) {
    memset(buf, c, n);
    buf[n] = '\0';
}

/* Writes "<prefix><n copies of c>\n" as one line. */
static int write_long_line(FILE *fp, const char *prefix, char c, size_t n) {
    char value[1024];
    if (n >= sizeof(value)) return -1;
    fill(value, c, n);
    return fprintf(fp, "%s%s\n", prefix, value) < 0 ? -1 : 0;
}

/* ---- eos_toolchain_load ---- */

static void test_toolchain_load_crlf_and_whitespace(void) {
    printf("test_toolchain_load_crlf_and_whitespace:\n");
    const char *path = "test_text_loaders_tc.yaml";
    ASSERT(write_fixture(path,
        "# toolchain descriptor\r\n"
        "\r\n"
        "name:   cross-a64  \r\n"
        "   target: aarch64-linux-gnu\r\n"
        "cc: aarch64-linux-gnu-gcc\r\n"
        "cxx:aarch64-linux-gnu-g++\r\n"
        "ar: aarch64-linux-gnu-ar\t\r\n"
        "ld: aarch64-linux-gnu-ld\r\n"
        "sysroot: /opt/sysroot\r\n"
        "cflags: -O2 -g\r\n"
        "ldflags: -static\r\n"
        "line without a separator\r\n"
        "unknown: ignored\r\n") == 0, "toolchain fixture written");

    static EosToolchain tc;
    ASSERT(eos_toolchain_load(&tc, path) == EOS_OK, "toolchain loads");
    ASSERT(strcmp(tc.name, "cross-a64") == 0, "name trimmed on both sides");
    ASSERT(strcmp(tc.target_triple, "aarch64-linux-gnu") == 0, "indented key read");
    ASSERT(strcmp(tc.cc, "aarch64-linux-gnu-gcc") == 0, "cc stripped of CR");
    ASSERT(strcmp(tc.cxx, "aarch64-linux-gnu-g++") == 0, "value with no space after colon");
    ASSERT(strcmp(tc.ar, "aarch64-linux-gnu-ar") == 0, "trailing tab trimmed");
    ASSERT(strcmp(tc.ld, "aarch64-linux-gnu-ld") == 0, "ld read");
    ASSERT(strcmp(tc.sysroot, "/opt/sysroot") == 0, "sysroot read");
    ASSERT(strcmp(tc.cflags, "-O2 -g") == 0, "inner spaces kept");
    ASSERT(strcmp(tc.ldflags, "-static") == 0, "ldflags read");
    ASSERT(tc.arch == EOS_ARCH_ARM64, "arch derived from target");
    remove(path);
}

static void test_toolchain_load_truncates_long_values(void) {
    printf("test_toolchain_load_truncates_long_values:\n");
    const char *path = "test_text_loaders_tc_long.yaml";
    FILE *fp = create_fixture(path);
    ASSERT(fp != NULL, "long toolchain fixture opened");
    if (!fp) return;
    int ok = write_long_line(fp, "name: ", 'n', EOS_MAX_NAME + 40) == 0 &&
             write_long_line(fp, "cc: ", 'c', EOS_MAX_PATH + 100) == 0;
    fclose(fp);
    ASSERT(ok, "long toolchain fixture written");

    static EosToolchain tc;
    ASSERT(eos_toolchain_load(&tc, path) == EOS_OK, "long toolchain loads");
    ASSERT(strlen(tc.name) == EOS_MAX_NAME - 1, "name truncated to EOS_MAX_NAME - 1");
    ASSERT(strlen(tc.cc) == EOS_MAX_PATH - 1, "cc truncated to EOS_MAX_PATH - 1");
    ASSERT(tc.cc[0] == 'c' && tc.cc[EOS_MAX_PATH - 2] == 'c', "truncation keeps the prefix");
    remove(path);
}

static void test_toolchain_detect_host(void) {
    printf("test_toolchain_detect_host:\n");
    static EosToolchain tc;
    ASSERT(eos_toolchain_detect_host(&tc) == EOS_OK, "host toolchain detected");
    ASSERT(strcmp(tc.name, "host") == 0, "host name");
    ASSERT(tc.arch == EOS_ARCH_HOST, "host arch");
    ASSERT(tc.target_triple[0] && tc.cc[0] && tc.cxx[0] && tc.ar[0] && tc.ld[0],
           "host tools populated");
#ifdef _WIN32
    ASSERT(strcmp(tc.cc, "cl.exe") == 0 && strcmp(tc.ld, "link.exe") == 0, "windows tools");
#endif
}

/* ---- eos_lockfile_save / eos_lockfile_load ---- */

static void test_lockfile_round_trip(void) {
    printf("test_lockfile_round_trip:\n");
    const char *path = "test_text_loaders.lock";
    static EosConfig cfg;
    static EosLockfile out, in;

    eos_config_init(&cfg);
    snprintf(cfg.project.name, sizeof(cfg.project.name), "%s", "demo");
    snprintf(cfg.project.version, sizeof(cfg.project.version), "%s", "3.1.4");
    cfg.package_count = 2;
    snprintf(cfg.packages[0].name, sizeof(cfg.packages[0].name), "%s", "alpha");
    snprintf(cfg.packages[0].version, sizeof(cfg.packages[0].version), "%s", "1.0");
    snprintf(cfg.packages[0].source, sizeof(cfg.packages[0].source), "%s",
             "https://example.com/alpha.tar.gz");
    snprintf(cfg.packages[0].hash, sizeof(cfg.packages[0].hash), "%s", "abc123");
    cfg.packages[0].build_type = EOS_BUILD_CMAKE;
    snprintf(cfg.packages[1].name, sizeof(cfg.packages[1].name), "%s", "beta");
    snprintf(cfg.packages[1].version, sizeof(cfg.packages[1].version), "%s", "2.0");
    cfg.packages[1].build_type = EOS_BUILD_MAKE;

    ASSERT(eos_lockfile_generate(&out, &cfg) == EOS_OK, "lockfile generated");
    ASSERT(strcmp(out.entries[0].hash, "abc123") == 0, "explicit hash carried");
    ASSERT(strlen(out.entries[1].hash) == EOS_HASH_LEN - 1, "computed hash is full length");
    ASSERT(eos_lockfile_save(&out, path) == EOS_OK, "lockfile saved");
    ASSERT(eos_lockfile_load(&in, path) == EOS_OK, "lockfile loaded");

    ASSERT(strcmp(in.project_name, "demo") == 0, "project name round-trips");
    ASSERT(strcmp(in.project_version, "3.1.4") == 0, "project version round-trips");
    ASSERT(in.count == 2, "entry count round-trips");
    ASSERT(strcmp(in.entries[0].name, "alpha") == 0, "entry name");
    ASSERT(strcmp(in.entries[0].version, "1.0") == 0, "entry version");
    ASSERT(strcmp(in.entries[0].resolved_version, "1.0") == 0, "entry resolved");
    ASSERT(strcmp(in.entries[0].source, "https://example.com/alpha.tar.gz") == 0,
           "entry source keeps the colon after the scheme");
    ASSERT(strcmp(in.entries[0].hash, "abc123") == 0, "entry hash");
    ASSERT(in.entries[0].build_type == EOS_BUILD_CMAKE, "entry build type");
    ASSERT(in.entries[1].build_type == EOS_BUILD_MAKE, "second build type");
    ASSERT(strcmp(in.entries[1].hash, out.entries[1].hash) == 0, "computed hash round-trips");
    ASSERT(in.entries[1].source[0] == '\0', "absent source stays empty");
    remove(path);
}

static void test_lockfile_load_crlf_and_truncation(void) {
    printf("test_lockfile_load_crlf_and_truncation:\n");
    const char *path = "test_text_loaders_crlf.lock";
    char long_hash[EOS_HASH_LEN + 32];
    fill(long_hash, 'h', sizeof(long_hash) - 1);

    FILE *fp = create_fixture(path);
    ASSERT(fp != NULL, "crlf lockfile fixture opened");
    if (!fp) return;
    fprintf(fp, "# comment\r\n"
                "project:  crlf-demo \r\n"
                "version: 0.9\r\n"
                "packages:\r\n"
                "  - name: gamma\r\n"
                "    version: 7\r\n"
                "    resolved: 7.0.1\r\n"
                "    build: kbuild\r\n"
                "    hash: %s\r\n", long_hash);
    fclose(fp);

    static EosLockfile lock;
    ASSERT(eos_lockfile_load(&lock, path) == EOS_OK, "crlf lockfile loads");
    ASSERT(strcmp(lock.project_name, "crlf-demo") == 0, "project trimmed and CR stripped");
    ASSERT(strcmp(lock.project_version, "0.9") == 0, "version CR stripped");
    ASSERT(lock.count == 1, "one entry");
    ASSERT(strcmp(lock.entries[0].name, "gamma") == 0, "entry name CR stripped");
    ASSERT(strcmp(lock.entries[0].resolved_version, "7.0.1") == 0, "resolved read");
    ASSERT(lock.entries[0].build_type == EOS_BUILD_KBUILD, "build type read");
    ASSERT(strlen(lock.entries[0].hash) == EOS_HASH_LEN - 1, "hash truncated to EOS_HASH_LEN - 1");
    remove(path);

    ASSERT(eos_lockfile_load(&lock, "test_text_loaders_missing.lock") == EOS_ERR_NOT_FOUND,
           "missing lockfile is NOT_FOUND");
}

/* ---- eos_config_load ---- */

static void test_config_load_crlf_and_scalars(void) {
    printf("test_config_load_crlf_and_scalars:\n");
    const char *path = "test_text_loaders_cfg.yaml";
    ASSERT(write_fixture(path,
        "# project file\r\n"
        "project:\r\n"
        "  name:  crlf-project  \r\n"
        "  version: 1.2\r\n"
        "workspace:\r\n"
        "  backend: make\r\n"
        "  build_dir: out/build\r\n"
        "system:\r\n"
        "  kind: linux\r\n"
        "  image_format: qcow2\r\n"
        "  image_format: not-a-format\r\n"
        "  rootfs:\r\n"
        "    hostname: box\r\n"
        "    init: something-else\r\n"
        "docs:\r\n"
        "  enabled: true\r\n"
        "  api_docs: 0\r\n"
        "  user_docs: no\r\n"
        "  title: Manual\r\n") == 0, "config fixture written");

    static EosConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    ASSERT(eos_config_load(&cfg, path) == EOS_OK, "config loads");
    ASSERT(strcmp(cfg.project.name, "crlf-project") == 0, "name trimmed and CR stripped");
    ASSERT(strcmp(cfg.project.version, "1.2") == 0, "version read");
    ASSERT(strcmp(cfg.workspace.backend, "make") == 0, "backend overrides default");
    ASSERT(strcmp(cfg.workspace.build_dir, "out/build") == 0, "build_dir read");
    ASSERT(strcmp(cfg.workspace.cache_dir, ".eos/cache") == 0, "unset cache_dir keeps default");
    ASSERT(cfg.system.image_format == EOS_IMG_QCOW2, "unknown image_format keeps prior value");
    ASSERT(strcmp(cfg.system.rootfs.hostname, "box") == 0, "hostname read");
    ASSERT(cfg.system.rootfs.init == EOS_INIT_NONE, "unknown init maps to NONE");
    ASSERT(cfg.docs.enabled == 1, "docs.enabled true");
    ASSERT(cfg.docs.api_docs == 0, "\"0\" disables a docs flag");
    ASSERT(cfg.docs.user_docs == 1, "only \"false\" and \"0\" disable a docs flag");
    ASSERT(strcmp(cfg.docs.api_tool, "doxygen") == 0, "unset api_tool keeps default");
    ASSERT(strcmp(cfg.docs.title, "Manual") == 0, "docs title read");
    eos_config_dispose(&cfg);
    remove(path);
}

static void test_config_load_truncates_long_values(void) {
    printf("test_config_load_truncates_long_values:\n");
    const char *path = "test_text_loaders_cfg_long.yaml";
    FILE *fp = create_fixture(path);
    ASSERT(fp != NULL, "long config fixture opened");
    if (!fp) return;
    int ok = fputs("project:\n", fp) >= 0 &&
             write_long_line(fp, "  name: ", 'p', EOS_MAX_NAME + 50) == 0 &&
             fputs("packages:\n  - name: pkg\n", fp) >= 0 &&
             write_long_line(fp, "    hash: ", 'h', EOS_HASH_LEN + 20) == 0 &&
             write_long_line(fp, "    source: ", 's', EOS_MAX_PATH + 50) == 0;
    fclose(fp);
    ASSERT(ok, "long config fixture written");

    static EosConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    ASSERT(eos_config_load(&cfg, path) == EOS_OK, "long config loads");
    ASSERT(strlen(cfg.project.name) == EOS_MAX_NAME - 1, "name truncated to EOS_MAX_NAME - 1");
    ASSERT(cfg.package_count == 1, "package parsed");
    ASSERT(strlen(cfg.packages[0].hash) == EOS_HASH_LEN - 1, "hash truncated to EOS_HASH_LEN - 1");
    /* The parser's value buffer is EOS_MAX_PATH bytes, so a source longer
     * than that is cut there before reaching the EOS_MAX_URL field. */
    ASSERT(strlen(cfg.packages[0].source) == EOS_MAX_PATH - 1,
           "source limited by the EOS_MAX_PATH value buffer");
    eos_config_dispose(&cfg);
    remove(path);
}

int main(void) {
    eos_log_set_level(EOS_LOG_ERROR);

    printf("=== EoS Text Loader Tests ===\n\n");

    test_toolchain_load_crlf_and_whitespace();
    test_toolchain_load_truncates_long_values();
    test_toolchain_detect_host();
    test_lockfile_round_trip();
    test_lockfile_load_crlf_and_truncation();
    test_config_load_crlf_and_scalars();
    test_config_load_truncates_long_values();

    printf("\n=== Results: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
