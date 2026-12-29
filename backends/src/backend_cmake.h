// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * Command builders shared by the CMake-based backends (cmake, freertos,
 * zephyr) and the -D options that meson takes in the same form. Private
 * to backends/src.
 */

#ifndef EOS_BACKEND_CMAKE_H
#define EOS_BACKEND_CMAKE_H

#include "eos/package.h"
#include "eos/shell_cmd.h"
#include <string.h>

/* -D<key>=<value> for every option; the key unquoted as one word, the value
 * quoted. A value with spaces used to split into two arguments. */
static inline void backend_append_defines(EosShellCmd *cmd, const EosPackage *pkg,
                                          const char *skip_key) {
    int option_count = eos_pkg_option_count(pkg);
    for (int i = 0; i < option_count; i++) {
        const EosKeyValue *opt = eos_pkg_option_at(pkg, i);
        if (skip_key && strcmp(opt->key, skip_key) == 0) continue;
        eos_shell_cmd_text(cmd, " -D");
        eos_shell_cmd_word(cmd, opt->key);
        eos_shell_cmd_text(cmd, "=");
        eos_shell_cmd_arg(cmd, opt->value);
    }
}

/* Appends "cmake -S <src> -B <build> -G Ninja". */
static inline void backend_append_cmake_generate(EosShellCmd *cmd, const char *src_dir,
                                                 const char *build_dir) {
    eos_shell_cmd_text(cmd, "cmake -S ");
    eos_shell_cmd_arg(cmd, src_dir);
    eos_shell_cmd_text(cmd, " -B ");
    eos_shell_cmd_arg(cmd, build_dir);
    eos_shell_cmd_text(cmd, " -G Ninja");
}

/* Appends " -DCMAKE_TOOLCHAIN_FILE=<file>" when a toolchain file is given. */
static inline void backend_append_toolchain_file(EosShellCmd *cmd,
                                                 const char *toolchain_file) {
    if (toolchain_file && toolchain_file[0]) {
        eos_shell_cmd_text(cmd, " -DCMAKE_TOOLCHAIN_FILE=");
        eos_shell_cmd_arg(cmd, toolchain_file);
    }
}

/* cmake -S <src> -B <build> -G Ninja [-DCMAKE_TOOLCHAIN_FILE=..] -D<options> */
static inline EosResult backend_cmake_configure(const char *src_dir, const char *build_dir,
                                                const char *toolchain_file,
                                                const EosPackage *pkg, const char *what) {
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    backend_append_cmake_generate(&cmd, src_dir, build_dir);
    backend_append_toolchain_file(&cmd, toolchain_file);
    backend_append_defines(&cmd, pkg, NULL);
    return eos_shell_cmd_run(&cmd, what);
}

/* cmake --build <build> -j <jobs>, 4 jobs when none are given. */
static inline EosResult backend_cmake_build(const char *build_dir, int jobs,
                                            const char *what) {
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cmake --build ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " -j ");
    eos_shell_cmd_int(&cmd, jobs > 0 ? jobs : 4);
    return eos_shell_cmd_run(&cmd, what);
}

/* cmake --build <build> --target clean */
static inline EosResult backend_cmake_clean(const char *build_dir, const char *what) {
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cmake --build ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " --target clean");
    return eos_shell_cmd_run(&cmd, what);
}

#endif /* EOS_BACKEND_CMAKE_H */
