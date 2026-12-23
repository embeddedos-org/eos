// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/backend.h"
#include "eos/shell_cmd.h"
#include "backend_cmake.h"
#include <stdio.h>
#include <string.h>

static EosResult cmake_configure(EosBackend *self, const char *src_dir,
                                 const char *build_dir, const char *toolchain_file,
                                 const EosPackage *pkg) {
    (void)self;
    return backend_cmake_configure(src_dir, build_dir, toolchain_file, pkg,
                                   "CMake configure");
}

static EosResult cmake_build(EosBackend *self, const char *build_dir, int jobs) {
    (void)self;
    return backend_cmake_build(build_dir, jobs, "CMake build");
}

static EosResult cmake_install(EosBackend *self, const char *build_dir,
                               const char *install_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cmake --install ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, " --prefix ");
    eos_shell_cmd_arg(&cmd, install_dir);
    return eos_shell_cmd_run(&cmd, "CMake install");
}

static EosResult cmake_clean(EosBackend *self, const char *build_dir) {
    (void)self;
    return backend_cmake_clean(build_dir, "CMake clean");
}

void eos_backend_cmake_init(EosBackend *b) {
    memset(b, 0, sizeof(*b));
    strncpy(b->name, "cmake", EOS_MAX_NAME - 1);
    b->type = EOS_BUILD_CMAKE;
    b->configure = cmake_configure;
    b->build = cmake_build;
    b->install = cmake_install;
    b->clean = cmake_clean;
}
