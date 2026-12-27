// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define mq_open eos_test_mq_open
#define mq_close eos_test_mq_close
#define mq_send eos_test_mq_send
#define mq_receive eos_test_mq_receive
#define mq_unlink eos_test_mq_unlink
#define pipe eos_test_pipe
#include "../services/posix/src/posix_ipc.c"

int eos_queue_create(eos_queue_handle_t *out, size_t item_size, uint32_t capacity) {
    (void)item_size; (void)capacity; *out = 1; return EOS_KERN_OK;
}
int eos_queue_delete(eos_queue_handle_t handle) { (void)handle; return EOS_KERN_OK; }
int eos_queue_send(eos_queue_handle_t handle, const void *data, uint32_t timeout) {
    (void)handle; (void)data; (void)timeout; return EOS_KERN_OK;
}
int eos_queue_receive(eos_queue_handle_t handle, void *data, uint32_t timeout) {
    (void)handle; (void)data; (void)timeout; return EOS_KERN_OK;
}
int eos_shmem_create(const eos_shmem_config_t *cfg, eos_shmem_region_t *region) { (void)cfg; (void)region; return EOS_KERN_OK; }
int eos_shmem_open(const char *name, eos_shmem_region_t *region) { (void)name; (void)region; return EOS_KERN_OK; }
int eos_shmem_close(eos_shmem_region_t *region) { (void)region; return EOS_KERN_OK; }

static void test_close_invalidates_descriptor(void) {
    struct mq_attr attr = { .mq_maxmsg = 4, .mq_msgsize = 16 };
    mqd_t mq = mq_open("/closed", EOS_O_CREAT | EOS_O_RDWR, 0, &attr);
    assert(mq >= 0);
    assert(mq_close(mq) == 0);
    assert(mq_send(mq, "x", 1, 0) == -1);
    assert(mq_receive(mq, (char[16]){0}, 16, NULL) == -1);
    assert(mq_close(mq) == -1);
    assert(mq_unlink("/closed") == 0);
    printf("[PASS] mq_close invalidates descriptor\n");
}

int main(void) {
    test_close_invalidates_descriptor();
    printf("All test_posix_mq_close tests passed.\n");
    return 0;
}
