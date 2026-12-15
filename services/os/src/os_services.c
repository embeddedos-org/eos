// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/os_services.h"
#include "eos/crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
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

/* Copy all of in to out. 0 on success. */
static int copy_stream(FILE *in, FILE *out) {
    unsigned char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) return -1;
    }
    return ferror(in) ? -1 : 0;
}

/* Install src at dst only if its bytes hash to expected_hex.
 *
 * Verify and install used to open the downloaded file once each, by name:
 * whatever was at local_path when install ran was copied, whether or not it
 * was the file verify had hashed, and install did not need verify to have
 * run at all. Here src is read once, and the digest is taken over exactly
 * the bytes read, as they are copied into an anonymous temporary file --
 * tmpfile() has no name anyone else can open, swap or link, and is deleted
 * on close. Only once that digest matches is the private copy written to
 * dst, so a mismatching image, or one swapped after verify, never reaches
 * dst at all.
 *
 * dst is then written in place, as before: a device node, a symlinked slot,
 * or an existing file's mode and owner are treated exactly as they were.
 * As before, a write that fails partway leaves dst partly written.
 *
 * computed_hex receives the digest of what was read (65 bytes). */
static int install_verified(const char *src, const char *dst,
                            const char *expected_hex, char *computed_hex) {
    FILE *in;
    FILE *tmp;
    FILE *out;
    EosSha256 ctx;
    uint8_t digest[EOS_SHA256_DIGEST_SIZE];
    unsigned char buf[8192];
    size_t n;
    int ok = 1;

    computed_hex[0] = '\0';
    in = fopen(src, "rb");
    if (!in) return -1;
    tmp = tmpfile();
    if (!tmp) { fclose(in); return -1; }

    eos_sha256_init(&ctx);
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        eos_sha256_update(&ctx, buf, n);
        if (fwrite(buf, 1, n, tmp) != n) { ok = 0; break; }
    }
    if (ferror(in)) ok = 0;
    fclose(in);
    if (ok && fflush(tmp) != 0) ok = 0;

    if (ok) {
        eos_sha256_final(&ctx, digest);
        eos_sha256_hex(digest, computed_hex);
        ok = (strcmp(computed_hex, expected_hex) == 0);
    }
    if (ok) {
        rewind(tmp);
        out = create_private(dst);
        if (!out) {
            ok = 0;
        } else {
            if (copy_stream(tmp, out) != 0) ok = 0;
            if (fclose(out) != 0) ok = 0;
        }
    }
    fclose(tmp);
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
    /* A fixed name in /tmp let any local user get there first: a symlink
     * planted at it sent the download wherever it pointed, and a file of
     * their own planted there stayed theirs to rewrite after verify. mkstemp
     * makes a fresh, unguessable name, created 0600 by this process, which
     * the downloader then writes in place. */
    {
        int fd;
        snprintf(ota->local_path, sizeof(ota->local_path), "/tmp/eos_ota_XXXXXX");
        fd = mkstemp(ota->local_path);
        if (fd < 0) { ota->state = EOS_OTA_FAILED; return -1; }
        close(fd);
    }
    {
        char *const argv[] = { "wget", "-q", "-O", ota->local_path, ota->url, NULL };
        if (run_argv(argv) != 0) {
            remove(ota->local_path);
            ota->state = EOS_OTA_FAILED;
            return -1;
        }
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

/* Install checks the digest itself, over the bytes it installs, rather than
 * trusting that verify was called and that local_path still holds what it
 * hashed. With no expected digest there is nothing to install against. */
int eos_ota_install(EosOtaUpdate *ota, const char *target_path) {
    if (!ota) return -1;
    if (!target_path || !target_path[0] || !ota->local_path[0] ||
        !ota->expected_hash[0]) {
        ota->state = EOS_OTA_FAILED;
        return -1;
    }
    ota->state = EOS_OTA_INSTALLING;
    if (install_verified(ota->local_path, target_path, ota->expected_hash,
                         ota->computed_hash) != 0) {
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

void eos_audit_init(EosAuditLog *log, const char *path) {
    memset(log, 0, sizeof(*log));
    if (path) {
        strncpy(log->log_path, path, sizeof(log->log_path) - 1);
        log->persist = 1;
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
        FILE *fp = fopen(log->log_path, "a");
        if (fp) {
            const char *lvl_str[] = {"INFO","WARN","ERROR","SECURITY","BOOT","UPDATE"};
            fprintf(fp, "[%u] %s [%s] %s: %s\n",
                    e->sequence, "(timestamp)", lvl_str[e->level], e->source, e->message);
            fclose(fp);
        }
    }
    return 0;
}

int eos_audit_save(const EosAuditLog *log) {
    if (!log->log_path[0]) return -1;
    FILE *fp = fopen(log->log_path, "w");
    if (!fp) return -1;
    const char *lvl_str[] = {"INFO","WARN","ERROR","SECURITY","BOOT","UPDATE"};
    for (int i = 0; i < log->count; i++) {
        int idx = (log->head + i) % EOS_AUDIT_MAX_ENTRIES;
        const EosAuditEntry *e = &log->entries[idx];
        fprintf(fp, "[%u] %s [%s] %s\n",
                e->sequence, lvl_str[e->level], e->source, e->message);
    }
    fclose(fp);
    return 0;
}

int eos_audit_load(EosAuditLog *log) {
    (void)log;
    return 0;
}

void eos_audit_dump(const EosAuditLog *log, int last_n) {
    const char *lvl_str[] = {"INFO","WARN","ERROR","SECURITY","BOOT","UPDATE"};
    int start = (last_n > 0 && last_n < log->count) ? log->count - last_n : 0;
    printf("Audit Log (%d entries):\n", log->count);
    for (int i = start; i < log->count; i++) {
        int idx = (log->head + i) % EOS_AUDIT_MAX_ENTRIES;
        const EosAuditEntry *e = &log->entries[idx];
        printf("  [%u] %s [%s] %s\n",
               e->sequence, lvl_str[e->level], e->source, e->message);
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
            return 0;
        }
    }

    if (ss->count >= EOS_STORAGE_MAX_ITEMS) return -1;
    EosStorageItem *item = &ss->items[ss->count];
    strncpy(item->key, key, sizeof(item->key) - 1);
    item->key[sizeof(item->key) - 1] = '\0';
    memcpy(item->value, value, len);
    item->value_len = len;
    item->encrypted = ss->encryption_enabled;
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
            /* The shift leaves a copy of the last item in the vacated
             * slot: a deleted secret would still be in memory, and in the
             * next save of a struct dumped whole. Clear it. */
            memset(&ss->items[ss->count], 0, sizeof(EosStorageItem));
            return 0;
        }
    }
    return -1;
}

int eos_storage_save(const EosSecureStorage *ss) {
    if (!ss->store_path[0]) return -1;
    /* The store holds secret values as written, so it is created owner
     * read/write only rather than 0666 & ~umask, which on the usual 022
     * umask left every stored value readable by every local user. */
    FILE *fp = create_private(ss->store_path);
    if (!fp) return -1;
#ifndef _WIN32
    /* The open's mode applies only when it creates the file: a store an
     * earlier version left 0644 would stay 0644. Tighten it before any
     * secret is written to it. */
    if (fchmod(fileno(fp), S_IRUSR | S_IWUSR) != 0) {
        fclose(fp);
        return -1;
    }
#endif
    int ok = (fwrite(&ss->count, sizeof(int), 1, fp) == 1);
    for (int i = 0; ok && i < ss->count; i++) {
        ok = (fwrite(&ss->items[i], sizeof(EosStorageItem), 1, fp) == 1);
    }
    /* A short write or a failed flush left a truncated store behind while
     * returning 0, and the next load then rejected the whole file. */
    if (fclose(fp) != 0) ok = 0;
    return ok ? 0 : -1;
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
    }
    fclose(fp);
    ss->count = ok ? count : 0;
    return ok ? 0 : -1;
}

void eos_storage_set_encryption(EosSecureStorage *ss, const uint8_t key[32]) {
    memcpy(ss->encryption_key, key, 32);
    ss->encryption_enabled = 1;
}

void eos_storage_dump(const EosSecureStorage *ss) {
    printf("Secure Storage: %s (%d items)\n", ss->store_path, ss->count);
    for (int i = 0; i < ss->count; i++) {
        printf("  [%s] %zu bytes %s\n",
               ss->items[i].key, ss->items[i].value_len,
               ss->items[i].encrypted ? "(encrypted)" : "");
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
