// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_datacenter.c
 * @brief RAID bookkeeping in the datacenter service.
 */

#include "eos/datacenter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg)                                         \
    do {                                                          \
        tests_run++;                                              \
        if (!(expr)) {                                            \
            printf("  FAIL: %s (line %d)\n", msg, __LINE__);      \
        } else {                                                  \
            tests_passed++;                                       \
            printf("  PASS: %s\n", msg);                          \
        }                                                         \
    } while (0)

/* eos_raid_rebuild() indexed disks[] with ids it had only checked for < 0,
 * so an id past the array wrote outside it. The array is allocated to its
 * exact size so a sanitizer build reports any stray write precisely. */
static void test_raid_rebuild_rejects_bad_ids(void)
{
    printf("test_raid_rebuild_rejects_bad_ids:\n");
    EosRaidArray *arr = malloc(sizeof(*arr));
    if (!arr) {
        printf("  FAIL: out of memory\n");
        exit(1);
    }
    eos_raid_init(arr, EOS_RAID_1, 2);
    ASSERT(eos_raid_add_disk(arr, 1000, "d0") == 0, "disk 0 added");
    ASSERT(eos_raid_add_disk(arr, 1000, "d1") == 1, "disk 1 added");
    ASSERT(eos_raid_remove_disk(arr, 0) == 0, "disk 0 failed");

    ASSERT(eos_raid_rebuild(arr, 0, 2) == -1, "spare id == disk_count rejected");
    ASSERT(eos_raid_rebuild(arr, 0, 1000) == -1, "spare id far past the array rejected");
    ASSERT(eos_raid_rebuild(arr, EOS_RAID_MAX_DISKS, 1) == -1, "failed id past the array rejected");
    ASSERT(eos_raid_rebuild(arr, 1, 1) == -1, "failed id == spare id rejected");
    ASSERT(arr->degraded == 1, "rejected rebuilds leave the array degraded");

    ASSERT(eos_raid_rebuild(arr, 0, 1) == 0, "valid rebuild succeeds");
    ASSERT(arr->degraded == 0, "valid rebuild clears degraded");
    free(arr);
}

/* RAID 6 keeps two parity disks; below three disks nothing is usable. The
 * capacity used to be computed with (uint64_t)(disk_count - 2), which wraps
 * for a single disk. */
static void test_raid6_capacity_small_array(void)
{
    printf("test_raid6_capacity_small_array:\n");
    EosRaidArray arr;
    eos_raid_init(&arr, EOS_RAID_6, 4);
    eos_raid_add_disk(&arr, 1000, "d0");
    ASSERT(arr.usable_capacity == 0, "one disk: no usable capacity");
    eos_raid_add_disk(&arr, 1000, "d1");
    ASSERT(arr.usable_capacity == 0, "two disks: no usable capacity");
    eos_raid_add_disk(&arr, 1000, "d2");
    ASSERT(arr.usable_capacity == 1000, "three disks: one disk of data");
    eos_raid_add_disk(&arr, 1000, "d3");
    ASSERT(arr.usable_capacity == 2000, "four disks: two disks of data");
}

/* eos_failover_failback() used to index fc->nodes[fc->primary_idx] without
 * checking bounds or whether primary_idx already named recovered_idx: an unset
 * primary_idx (-1) wrote before fc->nodes, and primary_idx == recovered_idx
 * demoted the recovered primary itself to standby. */
static void test_failover_failback_demotes_promoted_standby(void)
{
    printf("test_failover_failback_demotes_promoted_standby:\n");
    EosFailoverCluster fc;
    eos_failover_init(&fc, EOS_FAILOVER_ACTIVE_STANDBY, 1000);
    int primary = eos_failover_add_node(&fc, "primary", "10.0.0.1", 1);
    int standby = eos_failover_add_node(&fc, "standby", "10.0.0.2", 0);
    ASSERT(primary == 0 && standby == 1, "primary and standby nodes added");

    ASSERT(eos_failover_trigger(&fc, primary) == 0, "failover promotes standby");
    ASSERT(fc.primary_idx == standby, "primary_idx moved to promoted standby");
    ASSERT(fc.nodes[standby].state == EOS_NODE_ACTIVE, "standby is active");

    ASSERT(eos_failover_failback(&fc, primary) == 0, "failback succeeds");
    ASSERT(fc.nodes[primary].state == EOS_NODE_ACTIVE, "recovered primary is active");
    ASSERT(fc.nodes[standby].state == EOS_NODE_STANDBY, "promoted standby returns to standby");
    ASSERT(fc.primary_idx == primary, "primary_idx restored to primary");
}

static void test_failover_failback_keeps_same_primary_active(void)
{
    printf("test_failover_failback_keeps_same_primary_active:\n");
    EosFailoverCluster fc;
    eos_failover_init(&fc, EOS_FAILOVER_ACTIVE_STANDBY, 1000);
    int primary = eos_failover_add_node(&fc, "primary", "10.0.0.1", 1);
    ASSERT(primary == 0, "primary node added");

    /* No standby exists, so trigger() fails and primary_idx remains 0. */
    ASSERT(eos_failover_trigger(&fc, primary) == -1, "trigger fails without standby");
    ASSERT(fc.primary_idx == primary, "primary_idx still points to primary");

    ASSERT(eos_failover_failback(&fc, primary) == 0, "failback on own primary succeeds");
    ASSERT(fc.nodes[primary].state == EOS_NODE_ACTIVE,
           "recovered primary stays active instead of self-demoting");
    ASSERT(eos_failover_failback(&fc, primary) == 0, "repeated failback succeeds");
    ASSERT(fc.nodes[primary].state == EOS_NODE_ACTIVE,
           "repeated failback keeps primary active");
}

static void test_failover_failback_unset_primary_and_bounds(void)
{
    printf("test_failover_failback_unset_primary_and_bounds:\n");
    EosFailoverCluster *fc = malloc(sizeof(*fc));
    if (!fc) {
        printf("  FAIL: out of memory\n");
        exit(1);
    }
    eos_failover_init(fc, EOS_FAILOVER_ACTIVE_STANDBY, 1000);
    int idx = eos_failover_add_node(fc, "n0", "10.0.0.1", 0);
    ASSERT(idx == 0 && fc->primary_idx == -1, "node added with unset primary_idx");

    fc->nodes[idx].is_primary = 1;
    fc->nodes[idx].state = EOS_NODE_FAILED;

    ASSERT(eos_failover_failback(fc, idx) == 0, "failback with primary_idx == -1 succeeds");
    ASSERT(fc->nodes[idx].state == EOS_NODE_ACTIVE, "recovered primary becomes active");
    ASSERT(fc->primary_idx == idx, "primary_idx set to recovered primary");
    ASSERT(fc->mode == EOS_FAILOVER_ACTIVE_STANDBY, "cluster mode undisturbed");

    ASSERT(eos_failover_failback(NULL, 0) == -1, "NULL cluster rejected");
    ASSERT(eos_failover_failback(fc, -1) == -1, "negative index rejected");
    ASSERT(eos_failover_failback(fc, 1) == -1, "out-of-bounds index rejected");
    free(fc);
}

int main(void)
{
    printf("=== EoS Datacenter Tests ===\n\n");
    test_raid_rebuild_rejects_bad_ids();
    test_raid6_capacity_small_array();
    test_failover_failback_demotes_promoted_standby();
    test_failover_failback_keeps_same_primary_active();
    test_failover_failback_unset_primary_and_bounds();
    printf("\n%d/%d assertions passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
