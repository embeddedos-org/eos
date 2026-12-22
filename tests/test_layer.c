// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "eos/layer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static char g_paths[EOS_MAX_LAYERS + 1][EOS_MAX_PATH];

static void make_paths(int n)
{
    for (int i = 0; i < n; i++)
        snprintf(g_paths[i], EOS_MAX_PATH, "no_such_dir/bsp/layer%d", i);
}

int main(void)
{
    static EosLayerSet set;

    /* Exactly EOS_MAX_LAYERS paths fit: each is loaded (inferred, since no
     * layer.yaml exists) and the call succeeds. */
    make_paths(EOS_MAX_LAYERS);
    assert(eos_layer_set_load(&set, (const char (*)[EOS_MAX_PATH])g_paths,
                              EOS_MAX_LAYERS) == EOS_OK);
    assert(set.count == EOS_MAX_LAYERS);
    {
        char last[EOS_MAX_NAME];
        snprintf(last, sizeof(last), "layer%d", EOS_MAX_LAYERS - 1);
        assert(strcmp(set.layers[EOS_MAX_LAYERS - 1].name, last) == 0);
    }

    /* One path more than fits is refused, not cut to the first
     * EOS_MAX_LAYERS: a project whose last layer was dropped would build
     * without it. The set is left empty. */
    make_paths(EOS_MAX_LAYERS + 1);
    assert(eos_layer_set_load(&set, (const char (*)[EOS_MAX_PATH])g_paths,
                              EOS_MAX_LAYERS + 1) == EOS_ERR_OVERFLOW);
    assert(set.count == 0);
    assert(eos_layer_find_by_name(&set, "layer0") == NULL);

    printf("test_layer: all checks passed\n");
    return 0;
}
