// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_rtos_acl.c
 * @brief eos_rtos_acl_check() must apply a deny rule to any request that
 *        includes a permission it denies
 *
 * Every rule used to match only when it held all of the requested
 * permissions. That is right for an allow rule, but for a deny rule it let a
 * request for a superset (RW against a WRITE deny) skip the deny and fall
 * through to an earlier allow.
 */

#include "eos/rtos_security.h"
#include <stdio.h>
#include <stdlib.h>

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while (0)

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

/* Allow everyone read-write on all memory, then deny t1 writes to flash. */
static void build_policy(EosRtosAcl *acl)
{
    eos_rtos_acl_init(acl, 0);
    CHECK(eos_rtos_acl_add(acl, "*", EOS_RTOS_RES_MEMORY, "*",
                           EOS_MPU_RW, 1) == 0);
    CHECK(eos_rtos_acl_add(acl, "t1", EOS_RTOS_RES_MEMORY, "flash",
                           EOS_MPU_WRITE, 0) == 0);
}

static void test_deny_refuses_the_exact_permission(void)
{
    EosRtosAcl acl;
    build_policy(&acl);
    CHECK(eos_rtos_acl_check(&acl, "t1", EOS_RTOS_RES_MEMORY, "flash",
                             EOS_MPU_WRITE) == 0);
    PASS("acl: a deny refuses the permission it names");
}

static void test_deny_refuses_a_request_that_includes_the_permission(void)
{
    EosRtosAcl acl;
    build_policy(&acl);
    CHECK(eos_rtos_acl_check(&acl, "t1", EOS_RTOS_RES_MEMORY, "flash",
                             EOS_MPU_RW) == 0);
    PASS("acl: a deny refuses a request that includes what it denies");
}

static void test_deny_leaves_other_permissions_and_tasks_alone(void)
{
    EosRtosAcl acl;
    build_policy(&acl);
    CHECK(eos_rtos_acl_check(&acl, "t1", EOS_RTOS_RES_MEMORY, "flash",
                             EOS_MPU_READ) == 1);
    CHECK(eos_rtos_acl_check(&acl, "t2", EOS_RTOS_RES_MEMORY, "flash",
                             EOS_MPU_RW) == 1);
    PASS("acl: a deny leaves permissions and tasks it does not name alone");
}

static void test_allow_still_has_to_cover_the_whole_request(void)
{
    EosRtosAcl acl;
    eos_rtos_acl_init(&acl, 1);
    CHECK(eos_rtos_acl_add(&acl, "t1", EOS_RTOS_RES_MEMORY, "sram",
                           EOS_MPU_READ, 1) == 0);
    CHECK(eos_rtos_acl_check(&acl, "t1", EOS_RTOS_RES_MEMORY, "sram",
                             EOS_MPU_READ) == 1);
    CHECK(eos_rtos_acl_check(&acl, "t1", EOS_RTOS_RES_MEMORY, "sram",
                             EOS_MPU_RW) == 0);
    PASS("acl: an allow grants only a request it fully covers");
}

int main(void)
{
    printf("=== EoS RTOS ACL Tests ===\n");
    test_deny_refuses_the_exact_permission();
    test_deny_refuses_a_request_that_includes_the_permission();
    test_deny_leaves_other_permissions_and_tasks_alone();
    test_allow_still_has_to_cover_the_whole_request();
    printf("=== ALL %d RTOS ACL TESTS PASSED ===\n", passed);
    return 0;
}
