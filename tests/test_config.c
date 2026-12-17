// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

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

/* Create a test fixture file with owner-only permissions (0600) on POSIX,
 * so CodeQL cpp/world-writable-file-creation does not fire on fopen("w").
 * open() with 0600 only sets the mode at creation, so fchmod() also tightens
 * a fixture left behind by an earlier run. Windows has no equivalent
 * portable CRT mode; its branch uses the build directory's inherited ACL. */
static FILE *create_test_config_file(const char *path)
{
#ifdef _WIN32
    return fopen(path, "w");
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    if (fd < 0) {
        return NULL;
    }
    (void)fchmod(fd, S_IRUSR | S_IWUSR);
    FILE *fp = fdopen(fd, "w");
    if (!fp) {
        close(fd);
    }
    return fp;
#endif
}

static void test_config_init(void) {
    printf("test_config_init:\n");
    static EosConfig cfg;
    eos_config_init(&cfg);

    ASSERT(strcmp(cfg.workspace.backend, "ninja") == 0, "default backend is ninja");
    ASSERT(strcmp(cfg.workspace.build_dir, ".eos/build") == 0, "default build_dir");
    ASSERT(strcmp(cfg.workspace.cache_dir, ".eos/cache") == 0, "default cache_dir");
    ASSERT(cfg.system.image_format == EOS_IMG_RAW, "default image format is raw");
    ASSERT(cfg.system.rootfs.init == EOS_INIT_BUSYBOX, "default init is busybox");
    ASSERT(cfg.package_count == 0, "no packages initially");
    ASSERT(cfg.layer_count == 0, "no layers initially");
}

static void test_config_load(void) {
    printf("test_config_load:\n");
    static EosConfig cfg;

    /* Write a test config file */
    FILE *fp = fopen("test_eos.yaml", "w");
    if (!fp) {
        printf("  SKIP: cannot create test config file\n");
        return;
    }

    fprintf(fp, "project:\n");
    fprintf(fp, "  name: test-project\n");
    fprintf(fp, "  version: 1.2.3\n");
    fprintf(fp, "\n");
    fprintf(fp, "workspace:\n");
    fprintf(fp, "  backend: cmake\n");
    fprintf(fp, "  build_dir: build/output\n");
    fprintf(fp, "\n");
    fprintf(fp, "toolchain:\n");
    fprintf(fp, "  target: aarch64-linux-gnu\n");
    fprintf(fp, "\n");
    fprintf(fp, "layers:\n");
    fprintf(fp, "  - layers/core\n");
    fprintf(fp, "  - layers/bsp/qemu-arm64\n");
    fprintf(fp, "\n");
    fprintf(fp, "packages:\n");
    fprintf(fp, "  - name: zlib\n");
    fprintf(fp, "    version: 1.2.13\n");
    fprintf(fp, "    build:\n");
    fprintf(fp, "      type: cmake\n");
    fprintf(fp, "\n");
    fprintf(fp, "system:\n");
    fprintf(fp, "  kernel:\n");
    fprintf(fp, "    provider: kbuild\n");
    fprintf(fp, "  rootfs:\n");
    fprintf(fp, "    provider: eos\n");
    fclose(fp);

    EosResult res = eos_config_load(&cfg, "test_eos.yaml");

    ASSERT(res == EOS_OK, "config loads successfully");
    ASSERT(strcmp(cfg.project.name, "test-project") == 0, "project name parsed");
    ASSERT(strcmp(cfg.project.version, "1.2.3") == 0, "project version parsed");
    ASSERT(strcmp(cfg.workspace.backend, "cmake") == 0, "workspace backend parsed");
    ASSERT(strcmp(cfg.toolchain.target, "aarch64-linux-gnu") == 0, "toolchain target parsed");
    ASSERT(cfg.layer_count == 2, "two layers parsed");
    ASSERT(strcmp(cfg.layers[0], "layers/core") == 0, "first layer path");
    ASSERT(cfg.package_count == 1, "one package parsed");
    ASSERT(strcmp(cfg.packages[0].name, "zlib") == 0, "package name parsed");
    ASSERT(strcmp(cfg.packages[0].version, "1.2.13") == 0, "package version parsed");
    ASSERT(cfg.packages[0].build_type == EOS_BUILD_CMAKE, "package build type parsed");
    ASSERT(strcmp(cfg.system.kernel.provider, "kbuild") == 0, "kernel provider parsed");
    ASSERT(strcmp(cfg.system.rootfs.provider, "eos") == 0, "rootfs provider parsed");

    remove("test_eos.yaml");
}

static void test_config_missing_file(void) {
    printf("test_config_missing_file:\n");
    static EosConfig cfg;
    EosResult res = eos_config_load(&cfg, "nonexistent.yaml");
    ASSERT(res == EOS_ERR_IO, "returns IO error for missing file");
}

/*
 * Regression test for the out-of-bounds write in eos_config_load(): a
 * config listing more than EOS_MAX_PACKAGES packages used to leave pkg_idx
 * pointing past the end of cfg->packages[] while `section` stayed in
 * SEC_PKG_ENTRY/SEC_PKG_BUILD/SEC_PKG_OPTIONS, so the *next* package's
 * fields (version/build/options) were written through cfg->packages[pkg_idx]
 * with pkg_idx == EOS_MAX_PACKAGES -- one element past the array, which in
 * EosConfig is immediately followed by `int package_count`. A pre-fix build
 * would clobber package_count (and beyond) here; this test pins the correct,
 * safe behavior: extra packages are rejected and package_count stays capped.
 */
static void test_config_load_package_overflow(void) {
    printf("test_config_load_package_overflow:\n");
    static EosConfig cfg;

    const int total_packages = EOS_MAX_PACKAGES + 3;

    FILE *fp = fopen("test_eos_overflow.yaml", "w");
    if (!fp) {
        printf("  SKIP: cannot create test config file\n");
        return;
    }

    fprintf(fp, "project:\n");
    fprintf(fp, "  name: overflow-project\n");
    fprintf(fp, "  version: 1.0.0\n");
    fprintf(fp, "\n");
    fprintf(fp, "packages:\n");
    for (int i = 0; i < total_packages; i++) {
        fprintf(fp, "  - name: pkg%d\n", i);
        fprintf(fp, "    version: 1.0.%d\n", i);
        fprintf(fp, "    build:\n");
        fprintf(fp, "      type: cmake\n");
        fprintf(fp, "    options:\n");
        fprintf(fp, "      opt%d: val%d\n", i, i);
    }
    fclose(fp);

    EosResult res = eos_config_load(&cfg, "test_eos_overflow.yaml");

    ASSERT(res == EOS_OK, "config with too many packages still loads");
    ASSERT(cfg.package_count == EOS_MAX_PACKAGES,
           "package_count is capped at EOS_MAX_PACKAGES, not corrupted");

    /* The first package must be entirely unaffected. */
    ASSERT(strcmp(cfg.packages[0].name, "pkg0") == 0, "first package name intact");
    ASSERT(strcmp(cfg.packages[0].version, "1.0.0") == 0, "first package version intact");

    /* The last IN-BOUNDS package (index EOS_MAX_PACKAGES-1) must hold its
     * own data, not data bled in from the rejected packages that follow. */
    int last = EOS_MAX_PACKAGES - 1;
    char expected_name[EOS_MAX_NAME];
    char expected_version[EOS_MAX_NAME];
    snprintf(expected_name, sizeof(expected_name), "pkg%d", last);
    snprintf(expected_version, sizeof(expected_version), "1.0.%d", last);
    ASSERT(strcmp(cfg.packages[last].name, expected_name) == 0,
           "last in-bounds package name is its own, not overwritten");
    ASSERT(strcmp(cfg.packages[last].version, expected_version) == 0,
           "last in-bounds package version is its own, not overwritten");
    ASSERT(cfg.packages[last].option_count == 1,
           "last in-bounds package option_count is its own, not overwritten");

    remove("test_eos_overflow.yaml");
}
static void test_lockfile_freshness(void) {
    printf("test_lockfile_freshness:\n");
    static EosConfig cfg;
    static EosLockfile lock;

    eos_config_init(&cfg);
    snprintf(cfg.project.name, sizeof(cfg.project.name), "%s", "demo");
    snprintf(cfg.project.version, sizeof(cfg.project.version), "%s", "1.0.0");
    cfg.package_count = 2;

    snprintf(cfg.packages[0].name, sizeof(cfg.packages[0].name), "%s", "alpha");
    snprintf(cfg.packages[0].version, sizeof(cfg.packages[0].version), "%s", "1.2.3");
    snprintf(cfg.packages[0].source, sizeof(cfg.packages[0].source), "%s", "https://example.com/alpha.tar.gz");
    snprintf(cfg.packages[0].hash, sizeof(cfg.packages[0].hash), "%s", "explicit-checksum");
    cfg.packages[0].build_type = EOS_BUILD_CMAKE;

    snprintf(cfg.packages[1].name, sizeof(cfg.packages[1].name), "%s", "beta");
    snprintf(cfg.packages[1].version, sizeof(cfg.packages[1].version), "%s", "4.5.6");
    snprintf(cfg.packages[1].source, sizeof(cfg.packages[1].source), "%s", "https://example.com/beta.tar.gz");
    cfg.packages[1].build_type = EOS_BUILD_MAKE;

    ASSERT(eos_lockfile_generate(&lock, &cfg) == EOS_OK, "lockfile generates");
    ASSERT(eos_lockfile_is_current(&lock, &cfg), "generated lockfile is current");

    EosLockEntry tmp = lock.entries[0];
    lock.entries[0] = lock.entries[1];
    lock.entries[1] = tmp;
    ASSERT(eos_lockfile_is_current(&lock, &cfg), "package order does not affect freshness");
    tmp = lock.entries[0];
    lock.entries[0] = lock.entries[1];
    lock.entries[1] = tmp;

    snprintf(cfg.project.version, sizeof(cfg.project.version), "%s", "2.0.0");
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "project version change is stale");
    snprintf(cfg.project.version, sizeof(cfg.project.version), "%s", "1.0.0");

    snprintf(cfg.packages[0].name, sizeof(cfg.packages[0].name), "%s", "renamed-alpha");
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "package name change is stale");
    snprintf(cfg.packages[0].name, sizeof(cfg.packages[0].name), "%s", "alpha");

    snprintf(cfg.packages[0].version, sizeof(cfg.packages[0].version), "%s", "1.2.4");
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "requested version change is stale");
    snprintf(cfg.packages[0].version, sizeof(cfg.packages[0].version), "%s", "1.2.3");

    snprintf(cfg.packages[0].source, sizeof(cfg.packages[0].source), "%s", "https://example.com/alpha-v2.tar.gz");
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "package source change is stale");
    snprintf(cfg.packages[0].source, sizeof(cfg.packages[0].source), "%s", "https://example.com/alpha.tar.gz");

    snprintf(cfg.packages[0].hash, sizeof(cfg.packages[0].hash), "%s", "new-checksum");
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "explicit checksum change is stale");
    snprintf(cfg.packages[0].hash, sizeof(cfg.packages[0].hash), "%s", "explicit-checksum");

    cfg.packages[0].build_type = EOS_BUILD_MAKE;
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "build type change is stale");
    cfg.packages[0].build_type = EOS_BUILD_CMAKE;

    snprintf(lock.entries[0].resolved_version, sizeof(lock.entries[0].resolved_version), "%s", "1.2.4");
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "resolved version change is stale");
    snprintf(lock.entries[0].resolved_version, sizeof(lock.entries[0].resolved_version), "%s", "1.2.3");

    lock.entries[1].hash[0] ^= 1;
    ASSERT(!eos_lockfile_is_current(&lock, &cfg), "generated checksum change is stale");
}

static void test_package_after_dependencies(void) {
    printf("test_package_after_dependencies:\n");

    static EosConfig cfg;

    FILE *fp = fopen("test_package_dependencies.yaml", "w");
    if (!fp) {
        printf("  SKIP: cannot create dependency test file\n");
        return;
    }

    fprintf(fp, "packages:\n");
    fprintf(fp, "  - name: application\n");
    fprintf(fp, "    version: 1.0.0\n");
    fprintf(fp, "    deps:\n");
    fprintf(fp, "      - logging-library\n");
    fprintf(fp, "  - name: network-library\n");
    fprintf(fp, "    version: 2.0.0\n");

    fclose(fp);

    EosResult res = eos_config_load(
        &cfg,
        "test_package_dependencies.yaml"
    );

    ASSERT(res == EOS_OK,
           "configuration with package dependencies loads");

    ASSERT(cfg.package_count == 2,
           "two separate packages are parsed");

    ASSERT(strcmp(cfg.packages[0].name, "application") == 0,
           "first package name is correct");

    ASSERT(cfg.packages[0].dep_count == 1,
           "first package has exactly one dependency");

    ASSERT(strcmp(cfg.packages[0].deps[0], "logging-library") == 0,
           "dependency value is correct");

    ASSERT(strcmp(cfg.packages[1].name, "network-library") == 0,
           "package following dependency list is parsed");

    ASSERT(strcmp(cfg.packages[1].version, "2.0.0") == 0,
           "second package version is parsed");

    remove("test_package_dependencies.yaml");
}

static void test_dependencies_after_build(void) {
    printf("test_dependencies_after_build:\n");

    static EosConfig cfg;

    FILE *fp = fopen("test_dependencies_after_build.yaml", "w");
    if (!fp) {
        printf("  SKIP: cannot create build dependency test file\n");
        return;
    }

    fprintf(fp, "packages:\n");
    fprintf(fp, "  - name: busybox\n");
    fprintf(fp, "    version: 1.36.1\n");
    fprintf(fp, "    build:\n");
    fprintf(fp, "      type: kbuild\n");
    fprintf(fp, "    deps:\n");
    fprintf(fp, "      - zlib\n");
    fclose(fp);

    EosResult res = eos_config_load(
        &cfg,
        "test_dependencies_after_build.yaml"
    );

    ASSERT(res == EOS_OK,
           "configuration with dependencies after build loads");

    ASSERT(cfg.package_count == 1,
           "one package is parsed");

    ASSERT(strcmp(cfg.packages[0].name, "busybox") == 0,
           "package name is correct");

    ASSERT(cfg.packages[0].build_type == EOS_BUILD_KBUILD,
           "build type before dependencies is parsed");

    ASSERT(cfg.packages[0].dep_count == 1,
           "package has one dependency");

    ASSERT(strcmp(cfg.packages[0].deps[0], "zlib") == 0,
           "dependency after build is parsed");

    remove("test_dependencies_after_build.yaml");
}

/* Package keys may come in any order. A key at the package's own indent
 * after a build:, deps: or options: block belongs to the package. */
static void test_package_keys_after_sub_blocks(void) {
    printf("test_package_keys_after_sub_blocks:\n");
    static EosConfig cfg;
    eos_config_init(&cfg);

    FILE *fp = create_test_config_file("test_pkg_key_order.yaml");
    if (!fp) {
        printf("  SKIP: cannot create package key order test file\n");
        return;
    }
    fprintf(fp, "packages:\n");
    /* source/hash after build */
    fprintf(fp, "  - name: zlib\n");
    fprintf(fp, "    version: 1.2.13\n");
    fprintf(fp, "    build:\n");
    fprintf(fp, "      type: cmake\n");
    fprintf(fp, "    source: https://example.invalid/zlib.tar.gz\n");
    fprintf(fp, "    hash: abcd\n");
    /* version and build after deps */
    fprintf(fp, "  - name: app\n");
    fprintf(fp, "    deps:\n");
    fprintf(fp, "      - zlib\n");
    fprintf(fp, "    version: 1.2.3\n");
    fprintf(fp, "    build:\n");
    fprintf(fp, "      type: make\n");
    /* deps after options */
    fprintf(fp, "  - name: tool\n");
    fprintf(fp, "    options:\n");
    fprintf(fp, "      FOO: 1\n");
    fprintf(fp, "    deps:\n");
    fprintf(fp, "      - app\n");
    fclose(fp);

    EosResult res = eos_config_load(&cfg, "test_pkg_key_order.yaml");
    ASSERT(res == EOS_OK, "package key order config loads");
    ASSERT(cfg.package_count == 3, "three packages are parsed");

    ASSERT(strcmp(cfg.packages[0].source, "https://example.invalid/zlib.tar.gz") == 0,
           "source after build is parsed");
    ASSERT(strcmp(cfg.packages[0].hash, "abcd") == 0,
           "hash after build is parsed");

    ASSERT(strcmp(cfg.packages[1].version, "1.2.3") == 0,
           "version after deps is parsed");
    ASSERT(cfg.packages[1].build_type == EOS_BUILD_MAKE,
           "build after deps is parsed");
    ASSERT(cfg.packages[1].dep_count == 1, "deps before version kept");

    ASSERT(cfg.packages[2].option_count == 1,
           "deps after options is not taken as an option");
    ASSERT(eos_package_option_get(&cfg.packages[2], "FOO") != NULL,
           "option before deps is parsed");
    ASSERT(cfg.packages[2].dep_count == 1 &&
           strcmp(cfg.packages[2].deps[0], "app") == 0,
           "deps after options is parsed");

    eos_config_dispose(&cfg);
    remove("test_pkg_key_order.yaml");

    /* Compact layout: "- name:" at column 0, so package keys sit at indent
     * 1 and build/options children at 2. A fixed "package keys are at 2"
     * rule would read type:/FOO: as package keys and lose them. */
    eos_config_init(&cfg);
    fp = create_test_config_file("test_pkg_key_order_compact.yaml");
    if (!fp) {
        printf("  SKIP: cannot create compact layout test file\n");
        return;
    }
    fprintf(fp, "packages:\n");
    fprintf(fp, "- name: tool\n");
    fprintf(fp, "  build:\n");
    fprintf(fp, "    type: make\n");
    fprintf(fp, "  options:\n");
    fprintf(fp, "    FOO: 1\n");
    fprintf(fp, "  deps:\n");
    fprintf(fp, "    - lib\n");
    fprintf(fp, "  hash: beef\n");
    fclose(fp);

    res = eos_config_load(&cfg, "test_pkg_key_order_compact.yaml");
    ASSERT(res == EOS_OK, "compact layout config loads");
    ASSERT(cfg.package_count == 1, "compact: one package is parsed");
    ASSERT(cfg.packages[0].build_type == EOS_BUILD_MAKE,
           "compact: build type is parsed");
    ASSERT(cfg.packages[0].option_count == 1 &&
           eos_package_option_get(&cfg.packages[0], "FOO") != NULL,
           "compact: option is parsed, deps is not an option");
    ASSERT(cfg.packages[0].dep_count == 1, "compact: deps after options parsed");
    ASSERT(strcmp(cfg.packages[0].hash, "beef") == 0,
           "compact: hash after deps parsed");

    eos_config_dispose(&cfg);
    remove("test_pkg_key_order_compact.yaml");
}

/* #148 Step 0a: the options accessors over a loaded config — a
 * two-option package, a zero-option package, and NULL safety. */
static void test_package_option_accessors(void) {
    printf("test_package_option_accessors:\n");
    static EosConfig cfg;

    FILE *fp = fopen("test_eos_options.yaml", "w");
    if (!fp) {
        printf("  SKIP: cannot create test config file\n");
        return;
    }

    fprintf(fp, "project:\n");
    fprintf(fp, "  name: options-project\n");
    fprintf(fp, "  version: 1.0.0\n");
    fprintf(fp, "\n");
    fprintf(fp, "packages:\n");
    fprintf(fp, "  - name: withopts\n");
    fprintf(fp, "    version: 1.0.0\n");
    fprintf(fp, "    build:\n");
    fprintf(fp, "      type: cmake\n");
    fprintf(fp, "    options:\n");
    fprintf(fp, "      alpha: one\n");
    fprintf(fp, "      beta: two\n");
    fprintf(fp, "  - name: noopts\n");
    fprintf(fp, "    version: 2.0.0\n");
    fclose(fp);

    EosResult res = eos_config_load(&cfg, "test_eos_options.yaml");
    ASSERT(res == EOS_OK, "options config loads successfully");
    ASSERT(cfg.package_count == 2, "two packages loaded");

    const EosPackageConfig *withopts = &cfg.packages[0];
    const EosPackageConfig *noopts = &cfg.packages[1];

    ASSERT(eos_package_option_count(withopts) == 2, "count is 2 for two-option package");
    const EosKeyValue *first = eos_package_option_at(withopts, 0);
    ASSERT(first && strcmp(first->key, "alpha") == 0 && strcmp(first->value, "one") == 0,
           "at(0) returns the first loaded pair");
    const EosKeyValue *second = eos_package_option_at(withopts, 1);
    ASSERT(second && strcmp(second->key, "beta") == 0 && strcmp(second->value, "two") == 0,
           "at(1) returns the second loaded pair");
    ASSERT(eos_package_option_at(withopts, 2) == NULL, "at(count) is NULL");
    ASSERT(eos_package_option_at(withopts, -1) == NULL, "at(-1) is NULL");

    const char *beta = eos_package_option_get(withopts, "beta");
    ASSERT(beta && strcmp(beta, "two") == 0, "get returns the value on a hit");
    ASSERT(eos_package_option_get(withopts, "missing") == NULL, "get is NULL on a miss");
    ASSERT(eos_package_option_get(withopts, NULL) == NULL, "get is NULL for a NULL key");

    ASSERT(eos_package_option_count(noopts) == 0, "count is 0 for option-less package");
    ASSERT(eos_package_option_at(noopts, 0) == NULL, "at(0) is NULL with no options");
    ASSERT(eos_package_option_get(noopts, "alpha") == NULL, "get is NULL with no options");

    ASSERT(eos_package_option_count(NULL) == 0, "count is 0 for NULL package");
    ASSERT(eos_package_option_at(NULL, 0) == NULL, "at is NULL for NULL package");
    ASSERT(eos_package_option_get(NULL, "alpha") == NULL, "get is NULL for NULL package");

    remove("test_eos_options.yaml");
}


/* #148 Step 0c: options beyond EOS_MAX_OPTIONS are dropped at the cap
 * (and counted for the load-time diagnostic) — the stored set is exactly
 * the first EOS_MAX_OPTIONS options, in order, with nothing past the
 * cap written or counted. */
static void test_config_load_option_overflow(void) {
    printf("test_config_load_option_overflow:\n");
    static EosConfig cfg;

    const int total_options = EOS_MAX_OPTIONS + 3;

    FILE *fp = fopen("test_eos_opt_overflow.yaml", "w");
    if (!fp) {
        printf("  SKIP: cannot create test config file\n");
        return;
    }

    fprintf(fp, "project:\n");
    fprintf(fp, "  name: opt-overflow-project\n");
    fprintf(fp, "  version: 1.0.0\n");
    fprintf(fp, "\n");
    fprintf(fp, "packages:\n");
    fprintf(fp, "  - name: manyopts\n");
    fprintf(fp, "    version: 1.0.0\n");
    fprintf(fp, "    build:\n");
    fprintf(fp, "      type: cmake\n");
    fprintf(fp, "    options:\n");
    for (int i = 0; i < total_options; i++) {
        fprintf(fp, "      opt%d: val%d\n", i, i);
    }
    fclose(fp);

    EosResult res = eos_config_load(&cfg, "test_eos_opt_overflow.yaml");
    ASSERT(res == EOS_OK, "option-overflow config still loads");
    ASSERT(cfg.package_count == 1, "one package loaded");
    ASSERT(cfg.packages[0].option_count == EOS_MAX_OPTIONS,
           "option_count is capped at EOS_MAX_OPTIONS");
    ASSERT(eos_package_option_count(&cfg.packages[0]) == EOS_MAX_OPTIONS,
           "accessor count agrees with the cap");
    const EosKeyValue *first = eos_package_option_at(&cfg.packages[0], 0);
    ASSERT(first && strcmp(first->key, "opt0") == 0, "first stored option is opt0");
    const EosKeyValue *last = eos_package_option_at(&cfg.packages[0], EOS_MAX_OPTIONS - 1);
    char expected_key[EOS_MAX_NAME];
    snprintf(expected_key, sizeof(expected_key), "opt%d", EOS_MAX_OPTIONS - 1);
    ASSERT(last && strcmp(last->key, expected_key) == 0,
           "last stored option is the cap-th option, in order");
    ASSERT(eos_package_option_at(&cfg.packages[0], EOS_MAX_OPTIONS) == NULL,
           "at(cap) is NULL — nothing stored past the cap");

    remove("test_eos_opt_overflow.yaml");
}

/* YAML lets any scalar be quoted, and the quotes are syntax, not part of
 * the value. The parser kept them: provider: "zephyr" did not name Zephyr
 * (the unknown-name fallback picked FreeRTOS), image_format: "qcow2" left
 * the image raw, and a quoted version or option value carried literal
 * quote characters into paths and command lines. */
static void test_config_quoted_scalars(void) {
    printf("test_config_quoted_scalars:\n");
    static EosConfig cfg;

    FILE *fp = create_test_config_file("test_eos_quoted.yaml");
    if (!fp) {
        printf("  SKIP: cannot create test config file\n");
        return;
    }
    fprintf(fp, "project:\n");
    fprintf(fp, "  name: \"quoted-project\"\n");
    fprintf(fp, "  version: '1.2.3'\n");
    fprintf(fp, "layers:\n");
    fprintf(fp, "  - \"layers/core\"\n");
    fprintf(fp, "packages:\n");
    fprintf(fp, "  - name: \"zlib\"\n");
    fprintf(fp, "    version: \"1.3\"\n");
    fprintf(fp, "    build:\n");
    fprintf(fp, "      type: \"make\"\n");
    fprintf(fp, "    deps:\n");
    fprintf(fp, "      - 'libc'\n");
    fprintf(fp, "    options:\n");
    fprintf(fp, "      BUILD_TESTS: \"OFF\"\n");
    fprintf(fp, "system:\n");
    fprintf(fp, "  kind: \"hybrid\"\n");
    fprintf(fp, "  image_format: \"qcow2\"\n");
    fprintf(fp, "  rtos:\n");
    fprintf(fp, "    - provider: \"zephyr\"\n");
    fprintf(fp, "      board: 'nrf52840dk'\n");
    fprintf(fp, "  rootfs:\n");
    fprintf(fp, "    hostname: \"gw\"\n");
    fclose(fp);

    EosResult res = eos_config_load(&cfg, "test_eos_quoted.yaml");
    ASSERT(res == EOS_OK, "config with quoted scalars loads");
    ASSERT(strcmp(cfg.project.name, "quoted-project") == 0,
           "double quotes are not part of the project name");
    ASSERT(strcmp(cfg.project.version, "1.2.3") == 0,
           "single quotes are not part of the version");
    ASSERT(cfg.layer_count == 1 && strcmp(cfg.layers[0], "layers/core") == 0,
           "a quoted list item is unquoted");
    ASSERT(cfg.package_count == 1 && strcmp(cfg.packages[0].name, "zlib") == 0,
           "a quoted package name is unquoted");
    ASSERT(strcmp(cfg.packages[0].version, "1.3") == 0,
           "a quoted package version is unquoted");
    ASSERT(cfg.packages[0].build_type == EOS_BUILD_MAKE,
           "a quoted build type is recognised");
    ASSERT(cfg.packages[0].dep_count == 1 &&
           strcmp(cfg.packages[0].deps[0], "libc") == 0,
           "a quoted dependency is unquoted");
    const char *opt = eos_package_option_get(&cfg.packages[0], "BUILD_TESTS");
    ASSERT(opt && strcmp(opt, "OFF") == 0, "a quoted option value is unquoted");
    ASSERT(cfg.system.kind == EOS_SYSTEM_HYBRID, "a quoted system kind is recognised");
    ASSERT(cfg.system.image_format == EOS_IMG_QCOW2,
           "a quoted image format is recognised");
    ASSERT(cfg.system.rtos_count == 1 &&
           cfg.system.rtos[0].provider == EOS_RTOS_ZEPHYR,
           "a quoted RTOS provider is recognised");
    ASSERT(strcmp(cfg.system.rtos[0].board, "nrf52840dk") == 0,
           "a quoted board is unquoted");
    ASSERT(strcmp(cfg.system.rootfs.hostname, "gw") == 0,
           "a quoted hostname is unquoted");

    eos_config_dispose(&cfg);
    remove("test_eos_quoted.yaml");
}

int main(void) {
    eos_log_set_level(EOS_LOG_ERROR);

    printf("=== EoS Config Tests ===\n\n");

    test_config_init();
    test_config_load();
    test_package_after_dependencies();
    test_dependencies_after_build();
    test_package_keys_after_sub_blocks();
    test_config_missing_file();
    test_config_load_package_overflow();
    test_package_option_accessors();
    test_config_load_option_overflow();
    test_lockfile_freshness();
    test_config_quoted_scalars();

    printf("\n=== Results: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}

