// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/backend.h"
#include "eos/shell_cmd.h"
#include "eos/log.h"
#include <stdio.h>
#include <string.h>

/* Written into the build directory by configure: the path of the
 * package's Cargo.toml. */
#define CARGO_MANIFEST_MARKER ".eos-cargo-manifest"

static EosResult cargo_configure(EosBackend *self, const char *src_dir,
                                 const char *build_dir, const char *toolchain_file,
                                 const EosPackage *pkg) {
    (void)self; (void)pkg;

    if (toolchain_file && toolchain_file[0]) {
        EOS_DEBUG("Cargo: toolchain file %s is not used; set a target in Cargo config",
                  toolchain_file);
    }

    /* Cargo doesn't have a separate configure step; verify Cargo.toml exists */
    char toml_path[EOS_MAX_PATH];
    snprintf(toml_path, sizeof(toml_path), "%s/Cargo.toml", src_dir);
    FILE *fp = fopen(toml_path, "r");
    if (!fp) {
        EOS_ERROR("Cargo.toml not found at %s", toml_path);
        return EOS_ERR_NOT_FOUND;
    }
    fclose(fp);

    /* build and clean are given only the build directory, and the manifest
     * is in the source directory. Record where it is. */
    char marker[EOS_MAX_PATH];
    int n = snprintf(marker, sizeof(marker), "%s/" CARGO_MANIFEST_MARKER, build_dir);
    if (n < 0 || (size_t)n >= sizeof(marker)) return EOS_ERR_OVERFLOW;
    fp = fopen(marker, "w");
    if (!fp) {
        EOS_ERROR("Cargo: cannot write %s", marker);
        return EOS_ERR_IO;
    }
    int ok = fputs(toml_path, fp) >= 0;
    if (fclose(fp) != 0) ok = 0;
    return ok ? EOS_OK : EOS_ERR_IO;
}

/* The manifest cargo_configure recorded for build_dir. */
static EosResult cargo_manifest(const char *build_dir, char *out, size_t out_sz) {
    char marker[EOS_MAX_PATH];
    int n = snprintf(marker, sizeof(marker), "%s/" CARGO_MANIFEST_MARKER, build_dir);
    if (n < 0 || (size_t)n >= sizeof(marker)) return EOS_ERR_OVERFLOW;
    FILE *fp = fopen(marker, "r");
    if (!fp) {
        EOS_ERROR("Cargo: %s is not configured (no %s)", build_dir, CARGO_MANIFEST_MARKER);
        return EOS_ERR_NOT_FOUND;
    }
    char *got = fgets(out, (int)out_sz, fp);
    fclose(fp);
    if (!got || out[0] == '\0') return EOS_ERR_NOT_FOUND;
    out[strcspn(out, "\r\n")] = '\0';
    return EOS_OK;
}

/* --manifest-path <recorded> --target-dir <build>/target: the sources stay
 * where they are, and the artifacts land in <build>/target, where
 * cargo_install looks for them. */
static EosResult cargo_locate(EosShellCmd *cmd, const char *build_dir) {
    char manifest[EOS_MAX_PATH], target_dir[EOS_MAX_PATH];
    /* The refusal every backend gives a directory the shell builder would
     * not quote (test_shell_cmd.c), before the marker is looked for. */
    if (!eos_shell_arg_is_safe(build_dir)) {
        EOS_ERROR("Cargo: refusing an unsafe build directory name");
        return EOS_ERR_INVALID;
    }
    EosResult res = cargo_manifest(build_dir, manifest, sizeof(manifest));
    if (res != EOS_OK) return res;
    int n = snprintf(target_dir, sizeof(target_dir), "%s/target", build_dir);
    if (n < 0 || (size_t)n >= sizeof(target_dir)) return EOS_ERR_OVERFLOW;
    eos_shell_cmd_text(cmd, " --manifest-path ");
    eos_shell_cmd_arg(cmd, manifest);
    eos_shell_cmd_text(cmd, " --target-dir ");
    eos_shell_cmd_arg(cmd, target_dir);
    return EOS_OK;
}

static EosResult cargo_build(EosBackend *self, const char *build_dir, int jobs) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cargo build");
    EosResult res = cargo_locate(&cmd, build_dir);
    if (res != EOS_OK) return res;
    eos_shell_cmd_text(&cmd, " --release -j ");
    eos_shell_cmd_int(&cmd, jobs > 0 ? jobs : 4);
    return eos_shell_cmd_run(&cmd, "Cargo build");
}

static EosResult cargo_install(EosBackend *self, const char *build_dir,
                               const char *install_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
#ifdef _WIN32
    eos_shell_cmd_text(&cmd, "if not exist ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "\\bin mkdir ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "\\bin && copy /Y ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "\\target\\release\\*.exe ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "\\bin\\ 2>nul");
#else
    eos_shell_cmd_text(&cmd, "mkdir -p ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "/bin && find ");
    eos_shell_cmd_arg(&cmd, build_dir);
    eos_shell_cmd_text(&cmd, "/target/release -maxdepth 1 -type f \\( -perm -0100 -o -perm -0010 -o -perm -0001 \\) -exec cp {} ");
    eos_shell_cmd_arg(&cmd, install_dir);
    eos_shell_cmd_text(&cmd, "/bin/ \\;");
#endif
    return eos_shell_cmd_run(&cmd, "Cargo install");
}

static EosResult cargo_clean(EosBackend *self, const char *build_dir) {
    (void)self;
    EosShellCmd cmd;
    eos_shell_cmd_init(&cmd);
    eos_shell_cmd_text(&cmd, "cargo clean");
    EosResult res = cargo_locate(&cmd, build_dir);
    if (res != EOS_OK) return res;
    return eos_shell_cmd_run(&cmd, "Cargo clean");
}

void eos_backend_cargo_init(EosBackend *b) {
    memset(b, 0, sizeof(*b));
    strncpy(b->name, "cargo", EOS_MAX_NAME - 1);
    b->type = EOS_BUILD_CUSTOM;
    b->configure = cargo_configure;
    b->build = cargo_build;
    b->install = cargo_install;
    b->clean = cargo_clean;
}
