// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include "eos/filesystem.h"

static void test_fs_init(void) {
    assert(eos_fs_init(NULL) == 0);
    eos_fs_stat_t st;
    (void)st;
    assert(eos_fs_stat(&st) == 0);
    assert(st.free_bytes > 0);
    eos_fs_deinit();
    printf("[PASS] fs init\n");
}

static void test_fs_write_read(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/test.txt", EOS_O_CREATE | EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    const char *data = "Hello EoS!";
    int n = eos_fs_write(fd, data, strlen(data));
    assert(n == (int)strlen(data));
    eos_fs_close(fd);
    fd = eos_fs_open("/test.txt", EOS_O_READ);
    assert(fd != EOS_FILE_INVALID);
    char buf[64] = {0};
    n = eos_fs_read(fd, buf, sizeof(buf));
    assert(n == (int)strlen(data));
    assert(strcmp(buf, data) == 0);
    eos_fs_close(fd);
    eos_fs_deinit();
    printf("[PASS] fs write/read\n");
}

static void test_fs_append_uses_current_end(void) {
    eos_fs_init(NULL);
    eos_file_t first = eos_fs_open("/append.txt", EOS_O_CREATE | EOS_O_APPEND | EOS_O_WRITE);
    eos_file_t second = eos_fs_open("/append.txt", EOS_O_APPEND | EOS_O_WRITE);
    assert(first != EOS_FILE_INVALID);
    assert(second != EOS_FILE_INVALID);
    assert(eos_fs_write(first, "A", 1) == 1);
    assert(eos_fs_write(second, "B", 1) == 1);
    assert(eos_fs_close(first) == 0);
    assert(eos_fs_close(second) == 0);

    eos_file_t reader = eos_fs_open("/append.txt", EOS_O_READ);
    char contents[3] = {0};
    assert(reader != EOS_FILE_INVALID);
    assert(eos_fs_read(reader, contents, sizeof(contents)) == 2);
    assert(strcmp(contents, "AB") == 0);
    assert(eos_fs_close(reader) == 0);
    eos_fs_deinit();
    printf("[PASS] fs append uses current end\n");
}

static void test_fs_seek(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/s.txt", EOS_O_CREATE | EOS_O_READ | EOS_O_WRITE);
    eos_fs_write(fd, "ABCDEFGH", 8);
    eos_fs_seek(fd, 4, EOS_SEEK_SET);
    uint32_t pos; eos_fs_tell(fd, &pos);
    assert(pos == 4);
    char buf[4]; eos_fs_read(fd, buf, 4);
    assert(memcmp(buf, "EFGH", 4) == 0);
    assert(eos_fs_seek(fd, 1, EOS_SEEK_SET) == 0);
    assert(eos_fs_seek(fd, INT32_MAX, EOS_SEEK_CUR) == 0);
    assert(eos_fs_tell(fd, &pos) == 0);
    assert(pos == 4096);
    eos_fs_close(fd);
    eos_fs_deinit();
    printf("[PASS] fs seek\n");
}

static void test_fs_truncate(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/t.txt", EOS_O_CREATE | EOS_O_WRITE);
    eos_fs_write(fd, "1234567890", 10);
    eos_fs_truncate(fd, 5);
    uint32_t pos; eos_fs_tell(fd, &pos);
    assert(pos == 5);
    eos_fs_close(fd);
    eos_fs_deinit();
    printf("[PASS] fs truncate\n");
}

/* Growing a truncated file must not make discarded contents readable again. */
static void test_fs_truncate_growth_zero_fills_stale_bytes(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/secret", EOS_O_CREATE | EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_write(fd, "secret", 6) == 6);
    assert(eos_fs_close(fd) == 0);

    fd = eos_fs_open("/secret", EOS_O_TRUNC | EOS_O_READ | EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_truncate(fd, 6) == 0);
    assert(eos_fs_seek(fd, 0, EOS_SEEK_SET) == 0);

    uint8_t buf[6] = {1, 1, 1, 1, 1, 1};
    static const uint8_t zeros[6] = {0};
    assert(eos_fs_read(fd, buf, sizeof(buf)) == (int)sizeof(buf));
    assert(memcmp(buf, zeros, sizeof(buf)) == 0);
    assert(eos_fs_close(fd) == 0);
    eos_fs_deinit();
    printf("[PASS] fs truncate growth zero-fills stale bytes\n");
}

/* A sparse write has the same zero-fill requirement for its unwritten gap. */
static void test_fs_sparse_write_zero_fills_gap(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/sparse", EOS_O_CREATE | EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_write(fd, "secret", 6) == 6);
    assert(eos_fs_close(fd) == 0);

    fd = eos_fs_open("/sparse", EOS_O_TRUNC | EOS_O_READ | EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_seek(fd, 4, EOS_SEEK_SET) == 0);
    assert(eos_fs_write(fd, "X", 1) == 1);
    assert(eos_fs_seek(fd, 0, EOS_SEEK_SET) == 0);

    uint8_t buf[5] = {1, 1, 1, 1, 1};
    static const uint8_t expected[5] = {0, 0, 0, 0, 'X'};
    assert(eos_fs_read(fd, buf, sizeof(buf)) == (int)sizeof(buf));
    assert(memcmp(buf, expected, sizeof(buf)) == 0);
    assert(eos_fs_close(fd) == 0);
    eos_fs_deinit();
    printf("[PASS] fs sparse write zero-fills gap\n");
}

static void test_fs_dir(void) {
    eos_fs_init(NULL);
    assert(eos_fs_mkdir("/data") == 0);
    assert(eos_fs_exists("/data"));
    eos_file_t fd = eos_fs_open("/f1.txt", EOS_O_CREATE | EOS_O_WRITE);
    eos_fs_close(fd);
    assert(eos_fs_exists("/f1.txt"));
    eos_dir_t dir = eos_fs_opendir("/");
    assert(dir != EOS_DIR_INVALID);
    eos_dirent_t entry; int count = 0;
    while (eos_fs_readdir(dir, &entry) == 0) count++;
    eos_fs_closedir(dir);
    assert(count >= 2);
    eos_fs_deinit();
    printf("[PASS] fs dir\n");
}

static void test_fs_remove_rename(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/rm.txt", EOS_O_CREATE | EOS_O_WRITE);
    eos_fs_write(fd, "x", 1);
    eos_fs_close(fd);
    assert(eos_fs_exists("/rm.txt"));
    assert(eos_fs_rename("/rm.txt", "/renamed.txt") == 0);
    assert(!eos_fs_exists("/rm.txt"));
    assert(eos_fs_exists("/renamed.txt"));
    assert(eos_fs_remove("/renamed.txt") == 0);
    assert(!eos_fs_exists("/renamed.txt"));

    /* The root directory cannot be removed, renamed, or replaced. Removing
     * it freed inode 0, after which an O_CREATE open of "/" made a regular
     * file of the root. */
    assert(eos_fs_mkdir("/d") == 0);
    assert(eos_fs_remove("/") == -1);
    assert(eos_fs_rename("/", "/moved") == -1);
    assert(eos_fs_rename("/d", "/") == -1);
    assert(eos_fs_exists("/") && eos_fs_exists("/d") && !eos_fs_exists("/moved"));
    assert(eos_fs_open("/", EOS_O_CREATE | EOS_O_WRITE) == EOS_FILE_INVALID);
    eos_fs_deinit();
    printf("[PASS] fs remove/rename\n");
}

static void test_fs_format(void) {
    eos_fs_init(NULL);
    eos_fs_open("/f.txt", EOS_O_CREATE | EOS_O_WRITE);
    eos_fs_format();
    assert(!eos_fs_exists("/f.txt"));
    eos_fs_deinit();
    printf("[PASS] fs format\n");
}

/*
 * Regression: eos_fs_remove() released the inode outright, so the next
 * eos_fs_open(..., EOS_O_CREATE) was handed the same slot while a descriptor
 * was still open on it. The stale descriptor then read and wrote the new,
 * unrelated file.
 */
static void test_fs_remove_with_open_fd_does_not_alias(void) {
    eos_fs_init(NULL);
    eos_file_t a = eos_fs_open("/a.txt", EOS_O_CREATE | EOS_O_WRITE | EOS_O_READ);
    assert(a != EOS_FILE_INVALID);
    assert(eos_fs_write(a, "AAAAAAAA", 8) == 8);

    assert(eos_fs_remove("/a.txt") == 0);
    assert(!eos_fs_exists("/a.txt"));       /* the name is gone at once */

    eos_file_t b = eos_fs_open("/b.txt", EOS_O_CREATE | EOS_O_WRITE | EOS_O_READ);
    assert(b != EOS_FILE_INVALID);
    assert(eos_fs_write(b, "BBBBBBBB", 8) == 8);

    /* The unlinked file stays readable through its own descriptor... */
    char buf[16] = {0};
    assert(eos_fs_seek(a, 0, EOS_SEEK_SET) == 0);
    assert(eos_fs_read(a, buf, 8) == 8);
    assert(memcmp(buf, "AAAAAAAA", 8) == 0);

    /* ...and writing through it must not reach /b.txt. */
    assert(eos_fs_seek(a, 0, EOS_SEEK_SET) == 0);
    assert(eos_fs_write(a, "XXXXXXXX", 8) == 8);
    memset(buf, 0, sizeof(buf));
    assert(eos_fs_seek(b, 0, EOS_SEEK_SET) == 0);
    assert(eos_fs_read(b, buf, 8) == 8);
    assert(memcmp(buf, "BBBBBBBB", 8) == 0);

    assert(eos_fs_close(a) == 0);
    assert(eos_fs_close(b) == 0);
    eos_fs_deinit();
    printf("[PASS] fs remove with open fd does not alias\n");
}

/* The inode an unlinked-but-open file holds is released on the last close. */
static void test_fs_unlinked_inode_is_reclaimed_on_close(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/u.txt", EOS_O_CREATE | EOS_O_WRITE);
    assert(eos_fs_write(fd, "0123456789", 10) == 10);

    eos_fs_stat_t st;
    assert(eos_fs_stat(&st) == 0);
    assert(st.used_bytes == 10);

    assert(eos_fs_remove("/u.txt") == 0);
    assert(eos_fs_stat(&st) == 0);
    assert(st.used_bytes == 10);            /* still occupying space */

    assert(eos_fs_close(fd) == 0);
    assert(eos_fs_stat(&st) == 0);
    assert(st.used_bytes == 0);             /* reclaimed */
    eos_fs_deinit();
    printf("[PASS] fs unlinked inode reclaimed on close\n");
}

/*
 * Regression: used_bytes was a running total that eos_fs_remove() and
 * eos_fs_truncate() could each subtract for the same bytes, wrapping the
 * unsigned counter so free_bytes came out larger than total_bytes.
 */
static void test_fs_used_bytes_never_underflows(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/c.txt", EOS_O_CREATE | EOS_O_WRITE);
    assert(eos_fs_write(fd, "0123456789", 10) == 10);
    assert(eos_fs_remove("/c.txt") == 0);
    assert(eos_fs_truncate(fd, 0) == 0);

    eos_fs_stat_t st;
    assert(eos_fs_stat(&st) == 0);
    assert(st.used_bytes == 0);
    assert(st.free_bytes <= st.total_bytes);
    assert(st.used_bytes + st.free_bytes == st.total_bytes);

    assert(eos_fs_close(fd) == 0);
    eos_fs_deinit();
    printf("[PASS] fs used_bytes never underflows\n");
}

/*
 * Regression: eos_fs_rename() overwrote the source inode's name without
 * looking at the destination, leaving two in_use inodes carrying the same
 * path. readdir() listed both and removing the name once left one behind.
 */
static void test_fs_rename_replaces_existing_target(void) {
    eos_fs_init(NULL);
    eos_file_t x = eos_fs_open("/x.txt", EOS_O_CREATE | EOS_O_WRITE);
    assert(eos_fs_write(x, "XX", 2) == 2);
    assert(eos_fs_close(x) == 0);
    eos_file_t y = eos_fs_open("/y.txt", EOS_O_CREATE | EOS_O_WRITE);
    assert(eos_fs_write(y, "YYYY", 4) == 4);
    assert(eos_fs_close(y) == 0);

    assert(eos_fs_rename("/x.txt", "/y.txt") == 0);
    assert(!eos_fs_exists("/x.txt"));
    assert(eos_fs_exists("/y.txt"));

    /* Exactly one directory entry, and it is the source file's contents. */
    eos_dir_t dir = eos_fs_opendir("/");
    assert(dir != EOS_DIR_INVALID);
    eos_dirent_t entry;
    int seen = 0;
    while (eos_fs_readdir(dir, &entry) == 0)
        if (strcmp(entry.name, "/y.txt") == 0) seen++;
    eos_fs_closedir(dir);
    assert(seen == 1);

    eos_file_t r = eos_fs_open("/y.txt", EOS_O_READ);
    char buf[8] = {0};
    assert(eos_fs_read(r, buf, sizeof(buf)) == 2);
    assert(memcmp(buf, "XX", 2) == 0);
    assert(eos_fs_close(r) == 0);

    /* One remove is enough to make the name go away. */
    assert(eos_fs_remove("/y.txt") == 0);
    assert(!eos_fs_exists("/y.txt"));
    eos_fs_deinit();
    printf("[PASS] fs rename replaces existing target\n");
}

/* Renaming a file onto its own name is a no-op, not a self-destruct. */
static void test_fs_rename_onto_itself_is_a_noop(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/same.txt", EOS_O_CREATE | EOS_O_WRITE);
    assert(eos_fs_write(fd, "keep", 4) == 4);
    assert(eos_fs_close(fd) == 0);

    assert(eos_fs_rename("/same.txt", "/same.txt") == 0);
    assert(eos_fs_exists("/same.txt"));

    fd = eos_fs_open("/same.txt", EOS_O_READ);
    char buf[8] = {0};
    assert(eos_fs_read(fd, buf, sizeof(buf)) == 4);
    assert(memcmp(buf, "keep", 4) == 0);
    assert(eos_fs_close(fd) == 0);
    eos_fs_deinit();
    printf("[PASS] fs rename onto itself is a no-op\n");
}

/* Running out of descriptors must not strand the inode open() just created. */
static void test_fs_open_does_not_leak_inode_when_fds_exhausted(void) {
    eos_fs_init(NULL);
    char path[16];
    for (int i = 0; i < EOS_FILE_MAX; i++) {
        snprintf(path, sizeof(path), "/fd%d", i);
        assert(eos_fs_open(path, EOS_O_CREATE | EOS_O_WRITE) != EOS_FILE_INVALID);
    }
    assert(eos_fs_open("/overflow", EOS_O_CREATE | EOS_O_WRITE) == EOS_FILE_INVALID);
    /* The failed open must not have left a nameless inode behind. */
    assert(!eos_fs_exists("/overflow"));

    eos_dir_t dir = eos_fs_opendir("/");
    eos_dirent_t entry;
    int count = 0;
    while (eos_fs_readdir(dir, &entry) == 0) count++;
    eos_fs_closedir(dir);
    assert(count == EOS_FILE_MAX + 1);   /* the files plus the root directory */
    eos_fs_deinit();
    printf("[PASS] fs open does not leak inode when fds exhausted\n");
}

/*
 * Regression: p + len was compared against cap. When pos > 0 and len is
 * near SIZE_MAX, that add wraps and the clamp is skipped, so memcpy is
 * handed an unbounded length. Compare remaining capacity instead.
 */
static void test_fs_write_clamps_wrapping_length(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/wrap.txt", EOS_O_CREATE | EOS_O_WRITE | EOS_O_READ);
    assert(fd != EOS_FILE_INVALID);

    /* Discover inode capacity without using the private BLOCK_SIZE. A
     * merely-oversized (non-wrapping) write already clamps on master. */
    char src[65536];
    memset(src, 'Z', sizeof(src));
    int cap = eos_fs_write(fd, src, sizeof(src));
    assert(cap > 0);
    assert(cap < (int)sizeof(src));

    assert(eos_fs_seek(fd, 2, EOS_SEEK_SET) == 0);
    int n = eos_fs_write(fd, src, (size_t)-1);
    assert(n == cap - 2);

    uint32_t pos;
    assert(eos_fs_tell(fd, &pos) == 0);
    assert(pos == (uint32_t)cap);

    eos_fs_stat_t st;
    assert(eos_fs_stat(&st) == 0);
    assert(st.used_bytes == (uint32_t)cap);

    assert(eos_fs_close(fd) == 0);
    eos_fs_deinit();
    printf("[PASS] fs write clamps wrapping length\n");
}

/*
 * Regression: readdir() copied the name with strncpy(..., EOS_PATH_MAX - 1),
 * which writes no terminator for the longest valid path (EOS_PATH_MAX - 1
 * chars), leaving the caller's last byte in place. Pre-fill the entry so a
 * missing terminator cannot be masked by a zeroed buffer.
 */
static void test_fs_readdir_terminates_longest_name(void) {
    eos_fs_init(NULL);
    char path[EOS_PATH_MAX];
    path[0] = '/';
    memset(path + 1, 'n', EOS_PATH_MAX - 2);
    path[EOS_PATH_MAX - 1] = '\0';
    assert(eos_fs_mkdir(path) == 0);

    eos_dir_t dir = eos_fs_opendir("/");
    assert(dir != EOS_DIR_INVALID);
    eos_dirent_t entry;
    int seen = 0;
    for (;;) {
        memset(&entry, 'X', sizeof(entry));
        if (eos_fs_readdir(dir, &entry) != 0) break;
        if (entry.name[1] != 'n') continue;
        assert(entry.name[EOS_PATH_MAX - 1] == '\0');
        assert(strcmp(entry.name, path) == 0);
        seen++;
    }
    eos_fs_closedir(dir);
    assert(seen == 1);
    eos_fs_deinit();
    printf("[PASS] fs readdir terminates longest name\n");
}

/*
 * Regression (foundation PR-EOS-6): EOS_O_READ/EOS_O_WRITE were defined but
 * never enforced — a read-only descriptor could write, a write-only one
 * could read, a directory could be opened as a file, and EOS_O_TRUNC
 * truncated a file opened read-only. Every assertion here fails pre-fix.
 */
static void test_fs_access_flags_enforced(void) {
    eos_fs_init(NULL);
    eos_file_t fd = eos_fs_open("/secret.txt", EOS_O_CREATE | EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_write(fd, "secret", 6) == 6);
    assert(eos_fs_close(fd) == 0);

    /* Write through a read-only descriptor fails and changes nothing. */
    fd = eos_fs_open("/secret.txt", EOS_O_READ);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_write(fd, "pwned!", 6) == -1);
    assert(eos_fs_truncate(fd, 0) == -1);
    assert(eos_fs_close(fd) == 0);
    fd = eos_fs_open("/secret.txt", EOS_O_READ);
    char buf[8] = {0};
    assert(eos_fs_read(fd, buf, sizeof(buf)) == 6);
    assert(memcmp(buf, "secret", 6) == 0);
    assert(eos_fs_close(fd) == 0);

    /* Read through a write-only descriptor fails. */
    fd = eos_fs_open("/secret.txt", EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_read(fd, buf, sizeof(buf)) == -1);
    assert(eos_fs_close(fd) == 0);

    /* An open naming neither read nor write access is rejected, and it
     * must not create the file as a side effect. */
    assert(eos_fs_open("/noaccess.txt", EOS_O_CREATE) == EOS_FILE_INVALID);
    assert(!eos_fs_exists("/noaccess.txt"));
    assert(eos_fs_open("/secret.txt", 0) == EOS_FILE_INVALID);

    /* O_TRUNC without write access is rejected, file contents intact. */
    assert(eos_fs_open("/secret.txt", EOS_O_READ | EOS_O_TRUNC) == EOS_FILE_INVALID);
    fd = eos_fs_open("/secret.txt", EOS_O_READ);
    assert(eos_fs_read(fd, buf, sizeof(buf)) == 6);
    assert(memcmp(buf, "secret", 6) == 0);
    assert(eos_fs_close(fd) == 0);

    /* A directory cannot be opened as a file — neither the root nor one
     * created with mkdir — but stays listable through opendir. */
    assert(eos_fs_open("/", EOS_O_READ) == EOS_FILE_INVALID);
    assert(eos_fs_mkdir("/dir") == 0);
    assert(eos_fs_open("/dir", EOS_O_READ | EOS_O_WRITE) == EOS_FILE_INVALID);
    assert(eos_fs_opendir("/dir") != EOS_DIR_INVALID);

    eos_fs_deinit();
    printf("[PASS] fs access flags enforced\n");
}

/*
 * Regression (#1622): eos_fs_init() discarded its configuration, so a
 * caller asking for a flash-backed FAT/LittleFS/SPIFFS volume got the
 * volatile RAM table and a return value of 0 -- and eos_fs_sync()
 * reported success without storing anything. Files that had to outlive
 * a restart were lost silently. The only backend that exists is RAMFS,
 * so every other type (and a RAMFS config naming flash storage or a
 * capacity this volume does not have) must be refused, and a refused
 * init must not destroy a volume that is already mounted. NULL is the
 * documented default: RAMFS (eos_fs_format() relies on it).
 */
static void test_fs_flash_backed_types_refused(void) {
    eos_fs_config_t cfg = { .type = EOS_FS_RAMFS, .flash_id = 0,
                            .base_addr = 0, .size = 0 };
    assert(eos_fs_init(&cfg) == 0);
    eos_file_t fd = eos_fs_open("/total.bin", EOS_O_CREATE | EOS_O_WRITE);
    assert(fd != EOS_FILE_INVALID);
    assert(eos_fs_write(fd, "1234", 4) == 4);
    /* Sync on the RAM volume succeeds but makes nothing permanent. */
    assert(eos_fs_sync(fd) == 0);
    assert(eos_fs_sync(EOS_FILE_INVALID) == -1);
    assert(eos_fs_close(fd) == 0);

    const eos_fs_type_t flash_types[] = { EOS_FS_FAT, EOS_FS_LITTLEFS,
                                          EOS_FS_SPIFFS };
    for (size_t i = 0; i < sizeof(flash_types) / sizeof(flash_types[0]); i++) {
        eos_fs_config_t flash = { .type = flash_types[i], .flash_id = 0,
                                  .base_addr = 0x08080000u,
                                  .size = 512u * 1024u };
        assert(eos_fs_init(&flash) == -1);
        /* The refused init leaves the mounted RAM volume intact. */
        assert(eos_fs_exists("/total.bin"));
    }

    /* Unknown types are refused, not silently treated as RAM. */
    eos_fs_config_t unknown = { .type = (eos_fs_type_t)99, .flash_id = 0,
                                .base_addr = 0, .size = 0 };
    assert(eos_fs_init(&unknown) == -1);
    assert(eos_fs_exists("/total.bin"));

    /* A RAMFS config that names flash storage, or a capacity larger
     * than the fixed RAM volume, asks for something that does not
     * exist here and is refused rather than silently approximated. */
    eos_fs_config_t ram_on_flash = { .type = EOS_FS_RAMFS, .flash_id = 0,
                                     .base_addr = 0x08080000u, .size = 0 };
    assert(eos_fs_init(&ram_on_flash) == -1);
    eos_fs_config_t ram_too_big = { .type = EOS_FS_RAMFS, .flash_id = 0,
                                    .base_addr = 0, .size = 512u * 1024u };
    assert(eos_fs_init(&ram_too_big) == -1);
    assert(eos_fs_exists("/total.bin"));

    /* NULL remains the RAMFS default and resets the volume. */
    assert(eos_fs_init(NULL) == 0);
    assert(!eos_fs_exists("/total.bin"));
    assert(eos_fs_format() == 0);

    eos_fs_deinit();
    printf("[PASS] fs flash-backed types refused\n");
}

int main(void) {
    printf("=== EoS Filesystem Tests ===\n");
    test_fs_init();
    test_fs_write_read();
    test_fs_append_uses_current_end();
    test_fs_seek();
    test_fs_truncate();
    test_fs_truncate_growth_zero_fills_stale_bytes();
    test_fs_sparse_write_zero_fills_gap();
    test_fs_dir();
    test_fs_remove_rename();
    test_fs_format();
    test_fs_remove_with_open_fd_does_not_alias();
    test_fs_unlinked_inode_is_reclaimed_on_close();
    test_fs_used_bytes_never_underflows();
    test_fs_rename_replaces_existing_target();
    test_fs_rename_onto_itself_is_a_noop();
    test_fs_write_clamps_wrapping_length();

    test_fs_open_does_not_leak_inode_when_fds_exhausted();
    test_fs_readdir_terminates_longest_name();
    test_fs_access_flags_enforced();
    test_fs_flash_backed_types_refused();
    printf("=== ALL FS TESTS PASSED (20/20) ===\n");
    return 0;
}
