// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/os_services.h"
#include "eos/crypto.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <io.h>
#include <process.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

static uint64_t get_timestamp_ms(void) {
    return (uint64_t)time(NULL) * 1000;
}

/* ---- Watchdog ---- */

/* Milliseconds for the watchdog's kick and expiry times. get_timestamp_ms()
 * counts whole seconds of time(), so a timeout under a second could not
 * expire until the second changed, and any timeout was out by up to a
 * second.
 *
 * Every path here is monotonic. A watchdog measures an interval, so a clock
 * that can be set -- by NTP, by an operator, by a DST rule -- is the wrong
 * instrument: moving it forward expires a healthy system, and moving it
 * back makes a hung one look alive. That rules out timespec_get(TIME_UTC),
 * which is calendar time, and leaves time() usable only as a last resort on
 * a target that offers nothing better. */
/* Test seam; see os_services_test_hook.h. NULL in every build but the
 * watchdog tests, which need a clock they control: an assertion that the
 * watchdog has *not* expired is otherwise a race with the scheduler, which
 * can deschedule the process for longer than the timeout, expire the
 * watchdog correctly, and fail the test. */
static uint64_t (*s_watchdog_clock_hook)(void);

void eos_watchdog_set_test_clock(uint64_t (*fn)(void)) {
    s_watchdog_clock_hook = fn;
}

static uint64_t watchdog_now_ms(void) {
    if (s_watchdog_clock_hook != NULL) return s_watchdog_clock_hook();
#if defined(_WIN32)
    /* Milliseconds since boot, never adjusted. */
    return (uint64_t)GetTickCount64();
#elif defined(CLOCK_MONOTONIC)
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
    return get_timestamp_ms();
#else
    /* No monotonic clock on this target: whole seconds of time(), the
     * behaviour this fix replaces everywhere else. eos_watchdog_check()
     * refuses to treat a backwards step as elapsed time. */
    return get_timestamp_ms();
#endif
}

void eos_watchdog_init(EosWatchdog *wd, uint32_t timeout_ms) {
    memset(wd, 0, sizeof(*wd));
    wd->timeout_ms = timeout_ms;
    wd->kick_interval_ms = timeout_ms / 2;
    wd->state = EOS_WDG_DISABLED;
    wd->auto_reboot = 1;
}

int eos_watchdog_start(EosWatchdog *wd) {
    wd->state = EOS_WDG_RUNNING;
    wd->start_time = watchdog_now_ms();
    wd->last_kick = wd->start_time;
    return 0;
}

int eos_watchdog_kick(EosWatchdog *wd) {
    if (wd->state != EOS_WDG_RUNNING) return -1;
    wd->last_kick = watchdog_now_ms();
    return 0;
}

int eos_watchdog_stop(EosWatchdog *wd) {
    wd->state = EOS_WDG_DISABLED;
    return 0;
}

int eos_watchdog_check(EosWatchdog *wd) {
    if (wd->state != EOS_WDG_RUNNING) return 0;
    uint64_t now = watchdog_now_ms();
    /* One read of last_kick, and never a wrapping subtraction. now can sit
     * below last_kick two ways: a kick landing between these reads, or the
     * time() fallback being set backwards. Unsigned, that subtraction would
     * read as some 580 million years elapsed and expire the watchdog
     * immediately -- exactly when it has just been kicked, or when the
     * clock moved. Neither is elapsed time, so neither expires anything. */
    uint64_t last = wd->last_kick;
    if (now <= last) return 0;
    if (now - last > wd->timeout_ms) {
        wd->state = EOS_WDG_EXPIRED;
        if (wd->callback) wd->callback(wd->user_data);
        return -1;
    }
    return 0;
}

void eos_watchdog_set_callback(EosWatchdog *wd, void (*cb)(void *), void *data) {
    wd->callback = cb;
    wd->user_data = data;
}

void eos_watchdog_dump(const EosWatchdog *wd) {
    const char *states[] = {"DISABLED","RUNNING","EXPIRED","PAUSED"};
    printf("Watchdog:\n");
    printf("  Timeout:  %u ms\n", wd->timeout_ms);
    printf("  State:    %s\n", states[wd->state]);
    printf("  Reboot:   %s\n", wd->auto_reboot ? "yes" : "no");
}

/* ---- OTA Update ---- */

void eos_ota_update_init(EosOtaUpdate *ota) {
    memset(ota, 0, sizeof(*ota));
    ota->state = EOS_OTA_IDLE;
}

int eos_ota_set_source(EosOtaUpdate *ota, const char *url,
                       const char *expected_hash) {
    /* A URL that does not fit would be stored truncated, and the prefix is
     * still a fetchable URL: download would fetch a different resource.
     * Refuse it instead. The same goes for the digest -- a truncated hash
     * is simply a different hash, and it would be compared as one. */
    size_t url_len = strlen(url);
    size_t hash_len = (expected_hash != NULL) ? strlen(expected_hash) : 0;
    if (url_len >= sizeof(ota->url)) return -1;
    if (hash_len >= sizeof(ota->expected_hash)) return -1;

    /* Both lengths are checked before anything is written, so a rejected
     * call stores nothing -- an over-long hash must not leave the new URL
     * behind next to the old digest.
     *
     * memcpy with an explicit NUL rather than strncpy: strncpy does not
     * terminate when the source fills the field exactly, and pads the
     * whole remainder with NULs when it does not. */
    memcpy(ota->url, url, url_len);
    ota->url[url_len] = '\0';
    if (expected_hash != NULL) {
        memcpy(ota->expected_hash, expected_hash, hash_len);
        ota->expected_hash[hash_len] = '\0';
    }
    return 0;
}

/* ---- OTA: no shell ----
 *
 * The download and the install used to be snprintf'd into a line and handed
 * to system(): `wget -q -O "%s" "%s"` and `cp -f "%s" "%s"`. Each was guarded
 * by its own denylist, and each denylist had holes -- the URL's omitted the
 * double quote and the ampersand, so a URL carrying `" & <cmd> & "` left the
 * quoting and ran the command; the install path's omitted the backtick,
 * which is command substitution inside double quotes, so a target of
 * `x\`<cmd>\`` ran the command and then reported EOS_OTA_COMPLETE. Both were
 * demonstrated by execution in review.
 *
 * Neither step needs a shell. The fetch runs the downloader with an argv,
 * so nothing is parsed as shell syntax whatever the URL holds, and the
 * install is a file copy in C. What is left to check about the URL is only
 * what the downloader would do with it: it must be an http(s) URL made of
 * URL characters, so it cannot be mistaken for an option (`-O ...`) or a
 * local file, and it cannot smuggle a control character into a log line.
 */

static int url_is_fetchable(const char *url) {
    /* RFC 3986: unreserved, reserved (gen-delims and sub-delims), and %. */
    static const char extra[] = "-._~:/?#[]@!$&'()*+,;=%";
    const unsigned char *p;
    if (!url) return 0;
    if (strncmp(url, "https://", 8) != 0 && strncmp(url, "http://", 7) != 0) return 0;
    for (p = (const unsigned char *)url; *p; p++) {
        if (*p <= 0x20 || *p >= 0x7F) return 0;
        if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') ||
              (*p >= 'A' && *p <= 'Z') || strchr(extra, (int)*p)))
            return 0;
    }
    return 1;
}

/* Quote one argument so the Microsoft C runtime parses it back unchanged.
 *
 * _spawnvp() does not quote: it joins argv with single spaces into one
 * command line, and the child's runtime splits that line again. A download
 * path under %TEMP% such as `C:\Users\First Last\...` therefore reached
 * curl as two arguments. This applies the inverse of the CRT's parsing
 * rules: an argument with no space, tab, newline, vertical tab or double
 * quote is left alone; otherwise it is wrapped in double quotes, a quote is
 * written as \", and the backslashes in front of a quote or of the closing
 * quote are doubled. Plain C so it is unit-tested on every host.
 *
 * Writes at most out_sz bytes including the terminator. Returns 0, or -1 if
 * in or out is NULL or the result does not fit. */
int eos_os_quote_win_arg(const char *in, char *out, size_t out_sz);
int eos_os_quote_win_arg(const char *in, char *out, size_t out_sz) {
    size_t o = 0;
    const char *p;
    if (!in || !out || out_sz == 0) return -1;
#define EOS_QPUT(c) do { if (o + 1 >= out_sz) return -1; out[o++] = (char)(c); } while (0)
    if (in[0] != '\0' && !strpbrk(in, " \t\n\v\"")) {
        size_t n = strlen(in);
        if (n + 1 > out_sz) return -1;
        memcpy(out, in, n + 1);
        return 0;
    }
    EOS_QPUT('"');
    for (p = in; ; p++) {
        size_t slashes = 0;
        while (*p == '\\') { slashes++; p++; }
        if (*p == '\0') {
            while (slashes--) { EOS_QPUT('\\'); EOS_QPUT('\\'); }
            break;
        }
        if (*p == '"') {
            while (slashes--) { EOS_QPUT('\\'); EOS_QPUT('\\'); }
            EOS_QPUT('\\');
        } else {
            while (slashes--) EOS_QPUT('\\');
        }
        EOS_QPUT(*p);
    }
    EOS_QPUT('"');
#undef EOS_QPUT
    out[o] = '\0';
    return 0;
}

/* Run argv[0] with argv, no shell in between. 0 when it exited 0. */
static int run_argv(char *const argv[]) {
#ifdef _WIN32
    /* _spawnvp() joins argv unquoted (see eos_os_quote_win_arg), so every
     * element is quoted first. 8 slots covers every caller in this file. */
    enum { MAX_ARGS = 8 };
    char *quoted[MAX_ARGS + 1];
    size_t n = 0, i;
    intptr_t rc = -1;
    for (; argv[n]; n++) {
        size_t cap;
        if (n == MAX_ARGS) goto out;
        cap = 2 * strlen(argv[n]) + 3;
        quoted[n] = (char *)malloc(cap);
        if (!quoted[n] || eos_os_quote_win_arg(argv[n], quoted[n], cap) != 0) {
            free(quoted[n]);
            goto out;
        }
    }
    quoted[n] = NULL;
    rc = _spawnvp(_P_WAIT, argv[0], (const char *const *)quoted);
out:
    for (i = 0; i < n; i++) free(quoted[i]);
    return (rc == 0) ? 0 : -1;
#else
    pid_t pid;
    int status = 0;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) return -1;
    if (waitpid(pid, &status, 0) != pid) return -1;
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
#endif
}

/* Create dst for writing, owner read/write only. fopen("wb") creates with
 * 0666 masked by umask, so on a permissive umask the installed image would
 * be readable -- and writable -- by every user on the host. The updater is
 * the one that writes the image and the one that reads it back, so 0600 is
 * the right mode; a consumer that needs it wider is a policy of its own. */
static FILE *create_private(const char *dst) {
#ifdef _WIN32
    return fopen(dst, "wb");
#else
    int fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, S_IRUSR | S_IWUSR);
    FILE *f;
    if (fd < 0) return NULL;
    f = fdopen(fd, "wb");
    if (!f) close(fd);
    return f;
#endif
}

/* Copy src to dst byte for byte. 0 on success; dst is not left half-written
 * on a read or write error only in the sense that the error is reported. */
static int copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    FILE *out;
    unsigned char buf[8192];
    size_t n;
    int ok = 1;
    if (!in) return -1;
    out = create_private(dst);
    if (!out) { fclose(in); return -1; }
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { ok = 0; break; }
    }
    if (ferror(in)) ok = 0;
    if (fclose(out) != 0) ok = 0;
    fclose(in);
    return ok ? 0 : -1;
}

int eos_ota_download(EosOtaUpdate *ota) {
    if (!ota || !url_is_fetchable(ota->url)) {
        if (ota) ota->state = EOS_OTA_FAILED;
        return -1;
    }
    ota->state = EOS_OTA_DOWNLOADING;
#ifdef _WIN32
    snprintf(ota->local_path, sizeof(ota->local_path), "%s\\eos_ota_update.bin",
             getenv("TEMP") ? getenv("TEMP") : ".");
    {
        char *const argv[] = { "curl", "-fSL", "-o", ota->local_path, ota->url, NULL };
        if (run_argv(argv) != 0) { ota->state = EOS_OTA_FAILED; return -1; }
    }
#else
    snprintf(ota->local_path, sizeof(ota->local_path), "/tmp/eos_ota_update.bin");
    {
        char *const argv[] = { "wget", "-q", "-O", ota->local_path, ota->url, NULL };
        if (run_argv(argv) != 0) { ota->state = EOS_OTA_FAILED; return -1; }
    }
#endif
    ota->state = EOS_OTA_VERIFYING;
    return 0;
}

int eos_ota_update_verify(EosOtaUpdate *ota) {
    if (!ota) return -1;
    ota->state = EOS_OTA_VERIFYING;
    /* With no expected digest there is nothing to verify against; passing
     * here accepted whatever bytes were downloaded. */
    if (!ota->expected_hash[0]) {
        ota->state = EOS_OTA_FAILED;
        return -1;
    }
    if (eos_sha256_file(ota->local_path, ota->computed_hash) != 0) {
        ota->state = EOS_OTA_FAILED;
        return -1;
    }
    if (strcmp(ota->computed_hash, ota->expected_hash) != 0) {
        ota->state = EOS_OTA_FAILED;
        return -1;
    }
    return 0;
}

int eos_ota_install(EosOtaUpdate *ota, const char *target_path) {
    if (!ota) return -1;
    if (!target_path || !target_path[0] || !ota->local_path[0]) {
        ota->state = EOS_OTA_FAILED;
        return -1;
    }
    ota->state = EOS_OTA_INSTALLING;
    if (copy_file(ota->local_path, target_path) != 0) {
        ota->state = EOS_OTA_FAILED;
        return -1;
    }
    ota->state = EOS_OTA_COMPLETE;
    return 0;
}

int eos_ota_update_rollback(EosOtaUpdate *ota) {
    ota->state = EOS_OTA_ROLLBACK;
    return 0;
}

void eos_ota_dump(const EosOtaUpdate *ota) {
    const char *states[] = {"IDLE","DOWNLOADING","VERIFYING","INSTALLING","COMPLETE","FAILED","ROLLBACK"};
    printf("OTA Update:\n");
    printf("  URL:    %s\n", ota->url);
    printf("  State:  %s\n", states[ota->state]);
    if (ota->computed_hash[0]) printf("  Hash:   %s\n", ota->computed_hash);
}

/* ---- Audit Trail ---- */

static const char *const s_audit_levels[] = {
    "INFO", "WARN", "ERROR", "SECURITY", "BOOT", "UPDATE"
};
#define AUDIT_LEVEL_COUNT (sizeof(s_audit_levels) / sizeof(s_audit_levels[0]))

/* Longest line audit_write_line() makes: sequence, time, level, source,
 * message and the separators, below 400 characters. */
#define AUDIT_LINE_LEN 512

/* A write that was cut off leaves a last line without its newline. A file that
 * cannot be read says nothing about that and counts as whole. */
static int audit_last_line_is_cut(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    int cut = 0;
    if (fseek(fp, -1, SEEK_END) == 0) {
        int c = fgetc(fp);
        cut = c != EOF && c != '\n';
    }
    fclose(fp);
    return cut;
}

/* fopen() would create the log writable by everyone when the umask allows it.
 * Write-only, so a caller that may add to the log but not read it still can. */
static FILE *audit_open_to_append(const char *path) {
#ifdef _WIN32
    return fopen(path, "ab");
#else
    int fd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0644);
    if (fd < 0) return NULL;
    FILE *fp = fdopen(fd, "ab");
    if (!fp) close(fd);
    return fp;
#endif
}

/* Creates the file that will take the place of the log at `path`, with the
 * same owner, group and permissions. NULL if the caller may not write to that
 * log or cannot give the new file its owner and group, and if the log is a
 * link or a device: the rename would replace that and not what is behind it. */
static FILE *audit_open_replacement(const char *tmp_path, const char *path) {
    remove(tmp_path); /* left by a save that was cut off */
#ifdef _WIN32
    (void)path;
    return fopen(tmp_path, "wb");
#else
    struct stat st, made;
    int exists = 0;
    int fd = open(path, O_WRONLY | O_NOFOLLOW);
    if (fd >= 0) {
        exists = fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
        close(fd);
        if (!exists) return NULL;
    } else if (errno != ENOENT) {
        return NULL;
    }

    fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL, exists ? 0600 : 0644);
    if (fd < 0) return NULL;
    FILE *fp = NULL;
    if (!exists ||
        (fstat(fd, &made) == 0 &&
         ((made.st_uid == st.st_uid && made.st_gid == st.st_gid) ||
          fchown(fd, st.st_uid, st.st_gid) == 0) &&
         fchmod(fd, st.st_mode & 0777) == 0))
        fp = fdopen(fd, "wb");
    if (!fp) {
        close(fd);
        remove(tmp_path);
    }
    return fp;
#endif
}

/* Hands the file's content to the storage device. Without this the rename in
 * eos_audit_save() could reach it first, and a power cut leave an empty log. */
static int audit_sync(FILE *fp) {
    if (fflush(fp) != 0) return -1;
#ifdef _WIN32
    return _commit(_fileno(fp));
#else
    return fsync(fileno(fp));
#endif
}

/* The one line format of the log file; audit_parse_line() reads it back:
 *   [sequence] milliseconds LEVEL [source] message
 * The time is turned into digits here because the printf() of newlib-nano,
 * which the Arm toolchain files link, has no 64-bit conversions. */
static void audit_write_line(FILE *fp, const EosAuditEntry *e) {
    char digits[21]; /* UINT64_MAX has 20 */
    char *ms = &digits[sizeof(digits) - 1];
    uint64_t v = e->timestamp;
    *ms = '\0';
    do {
        *--ms = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v != 0);
    fprintf(fp, "[%lu] %s %s [%s] %s\n",
            (unsigned long)e->sequence, ms, s_audit_levels[e->level],
            e->source, e->message);
}

/* Reads digits up to `end` into *out and returns the text after `end`, or
 * NULL. strtoull() would also take blanks, signs and values out of range. */
static const char *audit_parse_number(const char *s, const char *end,
                                      uint64_t max, uint64_t *out) {
    uint64_t v = 0;
    const char *start = s;
    for (; *s >= '0' && *s <= '9'; s++) {
        uint64_t digit = (uint64_t)(*s - '0');
        if (v > (max - digit) / 10) return NULL;
        v = v * 10 + digit;
    }
    if (s == start || strncmp(s, end, strlen(end)) != 0) return NULL;
    *out = v;
    return s + strlen(end);
}

static int audit_parse_line(const char *line, EosAuditEntry *e) {
    uint64_t sequence, timestamp;
    size_t level, len;
    memset(e, 0, sizeof(*e));

    if (*line++ != '[') return -1;
    /* The last number is refused: no sequence could follow it. */
    line = audit_parse_number(line, "] ", UINT32_MAX - 1, &sequence);
    if (!line) return -1;
    line = audit_parse_number(line, " ", UINT64_MAX, &timestamp);
    if (!line) return -1;

    for (level = 0; level < AUDIT_LEVEL_COUNT; level++) {
        len = strlen(s_audit_levels[level]);
        if (strncmp(line, s_audit_levels[level], len) == 0 &&
            strncmp(line + len, " [", 2) == 0) break;
    }
    if (level == AUDIT_LEVEL_COUNT) return -1;
    line += len + 2;

    const char *close = strstr(line, "] ");
    if (!close || (size_t)(close - line) >= sizeof(e->source)) return -1;
    memcpy(e->source, line, (size_t)(close - line));
    line = close + 2;

    len = strlen(line);
    if (len >= sizeof(e->message)) return -1;
    memcpy(e->message, line, len);

    e->sequence = (uint32_t)sequence;
    e->timestamp = timestamp;
    e->level = (EosAuditLevel)level;
    return 0;
}

/* Reads one line without its newline. Returns 1 for a line, 0 at the end of
 * the file, and -1 for a line that cannot be an entry: too long, holding a
 * NUL, or cut off by the end of the file (a write that was interrupted). */
static int audit_read_line(FILE *fp, char *buf, size_t size) {
    size_t n = 0;
    int bad = 0;
    int c;
    while ((c = fgetc(fp)) != EOF && c != '\n') {
        if (c == '\0' || n + 1 >= size) bad = 1;
        else buf[n++] = (char)c;
    }
    buf[n] = '\0';
    if (c == EOF) return (n == 0 && !bad) ? 0 : -1;
    return bad ? -1 : 1;
}

void eos_audit_init(EosAuditLog *log, const char *path) {
    memset(log, 0, sizeof(*log));
    if (path) {
        strncpy(log->log_path, path, sizeof(log->log_path) - 1);
        log->persist = 1;
        /* Whatever the file holds is not in memory yet: save() must not
         * replace it. A file that cannot be opened counts as holding some. */
        FILE *fp = fopen(log->log_path, "rb");
        if (fp) {
            log->unread = fgetc(fp) != EOF || ferror(fp);
            fclose(fp);
        } else {
            log->unread = errno != ENOENT;
        }
    }
}

int eos_audit_record(EosAuditLog *log, EosAuditLevel level,
                     const char *source, const char *message) {
    int idx;
    if (log->count < EOS_AUDIT_MAX_ENTRIES) {
        idx = log->count++;
    } else {
        idx = log->head;
        log->head = (log->head + 1) % EOS_AUDIT_MAX_ENTRIES;
    }

    EosAuditEntry *e = &log->entries[idx];
    e->timestamp = get_timestamp_ms();
    e->level = level;
    e->sequence = log->next_seq++;
    strncpy(e->source, source, sizeof(e->source) - 1);
    strncpy(e->message, message, sizeof(e->message) - 1);

    if (log->persist && log->log_path[0]) {
        /* After a cut-off line, start one of our own, or this entry becomes
         * the tail of that one. */
        int cut = audit_last_line_is_cut(log->log_path);
        FILE *fp = audit_open_to_append(log->log_path);
        if (fp) {
            if (cut) fputc('\n', fp);
            audit_write_line(fp, e);
            fclose(fp);
        }
    }
    return 0;
}

int eos_audit_save(const EosAuditLog *log) {
    char tmp_path[sizeof(log->log_path) + 4];
    int failed;

    if (!log->log_path[0]) return -1;
    if (log->unread) return -1;

    /* Written next to the log and then put in its place: a full disk or a
     * power cut in the middle must not cost the entries already there. */
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", log->log_path);
    FILE *fp = audit_open_replacement(tmp_path, log->log_path);
    if (!fp) return -1;
    for (int i = 0; i < log->count; i++) {
        int idx = (log->head + i) % EOS_AUDIT_MAX_ENTRIES;
        audit_write_line(fp, &log->entries[idx]);
    }
    failed = ferror(fp) || audit_sync(fp) != 0;
    if (fclose(fp) != 0) failed = 1;
    if (!failed) {
#ifdef _WIN32
        failed = !MoveFileExA(tmp_path, log->log_path,
                              MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
        failed = rename(tmp_path, log->log_path) != 0;
#endif
    }
    if (failed) {
        remove(tmp_path);
        return -1;
    }
    return 0;
}

int eos_audit_load(EosAuditLog *log) {
    char line[AUDIT_LINE_LEN];
    int got, complete = 1;
    int next = 0; /* where the next entry goes: the oldest once it is full */

    if (!log->log_path[0] || log->count > 0) return -1;
    FILE *fp = fopen(log->log_path, "rb");
    if (!fp) {
        /* No file yet, as on a first start, is an empty log. */
        if (errno != ENOENT) return -1;
        log->unread = 0;
        return 0;
    }

    while ((got = audit_read_line(fp, line, sizeof(line))) != 0) {
        EosAuditEntry e;
        if (got < 0 || audit_parse_line(line, &e) != 0) {
            complete = 0;
            continue;
        }
        log->entries[next] = e;
        next = (next + 1) % EOS_AUDIT_MAX_ENTRIES;
        if (log->count < EOS_AUDIT_MAX_ENTRIES) log->count++;
        /* Highest, not last: files written before a restart was handled
         * start again at 0 in the middle. */
        if (e.sequence >= log->next_seq) log->next_seq = e.sequence + 1;
    }
    if (ferror(fp)) complete = 0;
    fclose(fp);

    if (log->count == EOS_AUDIT_MAX_ENTRIES) log->head = next;
    log->unread = !complete;
    return complete ? 0 : -1;
}

void eos_audit_dump(const EosAuditLog *log, int last_n) {
    int start = (last_n > 0 && last_n < log->count) ? log->count - last_n : 0;
    printf("Audit Log (%d entries):\n", log->count);
    for (int i = start; i < log->count; i++) {
        int idx = (log->head + i) % EOS_AUDIT_MAX_ENTRIES;
        const EosAuditEntry *e = &log->entries[idx];
        printf("  [%u] %s [%s] %s\n",
               e->sequence, s_audit_levels[e->level], e->source, e->message);
    }
}

/* ---- Secure Storage ---- */

void eos_storage_init(EosSecureStorage *ss, const char *path) {
    memset(ss, 0, sizeof(*ss));
    if (path) strncpy(ss->store_path, path, sizeof(ss->store_path) - 1);
}

int eos_storage_set(EosSecureStorage *ss, const char *key,
                    const void *value, size_t len) {
    if (len > EOS_STORAGE_MAX_VALUE) return -1;
    /* A key that does not fit would be stored truncated: get() and delete()
     * with the same key would then miss it, and every further set() would
     * add another copy. Refuse it instead. */
    if (strlen(key) >= sizeof(ss->items[0].key)) return -1;

    /* Update existing */
    for (int i = 0; i < ss->count; i++) {
        if (strcmp(ss->items[i].key, key) == 0) {
            memcpy(ss->items[i].value, value, len);
            ss->items[i].value_len = len;
            /* Nothing is ever encrypted (see eos_storage_set_encryption):
             * never stamp a stored value as encrypted. */
            ss->items[i].encrypted = 0;
            return 0;
        }
    }

    if (ss->count >= EOS_STORAGE_MAX_ITEMS) return -1;
    EosStorageItem *item = &ss->items[ss->count];
    strncpy(item->key, key, sizeof(item->key) - 1);
    item->key[sizeof(item->key) - 1] = '\0';
    memcpy(item->value, value, len);
    item->value_len = len;
    /* No encryption is performed: always 0, never the (false) enabled flag. */
    item->encrypted = 0;
    ss->count++;
    return 0;
}

int eos_storage_get(const EosSecureStorage *ss, const char *key,
                    void *value, size_t *len) {
    for (int i = 0; i < ss->count; i++) {
        if (strcmp(ss->items[i].key, key) == 0) {
            if (*len < ss->items[i].value_len) return -1;
            memcpy(value, ss->items[i].value, ss->items[i].value_len);
            *len = ss->items[i].value_len;
            return 0;
        }
    }
    return -1;
}

int eos_storage_delete(EosSecureStorage *ss, const char *key) {
    for (int i = 0; i < ss->count; i++) {
        if (strcmp(ss->items[i].key, key) == 0) {
            memmove(&ss->items[i], &ss->items[i+1],
                    sizeof(EosStorageItem) * (size_t)(ss->count - i - 1));
            ss->count--;
            return 0;
        }
    }
    return -1;
}

int eos_storage_save(const EosSecureStorage *ss) {
    if (!ss->store_path[0]) return -1;
    /* Fail closed: if encryption was ever requested, refuse to write
     * cleartext to disk rather than persist values under a false
     * guarantee. eos_storage_set_encryption() sets this flag precisely so
     * that a caller which ignores its -1 still cannot persist cleartext. */
    if (ss->encryption_enabled) return -1;
    FILE *fp = fopen(ss->store_path, "wb");
    if (!fp) return -1;
    fwrite(&ss->count, sizeof(int), 1, fp);
    for (int i = 0; i < ss->count; i++) {
        fwrite(&ss->items[i], sizeof(EosStorageItem), 1, fp);
    }
    fclose(fp);
    return 0;
}

int eos_storage_load(EosSecureStorage *ss) {
    if (!ss->store_path[0]) return -1;
    FILE *fp = fopen(ss->store_path, "rb");
    if (!fp) return -1;
    /* The file is external input. A negative count passed the old clamp and
     * made the next eos_storage_set() write to items[-1]; an oversized
     * value_len or unterminated key made get() read past the item. Reject
     * the whole file rather than load part of it. */
    int count = 0;
    int ok = fread(&count, sizeof(int), 1, fp) == 1 &&
             count >= 0 && count <= EOS_STORAGE_MAX_ITEMS;
    for (int i = 0; ok && i < count; i++) {
        EosStorageItem *item = &ss->items[i];
        ok = fread(item, sizeof(*item), 1, fp) == 1 &&
             item->value_len <= EOS_STORAGE_MAX_VALUE &&
             memchr(item->key, '\0', sizeof(item->key)) != NULL;
        /* Stores written before the fix may carry the false "encrypted"
         * flag on cleartext values; drop it on load so in-memory state
         * never claims encryption that did not happen. */
        if (ok) item->encrypted = 0;
    }
    fclose(fp);
    ss->count = ok ? count : 0;
    return ok ? 0 : -1;
}

/* Encryption is NOT implemented: there is no cipher behind this API and
 * the key was never read anywhere, so enabling it used to report success
 * while values were stored -- and dumped as "(encrypted)" -- in cleartext.
 * Fail closed instead: record that encryption was requested, seal the
 * store against further writes to disk, and return -1. The key is NOT
 * copied: keeping a key that protects nothing would only preserve the
 * illusion.
 *
 * Recording the request is what makes this fail CLOSED. Returning -1
 * alone does not: a caller that ignores the return value would go on to
 * set() and save(), and eos_storage_save()'s guard -- which reads this
 * very flag -- would never fire, putting the cleartext on disk under a
 * request for encryption. (eos #351) */
int eos_storage_set_encryption(EosSecureStorage *ss, const uint8_t key[32]) {
    (void)key;
    if (!ss) return -1;
    ss->encryption_enabled = 1;
    return -1;
}

void eos_storage_dump(const EosSecureStorage *ss) {
    printf("Secure Storage: %s (%d items)\n", ss->store_path, ss->count);
    for (int i = 0; i < ss->count; i++) {
        /* Values are stored unencrypted: never print "(encrypted)". */
        printf("  [%s] %zu bytes\n",
               ss->items[i].key, ss->items[i].value_len);
    }
}

/* ---- Integrity Check ---- */

int eos_integrity_check_sha256(const char *path, const char *expected_hash,
                               EosIntegrityResult *result) {
    memset(result, 0, sizeof(*result));
    strncpy(result->path, path, sizeof(result->path) - 1);
    strncpy(result->expected_sha256, expected_hash, sizeof(result->expected_sha256) - 1);

    if (eos_sha256_file(path, result->computed_sha256) != 0) {
        result->sha256_ok = 0;
        return -1;
    }

    result->sha256_ok = (strcmp(result->computed_sha256, expected_hash) == 0);
    return result->sha256_ok ? 0 : -1;
}

int eos_integrity_check_crc32(const char *path, uint32_t expected_crc,
                              EosIntegrityResult *result) {
    memset(result, 0, sizeof(*result));
    strncpy(result->path, path, sizeof(result->path) - 1);
    result->expected_crc32 = expected_crc;

    /* A file that cannot be read is not a file that matched. eos_crc32_file()
     * returns 0 on a failed read, which is also the CRC of an empty file, so
     * comparing its result directly let a missing file pass whenever the
     * caller expected a CRC of 0. eos_integrity_check_sha256() above already
     * treats an unreadable file as a failure. */
    if (eos_crc32_file_ex(path, &result->computed_crc32) != 0) {
        result->crc32_ok = 0;
        return -1;
    }

    result->crc32_ok = (result->computed_crc32 == expected_crc);
    return result->crc32_ok ? 0 : -1;
}

void eos_integrity_dump(const EosIntegrityResult *result) {
    printf("Integrity Check: %s\n", result->path);
    if (result->expected_sha256[0]) {
        printf("  SHA-256: %s (%s)\n", result->computed_sha256,
               result->sha256_ok ? "OK" : "MISMATCH");
    }
    if (result->expected_crc32) {
        printf("  CRC-32:  0x%08x (%s)\n", result->computed_crc32,
               result->crc32_ok ? "OK" : "MISMATCH");
    }
}
