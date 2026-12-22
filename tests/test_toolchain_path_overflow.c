// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "eos/toolchain.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    EosToolchain toolchain;
    char target[EOS_MAX_PATH];
    memset(target, 'a', sizeof(target) - 1);
    target[sizeof(target) - 1] = '\0';

    assert(eos_toolchain_load_by_target(&toolchain, target, ".") ==
           EOS_ERR_OVERFLOW);

    /* A descriptor saved with a UTF-8 byte order mark (PowerShell 5.1's
     * default) must still name its toolchain: the mark is not part of the
     * first key. */
    FILE *fp = fopen("test_toolchain_bom.yaml", "wb");
    assert(fp != NULL);
    fputs("\xEF\xBB\xBFname: bom-gcc\r\n", fp);
    fputs("target: arm-none-eabi\r\n", fp);
    fclose(fp);
    assert(eos_toolchain_load(&toolchain, "test_toolchain_bom.yaml") == EOS_OK);
    remove("test_toolchain_bom.yaml");
    assert(strcmp(toolchain.name, "bom-gcc") == 0);
    assert(strcmp(toolchain.target_triple, "arm-none-eabi") == 0);
    return 0;
}
