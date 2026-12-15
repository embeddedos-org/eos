// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_os_services.c
 * @brief Unit tests for EoS OS services (watchdog, audit, secure storage)
 */

#include "eos/os_services.h"
#include "eos/crypto.h"
#include "os_services_test_hook.h"   /* internal: substitutes the watchdog clock */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        tests_run++; \
        printf("  %-50s ", #name); \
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
} while(0)

/* ---- Watchdog ---- */

TEST(test_watchdog_init) {
    EosWatchdog wd;
    eos_watchdog_init(&wd, 5000);
    ASSERT(wd.timeout_ms == 5000);
    ASSERT(wd.kick_interval_ms == 2500);
    ASSERT(wd.state == EOS_WDG_DISABLED);
    ASSERT(wd.auto_reboot == 1);
}

TEST(test_watchdog_start_kick) {
    EosWatchdog wd;
    eos_watchdog_init(&wd, 10000);
    ASSERT(eos_watchdog_start(&wd) == 0);
    ASSERT(wd.state == EOS_WDG_RUNNING);
    ASSERT(eos_watchdog_kick(&wd) == 0);
    ASSERT(eos_watchdog_check(&wd) == 0);
}

TEST(test_watchdog_stop) {
    EosWatchdog wd;
    eos_watchdog_init(&wd, 5000);
    eos_watchdog_start(&wd);
    ASSERT(eos_watchdog_stop(&wd) == 0);
    ASSERT(wd.state == EOS_WDG_DISABLED);
    ASSERT(eos_watchdog_kick(&wd) == -1);
}

static int callback_count = 0;
static void test_callback(void *data) { (void)data; callback_count++; }

TEST(test_watchdog_callback) {
    EosWatchdog wd;
    callback_count = 0;
    eos_watchdog_init(&wd, 5000);
    eos_watchdog_set_callback(&wd, test_callback, NULL);
    ASSERT(wd.callback == test_callback);
}

static void sleep_ms(unsigned ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec ts = { (time_t)(ms / 1000u), (long)(ms % 1000u) * 1000000L };
    while (nanosleep(&ts, &ts) != 0) { }
#endif
}

/*
 * Does the watchdog's clock actually resolve milliseconds?
 *
 * The one watchdog test that deliberately uses the *real* clock, because
 * the real clock is what it is about. It still asserts nothing about
 * elapsed time, so no scheduling delay can affect it: a clock counting
 * whole seconds can only ever produce a multiple of 1000, while a
 * millisecond clock produces a non-multiple 999 times in 1000. Twenty
 * samples give a false pass with probability around 1e-60.
 *
 * start() sets start_time and kick() sets last_kick, so sampling both shows
 * that each uses the millisecond clock. A kick left on the old clock while
 * start and check moved to the new one would fail here.
 */
TEST(test_watchdog_clock_resolves_milliseconds) {
    EosWatchdog wd;
    int start_sub_second = 0, kick_sub_second = 0;
    eos_watchdog_init(&wd, 100);
    for (int i = 0; i < 20 && !(start_sub_second && kick_sub_second); i++) {
        ASSERT(eos_watchdog_start(&wd) == 0);
        if (wd.start_time % 1000u != 0u) start_sub_second = 1;
        sleep_ms(7);
        ASSERT(eos_watchdog_kick(&wd) == 0);
        if (wd.last_kick % 1000u != 0u) kick_sub_second = 1;
    }
    ASSERT(start_sub_second);
    ASSERT(kick_sub_second);
}

/*
 * A clock the test moves by hand, for everything that measures an interval.
 *
 * Asserting that the watchdog has *not* expired is a race against the
 * scheduler on a real clock: a pause longer than the timeout expires the
 * watchdog correctly and fails the test. Lengthening the timeout widens
 * that window without closing it, so the tests below substitute the clock
 * and hold it still instead.
 */
static uint64_t fake_now_ms;
static uint64_t fake_clock(void) { return fake_now_ms; }

TEST(test_watchdog_expires_after_a_timeout_under_a_second) {
    EosWatchdog wd;
    callback_count = 0;
    fake_now_ms = 5000;
    eos_watchdog_set_test_clock(fake_clock);

    eos_watchdog_init(&wd, 100);
    eos_watchdog_set_callback(&wd, test_callback, NULL);
    ASSERT(eos_watchdog_start(&wd) == 0);

    /* The clock is held still, so this cannot expire however long the
     * process is descheduled for. */
    ASSERT(eos_watchdog_check(&wd) == 0);
    ASSERT(wd.state == EOS_WDG_RUNNING);

    fake_now_ms += 100;                     /* exactly the timeout: not past it */
    ASSERT(eos_watchdog_check(&wd) == 0);

    fake_now_ms += 1;                       /* 101 ms: past a 100 ms timeout */
    ASSERT(eos_watchdog_check(&wd) == -1);
    ASSERT(wd.state == EOS_WDG_EXPIRED);
    ASSERT(callback_count == 1);

    eos_watchdog_set_test_clock(NULL);
}

TEST(test_watchdog_kick_restarts_the_timeout) {
    EosWatchdog wd;
    callback_count = 0;
    fake_now_ms = 5000;
    eos_watchdog_set_test_clock(fake_clock);

    eos_watchdog_init(&wd, 100);
    eos_watchdog_set_callback(&wd, test_callback, NULL);
    ASSERT(eos_watchdog_start(&wd) == 0);

    fake_now_ms += 90;                      /* nearly expired */
    ASSERT(eos_watchdog_check(&wd) == 0);
    ASSERT(eos_watchdog_kick(&wd) == 0);    /* kick restarts the timeout */

    fake_now_ms += 90;                      /* 180 ms since start, 90 since kick */
    ASSERT(eos_watchdog_check(&wd) == 0);   /* so it is still running */
    ASSERT(wd.state == EOS_WDG_RUNNING);
    ASSERT(callback_count == 0);

    /* The restarted timeout still expires: a test that only checked right
     * after the kick would pass whatever clock the kick used. */
    fake_now_ms += 11;                      /* 101 ms since the kick */
    ASSERT(eos_watchdog_check(&wd) == -1);
    ASSERT(wd.state == EOS_WDG_EXPIRED);
    ASSERT(callback_count == 1);

    eos_watchdog_set_test_clock(NULL);
}

/*
 * A clock that steps backwards, or a kick landing mid-check, must not
 * expire the watchdog.
 *
 * now - last_kick is unsigned: if now is below last_kick the subtraction
 * wraps to roughly 1.8e19 ms -- some 580 million years -- which is greater
 * than any timeout, so the watchdog would fire the instant the clock moved
 * back or a kick was recorded between check()'s two reads. A watchdog that
 * trips because the clock was adjusted is worse than no watchdog: it
 * reboots a healthy system.
 */
TEST(test_watchdog_does_not_expire_when_time_moves_backwards) {
    EosWatchdog wd;
    callback_count = 0;
    fake_now_ms = 5000;
    eos_watchdog_set_test_clock(fake_clock);

    eos_watchdog_init(&wd, 100);
    eos_watchdog_set_callback(&wd, test_callback, NULL);
    ASSERT(eos_watchdog_start(&wd) == 0);

    fake_now_ms -= 5000;                    /* the clock is set back 5 s */
    ASSERT(eos_watchdog_check(&wd) == 0);
    ASSERT(wd.state == EOS_WDG_RUNNING);
    ASSERT(callback_count == 0);

    eos_watchdog_set_test_clock(NULL);
}

/* ---- Audit ---- */

TEST(test_audit_init) {
    EosAuditLog log;
    eos_audit_init(&log, NULL);
    ASSERT(log.count == 0);
    ASSERT(log.persist == 0);
}

TEST(test_audit_record) {
    EosAuditLog log;
    eos_audit_init(&log, NULL);

    ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "test", "hello") == 0);
    ASSERT(log.count == 1);
    ASSERT(log.entries[0].level == EOS_AUDIT_INFO);
    ASSERT(strcmp(log.entries[0].source, "test") == 0);
    ASSERT(strcmp(log.entries[0].message, "hello") == 0);
}

TEST(test_audit_multiple) {
    EosAuditLog log;
    eos_audit_init(&log, NULL);

    eos_audit_record(&log, EOS_AUDIT_INFO, "sys", "boot");
    eos_audit_record(&log, EOS_AUDIT_WARN, "net", "timeout");
    eos_audit_record(&log, EOS_AUDIT_ERROR, "disk", "io error");

    ASSERT(log.count == 3);
    ASSERT(log.entries[2].level == EOS_AUDIT_ERROR);
    ASSERT(log.entries[0].sequence == 0);
    ASSERT(log.entries[2].sequence == 2);
}

TEST(test_audit_save_preserves_order_after_wrap) {
    const char *path = "test_audit_wrap.log";
    EosAuditLog log;
    eos_audit_init(&log, path);

    for (uint32_t i = 0; i < EOS_AUDIT_MAX_ENTRIES + 1; i++) {
        char message[16];
        snprintf(message, sizeof(message), "entry-%u", i);
        ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "test", message) == 0);
    }
    ASSERT(log.count == EOS_AUDIT_MAX_ENTRIES);
    ASSERT(eos_audit_save(&log) == 0);

    FILE *fp = fopen(path, "r");
    ASSERT(fp != NULL);
    char line[512];
    for (uint32_t expected = 1; expected <= EOS_AUDIT_MAX_ENTRIES; expected++) {
        uint32_t sequence = UINT32_MAX;
        ASSERT(fgets(line, sizeof(line), fp) != NULL);
        ASSERT(sscanf(line, "[%u]", &sequence) == 1);
        ASSERT(sequence == expected);
    }
    ASSERT(fgets(line, sizeof(line), fp) == NULL);
    fclose(fp);
    remove(path);
}

/* ---- Secure Storage ---- */

TEST(test_storage_set_get) {
    EosSecureStorage ss;
    eos_storage_init(&ss, NULL);

    uint32_t val = 42;
    ASSERT(eos_storage_set(&ss, "count", &val, sizeof(val)) == 0);
    ASSERT(ss.count == 1);

    uint32_t out = 0;
    size_t len = sizeof(out);
    ASSERT(eos_storage_get(&ss, "count", &out, &len) == 0);
    ASSERT(out == 42);
    ASSERT(len == sizeof(uint32_t));
}

TEST(test_storage_overwrite) {
    EosSecureStorage ss;
    eos_storage_init(&ss, NULL);

    uint32_t v1 = 10, v2 = 20;
    eos_storage_set(&ss, "x", &v1, sizeof(v1));
    eos_storage_set(&ss, "x", &v2, sizeof(v2));

    uint32_t out = 0;
    size_t len = sizeof(out);
    eos_storage_get(&ss, "x", &out, &len);
    ASSERT(out == 20);
    ASSERT(ss.count == 1);
}

TEST(test_storage_delete) {
    EosSecureStorage ss;
    eos_storage_init(&ss, NULL);

    uint32_t v = 99;
    eos_storage_set(&ss, "temp", &v, sizeof(v));
    ASSERT(ss.count == 1);
    ASSERT(eos_storage_delete(&ss, "temp") == 0);
    ASSERT(ss.count == 0);

    size_t len = sizeof(v);
    ASSERT(eos_storage_get(&ss, "temp", &v, &len) == -1);
}

TEST(test_storage_not_found) {
    EosSecureStorage ss;
    eos_storage_init(&ss, NULL);

    uint32_t v = 0;
    size_t len = sizeof(v);
    ASSERT(eos_storage_get(&ss, "nope", &v, &len) == -1);
}

TEST(test_storage_string) {
    EosSecureStorage ss;
    eos_storage_init(&ss, NULL);

    const char *msg = "hello storage";
    eos_storage_set(&ss, "msg", msg, strlen(msg) + 1);

    char out[64] = {0};
    size_t len = sizeof(out);
    ASSERT(eos_storage_get(&ss, "msg", out, &len) == 0);
    ASSERT(strcmp(out, "hello storage") == 0);
}

/* A key longer than the slot used to be stored truncated. set() said 0, but
 * get() and delete() with the same key compared it against the truncated
 * copy and missed, and a second set() added a duplicate item. */
TEST(test_storage_rejects_a_key_that_does_not_fit) {
    EosSecureStorage ss;
    char long_key[sizeof(ss.items[0].key) + 1];
    char fits[sizeof(ss.items[0].key)];
    int v = 7;
    memset(long_key, 'k', sizeof(long_key) - 1);
    long_key[sizeof(long_key) - 1] = '\0';
    memset(fits, 'k', sizeof(fits) - 1);
    fits[sizeof(fits) - 1] = '\0';

    eos_storage_init(&ss, NULL);
    ASSERT(eos_storage_set(&ss, long_key, &v, sizeof(v)) == -1);
    ASSERT(eos_storage_set(&ss, long_key, &v, sizeof(v)) == -1);
    ASSERT(ss.count == 0);

    /* The longest key that fits still round-trips. */
    int out = 0;
    size_t len = sizeof(out);
    ASSERT(eos_storage_set(&ss, fits, &v, sizeof(v)) == 0);
    ASSERT(eos_storage_get(&ss, fits, &out, &len) == 0);
    ASSERT(out == 7);
    ASSERT(ss.count == 1);
}

/* ---- OTA: no shell between the caller's strings and the system ---- */

/* The two shell-injection probes the review executed against the old code,
 * as data. The URL one used to leave `wget -q -O "%s" "%s"`'s quoting and
 * run the command; the target one used backticks, which are substitution
 * inside double quotes, and reported EOS_OTA_COMPLETE afterwards. */
#define OTA_SENTINEL_DL  "eos_ota_probe_download"
#define OTA_SENTINEL_IN  "eos_ota_probe_install"

/* Fixtures are created 0600, not fopen("wb")'s 0666-masked-by-umask: the
 * same rule the code under test follows, and the one CodeQL holds this
 * repository's tests to as well. */
static FILE *create_fixture(const char *path) {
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

static int file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

TEST(test_ota_download_refuses_a_url_that_is_not_an_http_url) {
    EosOtaUpdate ota;
    const char *bad[] = {
        /* the probe from the review; the sentinel name is spelled out so
         * the compiler does not read the adjacent literals as one entry */
        "http://example.invalid/fw.bin\" & touch eos_ota_probe_download & \"",
        "-Oeos_ota_probe_download",               /* would be read as an option */
        "file:///etc/passwd",                     /* not a download */
        "ftp://example.invalid/fw.bin",
        "http://example.invalid/fw`id`",          /* not a URL character */
        "http://example.invalid/fw bin",          /* space */
        "http://example.invalid/fw\nbin",         /* control character */
        "",
    };
    remove(OTA_SENTINEL_DL);
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eos_ota_update_init(&ota);
        eos_ota_set_source(&ota, bad[i], NULL);
        ASSERT(eos_ota_download(&ota) == -1);
        ASSERT(ota.state == EOS_OTA_FAILED);
    }
    ASSERT(!file_exists(OTA_SENTINEL_DL));
}

/* A URL made of URL characters -- including the sub-delims a signed URL
 * carries -- passes the check; the refusal above is about shape, not about
 * characters that were dangerous only to a shell. */
TEST(test_ota_url_check_accepts_url_characters) {
    /* Reached through eos_ota_download() on a host with no downloader on the
     * PATH the state is DOWNLOADING or FAILED, never a refusal-before-start:
     * the refusal leaves local_path empty, a started fetch fills it. */
    EosOtaUpdate ota;
    eos_ota_update_init(&ota);
    eos_ota_set_source(&ota, "https://example.invalid/fw.bin?X-Sig=a%2Fb&Expires=1;v=2", NULL);
    (void)eos_ota_download(&ota);
    ASSERT(ota.local_path[0] != '\0');
}

/* A URL longer than the url field used to be cut to fit and accepted: the
 * prefix is still an http(s) URL, so download would fetch a different
 * resource than the one asked for. */
TEST(test_ota_set_source_rejects_a_url_that_does_not_fit) {
    EosOtaUpdate ota;
    char url[sizeof(ota.url) + 64];
    size_t prefix;
    snprintf(url, sizeof(url), "%s", "https://example.invalid/fw.bin?pad=");
    prefix = strlen(url);
    memset(url + prefix, 'a', sizeof(url) - prefix - 1);
    url[sizeof(url) - 1] = '\0';

    eos_ota_update_init(&ota);
    ASSERT(eos_ota_set_source(&ota, url, NULL) == -1);
    ASSERT(ota.url[0] == '\0');
    ASSERT(eos_ota_download(&ota) == -1);
    ASSERT(ota.local_path[0] == '\0');

    /* The longest URL that fits is still accepted whole. */
    url[sizeof(ota.url) - 1] = '\0';
    eos_ota_update_init(&ota);
    ASSERT(eos_ota_set_source(&ota, url, NULL) == 0);
    ASSERT(strcmp(ota.url, url) == 0);
}

TEST(test_ota_set_source_rejects_a_hash_that_does_not_fit) {
    EosOtaUpdate ota;
    const char *url = "https://example.invalid/fw.bin";
    char hash[sizeof(ota.expected_hash) + 8];

    memset(hash, 'd', sizeof(hash) - 1);
    hash[sizeof(hash) - 1] = '\0';

    /* A truncated digest is a different digest, so it must be refused
     * rather than stored short -- and nothing at all may be written,
     * including the URL, which on its own would have fitted. */
    eos_ota_update_init(&ota);
    ASSERT(eos_ota_set_source(&ota, url, hash) == -1);
    ASSERT(ota.expected_hash[0] == '\0');
    ASSERT(ota.url[0] == '\0');

    /* The longest hash that fits is accepted whole. */
    hash[sizeof(ota.expected_hash) - 1] = '\0';
    eos_ota_update_init(&ota);
    ASSERT(eos_ota_set_source(&ota, url, hash) == 0);
    ASSERT(strcmp(ota.expected_hash, hash) == 0);
    ASSERT(strcmp(ota.url, url) == 0);
}

/* Install now hashes what it installs against expected_hash. */
static void set_expected_digest(EosOtaUpdate *ota, const void *data, size_t len) {
    eos_sha256_data(data, len, ota->expected_hash);
}

static int file_equals(const char *path, const void *data, size_t len) {
    unsigned char back[256];
    size_t n;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    n = fread(back, 1, sizeof(back), f);
    fclose(f);
    return n == len && memcmp(back, data, len) == 0;
}

TEST(test_ota_install_copies_the_file_and_runs_nothing) {
    EosOtaUpdate ota;
    const char payload[] = "firmware bytes\x00\x01\x02 end";
    const char *target = "eos_ota_test_target`touch " OTA_SENTINEL_IN "`";
    FILE *f;
    char back[64];
    size_t n;

    remove(OTA_SENTINEL_IN);
    remove(target);
    eos_ota_update_init(&ota);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", "eos_ota_test_source.bin");
    f = create_fixture(ota.local_path);
    ASSERT(f != NULL);
    ASSERT(fwrite(payload, 1, sizeof(payload), f) == sizeof(payload));
    fclose(f);
    set_expected_digest(&ota, payload, sizeof(payload));

    /* The backticks are just characters in a file name now. */
    ASSERT(eos_ota_install(&ota, target) == 0);
    ASSERT(ota.state == EOS_OTA_COMPLETE);
    ASSERT(!file_exists(OTA_SENTINEL_IN));
    f = fopen(target, "rb");
    ASSERT(f != NULL);
    n = fread(back, 1, sizeof(back), f);
#ifndef _WIN32
    {
        /* The installed image is owner read/write only, whatever the umask.
         * Read the mode off the open descriptor, not the path: a path
         * stat'ed here and removed below is a check-then-use CodeQL
         * rightly flags, even in a test. */
        struct stat st;
        ASSERT(fstat(fileno(f), &st) == 0);
        ASSERT((st.st_mode & 077) == 0);
    }
#endif
    fclose(f);
    ASSERT(n == sizeof(payload));
    ASSERT(memcmp(back, payload, sizeof(payload)) == 0);

    remove(target);
    remove(ota.local_path);
}

TEST(test_ota_install_refuses_a_missing_source_or_target) {
    EosOtaUpdate ota;
    eos_ota_update_init(&ota);
    ASSERT(eos_ota_install(&ota, "eos_ota_never_written") == -1);   /* no local_path */
    ASSERT(ota.state == EOS_OTA_FAILED);
    ASSERT(!file_exists("eos_ota_never_written"));

    eos_ota_update_init(&ota);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", "eos_ota_does_not_exist.bin");
    set_expected_digest(&ota, "x", 1);   /* reach the open, not the digest guard */
    ASSERT(eos_ota_install(&ota, "eos_ota_never_written") == -1);
    ASSERT(ota.state == EOS_OTA_FAILED);
    ASSERT(!file_exists("eos_ota_never_written"));

    eos_ota_update_init(&ota);
    ASSERT(eos_ota_install(&ota, NULL) == -1);
    ASSERT(eos_ota_install(&ota, "") == -1);
}

/* Install copied whatever was at local_path: it did not need verify to
 * have passed, or to have run at all. It now checks the digest itself, over
 * the bytes it copies, and a mismatch leaves the target as it was. */
TEST(test_ota_install_refuses_an_image_that_does_not_match) {
    EosOtaUpdate ota;
    const char good[] = "the image the manifest names";
    const char evil[] = "a different image entirely";
    const char *target = "eos_ota_mismatch_target.bin";
    FILE *f;

    remove(target);
    f = create_fixture(target);
    ASSERT(f != NULL);
    ASSERT(fwrite("previous", 1, 8, f) == 8);
    fclose(f);

    eos_ota_update_init(&ota);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", "eos_ota_mismatch_src.bin");
    f = create_fixture(ota.local_path);
    ASSERT(f != NULL);
    ASSERT(fwrite(evil, 1, sizeof(evil), f) == sizeof(evil));
    fclose(f);
    set_expected_digest(&ota, good, sizeof(good));

    /* Install without a verify, as an updater that skipped it would. */
    ASSERT(eos_ota_install(&ota, target) == -1);
    ASSERT(ota.state == EOS_OTA_FAILED);
    ASSERT(file_equals(target, "previous", 8));

    /* No expected digest: nothing to install against. */
    ota.expected_hash[0] = '\0';
    ASSERT(eos_ota_install(&ota, target) == -1);
    ASSERT(file_equals(target, "previous", 8));

    /* The matching image replaces the old one. */
    f = create_fixture(ota.local_path);
    ASSERT(f != NULL);
    ASSERT(fwrite(good, 1, sizeof(good), f) == sizeof(good));
    fclose(f);
    set_expected_digest(&ota, good, sizeof(good));
    ASSERT(eos_ota_install(&ota, target) == 0);
    ASSERT(ota.state == EOS_OTA_COMPLETE);
    ASSERT(strcmp(ota.computed_hash, ota.expected_hash) == 0);
    ASSERT(file_equals(target, good, sizeof(good)));

    remove(target);
    remove(ota.local_path);
}

/* An image swapped after verify passed -- verify and install each opened
 * local_path by name -- is caught by install's own digest. */
TEST(test_ota_install_catches_an_image_swapped_after_verify) {
    EosOtaUpdate ota;
    const char good[] = "verified image";
    const char *target = "eos_ota_swap_target.bin";
    FILE *f;

    remove(target);
    eos_ota_update_init(&ota);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", "eos_ota_swap_src.bin");
    f = create_fixture(ota.local_path);
    ASSERT(f != NULL);
    ASSERT(fwrite(good, 1, sizeof(good), f) == sizeof(good));
    fclose(f);
    set_expected_digest(&ota, good, sizeof(good));
    ASSERT(eos_ota_update_verify(&ota) == 0);

    f = create_fixture(ota.local_path);              /* the swap */
    ASSERT(f != NULL);
    ASSERT(fwrite("swapped!", 1, 8, f) == 8);
    fclose(f);

    ASSERT(eos_ota_install(&ota, target) == -1);
    ASSERT(!file_exists(target));
    remove(ota.local_path);
}

#ifndef _WIN32
/* The download went to the fixed /tmp/eos_ota_update.bin, where another
 * local user could plant a symlink or a file of their own first. Each
 * download now gets a fresh name from mkstemp, and a failed one leaves no
 * file behind. Every host running this has no route to example.invalid, so
 * the downloader fails (or is absent); the path is what is checked. */
TEST(test_ota_download_uses_a_fresh_private_path) {
    EosOtaUpdate a, b;
    eos_ota_update_init(&a);
    eos_ota_update_init(&b);
    ASSERT(eos_ota_set_source(&a, "https://example.invalid/fw.bin", NULL) == 0);
    ASSERT(eos_ota_set_source(&b, "https://example.invalid/fw.bin", NULL) == 0);
    ASSERT(eos_ota_download(&a) == -1);
    ASSERT(eos_ota_download(&b) == -1);
    ASSERT(strcmp(a.local_path, "/tmp/eos_ota_update.bin") != 0);
    ASSERT(strncmp(a.local_path, "/tmp/eos_ota_", 13) == 0);
    ASSERT(strcmp(a.local_path, b.local_path) != 0);
    ASSERT(!file_exists(a.local_path));
    ASSERT(!file_exists(b.local_path));
}
#endif

/* ---- Storage and OTA verify: fail closed on untrusted input ---- */

#define STORE_FIXTURE "eos_storage_test.bin"

/* A store file is external input. A negative item count passed the old
 * `count > MAX` clamp, and the next set() wrote to items[-1]. */
TEST(test_storage_load_rejects_a_negative_count) {
    EosSecureStorage ss;
    int bad = -1;
    FILE *f = create_fixture(STORE_FIXTURE);
    ASSERT(f != NULL);
    ASSERT(fwrite(&bad, sizeof(bad), 1, f) == 1);
    fclose(f);

    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_load(&ss) == -1);
    ASSERT(ss.count == 0);
    remove(STORE_FIXTURE);
}

TEST(test_storage_load_rejects_bad_items) {
    EosSecureStorage ss;
    int one = 1;
    EosStorageItem item;
    FILE *f;

    /* value_len larger than value[]: get() would copy past the item. */
    memset(&item, 0, sizeof(item));
    strcpy(item.key, "k");
    item.value_len = EOS_STORAGE_MAX_VALUE + 1;
    f = create_fixture(STORE_FIXTURE);
    ASSERT(f != NULL);
    ASSERT(fwrite(&one, sizeof(one), 1, f) == 1);
    ASSERT(fwrite(&item, sizeof(item), 1, f) == 1);
    fclose(f);
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_load(&ss) == -1);
    ASSERT(ss.count == 0);

    /* Key with no terminator: strcmp() in get() would read past it. */
    memset(&item, 'A', sizeof(item.key));
    item.value_len = 1;
    f = create_fixture(STORE_FIXTURE);
    ASSERT(f != NULL);
    ASSERT(fwrite(&one, sizeof(one), 1, f) == 1);
    ASSERT(fwrite(&item, sizeof(item), 1, f) == 1);
    fclose(f);
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_load(&ss) == -1);
    ASSERT(ss.count == 0);

    /* Count promises more items than the file holds. */
    f = create_fixture(STORE_FIXTURE);
    ASSERT(f != NULL);
    ASSERT(fwrite(&one, sizeof(one), 1, f) == 1);
    fclose(f);
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_load(&ss) == -1);
    ASSERT(ss.count == 0);
    remove(STORE_FIXTURE);
}

TEST(test_storage_save_load_round_trips) {
    EosSecureStorage ss;
    int v = 42, out = 0;
    size_t len = sizeof(out);
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_set(&ss, "answer", &v, sizeof(v)) == 0);
    ASSERT(eos_storage_save(&ss) == 0);

    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_load(&ss) == 0);
    ASSERT(ss.count == 1);
    ASSERT(eos_storage_get(&ss, "answer", &out, &len) == 0);
    ASSERT(out == 42);
    remove(STORE_FIXTURE);
}

/* The store holds secret values as written. It was created with fopen's
 * 0666 & ~umask -- world-readable on the usual umask. */
TEST(test_storage_save_is_owner_only) {
    EosSecureStorage ss;
    const char secret[] = "hunter2";
    remove(STORE_FIXTURE);
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_set(&ss, "pw", secret, sizeof(secret)) == 0);
    ASSERT(eos_storage_save(&ss) == 0);
#ifndef _WIN32
    {
        struct stat st;
        FILE *f = fopen(STORE_FIXTURE, "rb");
        ASSERT(f != NULL);
        ASSERT(fstat(fileno(f), &st) == 0);
        fclose(f);
        ASSERT((st.st_mode & 077) == 0);
    }
#endif
    /* Save reports a store it could not open. A failed write after a
     * successful open is covered by
     * test_storage_save_reports_a_failed_write (POSIX). */
    snprintf(ss.store_path, sizeof(ss.store_path), "%s",
             "eos_no_such_dir/eos_storage_test.bin");
    ASSERT(eos_storage_save(&ss) == -1);
    remove(STORE_FIXTURE);
}

/* delete() shifted the later items down and left a copy of the last one,
 * secret value included, in the slot past the new count. */
TEST(test_storage_delete_clears_the_vacated_slot) {
    EosSecureStorage ss;
    const char secret[] = "top-secret-value";
    const uint8_t zero[sizeof(EosStorageItem)] = {0};
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_set(&ss, "a", "1", 1) == 0);
    ASSERT(eos_storage_set(&ss, "b", secret, sizeof(secret)) == 0);
    ASSERT(eos_storage_delete(&ss, "a") == 0);
    ASSERT(ss.count == 1);
    ASSERT(memcmp(&ss.items[1], zero, sizeof(zero)) == 0);
    ASSERT(eos_storage_delete(&ss, "b") == 0);
    ASSERT(memcmp(&ss.items[0], zero, sizeof(zero)) == 0);
}

#ifndef _WIN32
/* The target is written in place, as before the digest check was added: an
 * A/B layout whose target is a symlink to the inactive slot gets the slot
 * written, and the link itself stays a link. */
TEST(test_ota_install_writes_through_a_symlinked_target) {
    EosOtaUpdate ota;
    const char img[] = "slot image";
    struct stat st;
    FILE *f;

    remove("eos_ota_slot_link");
    remove("eos_ota_slot_b.bin");
    f = create_fixture("eos_ota_slot_b.bin");
    ASSERT(f != NULL);
    fclose(f);
    ASSERT(symlink("eos_ota_slot_b.bin", "eos_ota_slot_link") == 0);

    eos_ota_update_init(&ota);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", "eos_ota_slot_src.bin");
    f = create_fixture(ota.local_path);
    ASSERT(f != NULL);
    ASSERT(fwrite(img, 1, sizeof(img), f) == sizeof(img));
    fclose(f);
    set_expected_digest(&ota, img, sizeof(img));

    ASSERT(eos_ota_install(&ota, "eos_ota_slot_link") == 0);
    ASSERT(lstat("eos_ota_slot_link", &st) == 0 && S_ISLNK(st.st_mode));
    ASSERT(file_equals("eos_ota_slot_b.bin", img, sizeof(img)));

    remove("eos_ota_slot_link");
    remove("eos_ota_slot_b.bin");
    remove(ota.local_path);
}

/* A store an earlier version wrote 0644 stays 0644 if save only relies on
 * the open's create mode. */
TEST(test_storage_save_tightens_an_existing_store) {
    EosSecureStorage ss;
    struct stat st;
    FILE *f;
    int fd;
    remove(STORE_FIXTURE);
    fd = open(STORE_FIXTURE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    ASSERT(fd >= 0);
    ASSERT(fchmod(fd, 0644) == 0);       /* whatever the umask */
    close(fd);

    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_set(&ss, "pw", "s3cret", 6) == 0);
    ASSERT(eos_storage_save(&ss) == 0);
    f = fopen(STORE_FIXTURE, "rb");
    ASSERT(f != NULL);
    ASSERT(fstat(fileno(f), &st) == 0);
    fclose(f);
    ASSERT((st.st_mode & 077) == 0);
    remove(STORE_FIXTURE);
}

/* save() returned 0 whatever fwrite() and fclose() reported, leaving a
 * truncated store the next load rejected whole. RLIMIT_FSIZE makes the
 * write fail after the open succeeds, without needing a full disk. */
TEST(test_storage_save_reports_a_failed_write) {
    EosSecureStorage ss;
    struct rlimit old_lim, lim;
    void (*old_xfsz)(int);
    int rc;
    remove(STORE_FIXTURE);
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_set(&ss, "pw", "s3cret", 6) == 0);

    ASSERT(getrlimit(RLIMIT_FSIZE, &old_lim) == 0);
    lim = old_lim;
    lim.rlim_cur = 16;                  /* smaller than one stored item */
    old_xfsz = signal(SIGXFSZ, SIG_IGN); /* fail with EFBIG, do not kill */
    ASSERT(setrlimit(RLIMIT_FSIZE, &lim) == 0);
    rc = eos_storage_save(&ss);
    ASSERT(setrlimit(RLIMIT_FSIZE, &old_lim) == 0);
    signal(SIGXFSZ, old_xfsz);

    ASSERT(rc == -1);
    remove(STORE_FIXTURE);
}
#endif

/* With no expected digest, verify used to return 0 for any download. */
TEST(test_ota_verify_refuses_without_an_expected_hash) {
    EosOtaUpdate ota;
    FILE *f = create_fixture("eos_ota_verify_test.bin");
    ASSERT(f != NULL);
    ASSERT(fwrite("abc", 1, 3, f) == 3);
    fclose(f);

    eos_ota_update_init(&ota);
    eos_ota_set_source(&ota, "https://example.invalid/fw.bin", NULL);
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", "eos_ota_verify_test.bin");
    ASSERT(eos_ota_update_verify(&ota) == -1);
    ASSERT(ota.state == EOS_OTA_FAILED);

    /* The matching digest still passes: SHA-256("abc"). */
    eos_ota_update_init(&ota);
    eos_ota_set_source(&ota, "https://example.invalid/fw.bin",
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    snprintf(ota.local_path, sizeof(ota.local_path), "%s", "eos_ota_verify_test.bin");
    ASSERT(eos_ota_update_verify(&ota) == 0);
    remove("eos_ota_verify_test.bin");
}

/* Windows: run_argv() quotes each element for _spawnvp(), which joins argv
 * unquoted. The quoting is plain C, so it is checked here on every host. */
int eos_os_quote_win_arg(const char *in, char *out, size_t out_sz);

/* The Microsoft C runtime's rule for reading one argument back. */
static int crt_parse_one(const char *s, char *out, size_t out_sz, const char **end) {
    size_t o = 0;
    int inq = 0;
    while (*s) {
        size_t bs = 0;
        while (*s == '\\') { bs++; s++; }
        if (*s == '"') {
            size_t k;
            for (k = 0; k < bs / 2; k++) { if (o + 1 >= out_sz) return -1; out[o++] = '\\'; }
            if (bs % 2) { if (o + 1 >= out_sz) return -1; out[o++] = '"'; }
            else inq = !inq;
            s++;
            continue;
        }
        while (bs--) { if (o + 1 >= out_sz) return -1; out[o++] = '\\'; }
        if (*s == '\0') break;
        if (!inq && (*s == ' ' || *s == '\t')) break;
        if (o + 1 >= out_sz) return -1;
        out[o++] = *s++;
    }
    out[o] = '\0';
    *end = s;
    return 0;
}

TEST(test_win_arg_quoting_round_trips) {
    static const char *cases[] = {
        "curl", "-fSL", "", "C:\\Users\\First Last\\AppData\\Local\\Temp\\eos_ota_update.bin",
        "a\"b", "a\\\"b", "x y\\", "x y\\\\", "\\\\server\\share\\", "tab\there",
        "\"", "\\", " ", "https://example.com/a?b=c&d=e",
    };
    char q[256], back[256];
    const char *end;
    size_t i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        ASSERT(eos_os_quote_win_arg(cases[i], q, sizeof(q)) == 0);
        ASSERT(crt_parse_one(q, back, sizeof(back), &end) == 0);
        ASSERT(*end == '\0');                  /* one argument, all consumed */
        ASSERT(strcmp(back, cases[i]) == 0);
    }
    ASSERT(eos_os_quote_win_arg("plain", q, sizeof(q)) == 0 && strcmp(q, "plain") == 0);
    ASSERT(eos_os_quote_win_arg("a b", q, sizeof(q)) == 0 && strcmp(q, "\"a b\"") == 0);
    ASSERT(eos_os_quote_win_arg("x y\\", q, sizeof(q)) == 0 && strcmp(q, "\"x y\\\\\"") == 0);
    ASSERT(eos_os_quote_win_arg("a\"b", q, sizeof(q)) == 0 && strcmp(q, "\"a\\\"b\"") == 0);
    ASSERT(eos_os_quote_win_arg("a b", q, 5) == -1);   /* needs 6 */
    ASSERT(eos_os_quote_win_arg("a b", q, 6) == 0);
    ASSERT(eos_os_quote_win_arg(NULL, q, sizeof(q)) == -1);
}

int main(void) {
    printf("=== EoS: OS Services Unit Tests ===\n\n");
    run_test_watchdog_init();
    run_test_watchdog_start_kick();
    run_test_watchdog_stop();
    run_test_watchdog_callback();
    run_test_watchdog_clock_resolves_milliseconds();
    run_test_watchdog_expires_after_a_timeout_under_a_second();
    run_test_watchdog_kick_restarts_the_timeout();
    run_test_watchdog_does_not_expire_when_time_moves_backwards();
    run_test_audit_init();
    run_test_audit_record();
    run_test_audit_multiple();
    run_test_audit_save_preserves_order_after_wrap();
    run_test_storage_set_get();
    run_test_storage_overwrite();
    run_test_storage_delete();
    run_test_storage_not_found();
    run_test_storage_string();
    run_test_storage_rejects_a_key_that_does_not_fit();
    run_test_ota_download_refuses_a_url_that_is_not_an_http_url();
    run_test_ota_url_check_accepts_url_characters();
    run_test_ota_set_source_rejects_a_url_that_does_not_fit();
    run_test_ota_set_source_rejects_a_hash_that_does_not_fit();
    run_test_ota_install_copies_the_file_and_runs_nothing();
    run_test_ota_install_refuses_a_missing_source_or_target();
    run_test_ota_install_refuses_an_image_that_does_not_match();
    run_test_ota_install_catches_an_image_swapped_after_verify();
#ifndef _WIN32
    run_test_ota_download_uses_a_fresh_private_path();
    run_test_ota_install_writes_through_a_symlinked_target();
    run_test_storage_save_tightens_an_existing_store();
    run_test_storage_save_reports_a_failed_write();
#endif
    run_test_storage_load_rejects_a_negative_count();
    run_test_storage_load_rejects_bad_items();
    run_test_storage_save_load_round_trips();
    run_test_storage_save_is_owner_only();
    run_test_storage_delete_clears_the_vacated_slot();
    run_test_ota_verify_refuses_without_an_expected_hash();
    run_test_win_arg_quoting_round_trips();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
