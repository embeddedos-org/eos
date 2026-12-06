/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 EoS Project
 *
 * @file test_pkg_install_paths.c
 * @brief A .eapp header names files; it must not name paths.
 *
 * eos_pkg_install() writes the binary to apps_dir/<package_id>/<name> with
 * both fields taken raw from the package header. A signature proves who
 * signed a package, not that its names are safe: a validly signed package
 * could carry any package_id and name at all. "../escape" put a 0755 binary
 * outside apps_dir, a field with no terminator was printed and joined into
 * paths past the end of the header struct, and because eos_pkg_remove()
 * handed install_path to `rm -rf "..."` through system(), a quote in
 * package_id reached a shell.
 *
 * The packages below are signed over the v2 envelope (#162) with the same
 * test key test_pkg_trust_anchor.c uses, so every refusal here is about the
 * name and never about the signature: the control at the end installs the
 * same payload under a plain name and succeeds.
 */

#include <stdio.h>
#ifdef _WIN32
#include <eos/eos_windows.h>
#include <direct.h>
#define eos_test_rmdir(p) _rmdir(p)
#define eos_test_mkdir(p) _mkdir(p)
#define SEP "\\"   /* what install joins paths with; load_db compares the string exactly */
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#define eos_test_rmdir(p) rmdir(p)
#define eos_test_mkdir(p) mkdir(p, 0755)
#define SEP "/"
#endif
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "eos_pkg.h"
#include <eos/crypto.h>
#include <ed25519.h>

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-56s ", #name); \
        fflush(stdout); \
        tests_run++; \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

/* ---- signing key: the one test_pkg_trust_anchor.c uses ------------------- */

/* The derived public key was cross-validated against OpenSSL there; sign_v2()
 * asserts the derivation reproduces TEST_PUB, so a drift fails loudly. */
static const uint8_t TEST_SEED[32] = {
 0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x00,0x01,0x02,0x03,0x04,0x05,
 0x06,0x07,0x08,0x09,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x00,0x01};
static const uint8_t TEST_PUB[32] = {
 0xc9,0x9a,0xff,0x66,0x7c,0x75,0x78,0x05,0x6b,0xd7,0xd4,0x59,0x0d,0xf9,0x2b,0xf2,
 0xae,0x10,0x8a,0x6a,0x7f,0x33,0xdd,0x52,0x38,0x4a,0x83,0xbf,0x32,0x5f,0x02,0x69};
static const uint8_t T2_MSG[1] = { 0x72 };

/* ---- fixture layout, all relative to the test's working directory -------- */

#define EAPP_PATH   "test_install_paths.eapp"
#define APPS_DIR    "test_install_paths_apps"
#define ESCAPE_DIR  "test_install_paths_escape"   /* APPS_DIR/../ESCAPE_DIR */
#define GOOD_ID     "org.eos.test.paths"
#define GOOD_NAME   "payload-1.0_x"

static int path_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* Fixture files are created 0600 (fopen("wb") would be 0666 masked by
 * umask), the way write_eapp_named() already creates the package. */
static FILE *create_fixture(const char *path)
{
#ifdef _WIN32
    return fopen(path, "wb");
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    FILE *f;
    if (fd < 0) return NULL;
    f = fdopen(fd, "wb");
    if (!f) close(fd);
    return f;
#endif
}

static void remove_tree_best_effort(const char *dir, const char *file)
{
    char p[512];
    snprintf(p, sizeof(p), "%s/%s", dir, file);
    remove(p);
    snprintf(p, sizeof(p), "%s/resources/data.bin", dir);
    remove(p);
    snprintf(p, sizeof(p), "%s/resources", dir);
    eos_test_rmdir(p);
    snprintf(p, sizeof(p), "%s/.eapp_db", dir);
    remove(p);
    eos_test_rmdir(dir);
}

static void clean_fixture(void)
{
    char p[512];
    remove(EAPP_PATH);
    remove("test_install_paths_db_sentinel");
    snprintf(p, sizeof(p), "%s/%s/nested/`touch test_install_paths_db_sentinel`", APPS_DIR, GOOD_ID);
    remove(p);
    snprintf(p, sizeof(p), "%s/%s/nested", APPS_DIR, GOOD_ID);
    eos_test_rmdir(p);
    snprintf(p, sizeof(p), "%s/sibling/keep", APPS_DIR);
    remove(p);
    snprintf(p, sizeof(p), "%s/sibling", APPS_DIR);
    eos_test_rmdir(p);
    remove_tree_best_effort(ESCAPE_DIR, GOOD_NAME);
    remove_tree_best_effort(ESCAPE_DIR, "payload");
    snprintf(p, sizeof(p), "%s/%s", APPS_DIR, GOOD_ID);
    remove_tree_best_effort(p, GOOD_NAME);
    /* update()'s staging and backup directories, or a file squatting on one */
    snprintf(p, sizeof(p), "%s/.%s~new", APPS_DIR, GOOD_ID);
    remove(p);
    remove_tree_best_effort(p, GOOD_NAME);
    snprintf(p, sizeof(p), "%s/.%s~old", APPS_DIR, GOOD_ID);
    remove_tree_best_effort(p, GOOD_NAME);
    remove_tree_best_effort(APPS_DIR, ".eapp_db");
}

/* Sign the v2 envelope of (h, msg, no resources) with the test key and
 * embed the signature, so the names below are covered by a real signature. */
static void sign_v2(eapp_header_t *h, const uint8_t *msg, uint32_t msg_len)
{
    uint8_t digest[EAPP_HASH_LEN];
    uint8_t pub[EAPP_PUBKEY_LEN], priv[64];
    uint8_t sig[EAPP_SIGNATURE_LEN];

    ed25519_create_keypair(pub, priv, TEST_SEED);
    ASSERT(memcmp(pub, TEST_PUB, EAPP_PUBKEY_LEN) == 0);
    memset(h->signature, 0, sizeof(h->signature));
    eos_pkg_envelope_digest(h, msg, msg_len, NULL, 0, digest);
    ed25519_sign(sig, digest, sizeof(digest), pub, priv);
    memset(priv, 0, sizeof(priv));
    memcpy(h->signature, sig, sizeof(sig));
}

/* Write a genuinely signed package whose name fields are exactly `name_raw`
 * and `id_raw` (raw_len bytes each, copied without a terminator so an
 * unterminated field can be produced on purpose). */
static void write_eapp_named(const uint8_t *name_raw, size_t name_len,
                             const uint8_t *id_raw, size_t id_len)
{
    eapp_header_t h;
    EosSha256 c;
    FILE *f;

    ASSERT(name_len <= sizeof(h.name));
    ASSERT(id_len <= sizeof(h.package_id));

    memset(&h, 0, sizeof(h));
    h.magic = EAPP_MAGIC;
    h.version = EAPP_VERSION;
    memcpy(h.name, name_raw, name_len);
    memcpy(h.package_id, id_raw, id_len);
    h.ver_major = 1;
    h.arch_count = 1;
    memset(h.supported_archs, 1, sizeof(h.supported_archs));
    h.binary_offset = (uint32_t)sizeof(h);
    h.binary_size = (uint32_t)sizeof(T2_MSG);

    eos_sha256_init(&c);
    eos_sha256_update(&c, T2_MSG, sizeof(T2_MSG));
    eos_sha256_final(&c, h.hash);
    sign_v2(&h, T2_MSG, (uint32_t)sizeof(T2_MSG));

#ifdef _WIN32
    f = fopen(EAPP_PATH, "wb");
#else
    {
        int fd = open(EAPP_PATH, O_CREAT | O_WRONLY | O_TRUNC, S_IRUSR | S_IWUSR);
        ASSERT(fd >= 0);
        f = fdopen(fd, "wb");
        if (!f) close(fd);
    }
#endif
    ASSERT(f != NULL);
    ASSERT(fwrite(&h, sizeof(h), 1, f) == 1);
    ASSERT(fwrite(T2_MSG, 1, sizeof(T2_MSG), f) == sizeof(T2_MSG));
    fclose(f);
}

static void write_eapp_with_strings(const char *name, const char *id)
{
    write_eapp_named((const uint8_t *)name, strlen(name),
                     (const uint8_t *)id, strlen(id));
}

/* A genuinely signed GOOD_NAME/GOOD_ID package at version major.0.0 whose
 * binary is `payload`. */
static void write_eapp_version(uint8_t major, const char *payload)
{
    eapp_header_t h;
    EosSha256 c;
    size_t len = strlen(payload);
    FILE *f;

    memset(&h, 0, sizeof(h));
    h.magic = EAPP_MAGIC;
    h.version = EAPP_VERSION;
    memcpy(h.name, GOOD_NAME, strlen(GOOD_NAME));
    memcpy(h.package_id, GOOD_ID, strlen(GOOD_ID));
    h.ver_major = major;
    h.arch_count = 1;
    memset(h.supported_archs, 1, sizeof(h.supported_archs));
    h.binary_offset = (uint32_t)sizeof(h);
    h.binary_size = (uint32_t)len;
    eos_sha256_init(&c);
    eos_sha256_update(&c, payload, len);
    eos_sha256_final(&c, h.hash);
    sign_v2(&h, (const uint8_t *)payload, (uint32_t)len);

    f = create_fixture(EAPP_PATH);
    ASSERT(f != NULL);
    ASSERT(fwrite(&h, sizeof(h), 1, f) == 1);
    ASSERT(fwrite(payload, 1, len, f) == len);
    fclose(f);
}

/* The installed binary holds exactly `want`. */
static int installed_binary_is(const char *want)
{
    char buf[64] = {0};
    size_t n;
    FILE *f = fopen(APPS_DIR "/" GOOD_ID "/" GOOD_NAME, "rb");
    if (!f) return 0;
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    return n == strlen(want) && memcmp(buf, want, n) == 0;
}

#define STAGED_DIR  APPS_DIR "/." GOOD_ID "~new"
#define BACKUP_DIR  APPS_DIR "/." GOOD_ID "~old"

static void fresh_db(eapp_db_t *db)
{
    clean_fixture();
    ASSERT(eos_pkg_set_trust_anchor(TEST_PUB) == 0);
    ASSERT(eos_pkg_init(db, APPS_DIR) == 0);
    ASSERT(db->count == 0);
}

/* ---- tests --------------------------------------------------------------- */

/* The defect as found: a signed package whose package_id climbs out of
 * apps_dir. Before the fix this installed, returned 0, and left a 0755
 * binary at APPS_DIR/../ESCAPE_DIR/payload. */
TEST(test_install_refuses_a_package_id_that_leaves_apps_dir)
{
    eapp_db_t db;
    fresh_db(&db);
    write_eapp_with_strings("payload", "../" ESCAPE_DIR);

    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(!path_exists(ESCAPE_DIR "/payload"));
    ASSERT(!path_exists(ESCAPE_DIR));
    ASSERT(db.count == 0);
}

/* Same climb through the other field: the binary name. */
TEST(test_install_refuses_a_name_with_a_path_separator)
{
    eapp_db_t db;
    fresh_db(&db);
    write_eapp_with_strings("../../" ESCAPE_DIR "/payload", GOOD_ID);

    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(!path_exists(ESCAPE_DIR "/payload"));
    ASSERT(!path_exists(APPS_DIR "/" GOOD_ID "/payload"));
    ASSERT(db.count == 0);

    write_eapp_with_strings("sub\\payload", GOOD_ID);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(db.count == 0);
}

/* "." and ".." are components, but not names anything may be installed as. */
TEST(test_install_refuses_dot_and_dotdot)
{
    eapp_db_t db;
    fresh_db(&db);

    write_eapp_with_strings("payload", "..");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(!path_exists("payload"));            /* would have been APPS_DIR/../payload */

    write_eapp_with_strings("payload", ".");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(!path_exists(APPS_DIR "/payload"));

    write_eapp_with_strings("..", GOOD_ID);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(db.count == 0);
}

/* A leading '-' is refused with the rest of the name rule: names are path
 * components, and a name that could be read as an option must never reach
 * an argv. (stop() used to hand the name to pkill/taskkill, where "-u0"
 * made `pkill -f -u0` signal every process owned by root; it kills the
 * recorded PID now, and the refusal stays as the name rule.) */
TEST(test_install_refuses_a_leading_dash)
{
    static const char *bad[] = { "-u0", "-9", "--help", "-" };
    eapp_db_t db;
    fresh_db(&db);
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        write_eapp_with_strings(bad[i], GOOD_ID);
        ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
        ASSERT(db.count == 0);
        write_eapp_with_strings("payload", bad[i]);
        ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
        ASSERT(db.count == 0);
    }
    /* a dash anywhere else is still a plain name character */
    write_eapp_with_strings("pay-load", "com.example.my-app");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    ASSERT(db.count == 1);
}

/* install_path is later handed to `rm -rf "..."` through system(), so the
 * characters a shell reads are refused with the separators. */
TEST(test_install_refuses_shell_metacharacters_in_package_id)
{
    static const char *bad[] = {
        "x\" ; echo pwned ; \"", "x;y", "x y", "x$HOME", "x`id`", "x|y", "x&y",
        "x>y", "x'y", "x*", "x?", "x\n", "x\t",
    };
    eapp_db_t db;
    fresh_db(&db);
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        write_eapp_with_strings("payload", bad[i]);
        ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
        ASSERT(db.count == 0);
    }
}

/* A field that fills all 64 bytes has no terminator. Before the fix the
 * strings were printed and joined into paths with %s, reading past the
 * header struct on the stack. Both verify() and install() must refuse. */
TEST(test_unterminated_name_fields_are_refused)
{
    uint8_t full[EAPP_MAX_NAME];
    eapp_db_t db;
    fresh_db(&db);
    memset(full, 'A', sizeof(full));

    write_eapp_named(full, sizeof(full), (const uint8_t *)GOOD_ID, strlen(GOOD_ID));
    ASSERT(eos_pkg_verify(EAPP_PATH) != 0);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);

    write_eapp_named((const uint8_t *)GOOD_NAME, strlen(GOOD_NAME), full, sizeof(full));
    ASSERT(eos_pkg_verify(EAPP_PATH) != 0);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(db.count == 0);
}

/* An empty field is not a name either: an empty package_id would install
 * into apps_dir itself and an empty name would write to the directory. */
TEST(test_empty_name_fields_are_refused)
{
    eapp_db_t db;
    fresh_db(&db);

    write_eapp_with_strings("payload", "");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    write_eapp_with_strings("", GOOD_ID);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(db.count == 0);
}

/* update() reads the header before it verifies anything; the same rule
 * applies there, and an unterminated id must not be looked up or printed. */
TEST(test_update_refuses_a_bad_package_id_before_looking_it_up)
{
    uint8_t full[EAPP_MAX_NAME];
    eapp_db_t db;
    fresh_db(&db);
    memset(full, 'B', sizeof(full));

    write_eapp_with_strings("payload", "../" ESCAPE_DIR);
    ASSERT(eos_pkg_update(&db, EAPP_PATH) != 0);
    write_eapp_named((const uint8_t *)GOOD_NAME, strlen(GOOD_NAME), full, sizeof(full));
    ASSERT(eos_pkg_update(&db, EAPP_PATH) != 0);
    ASSERT(!path_exists(ESCAPE_DIR));
}

/* The db is the other ingress. A record written by an earlier version of
 * this tool from an unvalidated header carries whatever the header did, and
 * remove() used to hand its install_path to `rm -rf "..."` through
 * system(): install_path = apps/x" ; touch sentinel ; echo " ran the touch
 * and reported the package removed. load_db() now drops a record whose
 * names are not names, or whose install_path is not the one install builds,
 * so remove() and stop() never see it. */
#define DB_SENTINEL "test_install_paths_db_sentinel"

TEST(test_load_db_drops_a_record_that_would_reach_a_shell)
{
    eapp_db_t db;
    fresh_db(&db);
    remove(DB_SENTINEL);

    /* Write the db the way the pre-fix tool would have: a record whose
     * install_path carries a shell escape, and one whose name does. */
    eapp_package_t *legacy = &db.packages[0];
    memset(legacy, 0, sizeof(*legacy));
    snprintf(legacy->name, sizeof(legacy->name), "%s", "payload");
    snprintf(legacy->package_id, sizeof(legacy->package_id), "%s", "legacy");
    snprintf(legacy->install_path, sizeof(legacy->install_path),
             "%s/x\" ; touch " DB_SENTINEL " ; echo \"", APPS_DIR);
    legacy->state = EAPP_STATE_INSTALLED;
    eapp_package_t *hostile = &db.packages[1];
    memset(hostile, 0, sizeof(*hostile));
    snprintf(hostile->name, sizeof(hostile->name), "%s", "x\" ; touch " DB_SENTINEL " ; \"");
    snprintf(hostile->package_id, sizeof(hostile->package_id), "%s", "hostile");
    snprintf(hostile->install_path, sizeof(hostile->install_path), "%s" SEP "hostile", APPS_DIR);
    hostile->state = EAPP_STATE_RUNNING;
    eapp_package_t *fine = &db.packages[2];
    memset(fine, 0, sizeof(*fine));
    snprintf(fine->name, sizeof(fine->name), "%s", GOOD_NAME);
    snprintf(fine->package_id, sizeof(fine->package_id), "%s", GOOD_ID);
    snprintf(fine->install_path, sizeof(fine->install_path), "%s" SEP "%s", APPS_DIR, GOOD_ID);
    fine->state = EAPP_STATE_INSTALLED;
    db.count = 3;
    ASSERT(eos_pkg_save_db(&db) == 0);

    /* Reload: two records dropped, the well-formed one kept. */
    ASSERT(eos_pkg_init(&db, APPS_DIR) == 0);
    ASSERT(db.count == 1);
    ASSERT(strcmp(db.packages[0].package_id, GOOD_ID) == 0);
    ASSERT(eos_pkg_find(&db, "legacy") == NULL);
    ASSERT(eos_pkg_find(&db, "hostile") == NULL);

    /* Neither can be acted on, and nothing ran. */
    ASSERT(eos_pkg_remove(&db, "legacy") != 0);
    ASSERT(eos_pkg_stop(&db, "hostile") != 0);
    ASSERT(!path_exists(DB_SENTINEL));
}

/* remove() takes the package directory down with a walk in C: a file whose
 * name would have been shell syntax is just a file, and only the directory
 * install built is touched -- a sibling stays. */
TEST(test_remove_deletes_the_package_tree_and_nothing_else)
{
    eapp_db_t db;
    char p[512];
    FILE *f;
    fresh_db(&db);
    write_eapp_with_strings(GOOD_NAME, GOOD_ID);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    ASSERT(db.count == 1);

    /* Extra content under the install dir, including a nested directory
     * and a file with backticks in its name. */
    snprintf(p, sizeof(p), "%s/%s/nested", APPS_DIR, GOOD_ID);
    ASSERT(eos_test_mkdir(p) == 0);
    snprintf(p, sizeof(p), "%s/%s/nested/`touch " DB_SENTINEL "`", APPS_DIR, GOOD_ID);
    f = create_fixture(p); ASSERT(f != NULL); fputs("x", f); fclose(f);
    /* A sibling package directory that must survive. */
    snprintf(p, sizeof(p), "%s/sibling", APPS_DIR);
    ASSERT(eos_test_mkdir(p) == 0);
    snprintf(p, sizeof(p), "%s/sibling/keep", APPS_DIR);
    f = create_fixture(p); ASSERT(f != NULL); fputs("x", f); fclose(f);
#ifndef _WIN32
    /* And a symlink from inside the package to the sibling: the walk must
     * remove the link, not what it points at. */
    snprintf(p, sizeof(p), "%s/%s/nested/link-to-sibling", APPS_DIR, GOOD_ID);
    ASSERT(symlink("../../sibling", p) == 0);
#endif

    remove(DB_SENTINEL);
    ASSERT(eos_pkg_remove(&db, GOOD_ID) == 0);
    ASSERT(db.count == 0);
    snprintf(p, sizeof(p), "%s/%s", APPS_DIR, GOOD_ID);
    ASSERT(!path_exists(p));
    snprintf(p, sizeof(p), "%s/sibling/keep", APPS_DIR);
    ASSERT(path_exists(p));
    ASSERT(!path_exists(DB_SENTINEL));

    /* And a record whose install_path is not the directory install built is
     * refused at the point of removal too, even if it got into memory. */
    fresh_db(&db);
    write_eapp_with_strings(GOOD_NAME, GOOD_ID);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    snprintf(db.packages[0].install_path, sizeof(db.packages[0].install_path), "%s", APPS_DIR);
    ASSERT(eos_pkg_remove(&db, GOOD_ID) != 0);
    ASSERT(path_exists(APPS_DIR));
    snprintf(p, sizeof(p), "%s/sibling/keep", APPS_DIR);
    remove(p);
    snprintf(p, sizeof(p), "%s/sibling", APPS_DIR);
    eos_test_rmdir(p);
}

/* The package file is closed once its blobs are read; the error paths after
 * that closed it a second time (undefined behaviour -- glibc may abort or
 * corrupt the heap). Pre-creating the binary's path as a directory makes
 * fopen("wb") fail and drives the first of those paths. The double close is
 * not observable on every libc, so this test pins the path and its result;
 * it does not by itself prove the close count. */
TEST(test_install_fails_cleanly_when_the_binary_cannot_be_created)
{
    eapp_db_t db;
    fresh_db(&db);
    write_eapp_with_strings(GOOD_NAME, GOOD_ID);
    ASSERT(eos_test_mkdir(APPS_DIR) == 0 || path_exists(APPS_DIR));
    ASSERT(eos_test_mkdir(APPS_DIR "/" GOOD_ID) == 0);
    ASSERT(eos_test_mkdir(APPS_DIR "/" GOOD_ID "/" GOOD_NAME) == 0);

    ASSERT(eos_pkg_install(&db, EAPP_PATH) != 0);
    ASSERT(db.count == 0);

    ASSERT(eos_test_rmdir(APPS_DIR "/" GOOD_ID "/" GOOD_NAME) == 0);
}

/* An older release is still validly signed. update() used to install
 * whatever verified, so it rolled a package back to a version with known
 * bugs; it now takes only a strictly newer version, and a refused update
 * leaves the installed one as it was. */
TEST(test_update_refuses_an_older_or_equal_version)
{
    eapp_db_t db;
    fresh_db(&db);
    write_eapp_version(2, "two");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);

    write_eapp_version(1, "one");
    ASSERT(eos_pkg_update(&db, EAPP_PATH) != 0);
    write_eapp_version(2, "two-again");
    ASSERT(eos_pkg_update(&db, EAPP_PATH) != 0);

    ASSERT(db.count == 1);
    ASSERT(db.packages[0].ver_major == 2);
    ASSERT(db.packages[0].state == EAPP_STATE_INSTALLED);
    ASSERT(installed_binary_is("two"));
}

TEST(test_update_installs_a_newer_version)
{
    eapp_db_t db;
    fresh_db(&db);
    write_eapp_version(1, "one");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);

    write_eapp_version(3, "three");
    ASSERT(eos_pkg_update(&db, EAPP_PATH) == 0);
    ASSERT(db.count == 1);
    ASSERT(db.packages[0].ver_major == 3);
    ASSERT(db.packages[0].state == EAPP_STATE_INSTALLED);
    ASSERT(installed_binary_is("three"));
    ASSERT(!path_exists(STAGED_DIR));
    ASSERT(!path_exists(BACKUP_DIR));

    /* the record survives a reload */
    ASSERT(eos_pkg_init(&db, APPS_DIR) == 0);
    ASSERT(db.count == 1 && db.packages[0].ver_major == 3);
}

/* update() used to remove the old version before installing the new one, so
 * any failure after that left nothing installed. A file squatting on the
 * staging path makes writing the new version fail; the old one must stay. */
TEST(test_update_keeps_the_old_version_when_the_new_one_cannot_be_written)
{
    eapp_db_t db;
    FILE *f;
    fresh_db(&db);
    write_eapp_version(1, "one");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);

    f = create_fixture(STAGED_DIR);
    ASSERT(f != NULL);
    fclose(f);

    write_eapp_version(2, "two");
    ASSERT(eos_pkg_update(&db, EAPP_PATH) != 0);
    ASSERT(db.count == 1);
    ASSERT(db.packages[0].ver_major == 1);
    ASSERT(db.packages[0].state == EAPP_STATE_INSTALLED);
    ASSERT(installed_binary_is("one"));
    remove(STAGED_DIR);
}

/* A crash between update()'s two renames leaves the old version only in
 * the backup directory. The next update must put it back, not delete it:
 * here the next update also fails, and the old version must still be
 * installed afterwards. */
TEST(test_update_restores_the_backup_of_an_interrupted_update)
{
    eapp_db_t db;
    FILE *f;
    fresh_db(&db);
    write_eapp_version(1, "one");
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);

    ASSERT(rename(APPS_DIR "/" GOOD_ID, BACKUP_DIR) == 0);   /* the crash */
    f = create_fixture(STAGED_DIR);                           /* staging fails */
    ASSERT(f != NULL);
    fclose(f);

    write_eapp_version(2, "two");
    ASSERT(eos_pkg_update(&db, EAPP_PATH) != 0);
    ASSERT(installed_binary_is("one"));
    ASSERT(!path_exists(BACKUP_DIR));
    remove(STAGED_DIR);

    /* and with staging possible, the update then goes through */
    ASSERT(eos_pkg_update(&db, EAPP_PATH) == 0);
    ASSERT(installed_binary_is("two"));
}

/* The control: the same signed payload under a plain reverse-DNS id and a
 * name with every allowed punctuation character installs where it should. */
TEST(test_install_accepts_a_plain_name)
{
    eapp_db_t db;
    fresh_db(&db);
    write_eapp_with_strings(GOOD_NAME, GOOD_ID);

    ASSERT(eos_pkg_verify(EAPP_PATH) == 0);
    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    ASSERT(db.count == 1);
    ASSERT(path_exists(APPS_DIR "/" GOOD_ID "/" GOOD_NAME));
    ASSERT(strcmp(db.packages[0].package_id, GOOD_ID) == 0);
    ASSERT(strcmp(db.packages[0].name, GOOD_NAME) == 0);
}

int main(void)
{
    printf("=== test_pkg_install_paths ===\n");
    run_test_install_refuses_a_package_id_that_leaves_apps_dir();
    run_test_install_refuses_a_name_with_a_path_separator();
    run_test_install_refuses_dot_and_dotdot();
    run_test_install_refuses_shell_metacharacters_in_package_id();
    run_test_install_refuses_a_leading_dash();
    run_test_unterminated_name_fields_are_refused();
    run_test_empty_name_fields_are_refused();
    run_test_update_refuses_a_bad_package_id_before_looking_it_up();
    run_test_load_db_drops_a_record_that_would_reach_a_shell();
    run_test_remove_deletes_the_package_tree_and_nothing_else();
    run_test_install_fails_cleanly_when_the_binary_cannot_be_created();
    run_test_install_accepts_a_plain_name();
    run_test_update_refuses_an_older_or_equal_version();
    run_test_update_installs_a_newer_version();
    run_test_update_keeps_the_old_version_when_the_new_one_cannot_be_written();
    run_test_update_restores_the_backup_of_an_interrupted_update();
    clean_fixture();
    printf("%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
