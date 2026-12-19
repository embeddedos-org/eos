/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 EmbeddedOS Project
 *
 * @file test_pkg_arch_name.c
 * @brief eos_pkg_arch_name() names every architecture in eapp_arch_t.
 *
 * eapp_arch_t lists 48 architectures and the .eapp header carries one
 * supported_archs[] slot for each, but eos_pkg_arch_name() knew only seven
 * of them: riscv32, mips, powerpc, avr and 37 others came back as
 * "unknown", so `eos-pkg list`, `eos-pkg info` and the install message
 * could not say which architecture a package was installed for.
 */

#include <stdio.h>
#include <string.h>

#include "eos_pkg.h"

#define ASSERT(cond)                                                          \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

int main(void)
{
    /* The spelling is the boards/<board>.yaml `arch:` spelling. */
    static const char *const expected[EAPP_ARCH_COUNT] = {
        "arm64", "armv7", "x86_64", "riscv64", "riscv32", "wasm", "jvm",
        "mips", "mips64", "powerpc", "ppc64", "sparc", "sparc64", "m68k",
        "sh", "avr", "avr32", "pic16", "pic18", "pic24", "dspic", "pic32",
        "msp430", "c28x", "c6000", "pru", "rl78", "rx", "tricore", "c166",
        "microblaze", "nios2", "openrisc", "lm32", "blackfin", "sharc",
        "hexagon", "ceva", "arc", "8051", "loongarch", "parisc", "ia64",
        "alpha", "s390", "cris", "kalimba", "xtensa",
    };

    printf("=== eos_pkg_arch_name ===\n");

    for (int a = 0; a < EAPP_ARCH_COUNT; a++) {
        const char *name = eos_pkg_arch_name((eapp_arch_t)a);
        if (name == NULL || strcmp(name, expected[a]) != 0) {
            fprintf(stderr, "[FAIL] arch %d: got \"%s\", expected \"%s\"\n",
                    a, name ? name : "(null)", expected[a]);
            return 1;
        }
    }
    printf("[PASS] every eapp_arch_t value has its own name\n");

    /* Two architectures must never share a name: the name is what list and
     * info print to tell packages apart. */
    for (int a = 0; a < EAPP_ARCH_COUNT; a++)
        for (int b = a + 1; b < EAPP_ARCH_COUNT; b++)
            ASSERT(strcmp(eos_pkg_arch_name((eapp_arch_t)a),
                          eos_pkg_arch_name((eapp_arch_t)b)) != 0);
    printf("[PASS] no two architectures share a name\n");

    /* Out of range is still "unknown". */
    ASSERT(strcmp(eos_pkg_arch_name(EAPP_ARCH_COUNT), "unknown") == 0);
    ASSERT(strcmp(eos_pkg_arch_name((eapp_arch_t)-1), "unknown") == 0);
    printf("[PASS] a value outside eapp_arch_t is \"unknown\"\n");

    return 0;
}
