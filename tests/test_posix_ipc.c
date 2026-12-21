// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * POSIX message queues: a short mq_send() must not carry bytes from past the
 * caller's buffer to the receiving task.
 *
 * mq_send() checked msg_len <= mq_msgsize and then called eos_queue_send(),
 * which always copies the queue's full item size. A 3-byte send into a
 * 16-byte queue read 13 bytes beyond the sender's message and delivered them
 * to whichever task called mq_receive().
 *
 * posix_ipc.c is #included with its POSIX names renamed (it defines
 * mq_open/mq_send/pipe/shm_open, which would otherwise collide with a host
 * libc's), the way test_posix_io.c and test_posix_time.c do. It runs on the
 * real eos_kernel queue, not a stub, so the bytes checked below are the ones
 * the kernel actually stored.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>

#define mq_open    eos_test_mq_open
#define mq_close   eos_test_mq_close
#define mq_send    eos_test_mq_send
#define mq_receive eos_test_mq_receive
#define mq_unlink  eos_test_mq_unlink
#define pipe       eos_test_pipe
#define shm_open   eos_test_shm_open
#define shm_unlink eos_test_shm_unlink
#define shm_mmap   eos_test_shm_mmap
#include "../services/posix/src/posix_ipc.c"

/* Host port for eos_kernel, as in test_priority_inherit.c: there is no host
 * arch port, and every send/receive here is non-blocking, so none of these
 * has to schedule anything. */
uint32_t eos_port_enter_critical(void) { return 0; }
void eos_port_exit_critical(uint32_t state) { (void)state; }
void eos_port_yield(void) {}
void eos_port_start_scheduler(void) {}
uint32_t *eos_port_init_stack(uint32_t *s, void (*e)(void*), void *a) { (void)e; (void)a; return s - 17; }
void eos_port_start_first_task(void) {}

static int tests_run = 0;

static void test_short_send_does_not_leak_adjacent_bytes(void) {
    struct mq_attr attr = { 0, 2, 16, 0 };
    mqd_t q = mq_open("/leak", EOS_O_CREAT | EOS_O_RDWR | EOS_O_NONBLOCK,
                      0u, &attr);
    assert(q >= 0);

    /* The message is "hi\0"; the bytes after it in the sender's memory are a
     * secret the receiver must never see. */
    char sender[16];
    memset(sender, 'S', sizeof(sender));
    memcpy(sender, "hi", 3);
    assert(mq_send(q, sender, 3, 0) == 0);

    char out[16];
    memset(out, 0x7F, sizeof(out));
    assert(mq_receive(q, out, sizeof(out), NULL) == 16);
    assert(strcmp(out, "hi") == 0);
    for (size_t i = 3; i < sizeof(out); i++) assert(out[i] == 0);

    assert(mq_unlink("/leak") == 0);
    tests_run++;
    printf("[PASS] short mq_send does not leak adjacent bytes\n");
}

static void test_send_size_limits(void) {
    struct mq_attr attr = { 0, 2, 8, 0 };
    mqd_t q = mq_open("/lim", EOS_O_CREAT | EOS_O_RDWR | EOS_O_NONBLOCK,
                      0u, &attr);
    assert(q >= 0);
    char buf[9] = "12345678";
    assert(mq_send(q, buf, 9, 0) == -1);   /* over mq_msgsize */
    assert(mq_send(q, buf, 8, 0) == 0);    /* exactly mq_msgsize */
    assert(mq_send(q, NULL, 1, 0) == -1);
    char out[8];
    assert(mq_receive(q, out, sizeof(out), NULL) == 8);
    assert(memcmp(out, buf, 8) == 0);
    assert(mq_unlink("/lim") == 0);
    tests_run++;
    printf("[PASS] mq_send size limits\n");
}

int main(void) {
    printf("=== EoS POSIX IPC Tests ===\n");
    assert(eos_kernel_init() == EOS_KERN_OK);
    test_short_send_does_not_leak_adjacent_bytes();
    test_send_size_limits();
    printf("=== ALL POSIX IPC TESTS PASSED (%d/%d) ===\n", tests_run, tests_run);
    return 0;
}
