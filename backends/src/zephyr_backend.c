// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/backend.h"
#include "eos/shell_cmd.h"
#include "backend_cmake.h"
#include <stdio.h>
#include <string.h>

static EosResult zephyr_configure(EosBackend *self, const char *src_dir,
                                  const char *build_dir, const char *toolchain_file,
                                  const EosPackage *pkg) {
    (void)self;
    /* Zephyr uses west + CMake under the hood */
    const char *board = eos_pkg_option_get(pkg, "board");

    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    if (board) {
        eos_shell_cmd_text(&cmd, "west build -b ");
        eos_shell_cmd_word(&cmd, board);
        eos_shell_cmd_text(&cmd, " -d ");
        eos_shell_cmd_arg(&cmd, build_dir);
        eos_shell_cmd_text(&cmd, " ");
        eos_shell_cmd_arg(&cmd, src_dir);
    } else {
        backend_append_cmake_generate(&cmd, src_dir, build_dir);
        eos_shell_cmd_text(&cmd, " -DBOARD=native_posix");
    }
    backend_append_toolchain_file(&cmd, toolchain_file);
    backend_append_defines(&cmd, pkg, "board");
    return eos_shell_cmd_run(&cmd, "Zephyr configure");
}

static EosResult zephyr_build(EosBackend *self, const char *build_dir, int jobs) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "west build -d ");
    eos_shell_cmd_arg(&cmd, build_dir);
    /* After "--" west hands arguments to CMake, not to ninja/make. */
    eos_shell_cmd_text(&cmd, " --build-opt=-j");
    eos_shell_cmd_int(&cmd, jobs > 0 ? jobs : 4);
    EosResult res = eos_shell_cmd_run(&cmd, "Zephyr build");
    if (res != EOS_ERR_BUILD) return res;   /* ran and succeeded, or was refused */

    /* west is not there or failed: the build directory is a CMake tree too. */
    return backend_cmake_build(build_dir, jobs, "Zephyr build (cmake)");
}

static EosResult zephyr_install(EosBackend *self, const char *build_dir,
                                const char *install_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
#ifdef _WIN32
    eos_shell_cmd_text(&cmd, "if not exist ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, " mkdir ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, " && copy /Y ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "\\zephyr\\zephyr.bin ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "\\firmware.bin");
#else
    eos_shell_cmd_text(&cmd, "mkdir -p ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, " && if [ -f ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "/zephyr/zephyr.bin ]; then cp -f ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "/zephyr/zephyr.bin ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "/firmware.bin; elif [ -f ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "/zephyr/zephyr.elf ]; then cp -f ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "/zephyr/zephyr.elf ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "/firmware.elf; else echo \"zephyr_install: no zephyr.bin or zephyr.elf in\" ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "/zephyr >&2; exit 1; fi");
#endif
    return eos_shell_cmd_run(&cmd, "Zephyr install");
}

static EosResult zephyr_clean(EosBackend *self, const char *build_dir) {
    (void)self;
    return backend_cmake_clean(build_dir, "Zephyr clean");
}

void eos_backend_zephyr_init(EosBackend *b) {
    memset(b, 0, sizeof(*b));
    strncpy(b->name, "zephyr", EOS_MAX_NAME - 1);
    b->type = EOS_BUILD_ZEPHYR;
    b->configure = zephyr_configure;
    b->build = zephyr_build;
    b->install = zephyr_install;
    b->clean = zephyr_clean;
}
