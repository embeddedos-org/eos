// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/toolchain.h"
#include "eos/log.h"
#include "eos/strutil.h"
#include <stdio.h>
#include <string.h>

static EosArch arch_from_target(const char *target) {
    if (strstr(target, "aarch64") || strstr(target, "arm64"))
        return EOS_ARCH_ARM64;
    if (strstr(target, "x86_64") || strstr(target, "x86-64"))
        return EOS_ARCH_X86_64;
    if (strstr(target, "riscv64"))
        return EOS_ARCH_RISCV64;
    if (strstr(target, "arm-none-eabi"))
        return EOS_ARCH_ARM_CORTEX_M;
    return EOS_ARCH_HOST;
}

EosResult eos_toolchain_load(EosToolchain *tc, const char *yaml_path) {
    FILE *fp = fopen(yaml_path, "r");
    if (!fp) {
        EOS_ERROR("Cannot open toolchain: %s", yaml_path);
        return EOS_ERR_IO;
    }

    memset(tc, 0, sizeof(*tc));
    char line[1024];

    while (fgets(line, sizeof(line), fp)) {
        eos_str_strip_eol(line);

        char *trimmed = eos_str_trim(line);
        if (trimmed[0] == '\0' || trimmed[0] == '#') continue;

        char *colon = strchr(trimmed, ':');
        if (!colon) continue;

        *colon = '\0';
        char *key = eos_str_trim(trimmed);
        char *val = eos_str_trim(colon + 1);

        if (strcmp(key, "name") == 0)           EOS_STR_COPY(tc->name, val);
        else if (strcmp(key, "target") == 0)    EOS_STR_COPY(tc->target_triple, val);
        else if (strcmp(key, "cc") == 0)        EOS_STR_COPY(tc->cc, val);
        else if (strcmp(key, "cxx") == 0)       EOS_STR_COPY(tc->cxx, val);
        else if (strcmp(key, "ar") == 0)        EOS_STR_COPY(tc->ar, val);
        else if (strcmp(key, "ld") == 0)        EOS_STR_COPY(tc->ld, val);
        else if (strcmp(key, "sysroot") == 0)   EOS_STR_COPY(tc->sysroot, val);
        else if (strcmp(key, "cflags") == 0)    EOS_STR_COPY(tc->cflags, val);
        else if (strcmp(key, "ldflags") == 0)   EOS_STR_COPY(tc->ldflags, val);
    }

    fclose(fp);

    tc->arch = arch_from_target(tc->target_triple);

    EOS_INFO("Toolchain loaded: %s (%s, arch=%s)",
               tc->name, tc->target_triple, eos_arch_str(tc->arch));
    return EOS_OK;
}

EosResult eos_toolchain_detect_host(EosToolchain *tc) {
    memset(tc, 0, sizeof(*tc));
    EOS_STR_COPY(tc->name, "host");
    tc->arch = EOS_ARCH_HOST;

#ifdef _WIN32
    EOS_STR_COPY(tc->target_triple, "x86_64-pc-windows-msvc");
    EOS_STR_COPY(tc->cc, "cl.exe");
    EOS_STR_COPY(tc->cxx, "cl.exe");
    EOS_STR_COPY(tc->ar, "lib.exe");
    EOS_STR_COPY(tc->ld, "link.exe");
#elif defined(__APPLE__)
    EOS_STR_COPY(tc->target_triple, "x86_64-apple-darwin");
    EOS_STR_COPY(tc->cc, "cc");
    EOS_STR_COPY(tc->cxx, "c++");
    EOS_STR_COPY(tc->ar, "ar");
    EOS_STR_COPY(tc->ld, "ld");
#else
    EOS_STR_COPY(tc->target_triple, "x86_64-linux-gnu");
    EOS_STR_COPY(tc->cc, "gcc");
    EOS_STR_COPY(tc->cxx, "g++");
    EOS_STR_COPY(tc->ar, "ar");
    EOS_STR_COPY(tc->ld, "ld");
#endif

    EOS_INFO("Detected host toolchain: %s", tc->target_triple);
    return EOS_OK;
}

EosResult eos_toolchain_load_by_target(EosToolchain *tc, const char *target,
                                            const char *search_dir) {
    char path[EOS_MAX_PATH];
    int path_length = snprintf(path, sizeof(path), "%s/%s.yaml", search_dir,
                               target);
    if (path_length < 0 || (size_t)path_length >= sizeof(path))
        return EOS_ERR_OVERFLOW;

    FILE *fp = fopen(path, "r");
    if (fp) {
        fclose(fp);
        return eos_toolchain_load(tc, path);
    }

    EOS_WARN("No toolchain YAML for '%s', detecting host", target);
    return eos_toolchain_detect_host(tc);
}

void eos_toolchain_dump(const EosToolchain *tc) {
    printf("Toolchain: %s\n", tc->name);
    printf("  Target: %s (arch: %s)\n", tc->target_triple, eos_arch_str(tc->arch));
    printf("  CC:     %s\n", tc->cc);
    printf("  CXX:    %s\n", tc->cxx);
    printf("  AR:     %s\n", tc->ar);
    printf("  LD:     %s\n", tc->ld);
    if (tc->sysroot[0]) printf("  Sysroot: %s\n", tc->sysroot);
    if (tc->cflags[0])  printf("  CFLAGS:  %s\n", tc->cflags);
    if (tc->ldflags[0]) printf("  LDFLAGS: %s\n", tc->ldflags);
}
