// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/system.h"
#include "eos/log.h"
#include <ctype.h>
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

static void mkdirs(const char *base, const char *sub) {
    char path[EOS_MAX_PATH];
    int n = snprintf(path, sizeof(path), "%s%s%s", base, PATH_SEP, sub);
    if (n < 0 || (size_t)n >= sizeof(path)) return;  /* never a truncated dir */
    MKDIR(path);
}

/*
 * Whether `name` is a hostname per RFC 1123: dot-separated labels of
 * letters, digits and '-', each 1..63 long and not starting or ending with
 * '-', 253 characters at most.
 *
 * The hostname is written into /etc/init.d/rcS as `hostname <name>`, a
 * shell script the target runs as root at every boot. Anything outside
 * this set -- `eos; rm -rf /`, `$(...)`, a line break -- would run there.
 * A positive definition rather than a denylist, so there is no character
 * left to forget.
 */
int eos_rootfs_hostname_is_valid(const char *name) {
    if (!name || !name[0]) return 0;
    size_t total = 0, label = 0;
    char prev = '.';
    for (const char *p = name; *p; p++, total++) {
        unsigned char c = (unsigned char)*p;
        if (total >= 253) return 0;
        if (c == '.') {
            if (label == 0 || prev == '-') return 0;
            label = 0;
        } else if (isalnum(c) || c == '-') {
            if (label == 0 && c == '-') return 0;
            if (++label > 63) return 0;
        } else {
            return 0;
        }
        prev = (char)c;
    }
    return label > 0 && prev != '-';
}

/* Build rootfs_dir/<rel> into `out`, refusing a path that does not fit:
 * a truncated "…/etc/passwd" names a different file. */
static int rootfs_path(char *out, size_t sz, const char *root, const char *rel) {
    int n = snprintf(out, sz, "%s%s%s", root, PATH_SEP, rel);
    if (n < 0 || (size_t)n >= sz) {
        EOS_ERROR("Rootfs path too long: %s%s%s", root, PATH_SEP, rel);
        return -1;
    }
    return 0;
}

EosResult eos_system_build_rootfs(EosSystem *sys) {
    EOS_INFO("Building rootfs: %s", sys->rootfs_dir);

    if (!eos_rootfs_hostname_is_valid(sys->hostname)) {
        EOS_ERROR("Invalid hostname '%s': use letters, digits, '-' and '.' "
                  "(RFC 1123)", sys->hostname);
        return EOS_ERR_INVALID;
    }

    MKDIR(sys->rootfs_dir);

    /* Create FHS directory skeleton */
    const char *dirs[] = {
        "bin", "sbin", "usr", "usr/bin", "usr/sbin", "usr/lib",
        "etc", "etc/init.d", "var", "var/log", "var/run",
        "tmp", "home", "root", "dev", "proc", "sys",
        "mnt", "opt", "lib", "boot"
    };

    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        mkdirs(sys->rootfs_dir, dirs[i]);
    }

    EOS_INFO("Created FHS directory skeleton in %s", sys->rootfs_dir);

    /* Create /etc/hostname */
    char path[EOS_MAX_PATH];
    if (rootfs_path(path, sizeof(path), sys->rootfs_dir, "etc" PATH_SEP "hostname") != 0)
        return EOS_ERR_INVALID;
    FILE *fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "%s\n", sys->hostname);
        fclose(fp);
    }

    /* Create /etc/fstab */
    if (rootfs_path(path, sizeof(path), sys->rootfs_dir, "etc" PATH_SEP "fstab") != 0)
        return EOS_ERR_INVALID;
    fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "# EoS auto-generated fstab\n");
        fprintf(fp, "proc      /proc  proc   defaults  0  0\n");
        fprintf(fp, "sysfs     /sys   sysfs  defaults  0  0\n");
        fprintf(fp, "devtmpfs  /dev   devtmpfs defaults 0  0\n");
        fprintf(fp, "/dev/sda1 /      ext4   defaults  1  1\n");
        fclose(fp);
    }

    /* Create init script based on init system */
    switch (sys->init_system) {
    case EOS_INIT_BUSYBOX:
        if (rootfs_path(path, sizeof(path), sys->rootfs_dir,
                        "etc" PATH_SEP "inittab") != 0)
            return EOS_ERR_INVALID;
        fp = fopen(path, "w");
        if (fp) {
            fprintf(fp, "::sysinit:/etc/init.d/rcS\n");
            fprintf(fp, "::respawn:-/bin/sh\n");
            fprintf(fp, "::ctrlaltdel:/sbin/reboot\n");
            fprintf(fp, "::shutdown:/bin/umount -a -r\n");
            fclose(fp);
        }
        if (rootfs_path(path, sizeof(path), sys->rootfs_dir,
                        "etc" PATH_SEP "init.d" PATH_SEP "rcS") != 0)
            return EOS_ERR_INVALID;
        fp = fopen(path, "w");
        if (fp) {
            fprintf(fp, "#!/bin/sh\n");
            fprintf(fp, "mount -t proc proc /proc\n");
            fprintf(fp, "mount -t sysfs sysfs /sys\n");
            fprintf(fp, "mount -t devtmpfs devtmpfs /dev\n");
            fprintf(fp, "hostname %s\n", sys->hostname);
            fprintf(fp, "echo \"EoS booted successfully\"\n");
            fclose(fp);
        }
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
    if (rootfs_path(path, sizeof(path), sys->rootfs_dir, "etc" PATH_SEP "passwd") != 0)
        return EOS_ERR_INVALID;
    fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "root:x:0:0:root:/root:/bin/sh\n");
        fprintf(fp, "nobody:x:65534:65534:nobody:/nonexistent:/usr/sbin/nologin\n");
        fclose(fp);
    }

    if (rootfs_path(path, sizeof(path), sys->rootfs_dir, "etc" PATH_SEP "group") != 0)
        return EOS_ERR_INVALID;
    fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "root:x:0:\n");
        fprintf(fp, "nogroup:x:65534:\n");
        fclose(fp);
    }

    EOS_INFO("Rootfs assembly complete");
    return EOS_OK;
}
