// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/* eos_layer_set_load(): a layer.yaml is parsed when present, and a layer
 * directory without one is described from its path alone. */

#include "eos/layer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(d) _mkdir(d)
#define REMOVE_DIR(d) _rmdir(d)
#else
#include <unistd.h>
#define MAKE_DIR(d) mkdir(d, 0755)
#define REMOVE_DIR(d) rmdir(d)
#endif

#define TMP_DIR "test_layer_tmp"

static void write_yaml(void)
{
    MAKE_DIR(TMP_DIR);
    FILE *fp = fopen(TMP_DIR "/layer.yaml", "wb");
    assert(fp != NULL);
    fputs("# a comment\n"
          "name: my-bsp\r\n"
          "type: bsp\n"
          "description:  A board layer  \n"
          "board: rpi4\n"
          "toolchain: aarch64\n"
          "provider: acme\n"
          "provides:\n"
          "  - uart\n"
          "  -   gpio  \n"
          "unknown_key: ignored\n"
          "  - not-provided\n", fp);
    fclose(fp);
}

static void test_yaml_layer(void)
{
    static const char paths[1][EOS_MAX_PATH] = { TMP_DIR };
    EosLayerSet set;

    write_yaml();
    assert(eos_layer_set_load(&set, paths, 1) == EOS_OK);
    assert(set.count == 1);

    const EosLayer *l = &set.layers[0];
    assert(l->loaded == 1);
    assert(strcmp(l->name, "my-bsp") == 0);
    assert(l->type == EOS_LAYER_BSP);
    assert(strcmp(l->description, "A board layer") == 0);
    assert(strcmp(l->board, "rpi4") == 0);
    assert(strcmp(l->toolchain, "aarch64") == 0);
    assert(strcmp(l->provider, "acme") == 0);
    assert(strcmp(l->path, TMP_DIR "/layer.yaml") == 0);
    /* A list item after another key is not part of provides. */
    assert(l->provides_count == 2);
    assert(strcmp(l->provides[0], "uart") == 0);
    assert(strcmp(l->provides[1], "gpio") == 0);

    remove(TMP_DIR "/layer.yaml");
    REMOVE_DIR(TMP_DIR);
}

static void test_inferred_layers(void)
{
    static const char paths[][EOS_MAX_PATH] = {
        "missing/bsp/board-a",
        "missing/distro/d",
        "missing/vendor/v",
        "missing/product/p",
        "missing/rtos/r",
        "missing/core",
        "missing/coreutils/x",      /* "/core" is matched as a prefix */
        "missing/rtos/bsp/both",    /* "/bsp/" is checked before "/rtos/" */
        "missing/other/thing",
        "noslash",
    };
    static const EosLayerType want[] = {
        EOS_LAYER_BSP, EOS_LAYER_DISTRO, EOS_LAYER_VENDOR, EOS_LAYER_PRODUCT,
        EOS_LAYER_RTOS, EOS_LAYER_CORE, EOS_LAYER_CORE, EOS_LAYER_BSP,
        EOS_LAYER_UNKNOWN, EOS_LAYER_UNKNOWN,
    };
    static const char *want_name[] = {
        "board-a", "d", "v", "p", "r", "core", "x", "both", "thing", "",
    };
    const int n = (int)(sizeof(want) / sizeof(want[0]));
    EosLayerSet set;

    assert(eos_layer_set_load(&set, paths, n) == EOS_OK);
    assert(set.count == n);
    for (int i = 0; i < n; i++) {
        const EosLayer *l = &set.layers[i];
        assert(l->loaded == 0);
        assert(l->type == want[i]);
        assert(strcmp(l->name, want_name[i]) == 0);
        assert(strcmp(l->path, paths[i]) == 0);
        assert(l->provides_count == 0);
    }

    assert(eos_layer_find_by_type(&set, EOS_LAYER_RTOS) == &set.layers[4]);
    assert(eos_layer_find_by_name(&set, "both") == &set.layers[7]);
    assert(eos_layer_find_by_name(&set, "nope") == NULL);
}

int main(void)
{
    test_yaml_layer();
    test_inferred_layers();
    printf("test_layer: all passed\n");
    return 0;
}
