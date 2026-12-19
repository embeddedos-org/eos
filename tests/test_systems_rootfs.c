// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_systems_rootfs.c
 * @brief eos_system_build_rootfs() builds the rootfs it reports, or fails.
 *
 * The rootfs directory was made with a single mkdir(), so when its parent
 * did not exist -- `eos system` on a fresh project, where the default
 * build_dir ".eos/build" has not been created yet -- nothing was made:
 * every mkdir and fopen after it failed silently and the function logged
 * "Rootfs assembly complete" and returned EOS_OK with no rootfs on disk.
 */

#include "eos/system.h"
#include "eos/error.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define RMDIR(d) _rmdir(d)
#else
#include <unistd.h>
#define RMDIR(d) rmdir(d)
#endif

#define ASSERT(cond)                                                          \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define BASE "eos_rootfs_test_tmp"
#define ROOT BASE "/nested/rootfs"

static const char *const skeleton[] = {
    "usr/bin", "usr/sbin", "usr/lib", "etc/init.d", "var/log", "var/run",
    "bin", "sbin", "usr", "etc", "var", "tmp", "home", "root", "dev",
    "proc", "sys", "mnt", "opt", "lib", "boot",
};

static const char *const files[] = {
    "etc/hostname", "etc/fstab", "etc/inittab", "etc/init.d/rcS",
    "etc/passwd", "etc/group",
};

static void cleanup(void)
{
    char p[512];
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        snprintf(p, sizeof(p), "%s/%s", ROOT, files[i]);
        remove(p);
    }
    for (size_t i = 0; i < sizeof(skeleton) / sizeof(skeleton[0]); i++) {
        snprintf(p, sizeof(p), "%s/%s", ROOT, skeleton[i]);
        RMDIR(p);
    }
    RMDIR(ROOT);
    RMDIR(BASE "/nested");
    remove(BASE "/file");
    RMDIR(BASE);
}

static void init_sys(EosSystem *sys, const char *rootfs_dir)
{
    memset(sys, 0, sizeof(*sys));
    snprintf(sys->rootfs_dir, sizeof(sys->rootfs_dir), "%s", rootfs_dir);
    snprintf(sys->hostname, sizeof(sys->hostname), "%s", "eos-test");
    sys->init_system = EOS_INIT_BUSYBOX;
}

int main(void)
{
    EosSystem sys;
    char line[64] = {0};
    FILE *f;

    printf("=== eos_system_build_rootfs ===\n");
    cleanup();

    /* Neither BASE nor BASE/nested exists yet. */
    init_sys(&sys, ROOT);
    ASSERT(eos_system_build_rootfs(&sys) == EOS_OK);
    f = fopen(ROOT "/etc/hostname", "r");
    ASSERT(f != NULL);
    ASSERT(fgets(line, sizeof(line), f) != NULL);
    fclose(f);
    ASSERT(strcmp(line, "eos-test\n") == 0);
    f = fopen(ROOT "/etc/init.d/rcS", "r");
    ASSERT(f != NULL);
    fclose(f);
    printf("[PASS] a rootfs whose parents do not exist yet is built\n");

    /* A rootfs that cannot be created is an error, not a success. Its
     * parent is a regular file, so no directory can be made under it. */
    f = fopen(BASE "/file", "w");
    ASSERT(f != NULL);
    fclose(f);
    init_sys(&sys, BASE "/file/rootfs");
    ASSERT(eos_system_build_rootfs(&sys) != EOS_OK);
    printf("[PASS] a rootfs that cannot be created is reported as a failure\n");

    cleanup();
    return 0;
}
