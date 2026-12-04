// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * eos_toolchain_load() derives tc->arch from the target triple. A 32-bit
 * RISC-V triple (riscv32-unknown-elf, riscv32-esp-elf, ...) matched none of
 * the cases and was reported as EOS_ARCH_HOST -- the host machine -- although
 * EOS_ARCH_RISCV32 exists for it.
 */

#include "eos/toolchain.h"
#include <assert.h>
#include <stdio.h>

static EosArch arch_of(const char *triple) {
    const char *path = "test_toolchain_arch.yaml";
    FILE *fp = fopen(path, "w");
    assert(fp);
    fprintf(fp, "name: t\ntarget: %s\ncc: %s-gcc\n", triple, triple);
    fclose(fp);

    EosToolchain tc;
    assert(eos_toolchain_load(&tc, path) == EOS_OK);
    remove(path);
    return tc.arch;
}

int main(void) {
    assert(arch_of("riscv32-unknown-elf") == EOS_ARCH_RISCV32);
    assert(arch_of("riscv32-esp-elf") == EOS_ARCH_RISCV32);

    /* The triples that were already recognised are unchanged. */
    assert(arch_of("riscv64-linux-gnu") == EOS_ARCH_RISCV64);
    assert(arch_of("aarch64-linux-gnu") == EOS_ARCH_ARM64);
    assert(arch_of("x86_64-linux-gnu") == EOS_ARCH_X86_64);
    assert(arch_of("arm-none-eabi") == EOS_ARCH_ARM_CORTEX_M);

    printf("test_toolchain_arch: all checks passed\n");
    return 0;
}
