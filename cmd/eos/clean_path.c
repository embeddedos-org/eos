// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "clean_path.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <limits.h>
#endif

#define CLEAN_PATH_MAX 4096

int eos_clean_is_sep(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    /* On POSIX a backslash is an ordinary filename character. Treating it
     * as a separator here while rm treats it as part of a name would make
     * the check and the delete name different files. */
    return c == '/';
#endif
}

#define is_sep eos_clean_is_sep

/* Relative, no component is "." or "..", and no trailing separator.
 *
 * On POSIX a backslash is refused outright: "foo\victim" is one file name
 * there, and a config written for Windows should fail loudly rather than
 * name something else.
 *
 * A trailing separator matters because the final component is removed as a
 * link, not followed -- but "link/" makes rm follow it: rm -rf out/ with
 * out -> $HOME empties $HOME. Callers strip trailing separators first (see
 * cmd_clean()); one that does not is refused. */
static int lexically_contained(const char *p) {
    int components = 0;
    if (!p || !p[0]) return 0;
#ifndef _WIN32
    if (strchr(p, '\\')) return 0;                    /* foo\victim */
#endif
    if (is_sep(p[0])) return 0;                       /* /x, \x, \\server */
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) &&
        p[1] == ':')
        return 0;                                     /* C:x, C:\x */
    if (is_sep(p[strlen(p) - 1])) return 0;           /* link/ */
    while (*p) {
        const char *start;
        size_t len;
        while (is_sep(*p)) p++;
        if (!*p) break;
        start = p;
        while (*p && !is_sep(*p)) p++;
        len = (size_t)(p - start);
        if ((len == 1 && start[0] == '.') ||
            (len == 2 && start[0] == '.' && start[1] == '.'))
            return 0;
#ifdef _WIN32
        /* Win32 drops trailing dots and spaces from a name, so ". ",
         * "..." and ".. " mean "." or ".." there. */
        if (start[len - 1] == '.' || start[len - 1] == ' ')
            return 0;
#endif
        components++;
    }
    return components > 0;
}

/* Canonical absolute path of an existing directory, with every symlink or
 * junction resolved. 0 on success; -1 with errno ENOENT if it is absent. */
static int resolve(const char *path, char *out, size_t out_sz) {
#ifdef _WIN32
    HANDLE h = CreateFileA(path, 0,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    DWORD n;
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        errno = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? ENOENT : EACCES;
        return -1;
    }
    n = GetFinalPathNameByHandleA(h, out, (DWORD)out_sz, FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n == 0 || n >= out_sz) { errno = ENAMETOOLONG; return -1; }
    return 0;
#else
    char buf[PATH_MAX];
    size_t n;
    if (!realpath(path, buf)) return -1;
    n = strlen(buf);
    if (n >= out_sz) { errno = ENAMETOOLONG; return -1; }
    memcpy(out, buf, n + 1);
    return 0;
#endif
}

static int same_char(char a, char b) {
#ifdef _WIN32
    /* NTFS names compare case-insensitively; both separators are equal. */
    if (is_sep(a) && is_sep(b)) return 1;
    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
#endif
    return a == b;
}

/* child is root itself or a path below it. */
static int is_within(const char *root, const char *child) {
    size_t i = 0;
    size_t rlen = strlen(root);
    /* A root that already ends in a separator ("/", "C:\\") is a prefix
     * boundary by itself. */
    int root_ends_sep = rlen > 0 && is_sep(root[rlen - 1]);
    for (; i < rlen; i++) {
        if (!same_char(root[i], child[i])) return 0;
    }
    return child[i] == '\0' || root_ends_sep || is_sep(child[i]);
}

int eos_clean_root_dir(const char *config_path, char *out, size_t out_sz) {
    size_t len;
    if (!config_path || !out || out_sz < 2) return -1;
    len = strlen(config_path);
    /* A config path cut short would leave a shorter root -- possibly an
     * ancestor of the project -- and widen what counts as inside it. */
    if (len >= out_sz) return -1;
    memcpy(out, config_path, len + 1);
    while (len > 0 && !is_sep(out[len - 1])) len--;
    if (len == 0) {
        out[0] = '.';
        out[1] = '\0';
        return 0;
    }
    /* Drop the separator before the file name, but keep a root of "/". */
    if (len > 1) len--;
    out[len] = '\0';
    return 0;
}

int eos_clean_path_check(const char *build_dir, const char *root_dir,
                         char *target, size_t target_sz) {
    char parent[CLEAN_PATH_MAX];
    char root_real[CLEAN_PATH_MAX];
    char parent_real[CLEAN_PATH_MAX];
    size_t len;
    int n;

    if (!target || target_sz == 0) return EOS_CLEAN_REFUSED;
    target[0] = '\0';
    if (!lexically_contained(build_dir)) return EOS_CLEAN_REFUSED;
    if (!root_dir || !root_dir[0]) return EOS_CLEAN_REFUSED;

    /* build_dir is relative to the project root, wherever eos was run
     * from: `eos clean -c proj/eos.yaml` cleans proj/<build_dir>. */
    if (strcmp(root_dir, ".") == 0)
        n = snprintf(target, target_sz, "%s", build_dir);
    else
        n = snprintf(target, target_sz, "%s%s%s", root_dir,
                     is_sep(root_dir[strlen(root_dir) - 1]) ? "" : "/",
                     build_dir);
    if (n < 0 || (size_t)n >= target_sz) {
        target[0] = '\0';
        return EOS_CLEAN_REFUSED;
    }

    /* The parent is what decides where the final component lives: drop
     * the last component (there is no trailing separator by now). */
    len = strlen(target);
    if (len >= sizeof(parent)) {
        target[0] = '\0';
        return EOS_CLEAN_REFUSED;
    }
    memcpy(parent, target, len + 1);
    while (len > 0 && !is_sep(parent[len - 1])) len--;
    while (len > 0 && is_sep(parent[len - 1])) len--;
    if (len == 0) {
        parent[0] = '.';
        parent[1] = '\0';
    } else {
        parent[len] = '\0';
    }

    if (resolve(root_dir, root_real, sizeof(root_real)) != 0) {
        target[0] = '\0';
        return EOS_CLEAN_REFUSED;
    }
    if (resolve(parent, parent_real, sizeof(parent_real)) != 0) {
        if (errno == ENOENT) return EOS_CLEAN_ABSENT;
        target[0] = '\0';
        return EOS_CLEAN_REFUSED;
    }
    if (!is_within(root_real, parent_real)) {
        target[0] = '\0';
        return EOS_CLEAN_REFUSED;
    }
    return EOS_CLEAN_OK;
}
