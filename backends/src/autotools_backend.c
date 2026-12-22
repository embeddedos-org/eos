// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/backend.h"
#include "eos/shell_cmd.h"
#include "eos/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define AT_PATH_SEP "\\"
#else
#define AT_PATH_SEP "/"
#endif

/* An absolute spelling of dir, which configure needs because it is run
 * from the build directory. Returns 0 if dir does not resolve or the
 * result does not fit. */
static int absolute_dir(const char *dir, char *out, size_t out_sz) {
#ifdef _WIN32
    return _fullpath(out, dir, out_sz) != NULL;
#else
    char resolved[4096];
    if (!realpath(dir, resolved)) return 0;
    int n = snprintf(out, out_sz, "%s", resolved);
    return n >= 0 && (size_t)n < out_sz;
#endif
}

static EosResult autotools_configure(EosBackend *self, const char *src_dir,
                                     const char *build_dir, const char *toolchain_file,
                                     const EosPackage *pkg) {
    (void)self;
    /* A VPATH build: configure runs in the build directory, where the
     * build, install and clean steps run make. Run in the source
     * directory, it left the Makefile there and `make -C <build>` found
     * none. */
    char abs_src[EOS_MAX_PATH], configure[EOS_MAX_PATH];
    if (!absolute_dir(src_dir, abs_src, sizeof(abs_src))) {
        EOS_ERROR("Autotools configure: source directory not found: %s", src_dir);
        return EOS_ERR_NOT_FOUND;
    }
    int n = snprintf(configure, sizeof(configure), "%s" AT_PATH_SEP "configure", abs_src);
    if (n < 0 || (size_t)n >= sizeof(configure)) return EOS_ERR_OVERFLOW;

    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cd ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " && ");
    eos_shell_cmd_arg(&cmd, configure);
    if (toolchain_file && toolchain_file[0]) {
        eos_shell_cmd_text(&cmd, " --host=");
        eos_shell_cmd_arg(&cmd, toolchain_file);
    }
    /* --<key>=<value>: the key is an option name, one word; the value quoted. */
    int option_count = eos_pkg_option_count(pkg);
    for (int i = 0; i < option_count; i++) {
        const EosKeyValue *opt = eos_pkg_option_at(pkg, i);
        eos_shell_cmd_text(&cmd, " --");
        eos_shell_cmd_word(&cmd, opt->key);
        eos_shell_cmd_text(&cmd, "=");
        eos_shell_cmd_arg(&cmd, opt->value);
    }
    return eos_shell_cmd_run(&cmd, "Autotools configure");
}

static EosResult autotools_build(EosBackend *self, const char *build_dir, int jobs) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " -j");
    eos_shell_cmd_int(&cmd, jobs > 0 ? jobs : 4);
    return eos_shell_cmd_run(&cmd, "Autotools build");
}

static EosResult autotools_clean(EosBackend *self, const char *build_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " distclean");
    return eos_shell_cmd_run(&cmd, "Autotools clean");
}

static EosResult autotools_install(EosBackend *self, const char *build_dir,
                                   const char *install_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " install DESTDIR=");
    eos_shell_cmd_arg(&cmd, install_dir);
    return eos_shell_cmd_run(&cmd, "Autotools install");
}

void eos_backend_autotools_init(EosBackend *b) {
    memset(b, 0, sizeof(*b));
    strncpy(b->name, "autotools", EOS_MAX_NAME - 1);
    b->type = EOS_BUILD_AUTOTOOLS;
    b->configure = autotools_configure;
    b->build = autotools_build;
    b->install = autotools_install;
    b->clean = autotools_clean;
}
