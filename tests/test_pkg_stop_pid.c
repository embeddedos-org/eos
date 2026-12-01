/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 EoS Project
 *
 * @file test_pkg_stop_pid.c
 * @brief eos_pkg_stop() must kill the recorded PID, never a name pattern.
 *
 * One defect (foundation PR-EOS-5, S-07):
 *
 * `eos_pkg_run()` forked and execv'd the binary, printed the child PID and
 * stored it nowhere, and never saved the database -- so even the RUNNING
 * state was lost across CLI invocations. `eos_pkg_stop()` then ran
 * `pkill -f -- <name>`: a full-command-line regex against every process
 * on the system. The validated name charset still includes `.`, a regex
 * wildcard, so the kill could take unrelated processes whose command line
 * contains the name, and could miss the package itself. The killer's
 * exit status was ignored and the state set to INSTALLED unconditionally.
 *
 * The fix records the child PID at run in <install_path>/.eos-pkg.pid
 * and persists the RUNNING state, and stop() signals exactly that PID
 * (SIGTERM, a grace period, then SIGKILL), or refuses fail-closed when
 * no PID record exists. A pidfile -- not a new eapp_package_t field --
 * keeps the version-1 .eapp_db record format untouched.
 *
 * The packages below are signed over the v2 envelope (#162) with the same
 * test key test_pkg_trust_anchor.c uses.
 */

#include <stdio.h>
#ifdef _WIN32
#include <eos/eos_windows.h>
#include <direct.h>
#define eos_test_rmdir(p) _rmdir(p)
#define SEP "\\"   /* what install joins paths with; load_db compares the string exactly */
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#define eos_test_rmdir(p) rmdir(p)
#define SEP "/"
#endif
#include <stdint.h>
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

static const uint8_t TEST_SEED[32] = {
 0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x00,0x01,0x02,0x03,0x04,0x05,
 0x06,0x07,0x08,0x09,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x00,0x01};
static const uint8_t TEST_PUB[32] = {
 0xc9,0x9a,0xff,0x66,0x7c,0x75,0x78,0x05,0x6b,0xd7,0xd4,0x59,0x0d,0xf9,0x2b,0xf2,
 0xae,0x10,0x8a,0x6a,0x7f,0x33,0xdd,0x52,0x38,0x4a,0x83,0xbf,0x32,0x5f,0x02,0x69};

/* A runnable binary for the launch test: a shell script that execs sleep,
 * so the recorded PID *is* the sleeping process (no shell left above it
 * for stop to kill instead, and no orphaned grandchild when it dies).
 * The run argument is the sleep duration. */
static const char PAYLOAD_SLEEP[] = "#!/bin/sh\nexec sleep 10\n";
/* Same, but exits at once: the recorded process is already dead by stop. */
static const char PAYLOAD_EXIT[] = "#!/bin/sh\nexec sleep 0\n";

/* ---- fixture layout, all relative to the test's working directory -------- */

#define EAPP_PATH   "test_pkg_stop_pid.eapp"
#define APPS_DIR    "test_pkg_stop_pid_apps"
#define GOOD_NAME   "stop-pid-sleeper"
#define GOOD_ID     "org.eos.test.stoppid"
#define PIDFILE     APPS_DIR "/" GOOD_ID "/.eos-pkg.pid"

static int path_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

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

static void remove_package_tree(const char *id)
{
    char p[512];
    snprintf(p, sizeof(p), "%s/%s/%s", APPS_DIR, id, GOOD_NAME);
    remove(p);
    snprintf(p, sizeof(p), "%s/%s/.eos-pkg.pid", APPS_DIR, id);
    remove(p);
    snprintf(p, sizeof(p), "%s/%s/resources/data.bin", APPS_DIR, id);
    remove(p);
    snprintf(p, sizeof(p), "%s/%s/resources", APPS_DIR, id);
    eos_test_rmdir(p);
    snprintf(p, sizeof(p), "%s/%s", APPS_DIR, id);
    eos_test_rmdir(p);
}

static void clean_fixture(void)
{
    remove(EAPP_PATH);
    remove_package_tree(GOOD_ID);
    {
        char id[64];
        snprintf(id, sizeof(id), "%s/.eapp_db", APPS_DIR);
        remove(id);
    }
    eos_test_rmdir(APPS_DIR);
}

static void sign_v2(eapp_header_t *h,
                    const uint8_t *payload, uint32_t payload_len,
                    const uint8_t *res, uint32_t res_len)
{
    uint8_t digest[EAPP_HASH_LEN];
    uint8_t pub[EAPP_PUBKEY_LEN], priv[64];
    uint8_t sig[EAPP_SIGNATURE_LEN];

    ed25519_create_keypair(pub, priv, TEST_SEED);
    ASSERT(memcmp(pub, TEST_PUB, EAPP_PUBKEY_LEN) == 0);
    memset(h->signature, 0, sizeof(h->signature));
    eos_pkg_envelope_digest(h, payload, payload_len, res, res_len, digest);
    ed25519_sign(sig, digest, sizeof(digest), pub, priv);
    memset(priv, 0, sizeof(priv));
    memcpy(h->signature, sig, sizeof(sig));
}

/* Write a genuinely signed package with no capabilities and the given
 * payload as its binary. */
static void write_eapp_payload(const char *payload)
{
    eapp_header_t h;
    EosSha256 c;
    uint32_t payload_len = (uint32_t)strlen(payload);
    FILE *f;

    memset(&h, 0, sizeof(h));
    h.magic = EAPP_MAGIC;
    h.version = EAPP_VERSION;
    snprintf(h.name, sizeof(h.name), "%s", GOOD_NAME);
    snprintf(h.package_id, sizeof(h.package_id), "%s", GOOD_ID);
    h.ver_major = 1;
    h.capabilities = 0;
    h.arch_count = 1;
    memset(h.supported_archs, 1, sizeof(h.supported_archs));
    h.binary_offset = (uint32_t)sizeof(h);
    h.binary_size = payload_len;

    eos_sha256_init(&c);
    eos_sha256_update(&c, (const uint8_t *)payload, payload_len);
    eos_sha256_final(&c, h.hash);
    sign_v2(&h, (const uint8_t *)payload, payload_len, NULL, 0);

    f = create_fixture(EAPP_PATH);
    ASSERT(f != NULL);
    ASSERT(fwrite(&h, sizeof(h), 1, f) == 1);
    ASSERT(fwrite(payload, 1, payload_len, f) == payload_len);
    fclose(f);
}

static void fresh_db(eapp_db_t *db)
{
    clean_fixture();
    ASSERT(eos_pkg_set_trust_anchor(TEST_PUB) == 0);
    ASSERT(eos_pkg_init(db, APPS_DIR) == 0);
    ASSERT(db->count == 0);
}

#ifndef _WIN32
/* The PID run() recorded, or -1 when there is no usable record. */
static long recorded_pid(void)
{
    char buf[32];
    char *end = NULL;
    long pid;
    FILE *f = fopen(PIDFILE, "r");
    if (!f) return -1;
    if (fgets(buf, sizeof(buf), f) == NULL) {
        fclose(f);
        return -1;
    }
    fclose(f);
    pid = strtol(buf, &end, 10);
    if (end == buf || pid <= 0) return -1;
    return pid;
}

/* Kill a leftover child (a package child or the decoy) and reap it, so a
 * test never leaves a sleeper behind. The child may already be reaped by
 * stop(); waitpid then fails with ECHILD, which is fine. */
static void kill_and_reap(pid_t pid)
{
    int status;
    if (pid <= 0) return;
    if (kill(pid, 0) == 0) (void)kill(pid, SIGKILL);
    (void)waitpid(pid, &status, 0);
}

/* A decoy: a process that is not the package, whose command line contains
 * the package name -- exactly what `pkill -f -- <name>` matches. argv[0]
 * is the name, so the cmdline is "<name> 10". Returns the decoy PID, or
 * -1 on failure. */
static pid_t spawn_decoy(void)
{
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        execl("/bin/sleep", GOOD_NAME, "10", (char *)NULL);
        _exit(127);
    }
    return pid;
}

/* ---- tests --------------------------------------------------------------- */

TEST(test_run_records_pid_and_persists_running_state)
{
    /* run() must record the child PID where a later process can find it,
     * and persist RUNNING: run and stop are separate CLI invocations, so
     * a record that lives only in the first process's memory is no
     * record at all. Stopping through a freshly loaded database is the
     * cross-process case, stated as a test. */
    eapp_db_t db, db2;
    eapp_package_t *pkg;
    long pid;
    fresh_db(&db);
    write_eapp_payload(PAYLOAD_SLEEP);

    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    {
        char *run_argv[] = { (char *)"10", NULL };
        ASSERT(eos_pkg_run(&db, GOOD_ID, 1, run_argv) == 0);
    }

    pkg = eos_pkg_find(&db, GOOD_ID);
    ASSERT(pkg != NULL);
    ASSERT(pkg->state == EAPP_STATE_RUNNING);

    pid = recorded_pid();
    ASSERT(pid > 0);
    ASSERT(kill((pid_t)pid, 0) == 0);   /* the recorded PID is alive */
    {
        /* The pidfile names the process stop() will signal, so it must
         * not be world-writable: anyone able to rewrite it could point
         * stop() at an arbitrary PID (CodeQL flagged the 0666 fopen). */
        struct stat st;
        ASSERT(stat(PIDFILE, &st) == 0);
        ASSERT((st.st_mode & 0777) == 0600);
    }

    /* A fresh process loading the same apps dir sees RUNNING, not the
     * INSTALLED the on-disk database held before the run. */
    memset(&db2, 0, sizeof(db2));
    ASSERT(eos_pkg_init(&db2, APPS_DIR) == 0);
    pkg = eos_pkg_find(&db2, GOOD_ID);
    ASSERT(pkg != NULL);
    ASSERT(pkg->state == EAPP_STATE_RUNNING);

    /* And that fresh process can stop exactly the recorded process. */
    ASSERT(eos_pkg_stop(&db2, GOOD_ID) == 0);
    pkg = eos_pkg_find(&db2, GOOD_ID);
    ASSERT(pkg != NULL);
    ASSERT(pkg->state == EAPP_STATE_INSTALLED);
    ASSERT(!path_exists(PIDFILE));
    ASSERT(kill((pid_t)pid, 0) != 0 && errno == ESRCH);
    (void)waitpid((pid_t)pid, NULL, WNOHANG); /* already reaped by stop() */
}

TEST(test_stop_kills_only_the_recorded_pid)
{
    /* The defect as found: stop() killed by name pattern, so any process
     * whose command line contained the name died with the package. The
     * decoy below is such a process -- same name in its cmdline, not the
     * package -- and it must survive the stop. */
    eapp_db_t db;
    eapp_package_t *pkg;
    long pid;
    pid_t decoy;
    int status;
    fresh_db(&db);
    write_eapp_payload(PAYLOAD_SLEEP);

    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    {
        char *run_argv[] = { (char *)"10", NULL };
        ASSERT(eos_pkg_run(&db, GOOD_ID, 1, run_argv) == 0);
    }
    pid = recorded_pid();
    ASSERT(pid > 0);

    decoy = spawn_decoy();
    ASSERT(decoy > 0);
    ASSERT(kill(decoy, 0) == 0);

    ASSERT(eos_pkg_stop(&db, GOOD_ID) == 0);
    pkg = eos_pkg_find(&db, GOOD_ID);
    ASSERT(pkg != NULL);
    ASSERT(pkg->state == EAPP_STATE_INSTALLED);

    /* The decoy, whose cmdline contains the name, must still be running:
     * waitpid WNOHANG returns 0 only while it lives (a dead child would
     * be reaped here and return its pid). Check this first: it is the
     * assertion that separates a PID kill from a pattern kill. */
    ASSERT(waitpid(decoy, &status, WNOHANG) == 0);
    /* ...and the package process is gone (reaped by stop()). */
    ASSERT(kill((pid_t)pid, 0) != 0 && errno == ESRCH);
    (void)waitpid((pid_t)pid, NULL, WNOHANG); /* already reaped by stop() */

    kill_and_reap(decoy);
}

TEST(test_stop_refuses_without_a_pid_record)
{
    /* With no PID record there is nothing safe to signal: stop() must
     * refuse fail-closed and leave the package running, never fall back
     * to killing by name. */
    eapp_db_t db;
    eapp_package_t *pkg;
    long pid;
    fresh_db(&db);
    write_eapp_payload(PAYLOAD_SLEEP);

    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    {
        char *run_argv[] = { (char *)"10", NULL };
        ASSERT(eos_pkg_run(&db, GOOD_ID, 1, run_argv) == 0);
    }
    pid = recorded_pid();
    ASSERT(pid > 0);

    remove(PIDFILE);   /* e.g. a package started before PIDs were recorded */

    ASSERT(eos_pkg_stop(&db, GOOD_ID) != 0);
    pkg = eos_pkg_find(&db, GOOD_ID);
    ASSERT(pkg != NULL);
    ASSERT(pkg->state == EAPP_STATE_RUNNING);
    ASSERT(kill((pid_t)pid, 0) == 0);   /* still running: nothing was killed */

    kill_and_reap((pid_t)pid);
}

TEST(test_stop_clears_state_when_process_already_dead)
{
    /* The recorded process exited on its own before stop: stop reports
     * the package stopped, drops the record, and does not fail. */
    eapp_db_t db;
    eapp_package_t *pkg;
    long pid;
    int status;
    fresh_db(&db);
    write_eapp_payload(PAYLOAD_EXIT);

    ASSERT(eos_pkg_install(&db, EAPP_PATH) == 0);
    {
        char *run_argv[] = { (char *)"10", NULL };
        ASSERT(eos_pkg_run(&db, GOOD_ID, 1, run_argv) == 0);
    }
    pid = recorded_pid();
    ASSERT(pid > 0);

    /* Reap the exited child, so kill(pid, 0) observes the truth. */
    ASSERT(waitpid((pid_t)pid, &status, 0) == (pid_t)pid);

    ASSERT(eos_pkg_stop(&db, GOOD_ID) == 0);
    pkg = eos_pkg_find(&db, GOOD_ID);
    ASSERT(pkg != NULL);
    ASSERT(pkg->state == EAPP_STATE_INSTALLED);
    ASSERT(!path_exists(PIDFILE));
}
#endif /* _WIN32 */

int main(void)
{
    printf("eos_pkg stop by recorded PID\n");

#ifndef _WIN32
    run_test_run_records_pid_and_persists_running_state();
    run_test_stop_kills_only_the_recorded_pid();
    run_test_stop_refuses_without_a_pid_record();
    run_test_stop_clears_state_when_process_already_dead();
#else
    printf("  (POSIX-only: run/stop fork and signal; skipped on Windows)\n");
#endif

    clean_fixture();

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
