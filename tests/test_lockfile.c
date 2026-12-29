// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/* eos_lockfile_save() / eos_lockfile_load(): a saved lockfile reads back
 * as the same entries, and the reader's handling of a hand-edited file
 * (comments, CRLF, spacing, unknown keys, fields outside an entry). */

#include "eos/config.h"
#include "eos/lockfile.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define SAVED  "test_lockfile_saved.lock"
#define EDITED "test_lockfile_edited.lock"

static EosConfig g_cfg;
static EosLockfile g_lock;
static EosLockfile g_back;

static void set_pkg(EosPackageConfig *pc, const char *name, const char *ver,
                    const char *src, const char *hash, EosBuildType type)
{
    snprintf(pc->name, sizeof(pc->name), "%s", name);
    snprintf(pc->version, sizeof(pc->version), "%s", ver);
    snprintf(pc->source, sizeof(pc->source), "%s", src);
    snprintf(pc->hash, sizeof(pc->hash), "%s", hash);
    pc->build_type = type;
}

static void test_round_trip(void)
{
    eos_config_init(&g_cfg);
    snprintf(g_cfg.project.name, sizeof(g_cfg.project.name), "%s", "demo");
    snprintf(g_cfg.project.version, sizeof(g_cfg.project.version), "%s", "1.0.0");
    g_cfg.package_count = 3;
    set_pkg(&g_cfg.packages[0], "alpha", "1.2.3", "https://example.com/a.tgz",
            "explicit", EOS_BUILD_CMAKE);
    set_pkg(&g_cfg.packages[1], "beta", "4.5.6", "https://example.com/b.tgz",
            "", EOS_BUILD_MAKE);
    set_pkg(&g_cfg.packages[2], "gamma", "7", "", "", EOS_BUILD_NUTTX);

    assert(eos_lockfile_generate(&g_lock, &g_cfg) == EOS_OK);
    assert(eos_lockfile_save(&g_lock, SAVED) == EOS_OK);
    assert(eos_lockfile_load(&g_back, SAVED) == EOS_OK);

    assert(strcmp(g_back.project_name, "demo") == 0);
    assert(strcmp(g_back.project_version, "1.0.0") == 0);
    assert(g_back.count == 3);
    for (int i = 0; i < 3; i++) {
        const EosLockEntry *a = &g_lock.entries[i];
        const EosLockEntry *b = &g_back.entries[i];
        assert(strcmp(a->name, b->name) == 0);
        assert(strcmp(a->version, b->version) == 0);
        assert(strcmp(a->resolved_version, b->resolved_version) == 0);
        assert(strcmp(a->source, b->source) == 0);
        assert(strcmp(a->hash, b->hash) == 0);
        assert(a->build_type == b->build_type);
    }
    assert(strcmp(g_back.entries[0].hash, "explicit") == 0);
    assert(g_back.entries[2].source[0] == '\0');
    assert(eos_lockfile_is_current(&g_back, &g_cfg));

    /* A change the lockfile does not record makes it stale. */
    snprintf(g_cfg.packages[1].version, sizeof(g_cfg.packages[1].version), "%s", "4.5.7");
    assert(!eos_lockfile_is_current(&g_back, &g_cfg));

    remove(SAVED);
}

static void test_hand_edited(void)
{
    FILE *fp = fopen(EDITED, "wb");
    assert(fp != NULL);
    fputs("# comment\r\n"
          "\n"
          "project:   tidy  \r\n"
          "version: 2.0\n"
          "no colon here\n"
          "name: ignored-before-packages\n"
          "packages:\n"
          "    version: ignored-before-any-entry\n"
          "  - name: one\r\n"
          "    version: 1.0\n"
          "    resolved: 1.0.1\n"
          "    build: cmake\n"
          "    source: https://example.com/one.tgz\n"
          "    hash: abc123\n"
          "    colour: blue\n"
          "  # comment inside the list\n"
          "  -   name:   two  \n"
          "    build: make\n"
          "  - version: 9\n"
          "    version: 3.0\n"
          "project: not-a-header-any-more\n", fp);
    fclose(fp);

    assert(eos_lockfile_load(&g_back, EDITED) == EOS_OK);
    assert(strcmp(g_back.project_name, "tidy") == 0);
    assert(strcmp(g_back.project_version, "2.0") == 0);
    assert(g_back.count == 2);

    const EosLockEntry *one = &g_back.entries[0];
    assert(strcmp(one->name, "one") == 0);
    assert(strcmp(one->version, "1.0") == 0);
    assert(strcmp(one->resolved_version, "1.0.1") == 0);
    assert(one->build_type == EOS_BUILD_CMAKE);
    assert(strcmp(one->source, "https://example.com/one.tgz") == 0);
    assert(strcmp(one->hash, "abc123") == 0);

    /* "- version:" starts no entry, so the version lines after it land
     * on the entry before it. */
    const EosLockEntry *two = &g_back.entries[1];
    assert(strcmp(two->name, "two") == 0);
    assert(two->build_type == EOS_BUILD_MAKE);
    assert(strcmp(two->version, "3.0") == 0);

    remove(EDITED);
    assert(eos_lockfile_load(&g_back, EDITED) == EOS_ERR_NOT_FOUND);
}

int main(void)
{
    test_round_trip();
    test_hand_edited();
    printf("test_lockfile: all passed\n");
    return 0;
}
