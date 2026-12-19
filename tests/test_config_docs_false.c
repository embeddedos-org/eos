// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * The docs switches in eos.yaml are YAML booleans. eos_config_load() read
 * a switch as off only for the exact strings "false" and "0", so
 * `enabled: False`, `enabled: FALSE`, `enabled: no` and `enabled: off`
 * all turned the docs build on -- False and FALSE are false in the YAML
 * 1.2 core schema, and no/off are false in YAML 1.1, which most YAML
 * tooling still writes.
 */

#include <stdio.h>
#include <string.h>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "eos/config.h"

/* Owner-only fixture on POSIX, as tests/test_config.c does. */
static FILE *create_fixture(const char *path)
{
#ifdef _WIN32
    return fopen(path, "w");
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
    if (fd < 0) return NULL;
    (void)fchmod(fd, S_IRUSR | S_IWUSR);
    FILE *fp = fdopen(fd, "w");
    if (!fp) close(fd);
    return fp;
#endif
}

static int load_docs(const char *enabled, const char *api, const char *user,
                     EosConfig *cfg)
{
    const char *path = "test_config_docs_false.yaml";
    FILE *fp = create_fixture(path);
    if (!fp) return -1;
    fprintf(fp, "project:\n  name: docs\n  version: 1.0\n");
    fprintf(fp, "docs:\n  enabled: %s\n  api_docs: %s\n  user_docs: %s\n",
            enabled, api, user);
    fclose(fp);
    memset(cfg, 0, sizeof(*cfg));
    EosResult r = eos_config_load(cfg, path);
    remove(path);
    return r == EOS_OK ? 0 : -1;
}

int main(void)
{
    static const char *const falses[] = {
        "false", "False", "FALSE", "no", "No", "NO", "off", "Off", "OFF", "0"
    };
    static const char *const trues[] = {
        "true", "True", "TRUE", "yes", "on", "1"
    };
    EosConfig cfg;
    int failures = 0;

    for (size_t i = 0; i < sizeof(falses) / sizeof(falses[0]); i++) {
        if (load_docs(falses[i], falses[i], falses[i], &cfg) != 0) return 1;
        if (cfg.docs.enabled || cfg.docs.api_docs || cfg.docs.user_docs) {
            fprintf(stderr, "FAIL: '%s' left the docs build switched on\n",
                    falses[i]);
            failures++;
        }
        eos_config_dispose(&cfg);
    }
    for (size_t i = 0; i < sizeof(trues) / sizeof(trues[0]); i++) {
        if (load_docs(trues[i], trues[i], trues[i], &cfg) != 0) return 1;
        if (!cfg.docs.enabled || !cfg.docs.api_docs || !cfg.docs.user_docs) {
            fprintf(stderr, "FAIL: '%s' switched the docs build off\n",
                    trues[i]);
            failures++;
        }
        eos_config_dispose(&cfg);
    }

    if (failures) return 1;
    printf("[PASS] a YAML false in the docs section switches docs off\n");
    return 0;
}
