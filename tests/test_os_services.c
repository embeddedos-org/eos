// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_os_services.c
 * @brief Unit tests for EoS OS services (watchdog, audit, secure storage)
 */

#include "eos/os_services.h"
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
    remove(path);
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

/* Files for the audit load tests. */
static void audit_write_file(const char *path, const char *text) {
#ifdef _WIN32
    FILE *fp = fopen(path, "wb");
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    ASSERT(fd >= 0);
    FILE *fp = fdopen(fd, "wb");
#endif
    ASSERT(fp != NULL);
    ASSERT(fputs(text, fp) >= 0);
    fclose(fp);
}

static size_t audit_read_file(const char *path, char *buf, size_t size) {
    FILE *fp = fopen(path, "rb");
    ASSERT(fp != NULL);
    size_t n = fread(buf, 1, size - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    return n;
}

static int audit_count_lines(const char *path) {
    FILE *fp = fopen(path, "rb");
    ASSERT(fp != NULL);
    int c, lines = 0;
    while ((c = fgetc(fp)) != EOF) lines += c == '\n';
    fclose(fp);
    return lines;
}

TEST(test_audit_survives_a_restart) {
    const char *path = "test_audit_restart.log";
    static EosAuditLog before, after;
    remove(path);

    eos_audit_init(&before, path);
    ASSERT(eos_audit_load(&before) == 0);        /* first start: no file yet */
    ASSERT(eos_audit_record(&before, EOS_AUDIT_UPDATE, "ota", "1.0 to 1.1") == 0);
    ASSERT(eos_audit_record(&before, EOS_AUDIT_SECURITY, "auth", "") == 0);

    eos_audit_init(&after, path);
    ASSERT(eos_audit_load(&after) == 0);
    ASSERT(after.count == 2);
    ASSERT(after.next_seq == 2);
    for (int i = 0; i < 2; i++) {
        ASSERT(after.entries[i].sequence == before.entries[i].sequence);
        ASSERT(after.entries[i].timestamp == before.entries[i].timestamp);
        ASSERT(after.entries[i].level == before.entries[i].level);
        ASSERT(strcmp(after.entries[i].source, before.entries[i].source) == 0);
        ASSERT(strcmp(after.entries[i].message, before.entries[i].message) == 0);
    }

    ASSERT(eos_audit_record(&after, EOS_AUDIT_BOOT, "sys", "up") == 0);
    ASSERT(after.entries[2].sequence == 2);
    ASSERT(audit_count_lines(path) == 3);

    /* save() writes what record() appended, byte for byte. */
    static char appended[2048], saved[2048];
    audit_read_file(path, appended, sizeof(appended));
    ASSERT(eos_audit_save(&after) == 0);
    audit_read_file(path, saved, sizeof(saved));
    ASSERT(strcmp(appended, saved) == 0);
    remove(path);
}

TEST(test_audit_save_refuses_a_file_that_was_not_loaded) {
    const char *path = "test_audit_unloaded.log";
    static EosAuditLog log;
    remove(path);
    eos_audit_init(&log, path);
    ASSERT(eos_audit_record(&log, EOS_AUDIT_UPDATE, "ota", "kept") == 0);

    eos_audit_init(&log, path);
    ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "sys", "new") == 0);
    ASSERT(eos_audit_save(&log) == -1);
    ASSERT(audit_count_lines(path) == 2);
    ASSERT(eos_audit_load(&log) == -1);          /* too late: it has entries */
    ASSERT(log.count == 1);
    ASSERT(eos_audit_save(&log) == -1);
    remove(path);
}

TEST(test_audit_line_holds_the_whole_time) {
    const char *path = "test_audit_time.log";
    static EosAuditLog log;
    static char text[64];
    static const char *const times[] = { "0", "1798750000000", "18446744073709551615" };
    for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
        snprintf(text, sizeof(text), "[4294967294] %s INFO [a] b\n", times[i]);
        audit_write_file(path, text);
        eos_audit_init(&log, path);
        ASSERT(eos_audit_load(&log) == 0);
        ASSERT(eos_audit_save(&log) == 0);
        static char saved[64];
        audit_read_file(path, saved, sizeof(saved));
        ASSERT(strcmp(saved, text) == 0);
    }
    remove(path);
}

#ifndef _WIN32
TEST(test_audit_save_that_cannot_write_keeps_the_file) {
    const char *path = "test_audit_full.log";
    static EosAuditLog log;
    struct rlimit saved_limit, none;
    remove(path);
    eos_audit_init(&log, path);
    for (int i = 0; i < 200; i++)
        ASSERT(eos_audit_record(&log, EOS_AUDIT_UPDATE, "ota", "kept") == 0);

    /* A file size limit of 0 stands for a full disk. */
    ASSERT(getrlimit(RLIMIT_FSIZE, &saved_limit) == 0);
    none = saved_limit;
    none.rlim_cur = 0;
    void (*old_handler)(int) = signal(SIGXFSZ, SIG_IGN);
    ASSERT(setrlimit(RLIMIT_FSIZE, &none) == 0);
    int rc = eos_audit_save(&log);
    ASSERT(setrlimit(RLIMIT_FSIZE, &saved_limit) == 0);
    signal(SIGXFSZ, old_handler);

    ASSERT(rc == -1);
    ASSERT(audit_count_lines(path) == 200);
    ASSERT(fopen("test_audit_full.log.tmp", "rb") == NULL);
    ASSERT(eos_audit_save(&log) == 0);
    ASSERT(audit_count_lines(path) == 200);
    remove(path);
}

/* Asks the open file, not the name, so nothing can change in between. */
static int audit_mode(const char *path) {
    struct stat st;
    int fd = open(path, O_WRONLY);
    ASSERT(fd >= 0);
    ASSERT(fstat(fd, &st) == 0);
    close(fd);
    return (int)(st.st_mode & 0777);
}

/* Runs save under a umask that would hide a missing fchmod() either way. */
TEST(test_audit_save_keeps_the_permissions_of_the_log) {
    static const mode_t modes[] = { 0600, 0640, 0660 };
    const char *path = "test_audit_perm.log";
    static EosAuditLog log;
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        remove(path);
        eos_audit_init(&log, path);
        ASSERT(eos_audit_record(&log, EOS_AUDIT_SECURITY, "a", "b") == 0);
        int fd = open(path, O_WRONLY);
        ASSERT(fd >= 0 && fchmod(fd, modes[i]) == 0);
        close(fd);
        audit_write_file("test_audit_perm.log.tmp", "left by a save that was cut off");
        mode_t old_mask = umask(022);
        int rc = eos_audit_save(&log);
        umask(old_mask);
        ASSERT(rc == 0);
        ASSERT(audit_mode(path) == (int)modes[i]);
        ASSERT(audit_count_lines(path) == 1);
    }
    remove(path);
}

/* The super-user passes every permission check but may change the owner of a
 * file, and other users the reverse, so each gets the part that can fail. */
TEST(test_audit_respects_the_owner_and_permissions_of_the_log) {
    const char *path = "test_audit_owner.log";
    static EosAuditLog log;
    remove(path);
    eos_audit_init(&log, path);
    ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "a", "one") == 0);
    int fd = open(path, O_RDWR);
    ASSERT(fd >= 0);
    if (geteuid() == 0) {
        struct stat st;
        ASSERT(fchown(fd, 12345, 54321) == 0);
        ASSERT(eos_audit_save(&log) == 0);
        close(fd);
        fd = open(path, O_WRONLY);
        ASSERT(fd >= 0 && fstat(fd, &st) == 0);
        ASSERT(st.st_uid == 12345 && st.st_gid == 54321);
    } else {
        ASSERT(fchmod(fd, 0200) == 0);           /* may add, may not read */
        ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "a", "two") == 0);
        ASSERT(fchmod(fd, 0400) == 0);           /* may read, may not write */
        ASSERT(audit_count_lines(path) == 2);
        ASSERT(eos_audit_save(&log) == -1);
        ASSERT(audit_count_lines(path) == 2);
    }
    close(fd);
    remove(path);
}

TEST(test_audit_save_does_not_replace_a_link) {
    const char *path = "test_audit_link.log", *target = "test_audit_target.log";
    static EosAuditLog log;
    struct stat st;
    remove(path);
    remove(target);
    audit_write_file(target, "[0] 5 INFO [a] b\n");
    ASSERT(symlink(target, path) == 0);
    eos_audit_init(&log, path);
    ASSERT(eos_audit_load(&log) == 0);
    ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "a", "c") == 0);
    ASSERT(eos_audit_save(&log) == -1);
    ASSERT(audit_count_lines(target) == 2);
    int rc = lstat(path, &st);
    ASSERT(rc == 0 && S_ISLNK(st.st_mode));
    remove(path);
    remove(target);
}

TEST(test_audit_log_is_not_writable_by_everyone) {
    const char *path = "test_audit_mode.log";
    static EosAuditLog log;
    remove(path);
    mode_t old_mask = umask(0);
    eos_audit_init(&log, path);
    eos_audit_record(&log, EOS_AUDIT_INFO, "a", "b");
    int after_record = audit_mode(path) & 022;
    int rc = eos_audit_save(&log);
    int after_save = audit_mode(path) & 022;
    umask(old_mask);
    ASSERT(!after_record && rc == 0 && !after_save);
    remove(path);
}
#endif

TEST(test_audit_load_keeps_the_newest_entries) {
    const char *path = "test_audit_newest.log";
    static EosAuditLog log;
    const uint32_t total = EOS_AUDIT_MAX_ENTRIES + 44;
    remove(path);
    eos_audit_init(&log, path);
    for (uint32_t i = 0; i < total; i++)
        ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "test", "x") == 0);

    eos_audit_init(&log, path);
    ASSERT(eos_audit_load(&log) == 0);
    ASSERT(log.count == EOS_AUDIT_MAX_ENTRIES);
    ASSERT(log.next_seq == total);
    ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "test", "x") == 0);
    for (uint32_t i = 0; i < EOS_AUDIT_MAX_ENTRIES; i++) {
        uint32_t idx = ((uint32_t)log.head + i) % EOS_AUDIT_MAX_ENTRIES;
        ASSERT(log.entries[idx].sequence == total + 1 - EOS_AUDIT_MAX_ENTRIES + i);
    }
    remove(path);
}

TEST(test_audit_load_reports_a_line_it_cannot_read) {
    const char *path = "test_audit_bad.log";
    static EosAuditLog log;
    static char text[1200];
    static const char *const bad[] = {
        "[1] (timestamp) [UPDATE] ota: written by an older version",
        "[1] UPDATE [ota] saved by an older version",
        "[1] 5 NOTICE [ota] no such level",
        "[1] 5 INFOX [ota] no such level",
        "[1] 5 INFO ota no brackets",
        "[1] 5 INFO [ota]",
        "[4294967296] 5 INFO [ota] sequence out of range",
        "[4294967295] 5 INFO [ota] nothing can follow this sequence",
        "[1] 18446744073709551616 INFO [ota] time out of range",
        "[-1] 5 INFO [ota] sign",
        "[ 1] 5 INFO [ota] blank",
        "[] 5 INFO [ota] no number",
        "",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        snprintf(text, sizeof(text),
                 "[7] 5 BOOT [sys] first\n%s\n[3] 6 WARN [net] last\n", bad[i]);
        audit_write_file(path, text);
        eos_audit_init(&log, path);
        ASSERT(eos_audit_load(&log) == -1);
        ASSERT(log.count == 2);                  /* the readable ones are there */
        ASSERT(strcmp(log.entries[1].message, "last") == 0);
        ASSERT(log.next_seq == 8);               /* after the highest, not the last */
        ASSERT(eos_audit_save(&log) == -1);      /* and the odd line is kept */
        ASSERT(audit_count_lines(path) == 3);
    }
    remove(path);
}

TEST(test_audit_load_refuses_fields_that_do_not_fit) {
    const char *path = "test_audit_long.log";
    static EosAuditLog log;
    static char text[1200], field[700];

    /* The longest source and message that fit, then one character more. */
    for (int extra = 0; extra < 3; extra++) {
        int source_len = 63 + (extra == 1);
        int message_len = EOS_AUDIT_MSG_LEN - 1 + (extra == 2);
        memset(field, 'a', sizeof(field));
        snprintf(text, sizeof(text), "[0] 5 INFO [%.*s] %.*s\n",
                 source_len, field, message_len, field);
        audit_write_file(path, text);
        eos_audit_init(&log, path);
        ASSERT(eos_audit_load(&log) == (extra ? -1 : 0));
        ASSERT(log.count == (extra ? 0 : 1));
    }

    /* Longer than the line buffer: refused, and the next line is still read. */
    snprintf(text, sizeof(text), "[0] 5 INFO [a] %.*s\n[1] 6 INFO [a] b\n", 699, field);
    audit_write_file(path, text);
    eos_audit_init(&log, path);
    ASSERT(eos_audit_load(&log) == -1);
    ASSERT(log.count == 1 && log.entries[0].sequence == 1);
    remove(path);
}

TEST(test_audit_entry_after_an_interrupted_write_is_readable) {
    const char *path = "test_audit_torn.log";
    static EosAuditLog log;
    audit_write_file(path, "[0] 5 INFO [a] whole\n[1] 6 INFO [a] cut o");

    eos_audit_init(&log, path);
    ASSERT(eos_audit_load(&log) == -1);
    ASSERT(log.count == 1);
    ASSERT(eos_audit_record(&log, EOS_AUDIT_INFO, "b", "next") == 0);

    static char text[512];
    audit_read_file(path, text, sizeof(text));
    ASSERT(strstr(text, "cut o\n[1] ") != NULL);
    ASSERT(strstr(text, " INFO [b] next\n") != NULL);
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
    ASSERT(eos_ota_install(&ota, "eos_ota_never_written") == -1);
    ASSERT(ota.state == EOS_OTA_FAILED);
    ASSERT(!file_exists("eos_ota_never_written"));

    eos_ota_update_init(&ota);
    ASSERT(eos_ota_install(&ota, NULL) == -1);
    ASSERT(eos_ota_install(&ota, "") == -1);
}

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

/* eos #351: secure storage reported encryption success but stored
 * cleartext. set_encryption() must fail closed, save() must refuse to
 * write once encryption has been requested, and no stored item may ever
 * carry the "encrypted" flag. */
TEST(test_storage_set_encryption_fails_closed) {
    EosSecureStorage ss;
    uint8_t key[32];
    memset(key, 0x5a, sizeof(key));
    eos_storage_init(&ss, NULL);
    ASSERT(eos_storage_set_encryption(&ss, key) == -1);
    /* The request is recorded so that save() refuses; see
     * test_storage_request_without_checking_the_return_cannot_persist. */
    ASSERT(ss.encryption_enabled == 1);
    /* The key is never retained. */
    ASSERT(memcmp(ss.encryption_key, key, sizeof(key)) != 0);
}

/* The whole point of failing closed: a caller that requests encryption and
 * does NOT check the return value must still be unable to put cleartext on
 * disk. Returning -1 without recording the request left save()'s guard
 * unreachable through the public API. */
TEST(test_storage_request_without_checking_the_return_cannot_persist) {
    EosSecureStorage ss;
    uint8_t key[32];
    const char *secret = "TOPSECRET-PASSWORD";
    memset(key, 0xab, sizeof(key));
    remove(STORE_FIXTURE);
    eos_storage_init(&ss, STORE_FIXTURE);
    /* Return value deliberately ignored, as a careless caller would. */
    (void)eos_storage_set_encryption(&ss, key);
    ASSERT(eos_storage_set(&ss, "pw", secret, strlen(secret)) == 0);
    ASSERT(eos_storage_save(&ss) == -1);
    ASSERT(!file_exists(STORE_FIXTURE));
    remove(STORE_FIXTURE);
}

TEST(test_storage_save_refuses_when_encryption_was_requested) {
    EosSecureStorage ss;
    int v = 7;
    remove(STORE_FIXTURE);
    eos_storage_init(&ss, STORE_FIXTURE);
    /* Set directly here to pin save()'s guard on its own, independently of
     * how eos_storage_set_encryption() records a request. */
    ss.encryption_enabled = 1;
    ASSERT(eos_storage_set(&ss, "k", &v, sizeof(v)) == 0);
    ASSERT(eos_storage_save(&ss) == -1);
    ASSERT(!file_exists(STORE_FIXTURE));
    /* With encryption off, the same store saves normally. */
    ss.encryption_enabled = 0;
    ASSERT(eos_storage_save(&ss) == 0);
    remove(STORE_FIXTURE);
}

TEST(test_storage_never_stamps_items_encrypted) {
    EosSecureStorage ss;
    EosStorageItem item;
    int one = 1;
    int v = 1, out = 0;
    size_t len = sizeof(out);
    FILE *f;

    eos_storage_init(&ss, STORE_FIXTURE);
    ss.encryption_enabled = 1;
    ASSERT(eos_storage_set(&ss, "k", &v, sizeof(v)) == 0);
    ASSERT(ss.items[0].encrypted == 0);

    /* The UPDATE branch of set() is a separate path from the insert above.
     * An existing item already carrying the false flag must have it
     * cleared when its value is updated, not left as it was. */
    ss.items[0].encrypted = 1;
    v = 2;
    ASSERT(eos_storage_set(&ss, "k", &v, sizeof(v)) == 0);
    ASSERT(ss.count == 1);
    ASSERT(ss.items[0].encrypted == 0);
    v = 1;
    ASSERT(eos_storage_set(&ss, "k", &v, sizeof(v)) == 0);

    /* An old store file carrying the false flag loads with it cleared. */
    memset(&item, 0, sizeof(item));
    strcpy(item.key, "k");
    memcpy(item.value, &v, sizeof(v));
    item.value_len = sizeof(v);
    item.encrypted = 1;
    f = create_fixture(STORE_FIXTURE);
    ASSERT(f != NULL);
    ASSERT(fwrite(&one, sizeof(one), 1, f) == 1);
    ASSERT(fwrite(&item, sizeof(item), 1, f) == 1);
    fclose(f);
    eos_storage_init(&ss, STORE_FIXTURE);
    ASSERT(eos_storage_load(&ss) == 0);
    ASSERT(ss.items[0].encrypted == 0);
    ASSERT(eos_storage_get(&ss, "k", &out, &len) == 0);
    ASSERT(out == 1);
    remove(STORE_FIXTURE);
}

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
    run_test_audit_survives_a_restart();
    run_test_audit_save_refuses_a_file_that_was_not_loaded();
    run_test_audit_line_holds_the_whole_time();
#ifndef _WIN32
    run_test_audit_save_that_cannot_write_keeps_the_file();
    run_test_audit_save_does_not_replace_a_link();
    run_test_audit_log_is_not_writable_by_everyone();
    run_test_audit_save_keeps_the_permissions_of_the_log();
    run_test_audit_respects_the_owner_and_permissions_of_the_log();
#endif
    run_test_audit_load_keeps_the_newest_entries();
    run_test_audit_load_reports_a_line_it_cannot_read();
    run_test_audit_load_refuses_fields_that_do_not_fit();
    run_test_audit_entry_after_an_interrupted_write_is_readable();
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
    run_test_storage_load_rejects_a_negative_count();
    run_test_storage_load_rejects_bad_items();
    run_test_storage_save_load_round_trips();
    run_test_storage_set_encryption_fails_closed();
    run_test_storage_request_without_checking_the_return_cannot_persist();
    run_test_storage_save_refuses_when_encryption_was_requested();
    run_test_storage_never_stamps_items_encrypted();
    run_test_ota_verify_refuses_without_an_expected_hash();
    run_test_win_arg_quoting_round_trips();
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
