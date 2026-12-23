// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/backend.h"
#include "eos/shell_cmd.h"
#include "backend_make.h"
#include <stdio.h>
#include <string.h>

static EosResult autotools_configure(EosBackend *self, const char *src_dir,
                                     const char *build_dir, const char *toolchain_file,
                                     const EosPackage *pkg) {
    (void)self; (void)build_dir;
    EosShellCmd cmd;
    backend_configure_script_start(&cmd, src_dir, toolchain_file);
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
    return backend_make_build(build_dir, jobs, "Autotools build");
}

static EosResult autotools_clean(EosBackend *self, const char *build_dir) {
    (void)self;
    return backend_make_target(build_dir, "distclean", "Autotools clean");
}

static EosResult autotools_install(EosBackend *self, const char *build_dir,
                                   const char *install_dir) {
    (void)self;
    return backend_make_install(build_dir, "DESTDIR", install_dir, "Autotools install");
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
