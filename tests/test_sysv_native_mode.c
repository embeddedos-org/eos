// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_sysv_native_mode.c
 * @brief The native SysV pass-through creates owner-only objects.
 *
 * Built with EOS_PLATFORM_LINUX against linux_sysv_ipc.c alone, so the
 * pass-through branch (not the RTOS emulation) is what runs. It forced mode
 * 0666 on every segment, queue and semaphore set: any local user could
 * attach, read and write them, or remove them.
 */

#include "eos/linux_sysv_ipc.h"

#include <stdio.h>
#include <stdlib.h>

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

int main(void)
{
    eos_shmid_ds_t shm;
    eos_msqid_ds_t msq;

    int shmid = eos_shmget(EOS_IPC_PRIVATE, 4096, EOS_IPC_CREAT);
    ASSERT(shmid >= 0);
    ASSERT(eos_shmctl(shmid, EOS_IPC_STAT, &shm) == 0);
    int shm_mode = shm.shm_perm & 0777;
    ASSERT(eos_shmctl(shmid, EOS_IPC_RMID, NULL) == 0);
    ASSERT(shm_mode == 0600);

    int msqid = eos_msgget(EOS_IPC_PRIVATE, EOS_IPC_CREAT);
    ASSERT(msqid >= 0);
    ASSERT(eos_msgctl(msqid, EOS_IPC_STAT, &msq) == 0);
    int msg_mode = msq.msg_perm & 0777;
    ASSERT(eos_msgctl(msqid, EOS_IPC_RMID, NULL) == 0);
    ASSERT(msg_mode == 0600);

    printf("[PASS] native SysV objects are created 0600\n");
    return 0;
}
