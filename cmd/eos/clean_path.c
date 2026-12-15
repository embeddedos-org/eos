// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "clean_path.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <limits.h>
#endif

#define CLEAN_PATH_MAX 4096

static int is_sep(char c) {
    return c == '/' || c == '\\';
}

/* Relative, no component is "." or "..", and no trailing separator. Both
 * separators are treated as separators on every host so a Windows-style
 * config cannot slip a "..\\" past a POSIX check, or the other way round.
 *
 * A trailing separator matters because the final component is removed as a
 * link, not followed -- but "link/" makes rm follow it: rm -rf out/ with
 * out -> $HOME empties $HOME. Callers strip trailing separators first (see
 * cmd_clean()); one that does not is refused. */
static int lexically_contained(const char *p) {
    int components = 0;
    if (!p || !p[0]) return 0;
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

int eos_clean_path_check(const char *build_dir, const char *root_dir) {
    char parent[CLEAN_PATH_MAX];
    char root_real[CLEAN_PATH_MAX];
    char parent_real[CLEAN_PATH_MAX];
    size_t len;

    if (!lexically_contained(build_dir)) return EOS_CLEAN_REFUSED;

    /* The parent is what decides where the final component lives: drop
     * the last component (there is no trailing separator by now). */
    len = strlen(build_dir);
    if (len >= sizeof(parent)) return EOS_CLEAN_REFUSED;
    memcpy(parent, build_dir, len + 1);
    while (len > 0 && !is_sep(parent[len - 1])) len--;
    while (len > 0 && is_sep(parent[len - 1])) len--;
    if (len == 0) {
        parent[0] = '.';
        parent[1] = '\0';
    } else {
        parent[len] = '\0';
    }

    if (!root_dir || !root_dir[0]) return EOS_CLEAN_REFUSED;
    if (resolve(root_dir, root_real, sizeof(root_real)) != 0) return EOS_CLEAN_REFUSED;
    if (resolve(parent, parent_real, sizeof(parent_real)) != 0)
        return (errno == ENOENT) ? EOS_CLEAN_ABSENT : EOS_CLEAN_REFUSED;
    return is_within(root_real, parent_real) ? EOS_CLEAN_OK : EOS_CLEAN_REFUSED;
}
