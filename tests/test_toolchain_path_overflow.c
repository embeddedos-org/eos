// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "eos/toolchain.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* toolchains/arm-none-eabi-r5.yaml: a Cortex-R5 toolchain whose triple is
 * the generic arm-none-eabi. Only -mcpu says it is Cortex-R; it was
 * reported as arm-cortex-m. */
static void check_cortex_r5_is_cortex_r(void) {
    const char *path = "test_toolchain_cortex_r5.yaml";
    FILE *fp = fopen(path, "w");
    assert(fp);
    fputs("name: arm-none-eabi-r5\n"
          "target: arm-none-eabi\n"
          "cc: arm-none-eabi-gcc\n"
          "cflags: -mcpu=cortex-r5 -mfloat-abi=hard -mfpu=vfpv3-d16\n", fp);
    fclose(fp);
    EosToolchain tc;
    assert(eos_toolchain_load(&tc, path) == EOS_OK);
    remove(path);
    assert(tc.arch == EOS_ARCH_ARM_CORTEX_R);

    fp = fopen(path, "w");
    assert(fp);
    fputs("name: arm-none-eabi\n"
          "target: arm-none-eabi\n"
          "cflags: -mcpu=cortex-m7 -mthumb\n", fp);
    fclose(fp);
    assert(eos_toolchain_load(&tc, path) == EOS_OK);
    remove(path);
    assert(tc.arch == EOS_ARCH_ARM_CORTEX_M);
}

int main(void) {
    EosToolchain toolchain;
    char target[EOS_MAX_PATH];
    memset(target, 'a', sizeof(target) - 1);
    target[sizeof(target) - 1] = '\0';

    assert(eos_toolchain_load_by_target(&toolchain, target, ".") ==
           EOS_ERR_OVERFLOW);
    check_cortex_r5_is_cortex_r();
    return 0;
}
