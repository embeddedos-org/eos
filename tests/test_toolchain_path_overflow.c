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

    /* A line over 1023 characters came back from fgets() in pieces, and the
     * tail of a long comment was parsed as a setting of its own. */
    const char *yaml = "test_toolchain_long_line.yaml";
    FILE *fp = fopen(yaml, "w");
    assert(fp);
    fputs("name: good\n# ", fp);
    for (int i = 2; i < 1023; i++) fputc('x', fp);
    fputs("name: evil\n", fp);
    fclose(fp);
    assert(eos_toolchain_load(&toolchain, yaml) == EOS_OK);
    assert(strcmp(toolchain.name, "good") == 0);

    fp = fopen(yaml, "w");
    assert(fp);
    fputs("name: good\ncflags: ", fp);
    for (int i = 8; i < 1023; i++) fputc('x', fp);
    fputs("name: evil\n", fp);
    fclose(fp);
    assert(eos_toolchain_load(&toolchain, yaml) == EOS_ERR_OVERFLOW);
    remove(yaml);
    return 0;
}
