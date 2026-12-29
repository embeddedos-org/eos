// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * Command builders shared by the make-driven backends (make, autotools,
 * kbuild, buildroot, nuttx). Private to backends/src.
 */

#ifndef EOS_BACKEND_MAKE_H
#define EOS_BACKEND_MAKE_H

#include "eos/shell_cmd.h"

/* Starts a new command "make -C <dir>". */
static inline void backend_make_start(EosShellCmd *cmd, const char *dir) {
    eos_shell_cmd_init(cmd);
    eos_shell_cmd_text(cmd, "make -C ");
    eos_shell_cmd_arg(cmd, dir);
}

/* make -C <build> -j<jobs>, 4 jobs when none are given. */
static inline EosResult backend_make_build(const char *build_dir, int jobs,
                                           const char *what) {
    EosShellCmd cmd;
    backend_make_start(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " -j");
    eos_shell_cmd_int(&cmd, jobs > 0 ? jobs : 4);
    return eos_shell_cmd_run(&cmd, what);
}

/* make -C <build> <target>, for a fixed target such as "clean". */
static inline EosResult backend_make_target(const char *build_dir, const char *target,
                                            const char *what) {
    EosShellCmd cmd;
    backend_make_start(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " ");
    eos_shell_cmd_text(&cmd, target);
    return eos_shell_cmd_run(&cmd, what);
}

/* make -C <build> install <var>=<install_dir>, var being DESTDIR or the
 * like. */
static inline EosResult backend_make_install(const char *build_dir, const char *var,
                                             const char *install_dir, const char *what) {
    EosShellCmd cmd;
    backend_make_start(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " install ");
    eos_shell_cmd_text(&cmd, var);
    eos_shell_cmd_text(&cmd, "=");
    eos_shell_cmd_arg(&cmd, install_dir);
    return eos_shell_cmd_run(&cmd, what);
}

/* Starts a new command "cd <src> && ./configure [--host=<toolchain>]". */
static inline void backend_configure_script_start(EosShellCmd *cmd, const char *src_dir,
                                                  const char *toolchain_file) {
    eos_shell_cmd_init(cmd);
    eos_shell_cmd_text(cmd, "cd ");
    eos_shell_cmd_arg(cmd, src_dir);
    eos_shell_cmd_text(cmd, " && ./configure");
    if (toolchain_file && toolchain_file[0]) {
        eos_shell_cmd_text(cmd, " --host=");
        eos_shell_cmd_arg(cmd, toolchain_file);
    }
}

#endif /* EOS_BACKEND_MAKE_H */
