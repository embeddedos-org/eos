// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/system.h"
#include "eos/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(d) _mkdir(d)
#define PATH_SEP "\\"
#else
#include <sys/types.h>
#define MKDIR(d) mkdir(d, 0755)
#define PATH_SEP "/"
#endif

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IFMT) == S_IFDIR;
}

/* Create path and any parent it is missing. 0 when path is a directory
 * afterwards. A single mkdir() of the rootfs directory failed whenever its
 * parent did not exist yet -- the default build_dir ".eos/build" on a fresh
 * project -- and every write below it then failed unreported. */
static int make_dirs(const char *path) {
    char tmp[EOS_MAX_PATH];
    int n = snprintf(tmp, sizeof(tmp), "%s", path);
    if (n < 0 || (size_t)n >= sizeof(tmp)) return -1;
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char c = *p;
            *p = '\0';
            MKDIR(tmp);
            *p = c;
        }
    }
    MKDIR(tmp);
    return is_dir(tmp) ? 0 : -1;
}

static int mkdirs(const char *base, const char *sub) {
    char path[EOS_MAX_PATH];
    int n = snprintf(path, sizeof(path), "%s%s%s", base, PATH_SEP, sub);
    if (n < 0 || (size_t)n >= sizeof(path)) return -1;
    MKDIR(path);
    return is_dir(path) ? 0 : -1;
}

/* Open <rootfs>/etc/<name> for writing; NULL (and an error logged) when the
 * path does not fit or the file cannot be created. */
static FILE *open_etc(const EosSystem *sys, const char *name) {
    char path[EOS_MAX_PATH];
    int n = snprintf(path, sizeof(path), "%s%setc%s%s",
                     sys->rootfs_dir, PATH_SEP, PATH_SEP, name);
    FILE *fp = NULL;
    if (n >= 0 && (size_t)n < sizeof(path)) fp = fopen(path, "w");
    if (!fp) EOS_ERROR("Cannot write %s in rootfs %s", name, sys->rootfs_dir);
    return fp;
}

EosResult eos_system_build_rootfs(EosSystem *sys) {
    EOS_INFO("Building rootfs: %s", sys->rootfs_dir);

    if (make_dirs(sys->rootfs_dir) != 0) {
        EOS_ERROR("Cannot create rootfs directory %s", sys->rootfs_dir);
        return EOS_ERR_IO;
    }

    /* Create FHS directory skeleton */
    const char *dirs[] = {
        "bin", "sbin", "usr", "usr/bin", "usr/sbin", "usr/lib",
        "etc", "etc/init.d", "var", "var/log", "var/run",
        "tmp", "home", "root", "dev", "proc", "sys",
        "mnt", "opt", "lib", "boot"
    };

    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        if (mkdirs(sys->rootfs_dir, dirs[i]) != 0) {
            EOS_ERROR("Cannot create %s in rootfs %s", dirs[i], sys->rootfs_dir);
            return EOS_ERR_IO;
        }
    }

    EOS_INFO("Created FHS directory skeleton in %s", sys->rootfs_dir);

    /* Create /etc/hostname */
    FILE *fp = open_etc(sys, "hostname");
    if (!fp) return EOS_ERR_IO;
    fprintf(fp, "%s\n", sys->hostname);
    fclose(fp);

    /* Create /etc/fstab */
    fp = open_etc(sys, "fstab");
    if (!fp) return EOS_ERR_IO;
    fprintf(fp, "# EoS auto-generated fstab\n");
    fprintf(fp, "proc      /proc  proc   defaults  0  0\n");
    fprintf(fp, "sysfs     /sys   sysfs  defaults  0  0\n");
    fprintf(fp, "devtmpfs  /dev   devtmpfs defaults 0  0\n");
    fprintf(fp, "/dev/sda1 /      ext4   defaults  1  1\n");
    fclose(fp);

    /* Create init script based on init system */
    switch (sys->init_system) {
    case EOS_INIT_BUSYBOX:
        fp = open_etc(sys, "inittab");
        if (!fp) return EOS_ERR_IO;
        fprintf(fp, "::sysinit:/etc/init.d/rcS\n");
        fprintf(fp, "::respawn:-/bin/sh\n");
        fprintf(fp, "::ctrlaltdel:/sbin/reboot\n");
        fprintf(fp, "::shutdown:/bin/umount -a -r\n");
        fclose(fp);
        fp = open_etc(sys, "init.d" PATH_SEP "rcS");
        if (!fp) return EOS_ERR_IO;
        fprintf(fp, "#!/bin/sh\n");
        fprintf(fp, "mount -t proc proc /proc\n");
        fprintf(fp, "mount -t sysfs sysfs /sys\n");
        fprintf(fp, "mount -t devtmpfs devtmpfs /dev\n");
        fprintf(fp, "hostname %s\n", sys->hostname);
        fprintf(fp, "echo \"EoS booted successfully\"\n");
        fclose(fp);
        break;

    case EOS_INIT_SYSVINIT:
        EOS_INFO("SysVinit: init scripts would be installed from packages");
        break;

    case EOS_INIT_SYSTEMD:
        EOS_INFO("systemd: unit files would be installed from packages");
        break;

    default:
        EOS_WARN("No init system configured");
        break;
    }

    /* Create /etc/passwd and /etc/group */
    fp = open_etc(sys, "passwd");
    if (!fp) return EOS_ERR_IO;
    fprintf(fp, "root:x:0:0:root:/root:/bin/sh\n");
    fprintf(fp, "nobody:x:65534:65534:nobody:/nonexistent:/usr/sbin/nologin\n");
    fclose(fp);

    fp = open_etc(sys, "group");
    if (!fp) return EOS_ERR_IO;
    fprintf(fp, "root:x:0:\n");
    fprintf(fp, "nogroup:x:65534:\n");
    fclose(fp);

    EOS_INFO("Rootfs assembly complete");
    return EOS_OK;
}
