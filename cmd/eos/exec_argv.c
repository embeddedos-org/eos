// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "exec_argv.h"

#ifdef _WIN32

#include <process.h>
#include <stdlib.h>
#include <string.h>

/* Quote one argument so the child's command-line parser (the CRT's, and
   CommandLineToArgvW) reads it back unchanged. Returns a malloc'd string,
   or NULL when out of memory. */
static char *quote_arg(const char *arg) {
    if (arg[0] != '\0' && strpbrk(arg, " \t\n\v\"") == NULL) {
        size_t len = strlen(arg) + 1;
        char *copy = malloc(len);
        if (copy) memcpy(copy, arg, len);
        return copy;
    }
    /* Worst case every character is a quote or backslash and doubles. */
    char *out = malloc(2 * strlen(arg) + 3);
    if (!out) return NULL;
    char *p = out;
    *p++ = '"';
    for (const char *s = arg;; s++) {
        size_t backslashes = 0;
        while (*s == '\\') { backslashes++; s++; }
        if (*s == '\0') {
            /* Doubled, so the closing quote is not escaped. */
            for (size_t i = 0; i < 2 * backslashes; i++) *p++ = '\\';
            break;
        }
        if (*s == '"') {
            for (size_t i = 0; i < 2 * backslashes + 1; i++) *p++ = '\\';
        } else {
            for (size_t i = 0; i < backslashes; i++) *p++ = '\\';
        }
        *p++ = *s;
    }
    *p++ = '"';
    *p = '\0';
    return out;
}

int eos_exec_argv(const char *file, char *const argv[]) {
    /* _spawnvp does not invoke a shell, but it does not quote either: it
       joins argv with spaces into one command line, which the child splits
       again. An argument with a space became two, an empty one vanished,
       and a quote could start a new argument. Quote each one so the child
       sees exactly what was passed. */
    size_t argc = 0;
    while (argv[argc]) argc++;
    char **quoted = calloc(argc + 1, sizeof(*quoted));
    if (!quoted) return -1;
    int rc = 0;
    for (size_t i = 0; i < argc; i++) {
        quoted[i] = quote_arg(argv[i]);
        if (!quoted[i]) { rc = -1; break; }
    }
    if (rc == 0) {
        /* _spawnvp returns -1 on failure to start; otherwise the exit code. */
        rc = (int)_spawnvp(_P_WAIT, file, (const char *const *)quoted);
    }
    for (size_t i = 0; i < argc; i++) free(quoted[i]);
    free(quoted);
    return rc;
}

#else /* POSIX */

#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

int eos_exec_argv(const char *file, char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) {
        return -1;
    }
    if (pid == 0) {
        /* Child: replace image directly. No shell, so argv entries are
           passed verbatim — even hostile ones. */
        execvp(file, argv);
        _exit(127); /* execvp failed */
    }
    int status = 0;
    pid_t w;
    do {
        w = waitpid(pid, &status, 0);
    } while (w < 0 && errno == EINTR);
    if (w < 0) {
        return -1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1; /* killed by signal or otherwise abnormal */
}

#endif /* _WIN32 */
