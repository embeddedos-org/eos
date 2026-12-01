// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_layer.c
 * @brief eos_layer_load() reads the layer's own keys, not nested ones.
 *
 * layers/ ships both shapes of layer.yaml: keys at the top level
 * (layers/bsp/generic-x86) and keys under a top-level "layer:" block
 * (layers/bsp/stm32h7). Both also carry nested blocks of their own --
 * "bootloader:\n  type: grub2", "branding:\n  name: EoS Demo" -- and a
 * nested key must not overwrite the layer's type or name.
 */

#include <stdio.h>
#include <string.h>
#include "eos/layer.h"
#include "eos/log.h"

static int tests_run = 0;
static int tests_passed = 0;

#define ASSERT(expr, msg)                                         \
    do {                                                          \
        tests_run++;                                              \
        if (!(expr)) {                                            \
            printf("  FAIL: %s (line %d)\n", msg, __LINE__);     \
        } else {                                                  \
            tests_passed++;                                       \
            printf("  PASS: %s\n", msg);                         \
        }                                                         \
    } while (0)

static const char *tmp_path = "test_layer_tmp.yaml";

static int load_text(EosLayer *layer, const char *text) {
    FILE *fp = fopen(tmp_path, "w");
    if (!fp) return 0;
    fputs(text, fp);
    fclose(fp);
    memset(layer, 0, sizeof(*layer));
    layer->type = EOS_LAYER_UNKNOWN;
    EosResult res = eos_layer_load(layer, tmp_path);
    remove(tmp_path);
    return res == EOS_OK;
}

static void test_top_level_keys_ignore_nested_blocks(void) {
    printf("test_top_level_keys_ignore_nested_blocks:\n");
    EosLayer layer;
    int ok = load_text(&layer,
        "# BSP Layer\n"
        "name: generic-x86\n"
        "type: bsp\n"
        "description: Generic x86_64 PC BSP\n"
        "\n"
        "kernel:\n"
        "  provider: kbuild\n"
        "  defconfig: x86_64_defconfig\n"
        "\n"
        "bootloader:\n"
        "  type: grub2\n"
        "\n"
        "branding:\n"
        "  name: EoS Demo\n"
        "variants:\n"
        "  min:\n"
        "    description: nested description\n");

    ASSERT(ok, "layer file loads");
    ASSERT(layer.type == EOS_LAYER_BSP, "nested 'type: grub2' does not replace the layer type");
    ASSERT(strcmp(layer.name, "generic-x86") == 0, "nested 'name:' does not replace the layer name");
    ASSERT(layer.provider[0] == '\0', "nested 'provider:' under kernel: is not the layer provider");
    ASSERT(strcmp(layer.description, "Generic x86_64 PC BSP") == 0,
           "nested 'description:' does not replace the layer description");
}

static void test_layer_block_keys_are_read(void) {
    printf("test_layer_block_keys_are_read:\n");
    EosLayer layer;
    int ok = load_text(&layer,
        "# EoS RTOS Layer\n"
        "layer:\n"
        "  name: rtos-freertos\n"
        "  type: rtos\n"
        "  description: FreeRTOS integration\n"
        "  board: stm32h743\n"
        "  toolchain: arm-none-eabi\n"
        "  provider: freertos\n"
        "  config:\n"
        "    type: heap_4\n"
        "  provides:\n"
        "    - hal-stm32h7\n"
        "    - startup-cortexm\n"
        "build:\n"
        "  type: make\n");

    ASSERT(ok, "layer file loads");
    ASSERT(strcmp(layer.name, "rtos-freertos") == 0, "name under layer: is read");
    ASSERT(layer.type == EOS_LAYER_RTOS, "type under layer: is read, deeper and later ones are not");
    ASSERT(strcmp(layer.description, "FreeRTOS integration") == 0, "description under layer: is read");
    ASSERT(strcmp(layer.board, "stm32h743") == 0, "board under layer: is read");
    ASSERT(strcmp(layer.toolchain, "arm-none-eabi") == 0, "toolchain under layer: is read");
    ASSERT(strcmp(layer.provider, "freertos") == 0, "provider under layer: is read");
    ASSERT(layer.provides_count == 2, "provides list under layer: is read");
    ASSERT(strcmp(layer.provides[1], "startup-cortexm") == 0, "provides items are kept in order");
}

int main(void) {
    eos_log_set_level(EOS_LOG_ERROR);

    printf("=== EoS Layer Tests ===\n\n");

    test_top_level_keys_ignore_nested_blocks();
    test_layer_block_keys_are_read();

    printf("\n=== Results: %d/%d passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
