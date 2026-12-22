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
#define MK_PATH_SEP "\\"
#else
#define MK_PATH_SEP "/"
#endif

/* An absolute spelling of dir: configure and the forwarding Makefile both
 * use the source directory from inside the build directory. Returns 0 if
 * dir does not resolve or the result does not fit. */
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

/* A Makefile in build_dir that hands every goal, with the variables make
 * was given (DESTDIR=... on install), to the source tree's Makefile. */
static EosResult write_forwarding_makefile(const char *build_dir, const char *abs_src) {
    char path[EOS_MAX_PATH];
    int n = snprintf(path, sizeof(path), "%s/Makefile", build_dir);
    if (n < 0 || (size_t)n >= sizeof(path)) return EOS_ERR_OVERFLOW;
    FILE *fp = fopen(path, "w");
    if (!fp) {
        EOS_ERROR("Make configure: cannot write %s", path);
        return EOS_ERR_IO;
    }
    int ok = fprintf(fp,
        "# Written by the EoS make backend: the package builds in its source tree.\n"
        ".DEFAULT_GOAL := all\n"
        ".PHONY: all\n"
        "Makefile: ;\n"
        "all:\n"
        "\t$(MAKE) -C \"%s\"\n"
        "%%:\n"
        "\t$(MAKE) -C \"%s\" $@\n", abs_src, abs_src) > 0;
    if (fclose(fp) != 0) ok = 0;
    return ok ? EOS_OK : EOS_ERR_IO;
}

static EosResult make_configure(EosBackend *self, const char *src_dir,
                                const char *build_dir, const char *toolchain_file,
                                const EosPackage *pkg) {
    (void)self; (void)pkg;

    /* build, install and clean run `make -C <build_dir>`, so whatever
     * happens here has to leave a Makefile in build_dir. */
    if (!eos_shell_arg_is_safe(src_dir) || !eos_shell_arg_is_safe(build_dir)) {
        EOS_ERROR("Make configure: refusing an unsafe directory name");
        return EOS_ERR_INVALID;
    }
    char abs_src[EOS_MAX_PATH];
    if (!absolute_dir(src_dir, abs_src, sizeof(abs_src))) {
        EOS_ERROR("Make configure: source directory not found: %s", src_dir);
        return EOS_ERR_NOT_FOUND;
    }

    /* Check for configure script (autotools-style) */
    char configure_path[EOS_MAX_PATH];
    int n = snprintf(configure_path, sizeof(configure_path),
                     "%s" MK_PATH_SEP "configure", abs_src);
    if (n < 0 || (size_t)n >= sizeof(configure_path)) return EOS_ERR_OVERFLOW;

    FILE *fp = fopen(configure_path, "r");
    if (!fp) {
        EOS_DEBUG("Make: no configure script; forwarding %s to %s", build_dir, abs_src);
        return write_forwarding_makefile(build_dir, abs_src);
    }
    fclose(fp);

    /* A VPATH build: configure runs in build_dir and writes its Makefile
     * there. */
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cd ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " && ");
    eos_shell_cmd_arg(&cmd, configure_path);
    if (toolchain_file && toolchain_file[0]) {
        eos_shell_cmd_text(&cmd, " --host=");
        eos_shell_cmd_arg(&cmd, toolchain_file);
    }
    return eos_shell_cmd_run(&cmd, "Make configure");
}

static EosResult make_build(EosBackend *self, const char *build_dir, int jobs) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " -j");
    eos_shell_cmd_int(&cmd, jobs > 0 ? jobs : 4);
    return eos_shell_cmd_run(&cmd, "Make build");
}

static EosResult make_clean(EosBackend *self, const char *build_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " clean");
    return eos_shell_cmd_run(&cmd, "Make clean");
}

static EosResult make_install(EosBackend *self, const char *build_dir,
                              const char *install_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " install DESTDIR=");
    eos_shell_cmd_arg(&cmd, install_dir);
    return eos_shell_cmd_run(&cmd, "Make install");
}

void eos_backend_make_init(EosBackend *b) {
    memset(b, 0, sizeof(*b));
    strncpy(b->name, "make", EOS_MAX_NAME - 1);
    b->type = EOS_BUILD_MAKE;
    b->configure = make_configure;
    b->build = make_build;
    b->install = make_install;
    b->clean = make_clean;
}
