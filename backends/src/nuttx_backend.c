// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/backend.h"
#include "eos/shell_cmd.h"
#include "eos/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* NuttX's make flow builds in its own source tree: tools/configure.sh
 * writes .config and Make.defs there, and nuttx.bin lands there. build,
 * clean and install are only given the build directory, so configure
 * records the tree in this file inside it and they work in that tree. */
#define NUTTX_TREE_RECORD ".eos-nuttx-tree"

/* An absolute spelling of dir. Returns 0 if dir does not resolve or the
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

/* The tree configure recorded for build_dir, or build_dir itself when it
 * recorded none (configured in place, or by an older version). */
static void nuttx_tree(const char *build_dir, char *out, size_t out_sz) {
    char path[EOS_MAX_PATH];
    snprintf(out, out_sz, "%s", build_dir);
    int n = snprintf(path, sizeof(path), "%s/" NUTTX_TREE_RECORD, build_dir);
    if (n < 0 || (size_t)n >= sizeof(path)) return;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[EOS_MAX_PATH];
    if (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0]) snprintf(out, out_sz, "%s", line);
    }
    fclose(fp);
}

static EosResult nuttx_configure(EosBackend *self, const char *src_dir,
                                 const char *build_dir, const char *toolchain_file,
                                 const EosPackage *pkg) {
    (void)self;
    /* NuttX uses its own tools/configure.sh <board>:<config> flow */
    const char *board_config = eos_pkg_option_get(pkg, "board_config");
    /* The firmware pipeline passes the board as "board", as for zephyr. */
    if (!board_config) board_config = eos_pkg_option_get(pkg, "board");
    if (!board_config) board_config = "sim:nsh";

    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cd ");
    eos_shell_cmd_arg(&cmd, src_dir);
    eos_shell_cmd_text(&cmd, " && ");
    if (toolchain_file && toolchain_file[0]) {
        eos_shell_cmd_text(&cmd, "CROSS_COMPILE=");
        eos_shell_cmd_word(&cmd, toolchain_file);
        eos_shell_cmd_text(&cmd, "- ");
    }
    eos_shell_cmd_text(&cmd, "./tools/configure.sh ");
    eos_shell_cmd_word(&cmd, board_config);
    EosResult res = eos_shell_cmd_run(&cmd, "NuttX configure");
    if (res != EOS_OK || !build_dir || strcmp(build_dir, src_dir) == 0) return res;

    char tree[EOS_MAX_PATH], record[EOS_MAX_PATH];
    if (!absolute_dir(src_dir, tree, sizeof(tree))) {
        EOS_ERROR("NuttX configure: source directory not found: %s", src_dir);
        return EOS_ERR_NOT_FOUND;
    }
    int n = snprintf(record, sizeof(record), "%s/" NUTTX_TREE_RECORD, build_dir);
    if (n < 0 || (size_t)n >= sizeof(record)) return EOS_ERR_OVERFLOW;
    FILE *fp = fopen(record, "w");
    if (!fp) {
        EOS_ERROR("NuttX configure: cannot write %s", record);
        return EOS_ERR_IO;
    }
    int ok = fprintf(fp, "%s\n", tree) > 0;
    if (fclose(fp) != 0) ok = 0;
    return ok ? EOS_OK : EOS_ERR_IO;
}

static EosResult nuttx_build(EosBackend *self, const char *build_dir, int jobs) {
    (void)self;
    char tree[EOS_MAX_PATH];
    nuttx_tree(build_dir, tree, sizeof(tree));
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, " -j");
    eos_shell_cmd_int(&cmd, jobs > 0 ? jobs : 4);
    return eos_shell_cmd_run(&cmd, "NuttX build");
}

static EosResult nuttx_clean(EosBackend *self, const char *build_dir) {
    (void)self;
    char tree[EOS_MAX_PATH];
    nuttx_tree(build_dir, tree, sizeof(tree));
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "make -C ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, " distclean");
    return eos_shell_cmd_run(&cmd, "NuttX clean");
}

static EosResult nuttx_install(EosBackend *self, const char *build_dir,
                               const char *install_dir) {
    (void)self;
    char tree[EOS_MAX_PATH];
    nuttx_tree(build_dir, tree, sizeof(tree));
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
#ifdef _WIN32
    eos_shell_cmd_text(&cmd, "if not exist ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, " mkdir ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, " && copy /Y ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, "\\nuttx.bin ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "\\firmware.bin 2>nul");
#else
    eos_shell_cmd_text(&cmd, "mkdir -p ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, " && if [ -f ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, "/nuttx.bin ]; then cp -f ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, "/nuttx.bin ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "/firmware.bin; elif [ -f ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, "/nuttx ]; then cp -f ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, "/nuttx ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "/firmware.elf; else echo \"nuttx_install: no nuttx.bin or nuttx image in\" ");
    eos_shell_cmd_arg(&cmd, tree);
    eos_shell_cmd_text(&cmd, " >&2; exit 1; fi");
#endif
    return eos_shell_cmd_run(&cmd, "NuttX install");
}

void eos_backend_nuttx_init(EosBackend *b) {
    memset(b, 0, sizeof(*b));
    strncpy(b->name, "nuttx", EOS_MAX_NAME - 1);
    b->type = EOS_BUILD_NUTTX;
    b->configure = nuttx_configure;
    b->build = nuttx_build;
    b->install = nuttx_install;
    b->clean = nuttx_clean;
}
