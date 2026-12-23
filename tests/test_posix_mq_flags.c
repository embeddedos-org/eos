// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * O_NONBLOCK on POSIX message queues belongs to the descriptor.
 *
 * mq_open() of a queue that already existed overwrote the flags kept with the
 * queue. A task that opened it with O_NONBLOCK made every other user of the
 * queue non-blocking, and one that opened it without made them all block.
 *
 * services/posix/src/posix_ipc.c is #included with its POSIX names renamed,
 * the way test_posix_threads.c does it. The kernel queue calls are stubbed
 * and record the timeout they were given.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/kernel.h>

#define mq_attr    eos_test_mq_attr
#define mqd_t      eos_test_mqd_t
#define mq_open    eos_test_mq_open
#define mq_close   eos_test_mq_close
#define mq_send    eos_test_mq_send
#define mq_receive eos_test_mq_receive
#define mq_unlink  eos_test_mq_unlink
#define pipe       eos_test_pipe
#define shm_open   eos_test_shm_open
#define shm_unlink eos_test_shm_unlink
#include "../services/posix/src/posix_ipc.c"

/* ---- Stubs ---- */

static uint32_t stub_timeout;
static int      stub_next;

int eos_queue_create(eos_queue_handle_t *out, size_t item_size, uint32_t capacity) {
    (void)item_size; (void)capacity;
    *out = (eos_queue_handle_t)stub_next++;
    return EOS_KERN_OK;
}
int eos_queue_send(eos_queue_handle_t h, const void *item, uint32_t timeout_ms) {
    (void)h; (void)item;
    stub_timeout = timeout_ms;
    return EOS_KERN_OK;
}
int eos_queue_receive(eos_queue_handle_t h, void *item, uint32_t timeout_ms) {
    (void)h; (void)item;
    stub_timeout = timeout_ms;
    return EOS_KERN_OK;
}
int eos_queue_delete(eos_queue_handle_t h) { (void)h; return EOS_KERN_OK; }
#if defined(EOS_ENABLE_MULTICORE) && EOS_ENABLE_MULTICORE
int eos_shmem_create(const eos_shmem_config_t *cfg, eos_shmem_region_t *region) {
    (void)cfg; (void)region; return EOS_KERN_INVALID;
}
int eos_shmem_open(const char *name, eos_shmem_region_t *region) {
    (void)name; (void)region; return EOS_KERN_INVALID;
}
int eos_shmem_close(eos_shmem_region_t *region) { (void)region; return EOS_KERN_OK; }
#endif

/* ---- Cases ---- */

static int failed;
#define CHECK(cond) do { \
    if (!(cond)) { printf("[FAIL] line %d: %s\n", __LINE__, #cond); failed++; } \
} while (0)

static uint32_t send_timeout(mqd_t d) {
    stub_timeout = 12345;
    CHECK(mq_send(d, "abcd", 4, 0) == 0);
    return stub_timeout;
}
static uint32_t receive_timeout(mqd_t d) {
    char buf[4];
    stub_timeout = 12345;
    CHECK(mq_receive(d, buf, sizeof(buf), NULL) == 4);
    return stub_timeout;
}

int main(void) {
    printf("=== EoS POSIX message queue flag tests ===\n");
    struct mq_attr attr = { .mq_maxmsg = 2, .mq_msgsize = 4 };

    mqd_t blocking = mq_open("/q", EOS_O_CREAT, (uint32_t)0, &attr);
    CHECK(blocking >= 0);
    CHECK(send_timeout(blocking) == EOS_WAIT_FOREVER);

    /* A second user that does not want to block changes only its own calls. */
    mqd_t polling = mq_open("/q", EOS_O_NONBLOCK);
    CHECK(polling >= 0);
    CHECK(send_timeout(polling) == EOS_NO_WAIT);
    CHECK(receive_timeout(polling) == EOS_NO_WAIT);
    CHECK(send_timeout(blocking) == EOS_WAIT_FOREVER);
    CHECK(receive_timeout(blocking) == EOS_WAIT_FOREVER);

    /* And the other way round. */
    mqd_t second = mq_open("/q2", EOS_O_CREAT | EOS_O_NONBLOCK, (uint32_t)0, &attr);
    CHECK(second >= 0);
    CHECK(mq_open("/q2", 0) >= 0);
    CHECK(receive_timeout(second) == EOS_NO_WAIT);

    CHECK(mq_close(polling) == 0);
    CHECK(mq_unlink("/q") == 0);
    CHECK(mq_send(polling, "abcd", 4, 0) == -1);
    CHECK(mq_send(blocking, "abcd", 4, 0) == -1);
    CHECK(mq_close(-1) == -1);
    CHECK(mq_close(EOS_POSIX_MQ_MAX) == -1);
    CHECK(mq_close(0x7FFFFFFF) == -1);

    printf("%s\n", failed ? "=== FAILED ===" : "=== ALL PASSED ===");
    return failed ? 1 : 0;
}
