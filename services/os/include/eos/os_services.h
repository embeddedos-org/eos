// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file os_services.h
 * @brief EoS Enhanced OS Services
 *
 * Runtime services for embedded targets: watchdog management,
 * OTA firmware updates, audit trail logging, secure storage,
 * and image/file integrity verification.
 */

#ifndef EOS_OS_SERVICES_H
#define EOS_OS_SERVICES_H

#include <stdint.h>
#include <stddef.h>

/* ---- Watchdog Management ---- */

typedef enum {
    EOS_WDG_DISABLED,
    EOS_WDG_RUNNING,
    EOS_WDG_EXPIRED,
    EOS_WDG_PAUSED
} EosWatchdogState;

typedef struct {
    uint32_t timeout_ms;
    uint32_t kick_interval_ms;
    EosWatchdogState state;
    /* last_kick and start_time are milliseconds from a monotonic clock with
     * an unspecified origin -- not Unix epoch milliseconds, and not a date.
     * Only differences between them are meaningful. Do not format either as
     * a time or compare it with a wall-clock timestamp; the origin is the
     * boot or process start of whichever clock the platform provides. */
    uint64_t last_kick;
    uint64_t start_time;
    int auto_reboot;
    void (*callback)(void *user_data);
    void *user_data;
} EosWatchdog;

void eos_watchdog_init(EosWatchdog *wd, uint32_t timeout_ms);
int  eos_watchdog_start(EosWatchdog *wd);
int  eos_watchdog_kick(EosWatchdog *wd);
int  eos_watchdog_stop(EosWatchdog *wd);
int  eos_watchdog_check(EosWatchdog *wd);
void eos_watchdog_set_callback(EosWatchdog *wd, void (*cb)(void *), void *data);
void eos_watchdog_dump(const EosWatchdog *wd);

/* ---- OTA Update Service ---- */

typedef enum {
    EOS_OTA_IDLE,
    EOS_OTA_DOWNLOADING,
    EOS_OTA_VERIFYING,
    EOS_OTA_INSTALLING,
    EOS_OTA_COMPLETE,
    EOS_OTA_FAILED,
    EOS_OTA_ROLLBACK
} EosOtaState;

typedef struct {
    char url[1024];
    char local_path[512];
    char expected_hash[129];
    char computed_hash[129];
    char current_version[128];
    char target_version[128];
    EosOtaState state;
    size_t total_bytes;
    size_t downloaded_bytes;
    int verify_signature;
    char sig_url[1024];
    char pubkey_path[512];
} EosOtaUpdate;

/* File-based updater. init/verify/rollback carry an _update_ infix because
 * eos/ota.h owns eos_ota_init(), eos_ota_verify() and eos_ota_rollback() for
 * the A/B slot service; both headers must be includable together. */
void eos_ota_update_init(EosOtaUpdate *ota);
int  eos_ota_set_source(EosOtaUpdate *ota, const char *url,
                        const char *expected_hash);
int  eos_ota_download(EosOtaUpdate *ota);
int  eos_ota_update_verify(EosOtaUpdate *ota);
int  eos_ota_install(EosOtaUpdate *ota, const char *target_path);
int  eos_ota_update_rollback(EosOtaUpdate *ota);
void eos_ota_dump(const EosOtaUpdate *ota);

/* ---- Audit Trail ---- */

#define EOS_AUDIT_MAX_ENTRIES 256
#define EOS_AUDIT_MSG_LEN     256

typedef enum {
    EOS_AUDIT_INFO,
    EOS_AUDIT_WARN,
    EOS_AUDIT_ERROR,
    EOS_AUDIT_SECURITY,
    EOS_AUDIT_BOOT,
    EOS_AUDIT_UPDATE
} EosAuditLevel;

typedef struct {
    uint64_t timestamp;
    EosAuditLevel level;
    char source[64];
    char message[EOS_AUDIT_MSG_LEN];
    uint32_t sequence;
} EosAuditEntry;

typedef struct {
    EosAuditEntry entries[EOS_AUDIT_MAX_ENTRIES];
    int count;
    int head;
    uint32_t next_seq;
    char log_path[512];
    int persist;
    int unread; /* the file may hold lines that load has not read */
} EosAuditLog;

/* Start: init, then load, then record. Without load the sequence starts at 0
 * again and save refuses to replace the file.
 *
 * File format, one entry per line: [sequence] milliseconds LEVEL [source] message */
void eos_audit_init(EosAuditLog *log, const char *path);
int  eos_audit_record(EosAuditLog *log, EosAuditLevel level,
                      const char *source, const char *message);

/* Replaces the file with the entries in memory, at most the newest
 * EOS_AUDIT_MAX_ENTRIES; older ones are dropped. Returns -1 and leaves the file
 * alone when it holds lines load has not read or the new one cannot be written.
 * Writes "<path>.tmp" and renames it, so the directory must be writable. Also
 * refuses if the log is not a regular file (a symbolic link, a device), or if
 * the new file cannot be given its owner and group. */
int  eos_audit_save(const EosAuditLog *log);

/* Reads the newest entries back and continues the sequence. Call it once,
 * before the first record. Returns 0 when the whole file was read or there is
 * no file yet, and -1 when there is no path, the log already has entries, the
 * file cannot be read, or a line in it is not an entry. In the last case the
 * other entries are loaded, record keeps appending, and save keeps refusing. */
int  eos_audit_load(EosAuditLog *log);
void eos_audit_dump(const EosAuditLog *log, int last_n);

/* ---- Secure Storage ---- */

#define EOS_STORAGE_MAX_ITEMS 64
#define EOS_STORAGE_MAX_VALUE 1024

typedef struct {
    char key[128];
    uint8_t value[EOS_STORAGE_MAX_VALUE];
    size_t value_len;
    /* Reserved, always 0: no encryption is performed on stored values
     * (see eos_storage_set_encryption). Retained so the on-disk layout
     * of stores written by earlier versions still loads. */
    int encrypted;
} EosStorageItem;

typedef struct {
    EosStorageItem items[EOS_STORAGE_MAX_ITEMS];
    int count;
    char store_path[512];
    /* 0 normally. Set to 1 by eos_storage_set_encryption() to record that
     * encryption was requested and is unavailable; while it is set,
     * eos_storage_save() refuses to write. It never means "values are
     * encrypted" -- no value is ever encrypted (see
     * eos_storage_set_encryption). */
    int encryption_enabled;
    /* Reserved, unused: no key is ever stored. Retained for ABI
     * compatibility. */
    uint8_t encryption_key[32];
} EosSecureStorage;

void eos_storage_init(EosSecureStorage *ss, const char *path);
int  eos_storage_set(EosSecureStorage *ss, const char *key,
                     const void *value, size_t len);
int  eos_storage_get(const EosSecureStorage *ss, const char *key,
                     void *value, size_t *len);
int  eos_storage_delete(EosSecureStorage *ss, const char *key);
int  eos_storage_save(const EosSecureStorage *ss);
int  eos_storage_load(EosSecureStorage *ss);
/**
 * @brief Request encryption of stored values. NOT IMPLEMENTED -- fails closed.
 *
 * Secure storage stores values in cleartext; there is no cipher behind this
 * API. Rather than report success for encryption that never happens, this
 * call always fails AND seals the store: it sets @c ss->encryption_enabled,
 * after which eos_storage_save() returns -1 and writes nothing. A caller
 * that ignores the return value therefore still cannot put cleartext on disk
 * under a request for encryption. @p key is never copied or stored.
 *
 * To use the store for non-secret data after a failed request, clear
 * @c ss->encryption_enabled yourself -- an explicit acknowledgement that the
 * values are not protected. Do not store secrets in secure storage until
 * at-rest encryption lands. (eos #351)
 *
 * @param ss  Storage handle, initialised by eos_storage_init(). NULL is
 *            rejected.
 * @param key 32-byte key. Ignored: not read, not copied, not retained.
 * @return Always -1 (encryption unimplemented). Never returns 0.
 *
 * Example (run against this header; output shown below):
 * @code
 * EosSecureStorage ss;
 * uint8_t key[32];
 * memset(key, 0xAB, sizeof key);
 * eos_storage_init(&ss, "/tmp/store.bin");
 *
 * int rc = eos_storage_set_encryption(&ss, key);   // rc  == -1
 * eos_storage_set(&ss, "pw", "s3cret", 6);         //     ==  0 (in memory)
 * int saved = eos_storage_save(&ss);               // saved == -1, no file
 *
 * printf("rc=%d saved=%d\n", rc, saved);           // prints: rc=-1 saved=-1
 * @endcode
 */
int  eos_storage_set_encryption(EosSecureStorage *ss,
                                const uint8_t key[32]);
void eos_storage_dump(const EosSecureStorage *ss);

/* ---- Integrity Check ---- */

typedef struct {
    char path[512];
    char expected_sha256[65];
    char computed_sha256[65];
    uint32_t expected_crc32;
    uint32_t computed_crc32;
    int sha256_ok;
    int crc32_ok;
} EosIntegrityResult;

int eos_integrity_check_sha256(const char *path, const char *expected_hash,
                               EosIntegrityResult *result);
int eos_integrity_check_crc32(const char *path, uint32_t expected_crc,
                              EosIntegrityResult *result);
void eos_integrity_dump(const EosIntegrityResult *result);

#endif /* EOS_OS_SERVICES_H */
