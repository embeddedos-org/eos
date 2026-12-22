// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/config.h"
#include "eos/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void eos_config_init(EosConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    strncpy(cfg->workspace.backend, "ninja", EOS_MAX_NAME - 1);
    strncpy(cfg->workspace.build_dir, ".eos/build", EOS_MAX_PATH - 1);
    strncpy(cfg->workspace.cache_dir, ".eos/cache", EOS_MAX_PATH - 1);
    cfg->system.kind = EOS_SYSTEM_LINUX;
    cfg->system.image_format = EOS_IMG_RAW;
    cfg->system.rootfs.init = EOS_INIT_BUSYBOX;
    strncpy(cfg->system.rootfs.hostname, "eos", EOS_MAX_NAME - 1);

    cfg->docs.enabled = 1;
    cfg->docs.api_docs = 1;
    cfg->docs.user_docs = 1;
    strncpy(cfg->docs.api_tool, "doxygen", EOS_MAX_NAME - 1);
    strncpy(cfg->docs.site_tool, "mkdocs", EOS_MAX_NAME - 1);
}

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s) - 1;
    while (end > s && isspace((unsigned char)*end)) *end-- = '\0';
    return s;
}

static int indent_spaces(const char *line) {
    int n = 0;
    while (line[n] == ' ') n++;
    return n;
}

/* Nesting depth of a line, in steps of the file's own indentation.
 * The parser's section rules are written in levels ("system's children
 * are at level 1"), and the level used to be spaces / 2. YAML lets a file
 * indent by any consistent amount, and in a file indented by four spaces
 * every child of a top-level section landed on level 2 -- so `rootfs:`
 * after a `kernel:` block was not seen as kernel's sibling, its keys were
 * read as kernel keys (rootfs `provider:` overwrote the kernel provider),
 * and system's own keys after that block were dropped. */
static int indent_level(const char *line, int unit) {
    return indent_spaces(line) / unit;
}

/* A package index is only safe to dereference when a `- name:` entry claimed
 * a slot for it. It is -1 before the first entry and after one is refused for
 * exceeding EOS_MAX_PACKAGES, so both ends have to be checked. */
#define PKG_IDX_VALID(i) ((i) >= 0 && (i) < EOS_MAX_PACKAGES)

static int parse_kv(const char *line, char *key, size_t ksz, char *val, size_t vsz) {
    const char *colon = strchr(line, ':');
    if (!colon) return -1;

    size_t klen = (size_t)(colon - line);
    if (klen >= ksz) klen = ksz - 1;
    memcpy(key, line, klen);
    key[klen] = '\0';

    const char *v = colon + 1;
    while (*v && isspace((unsigned char)*v)) v++;
    strncpy(val, v, vsz - 1);
    val[vsz - 1] = '\0';

    char *t = trim(key);
    if (t != key) memmove(key, t, strlen(t) + 1);
    return 0;
}

/* ---- #148 Step 2a: the EosConfig string table ----
 * Package options are interned here as key\0value\0 pairs instead of
 * living in a 20,480-byte inline array per package. The table is a heap
 * arena owned by EosConfig, lazily allocated on first intern; a NULL
 * table means "empty". Interning returns the byte offset of the pair.
 * Allocation failure is reported to the caller — never a silent
 * truncate (the bug class the Step 0c dropped-option diagnostic exists
 * to catch). Growing the table may move it, so packages hold offsets,
 * and eos_config_load() refreshes their borrowed pointers at the end. */
static int options_table_intern(EosConfig *cfg, const char *key,
                                const char *val, uint32_t *off_out) {
    size_t klen = strlen(key) + 1;
    size_t vlen = strlen(val) + 1;
    if (cfg->options_table_len + klen + vlen > cfg->options_table_cap) {
        size_t new_cap = cfg->options_table_cap ? cfg->options_table_cap : 4096;
        while (new_cap < cfg->options_table_len + klen + vlen) new_cap *= 2;
        char *grown = realloc(cfg->options_table, new_cap);
        if (!grown) return -1;
        cfg->options_table = grown;
        cfg->options_table_cap = new_cap;
    }
    *off_out = (uint32_t)cfg->options_table_len;
    memcpy(cfg->options_table + cfg->options_table_len, key, klen);
    memcpy(cfg->options_table + cfg->options_table_len + klen, val, vlen);
    cfg->options_table_len += klen + vlen;
    return 0;
}

void eos_config_dispose(EosConfig *cfg) {
    if (!cfg) return;
    free(cfg->options_table);
    cfg->options_table = NULL;
    cfg->options_table_len = 0;
    cfg->options_table_cap = 0;
    for (int i = 0; i < cfg->package_count && i < EOS_MAX_PACKAGES; i++) {
        cfg->packages[i].options_table = NULL;
        cfg->packages[i].options_off = 0;
        cfg->packages[i].option_count = 0;
    }
}

typedef enum {
    SEC_NONE,
    SEC_PROJECT,
    SEC_WORKSPACE,
    SEC_TOOLCHAIN,
    SEC_TOOLCHAIN_LINUX,
    SEC_TOOLCHAIN_RTOS,
    SEC_LAYERS,
    SEC_PACKAGES,
    SEC_SYSTEM,
    SEC_SYSTEM_KERNEL,
    SEC_SYSTEM_ROOTFS,
    SEC_SYSTEM_RTOS,
    SEC_SYSTEM_RTOS_ENTRY,
    SEC_SYSTEM_LINUX,
    SEC_PKG_ENTRY,
    SEC_PKG_BUILD,
    SEC_PKG_DEPS,
    SEC_PKG_OPTIONS,
    SEC_DOCS
} Section;

EosResult eos_config_load(EosConfig *cfg, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        EOS_ERROR("Cannot open config: %s", path);
        return EOS_ERR_IO;
    }

    /* A live config may already own a string table; release it before
     * init's memset would orphan it (#148 Step 2a lifetime contract). */
    if (cfg->options_table) eos_config_dispose(cfg);
    eos_config_init(cfg);

    char line[1024];
    Section section = SEC_NONE;
    int pkg_idx = -1;
    int rtos_idx = -1;
    int pkg_key_indent = 2; /* indent of the current package's own keys */
    int dropped_options = 0; /* #148 Step 0c: options dropped at the cap */
    int indent_unit = 0;     /* spaces per level; set by the first child key */
    int prev_spaces = -1;    /* indentation of the previous significant line */

    while (fgets(line, sizeof(line), fp)) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        nl = strchr(line, '\r');
        if (nl) *nl = '\0';

        char *trimmed = trim(line);
        if (trimmed[0] == '\0' || trimmed[0] == '#') continue;

        /* The step is the column of the first mapping key that sits
         * directly under a top-level key. A list item is not used, and
         * neither is a key under one: YAML lets "- " sit at its parent's
         * column or one step in, so those columns say nothing about the
         * step. Until a step is seen, it is two spaces, as before. */
        int spaces = indent_spaces(line);
        if (indent_unit == 0 && prev_spaces == 0 && spaces > 0 && trimmed[0] != '-')
            indent_unit = spaces;
        prev_spaces = spaces;
        int indent = indent_level(line, indent_unit > 0 ? indent_unit : 2);
        char key[EOS_MAX_NAME] = {0};
        char val[EOS_MAX_PATH] = {0};

        /* list item: "- something" */
        if (trimmed[0] == '-') {
            char *item = trim(trimmed + 1);

            if (section == SEC_LAYERS) {
                if (cfg->layer_count < EOS_MAX_LAYERS) {
                    strncpy(cfg->layers[cfg->layer_count], item, EOS_MAX_PATH - 1);
                    cfg->layer_count++;
                }
            } else if (section == SEC_PACKAGES ||
                       section == SEC_PKG_ENTRY ||
                       section == SEC_PKG_BUILD ||
                       section == SEC_PKG_OPTIONS ||
                       section == SEC_PKG_DEPS) {
                if (parse_kv(item, key, sizeof(key), val, sizeof(val)) == 0 &&
                    strcmp(key, "name") == 0) {
                    pkg_idx = cfg->package_count;
                    pkg_key_indent = indent + 1;
                    if (pkg_idx < EOS_MAX_PACKAGES) {
                        strncpy(cfg->packages[pkg_idx].name, val, EOS_MAX_NAME - 1);
                        cfg->package_count++;
                        section = SEC_PKG_ENTRY;
                    } else {
                        /* Bug fix: EOS_MAX_PACKAGES exceeded. pkg_idx is now
                         * out of range for cfg->packages[]. Fall back to the
                         * neutral SEC_PACKAGES state so the "key: val" lines
                         * that follow (belonging to this rejected package)
                         * are NOT dispatched into SEC_PKG_ENTRY/SEC_PKG_BUILD/
                         * SEC_PKG_OPTIONS below, which would otherwise index
                         * cfg->packages[pkg_idx] out of bounds -- previously
                         * this silently corrupted memory adjacent to the
                         * packages[] array (package_count and beyond). */
                        EOS_ERROR("Too many packages in config (max %d); ignoring '%s'",
                                   EOS_MAX_PACKAGES, val);
                        section = SEC_PACKAGES;
                    }
                } else if (section == SEC_PKG_DEPS &&
                           pkg_idx >= 0 && pkg_idx < EOS_MAX_PACKAGES) {
                    if (cfg->packages[pkg_idx].dep_count < EOS_MAX_DEPS) {
                        strncpy(cfg->packages[pkg_idx].deps[cfg->packages[pkg_idx].dep_count],
                                item, EOS_MAX_NAME - 1);
                        cfg->packages[pkg_idx].dep_count++;
                    }
                }
            } else if (section == SEC_SYSTEM_RTOS || section == SEC_SYSTEM_RTOS_ENTRY) {
                /* "- provider: freertos" starts a new RTOS entry */
                if (parse_kv(item, key, sizeof(key), val, sizeof(val)) == 0 &&
                    strcmp(key, "provider") == 0) {
                    rtos_idx = cfg->system.rtos_count;
                    if (rtos_idx < EOS_MAX_RTOS) {
                        cfg->system.rtos[rtos_idx].provider = eos_rtos_provider_from_str(val);
                        cfg->system.rtos_count++;
                        section = SEC_SYSTEM_RTOS_ENTRY;
                    }
                }
            }
            continue;
        }

        if (parse_kv(trimmed, key, sizeof(key), val, sizeof(val)) != 0) continue;

        /* top-level sections */
        if (indent == 0) {
            if (strcmp(key, "project") == 0)       { section = SEC_PROJECT; continue; }
            if (strcmp(key, "workspace") == 0)      { section = SEC_WORKSPACE; continue; }
            if (strcmp(key, "toolchain") == 0)      { section = SEC_TOOLCHAIN; continue; }
            if (strcmp(key, "layers") == 0)         { section = SEC_LAYERS; continue; }
            if (strcmp(key, "packages") == 0)       { section = SEC_PACKAGES; continue; }
            if (strcmp(key, "system") == 0)         { section = SEC_SYSTEM; continue; }
            if (strcmp(key, "docs") == 0)           { section = SEC_DOCS; continue; }
        }

        /* A key at system's own child indent belongs to system, not to
         * whichever sub-section was descended into last. Without this,
         * `system.linux` swallowed the sibling `rtos:` in every hybrid
         * config: SEC_SYSTEM_LINUX handles only `provider`, `kernel` and
         * `rootfs`, so the RTOS list was never entered, rtos_count stayed 0,
         * and a hybrid build produced no RTOS firmware without saying so.
         * SEC_SYSTEM_KERNEL already popped back for one specific sibling;
         * this does it for all of them, which is what the indentation means.
         *
         * The guard is structural rather than a list of the seven keys that
         * `case SEC_SYSTEM:` happens to handle today. A key list here is a
         * second authority on what a system child key is, kept in step with
         * the switch below by hand and by nothing else -- add an eighth key
         * there and the swallow returns for it, silently, with no test that
         * fails. Every descendant of a system sub-section sits at indent >= 2
         * (system.linux.provider at 2, rtos entry keys at 3) and list items
         * `continue` before reaching here, so indent <= 1 is exactly the
         * "back at system's own child level" condition. */
        if (indent <= 1 &&
            (section == SEC_SYSTEM_LINUX || section == SEC_SYSTEM_KERNEL ||
             section == SEC_SYSTEM_ROOTFS || section == SEC_SYSTEM_RTOS ||
             section == SEC_SYSTEM_RTOS_ENTRY)) {
            section = SEC_SYSTEM;
        }

        /* Same shape, one section up. SEC_TOOLCHAIN_LINUX popped back for
         * exactly one sibling and SEC_TOOLCHAIN_RTOS for none, so a `target:`
         * written at toolchain's own indent after the linux:/rtos: blocks
         * landed in toolchain.rtos_target instead of toolchain.target --
         * silently, exactly as rtos_count stayed 0. No config under examples/
         * is ordered that way today, which is the only reason it has not
         * bitten. */
        if (indent <= 1 &&
            (section == SEC_TOOLCHAIN_LINUX || section == SEC_TOOLCHAIN_RTOS)) {
            section = SEC_TOOLCHAIN;
        }

        /* And for a package entry. Package keys sit one level below their
         * "- name:" line (indent 2 under "  - name:", 1 under a compact
         * "- name:"); build/options children one level deeper. SEC_PKG_BUILD
         * popped back for three named siblings and SEC_PKG_OPTIONS /
         * SEC_PKG_DEPS for none, so `source:`/`hash:` after `build:` were
         * dropped, any key after a `deps:` list was dropped, and a `deps:`
         * after `options:` was interned as an option named "deps". The level
         * is taken from the entry rather than fixed at 2, so the compact
         * layout's build/options children are not mistaken for package keys. */
        if (indent <= pkg_key_indent &&
            (section == SEC_PKG_BUILD || section == SEC_PKG_OPTIONS ||
             section == SEC_PKG_DEPS)) {
            section = SEC_PKG_ENTRY;
        }

        /* sub-sections */
        switch (section) {
        case SEC_PROJECT:
            if (strcmp(key, "name") == 0)    strncpy(cfg->project.name, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "version") == 0) strncpy(cfg->project.version, val, EOS_MAX_NAME - 1);
            break;
        case SEC_WORKSPACE:
            if (strcmp(key, "backend") == 0)   strncpy(cfg->workspace.backend, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "build_dir") == 0) strncpy(cfg->workspace.build_dir, val, EOS_MAX_PATH - 1);
            if (strcmp(key, "cache_dir") == 0) strncpy(cfg->workspace.cache_dir, val, EOS_MAX_PATH - 1);
            break;
        case SEC_TOOLCHAIN:
            if (strcmp(key, "target") == 0) strncpy(cfg->toolchain.target, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "linux") == 0)  { section = SEC_TOOLCHAIN_LINUX; continue; }
            if (strcmp(key, "rtos") == 0)   { section = SEC_TOOLCHAIN_RTOS; continue; }
            break;
        case SEC_TOOLCHAIN_LINUX:
            if (strcmp(key, "target") == 0) strncpy(cfg->toolchain.target, val, EOS_MAX_NAME - 1);
            break;
        case SEC_TOOLCHAIN_RTOS:
            if (strcmp(key, "target") == 0) strncpy(cfg->toolchain.rtos_target, val, EOS_MAX_NAME - 1);
            break;
        case SEC_SYSTEM:
            if (strcmp(key, "kind") == 0)     cfg->system.kind = eos_system_kind_from_str(val);
            if (strcmp(key, "kernel") == 0)   { section = SEC_SYSTEM_KERNEL; continue; }
            if (strcmp(key, "rootfs") == 0)   { section = SEC_SYSTEM_ROOTFS; continue; }
            if (strcmp(key, "rtos") == 0)     { section = SEC_SYSTEM_RTOS; continue; }
            if (strcmp(key, "linux") == 0)    { section = SEC_SYSTEM_LINUX; continue; }
            if (strcmp(key, "image_format") == 0) {
                if (strcmp(val, "raw") == 0)       cfg->system.image_format = EOS_IMG_RAW;
                else if (strcmp(val, "qcow2") == 0) cfg->system.image_format = EOS_IMG_QCOW2;
                else if (strcmp(val, "iso") == 0)   cfg->system.image_format = EOS_IMG_ISO;
                else if (strcmp(val, "tar") == 0)   cfg->system.image_format = EOS_IMG_TAR;
            }
            if (strcmp(key, "output") == 0) strncpy(cfg->system.output, val, EOS_MAX_PATH - 1);
            break;
        case SEC_SYSTEM_LINUX:
            if (strcmp(key, "provider") == 0) {
                strncpy(cfg->system.kernel.provider, val, EOS_MAX_NAME - 1);
                strncpy(cfg->system.rootfs.provider, val, EOS_MAX_NAME - 1);
            }
            if (strcmp(key, "kernel") == 0)   { section = SEC_SYSTEM_KERNEL; continue; }
            if (strcmp(key, "rootfs") == 0)   { section = SEC_SYSTEM_ROOTFS; continue; }
            break;
        case SEC_SYSTEM_KERNEL:
            if (strcmp(key, "provider") == 0)  strncpy(cfg->system.kernel.provider, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "defconfig") == 0) strncpy(cfg->system.kernel.defconfig, val, EOS_MAX_PATH - 1);
            if (indent <= 1 && strcmp(key, "rootfs") == 0) { section = SEC_SYSTEM_ROOTFS; continue; }
            break;
        case SEC_SYSTEM_ROOTFS:
            if (strcmp(key, "provider") == 0)  strncpy(cfg->system.rootfs.provider, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "hostname") == 0)  strncpy(cfg->system.rootfs.hostname, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "init") == 0) {
                if (strcmp(val, "sysvinit") == 0)       cfg->system.rootfs.init = EOS_INIT_SYSVINIT;
                else if (strcmp(val, "systemd") == 0)    cfg->system.rootfs.init = EOS_INIT_SYSTEMD;
                else if (strcmp(val, "busybox") == 0)    cfg->system.rootfs.init = EOS_INIT_BUSYBOX;
                else                                    cfg->system.rootfs.init = EOS_INIT_NONE;
            }
            break;
        case SEC_SYSTEM_RTOS:
            /* Single RTOS config (system.kind: rtos) */
            if (strcmp(key, "provider") == 0) {
                rtos_idx = 0;
                cfg->system.rtos[0].provider = eos_rtos_provider_from_str(val);
                if (cfg->system.rtos_count == 0) cfg->system.rtos_count = 1;
                section = SEC_SYSTEM_RTOS_ENTRY;
            }
            break;
        case SEC_SYSTEM_RTOS_ENTRY:
            if (rtos_idx >= 0 && rtos_idx < EOS_MAX_RTOS) {
                EosRtosConfig *rc = &cfg->system.rtos[rtos_idx];
                if (strcmp(key, "provider") == 0) rc->provider = eos_rtos_provider_from_str(val);
                if (strcmp(key, "board") == 0)    strncpy(rc->board, val, EOS_MAX_NAME - 1);
                if (strcmp(key, "core") == 0)     strncpy(rc->core, val, EOS_MAX_NAME - 1);
                if (strcmp(key, "entry") == 0)    strncpy(rc->entry, val, EOS_MAX_PATH - 1);
                if (strcmp(key, "output") == 0)   strncpy(rc->output, val, EOS_MAX_PATH - 1);
                if (strcmp(key, "format") == 0)   rc->format = eos_firmware_format_from_str(val);
            }
            break;
        case SEC_PKG_ENTRY:
            /* Defense in depth: pkg_idx should always be in range here given
             * the SEC_PACKAGES fallback above, but bound it explicitly since
             * this indexes cfg->packages[] directly. */
            if (pkg_idx < 0 || pkg_idx >= EOS_MAX_PACKAGES) break;
            if (strcmp(key, "version") == 0) strncpy(cfg->packages[pkg_idx].version, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "source") == 0)  strncpy(cfg->packages[pkg_idx].source, val, EOS_MAX_URL - 1);
            if (strcmp(key, "hash") == 0)    strncpy(cfg->packages[pkg_idx].hash, val, EOS_HASH_LEN - 1);
            if (strcmp(key, "build") == 0)   { section = SEC_PKG_BUILD; continue; }
            if (strcmp(key, "deps") == 0)    { section = SEC_PKG_DEPS; continue; }
            if (strcmp(key, "options") == 0) { section = SEC_PKG_OPTIONS; continue; }
            break;
        case SEC_PKG_BUILD:
            if (pkg_idx < 0 || pkg_idx >= EOS_MAX_PACKAGES) break;
            if (strcmp(key, "type") == 0) {
                cfg->packages[pkg_idx].build_type = eos_build_type_from_str(val);
            }
            break;
        case SEC_PKG_OPTIONS:
            if (pkg_idx >= 0 && pkg_idx < EOS_MAX_PACKAGES) {
                if (cfg->packages[pkg_idx].option_count < EOS_MAX_OPTIONS) {
                    /* #148 Step 2a: intern into the config's string table.
                     * Keys/values keep the historical truncation bounds
                     * (EOS_MAX_NAME / EOS_MAX_PATH, as the inline array's
                     * fixed fields imposed). */
                    char tkey[EOS_MAX_NAME];
                    char tval[EOS_MAX_PATH];
                    strncpy(tkey, key, EOS_MAX_NAME - 1);
                    tkey[EOS_MAX_NAME - 1] = '\0';
                    strncpy(tval, val, EOS_MAX_PATH - 1);
                    tval[EOS_MAX_PATH - 1] = '\0';
                    uint32_t off = 0;
                    if (options_table_intern(cfg, tkey, tval, &off) != 0) {
                        fclose(fp);
                        EOS_ERROR("Out of memory interning package options from %s", path);
                        return EOS_ERR_NOMEM;
                    }
                    if (cfg->packages[pkg_idx].option_count == 0)
                        cfg->packages[pkg_idx].options_off = off;
                    cfg->packages[pkg_idx].option_count++;
                } else {
                    /* #148 Step 0c: count cap drops instead of dropping
                     * silently; reported once after the load loop. */
                    dropped_options++;
                }
            }
            break;
        case SEC_DOCS:
            if (strcmp(key, "enabled") == 0)    cfg->docs.enabled = (strcmp(val, "false") != 0 && strcmp(val, "0") != 0);
            if (strcmp(key, "api_docs") == 0)   cfg->docs.api_docs = (strcmp(val, "false") != 0 && strcmp(val, "0") != 0);
            if (strcmp(key, "user_docs") == 0)  cfg->docs.user_docs = (strcmp(val, "false") != 0 && strcmp(val, "0") != 0);
            if (strcmp(key, "output_dir") == 0) strncpy(cfg->docs.output_dir, val, EOS_MAX_PATH - 1);
            if (strcmp(key, "api_tool") == 0)   strncpy(cfg->docs.api_tool, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "api_config") == 0) strncpy(cfg->docs.api_config, val, EOS_MAX_PATH - 1);
            if (strcmp(key, "site_tool") == 0)  strncpy(cfg->docs.site_tool, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "site_config") == 0) strncpy(cfg->docs.site_config, val, EOS_MAX_PATH - 1);
            if (strcmp(key, "title") == 0)      strncpy(cfg->docs.title, val, EOS_MAX_NAME - 1);
            if (strcmp(key, "logo") == 0)       strncpy(cfg->docs.logo, val, EOS_MAX_PATH - 1);
            break;
        default:
            break;
        }
    }

    fclose(fp);
    /* The table may have moved as it grew; refresh every package's
     * borrowed pointer now that interning is done (#148 Step 2a). */
    for (int i = 0; i < cfg->package_count; i++)
        cfg->packages[i].options_table = cfg->options_table;
    if (dropped_options > 0) {
        EOS_WARN("Dropped %d package option(s) beyond EOS_MAX_OPTIONS (%d) while loading %s",
                 dropped_options, EOS_MAX_OPTIONS, path);
    }
    EOS_INFO("Loaded config: %s (%s v%s)", path, cfg->project.name, cfg->project.version);
    return EOS_OK;
}

/* ---- #148 Step 0a accessors, Step 2a storage ----
 * Readers over the config-owned string table (key\0value\0 pairs from
 * the package's options_off). No allocation, no logging. option_at()
 * materialises the pair into a static view — the returned pointer
 * stays valid until the next option_at() call; option_get() returns a
 * pointer directly into the table, valid while the owning EosConfig's
 * table lives. */

static const char *option_entry(const EosPackageConfig *pkg, int i) {
    if (!pkg || !pkg->options_table || i < 0 || i >= pkg->option_count)
        return NULL;
    const char *p = pkg->options_table + pkg->options_off;
    for (int j = 0; j < i; j++) {
        p += strlen(p) + 1; /* key */
        p += strlen(p) + 1; /* value */
    }
    return p;
}

int eos_package_option_count(const EosPackageConfig *pkg) {
    if (!pkg) return 0;
    return pkg->option_count;
}

const EosKeyValue *eos_package_option_at(const EosPackageConfig *pkg, int i) {
    static EosKeyValue view;
    const char *entry = option_entry(pkg, i);
    if (!entry) return NULL;
    memset(&view, 0, sizeof(view));
    strncpy(view.key, entry, EOS_MAX_NAME - 1);
    strncpy(view.value, entry + strlen(entry) + 1, EOS_MAX_PATH - 1);
    return &view;
}

const char *eos_package_option_get(const EosPackageConfig *pkg, const char *key) {
    if (!pkg || !key) return NULL;
    for (int i = 0; i < pkg->option_count; i++) {
        const char *entry = option_entry(pkg, i);
        if (entry && strcmp(entry, key) == 0)
            return entry + strlen(entry) + 1;
    }
    return NULL;
}

void eos_config_dump(const EosConfig *cfg) {
    printf("Project: %s v%s\n", cfg->project.name, cfg->project.version);
    printf("Workspace:\n");
    printf("  backend:   %s\n", cfg->workspace.backend);
    printf("  build_dir: %s\n", cfg->workspace.build_dir);
    printf("  cache_dir: %s\n", cfg->workspace.cache_dir);

    printf("Toolchain:\n");
    if (cfg->toolchain.target[0])
        printf("  target: %s\n", cfg->toolchain.target);
    if (cfg->toolchain.rtos_target[0])
        printf("  rtos:   %s\n", cfg->toolchain.rtos_target);

    printf("Layers (%d):\n", cfg->layer_count);
    for (int i = 0; i < cfg->layer_count; i++) {
        printf("  - %s\n", cfg->layers[i]);
    }

    printf("Packages (%d):\n", cfg->package_count);
    for (int i = 0; i < cfg->package_count; i++) {
        printf("  - %s %s [%s]\n", cfg->packages[i].name, cfg->packages[i].version,
               eos_build_type_str(cfg->packages[i].build_type));
    }

    printf("System:\n");
    printf("  kind: %s\n", eos_system_kind_str(cfg->system.kind));

    if (cfg->system.kind == EOS_SYSTEM_LINUX || cfg->system.kind == EOS_SYSTEM_HYBRID) {
        printf("  kernel provider: %s\n", cfg->system.kernel.provider);
        printf("  rootfs provider: %s\n", cfg->system.rootfs.provider);
    }

    if (cfg->system.kind == EOS_SYSTEM_RTOS || cfg->system.kind == EOS_SYSTEM_HYBRID) {
        printf("  RTOS targets (%d):\n", cfg->system.rtos_count);
        for (int i = 0; i < cfg->system.rtos_count; i++) {
            const EosRtosConfig *rc = &cfg->system.rtos[i];
            printf("    [%d] provider: %s\n", i, eos_rtos_provider_str(rc->provider));
            if (rc->board[0])  printf("        board:    %s\n", rc->board);
            if (rc->core[0])   printf("        core:     %s\n", rc->core);
            if (rc->entry[0])  printf("        entry:    %s\n", rc->entry);
            if (rc->output[0]) printf("        output:   %s\n", rc->output);
        }
    }

    printf("Docs:\n");
    printf("  enabled:    %s\n", cfg->docs.enabled ? "yes" : "no");
    if (cfg->docs.enabled) {
        printf("  api_docs:   %s (tool: %s)\n", cfg->docs.api_docs ? "yes" : "no", cfg->docs.api_tool);
        printf("  user_docs:  %s (tool: %s)\n", cfg->docs.user_docs ? "yes" : "no", cfg->docs.site_tool);
        if (cfg->docs.output_dir[0])
            printf("  output_dir: %s\n", cfg->docs.output_dir);
    }
}

