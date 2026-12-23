// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_rtos_security_output.c
 * @brief The files the RTOS security writers generate.
 *
 * Pins the exact text of the MPU config header, the ACL policy header and
 * the audit log export, including the permission, resource-type and log
 * level names they print.
 */

#include "eos/rtos_security.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

#define OUT_FILE "rtos_security_output.tmp"

/* Does the file at path hold exactly `want`? */
static int file_is(const char *path, const char *want) {
    static char buf[4096];
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    if (strcmp(buf, want) != 0) {
        printf("  got:\n%s\n", buf);
        return 0;
    }
    return 1;
}

static void test_mpu_config(void) {
    EosMpuConfig mpu;
    printf("  test_mpu_config\n");

    eos_mpu_init(&mpu, 8);
    int t = eos_mpu_add_task(&mpu, "net", 3, 0);
    CHECK(t == 0);
    CHECK(eos_mpu_add_region(&mpu, t, "code", 0x08000000, 0x1000,
                             EOS_MPU_RX, EOS_MPU_MEM_FLASH) == 0);
    CHECK(eos_mpu_add_region(&mpu, t, "guard", 0x20000000, 0x100,
                             EOS_MPU_NONE, EOS_MPU_MEM_SRAM) == 0);
    CHECK(eos_mpu_add_stack_region(&mpu, t, 0x20001000, 0x400) == 0);
    CHECK(eos_mpu_add_region(&mpu, t, "all", 0x20002000, 0x200,
                             (EosMpuPermission)7, EOS_MPU_MEM_SRAM) == 0);

    CHECK(eos_mpu_generate_config(&mpu, OUT_FILE) == 0);
    CHECK(file_is(OUT_FILE,
        "/* EoS auto-generated MPU configuration */\n"
        "#ifndef EOS_MPU_CONFIG_H\n#define EOS_MPU_CONFIG_H\n\n"
        "#include <stdint.h>\n\n"
        "#define EOS_MPU_HW_REGIONS 8\n\n"
        "/* Task: net (id=3, unprivileged) */\n"
        "#define TASK_net_REGIONS 4\n"
        "  /* [0] code: 0x08000000 size=0x1000 perm=RX */\n"
        "  /* [1] guard: 0x20000000 size=0x100 perm=NONE */\n"
        "  /* [2] stack: 0x20001000 size=0x400 perm=RW */\n"
        "  /* [3] all: 0x20002000 size=0x200 perm=RWX */\n"
        "\n"
        "#endif /* EOS_MPU_CONFIG_H */\n"));
}

static void test_acl_header(void) {
    EosRtosAcl acl;
    printf("  test_acl_header\n");

    eos_rtos_acl_init(&acl, 1);
    CHECK(eos_rtos_acl_add(&acl, "net", EOS_RTOS_RES_PERIPHERAL, "uart0",
                           EOS_MPU_RW, 1) == 0);
    CHECK(eos_rtos_acl_add(&acl, "*", EOS_RTOS_RES_MUTEX, "*",
                           EOS_MPU_RO, 0) == 0);
    CHECK(eos_rtos_acl_add(&acl, "log", EOS_RTOS_RES_TIMER, "t1",
                           EOS_MPU_RX, 1) == 0);

    CHECK(eos_rtos_acl_generate_header(&acl, OUT_FILE) == 0);
    CHECK(file_is(OUT_FILE,
        "/* EoS auto-generated RTOS access-control policy */\n"
        "#ifndef EOS_RTOS_ACL_POLICY_H\n#define EOS_RTOS_ACL_POLICY_H\n\n"
        "#define EOS_RTOS_ACL_DEFAULT_DENY\n\n"
        "/* 3 rules */\n"
        "/* Rule 0: ALLOW task=net res=PERIPHERAL:uart0 perm=0x3 */\n"
        "/* Rule 1: DENY task=* res=MUTEX:* perm=0x1 */\n"
        "/* Rule 2: ALLOW task=log res=TIMER:t1 perm=0x5 */\n"
        "\n#endif /* EOS_RTOS_ACL_POLICY_H */\n"));
}

static void test_log_export(void) {
    static EosRtosLog log;
    printf("  test_log_export\n");

    eos_rtos_log_init(&log, EOS_RTOS_LOG_TRACE);
    CHECK(eos_rtos_log_record(&log, 10, 1, EOS_RTOS_LOG_TRACE, 0x1, "boot") == 0);
    CHECK(eos_rtos_log_record(&log, 20, 2, EOS_RTOS_LOG_DEBUG, 0x2, "dbg") == 0);
    CHECK(eos_rtos_log_record(&log, 30, 3, EOS_RTOS_LOG_INFO, 0x3, "up") == 0);
    CHECK(eos_rtos_log_record(&log, 40, 4, EOS_RTOS_LOG_WARN, 0x4, "low") == 0);
    CHECK(eos_rtos_log_record(&log, 50, 5, EOS_RTOS_LOG_ERROR, 0x5, "bad") == 0);
    CHECK(eos_rtos_log_fault(&log, 60, 6, 0xbeef, 0x20000010) == 0);

    CHECK(eos_rtos_log_export(&log, OUT_FILE) == 0);
    CHECK(file_is(OUT_FILE,
        "# EoS RTOS audit log\n"
        "10,1,TRACE,0x0001,boot\n"
        "20,2,DEBUG,0x0002,dbg\n"
        "30,3,INFO,0x0003,up\n"
        "40,4,WARN,0x0004,low\n"
        "50,5,ERROR,0x0005,bad\n"
        "60,6,FAULT,0xbeef,FAULT 0xbeef at 0x20000010\n"));
}

int main(void) {
    printf("test_rtos_security_output\n");
    test_mpu_config();
    test_acl_header();
    test_log_export();
    remove(OUT_FILE);
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
