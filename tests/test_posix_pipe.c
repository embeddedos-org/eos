// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * POSIX pipe() used the way services/posix/include/eos/posix_ipc.h and the
 * book (docs/book/part3-services/ch15-compat.md, 15.4.2) show it:
 *
 *     pipe(pipefd);
 *     write(pipefd[1], "data", 4);
 *     read(pipefd[0], buf, sizeof(buf));
 *
 * posix_io.c and posix_ipc.c define open/read/write/close/pipe, which would
 * replace the host C library's own, so both are #included here with those
 * names renamed (as test_posix_io.c does) and run over the real kernel
 * queues. The filesystem is not linked: its calls are weak in posix_io.c,
 * and a pipe never reaches them.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define open   eos_test_posix_open
#define close  eos_test_posix_close
#define read   eos_test_posix_read
#define write  eos_test_posix_write
#define lseek  eos_test_posix_lseek
#define stat   eos_test_posix_stat
#define fstat  eos_test_posix_fstat
#define pipe   eos_test_posix_pipe
#include "../services/posix/src/posix_io.c"
#include "../services/posix/src/posix_ipc.c"

/* Strong definitions for the weak hooks posix_io.c declares, so the test
 * links on every host; a console read or write is recorded, not performed. */
static int console_reads = 0;
int eos_console_read(void *buf, size_t len) { (void)buf; (void)len; console_reads++; return -1; }
int eos_console_write(const void *buf, size_t len) { (void)buf; return (int)len; }
int eos_fs_open(const char *path, uint32_t flags) { (void)path; (void)flags; return -1; }
int eos_fs_close(int fh) { (void)fh; return -1; }
int eos_fs_read(int fh, void *buf, size_t len) { (void)fh; (void)buf; (void)len; return -1; }
int eos_fs_write(int fh, const void *buf, size_t len) { (void)fh; (void)buf; (void)len; return -1; }
int eos_fs_seek(int fh, int32_t offset, int whence) { (void)fh; (void)offset; (void)whence; return -1; }
int eos_fs_tell(int fh, uint32_t *pos) { (void)fh; (void)pos; return -1; }
int eos_fs_fstat(int fh, void *stat_buf) { (void)fh; (void)stat_buf; return -1; }

/* Host port layer for the kernel, as test_kernel.c provides it. */
uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
void eos_port_yield(void) {}
void eos_port_start_scheduler(void) {}
uint32_t *eos_port_init_stack(uint32_t *s, void (*e)(void *), void *a) {
    (void)e; (void)a; return s - 17;
}
void eos_port_start_first_task(void) {}

static int failures = 0;

#define CHECK(cond, what)                                                    \
    do {                                                                     \
        if (cond) {                                                          \
            printf("  [PASS] %s\n", (what));                                 \
        } else {                                                             \
            printf("  [FAIL] %s (%s:%d)\n", (what), __FILE__, __LINE__);     \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static void setup(void) {
    eos_kernel_init();
    eos_posix_io_init();
    console_reads = 0;
}

/* The book's example, verbatim apart from the checks. */
static void test_write_then_read_round_trips(void) {
    setup();
    int pipefd[2] = { -1, -1 };
    CHECK(pipe(pipefd) == 0, "pipe() succeeds");
    CHECK(pipefd[0] != pipefd[1], "the two ends are different descriptors");
    CHECK(pipefd[0] > 2 && pipefd[1] > 2,
          "neither end is a console descriptor (0, 1, 2)");

    CHECK(write(pipefd[1], "data", 4) == 4, "write(pipefd[1]) sends 4 bytes");

    char buf[8] = {0};
    CHECK(read(pipefd[0], buf, sizeof(buf)) == 4,
          "read(pipefd[0]) returns the 4 bytes written");
    CHECK(memcmp(buf, "data", 4) == 0, "and they are the bytes written");
    CHECK(console_reads == 0, "read(pipefd[0]) did not read the console");

    close(pipefd[0]);
    close(pipefd[1]);
}

/* Each end works in its own direction only. */
static void test_ends_are_one_way(void) {
    setup();
    int pipefd[2];
    CHECK(pipe(pipefd) == 0, "pipe() succeeds");
    char c = 'x';
    CHECK(write(pipefd[0], &c, 1) < 0, "write on the read end fails");
    CHECK(read(pipefd[1], &c, 1) < 0, "read on the write end fails");
    close(pipefd[0]);
    close(pipefd[1]);
}

/* Closing both ends gives the descriptors and the queue back: a pipe can be
 * made and closed more times than there are descriptors or queues. */
static void test_close_releases_both_ends(void) {
    setup();
    int ok = 1;
    for (int i = 0; i < 64 && ok; i++) {
        int pipefd[2];
        if (pipe(pipefd) != 0) { ok = 0; break; }
        if (write(pipefd[1], "z", 1) != 1) ok = 0;
        char c = 0;
        if (read(pipefd[0], &c, 1) != 1 || c != 'z') ok = 0;
        if (close(pipefd[0]) != 0 || close(pipefd[1]) != 0) ok = 0;
    }
    CHECK(ok, "64 pipes made, used and closed in turn");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== POSIX pipe() over read/write/close ===\n");
    test_write_then_read_round_trips();
    test_ends_are_one_way();
    test_close_releases_both_ends();
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
