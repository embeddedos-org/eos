// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/scheduler.h"
#include "eos/backend.h"
#include "eos/package.h"
#include "eos/log.h"
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(d) _mkdir(d)
#else
#include <sys/types.h>
#define MKDIR(d) mkdir(d, 0755)
#endif

#define SCHED_DEFAULT_BUILD_DIR ".eos/build"
#define SCHED_DEFAULT_JOBS      4

void eos_scheduler_init(EosScheduler *sched, EosGraph *graph) {
    memset(sched, 0, sizeof(*sched));
    sched->graph = graph;
    sched->build_dir = SCHED_DEFAULT_BUILD_DIR;
    sched->parallel_jobs = SCHED_DEFAULT_JOBS;
}

static const EosPackage *find_package_by_name(const EosPackageSet *pkgs,
                                              const char *name) {
    if (!pkgs) return NULL;
    for (int i = 0; i < pkgs->count; i++) {
        if (strcmp(pkgs->packages[i].name, name) == 0)
            return &pkgs->packages[i];
    }
    return NULL;
}

/**
 * Append to a fixed buffer and return the new length, never past the end.
 *
 * snprintf() returns the length it *would* have written, not what it wrote.
 * Accumulating that return value walks the offset past the end of the buffer
 * as soon as any one append truncates; the next call then gets a pointer past
 * the end and a size of `sizeof(buf) - len`, which underflows size_t to a
 * huge value. This clamps to what is actually in the buffer instead.
 */
static size_t append_clamped(char *buf, size_t cap, size_t len,
                             const char *fmt, const char *a, const char *b) {
    if (len >= cap - 1u) return cap - 1u;
    int n = b ? snprintf(buf + len, cap - len, fmt, a, b)
              : snprintf(buf + len, cap - len, fmt, a);
    if (n < 0) return len;
    return ((size_t)n >= cap - len) ? cap - 1u : len + (size_t)n;
}

static void compute_cache_key(const EosPackage *pkg, const char *toolchain,
                              char *key, size_t key_sz) {
    char input[2048];
    int  n = snprintf(input, sizeof(input), "%s:%s:%s:%s",
                      pkg->name, pkg->version,
                      eos_build_type_str(pkg->build_type),
                      toolchain ? toolchain : "host");
    size_t len = (n < 0) ? 0u
               : ((size_t)n >= sizeof(input) ? sizeof(input) - 1u : (size_t)n);

    /* Reserve room for the content hash so options can never crowd it out.
     * The hash is what identifies the source; dropping it while keeping the
     * options would let two different sources share a cache key. The old
     * `len < sizeof(input) - 128` guard was reaching for this, but it was
     * checked only before an iteration, so one long option still ran past it. */
    size_t options_cap = sizeof(input);
    if (pkg->hash[0]) {
        size_t hash_room = strlen(pkg->hash) + 2u; /* ':' + hash + NUL */
        options_cap = (hash_room < sizeof(input)) ? sizeof(input) - hash_room + 1u
                                                  : 1u;
    }

    for (int i = 0; i < eos_pkg_option_count(pkg) && len < options_cap - 1u; i++) {
        const EosKeyValue *opt = eos_pkg_option_at(pkg, i);
        len = append_clamped(input, options_cap, len, ":%s=%s",
                             opt->key, opt->value);
    }
    if (pkg->hash[0]) {
        len = append_clamped(input, sizeof(input), len, ":%s", pkg->hash, NULL);
    }
    (void)len;

    char hash[EOS_HASH_LEN];
    eos_cache_compute_hash(input, (size_t)strlen(input), hash, sizeof(hash));
    snprintf(key, key_sz, "%s-%s", pkg->name, hash);
}

/* 1 if the package's current cache key is already in the cache. */
static int cache_has_package(EosScheduler *sched, const EosPackage *pkg) {
    char cache_key[EOS_MAX_PATH];
    compute_cache_key(pkg, sched->toolchain_target, cache_key, sizeof(cache_key));

    int hit = 0;
    eos_cache_check(&sched->cache, cache_key, &hit);
    if (hit)
        EOS_INFO("  Cache hit: %s — skipping build", cache_key);
    return hit;
}

/* Record that the package was built under its current cache key. */
static void cache_store_package(EosScheduler *sched, const EosPackage *pkg) {
    char cache_key[EOS_MAX_PATH];
    compute_cache_key(pkg, sched->toolchain_target, cache_key, sizeof(cache_key));

    char hash[EOS_HASH_LEN];
    char hash_input[512];
    snprintf(hash_input, sizeof(hash_input), "%s:built", cache_key);
    eos_cache_compute_hash(hash_input, strlen(hash_input), hash, sizeof(hash));
    eos_cache_store(&sched->cache, cache_key, hash);
    EOS_DEBUG("  Cached: %s", cache_key);
}

/* The package's own directories, or <build_dir>/src/<name> and
 * <build_dir>/build/<name> for a node without package metadata. */
static void resolve_node_dirs(const EosScheduler *sched, const EosNode *node,
                              const EosPackage *pkg,
                              char src_dir[EOS_MAX_PATH],
                              char build_dir[EOS_MAX_PATH]) {
    if (pkg) {
        strncpy(src_dir, pkg->src_dir, EOS_MAX_PATH - 1);
        strncpy(build_dir, pkg->build_dir, EOS_MAX_PATH - 1);
        src_dir[EOS_MAX_PATH - 1] = '\0';
        build_dir[EOS_MAX_PATH - 1] = '\0';
    } else {
        snprintf(src_dir, EOS_MAX_PATH, "%s/src/%s",
                 sched->build_dir, node->name);
        snprintf(build_dir, EOS_MAX_PATH, "%s/build/%s",
                 sched->build_dir, node->name);
    }
}

static void mark_failed(EosScheduler *sched, EosNode *node) {
    node->status = EOS_NODE_FAILED;
    sched->failed_count++;
}

/* Configure, build and install one node with its backend. A missing
 * backend, or a failed configure or build, marks the node failed and is
 * returned; a failed install is only a warning. */
static EosResult build_node(EosScheduler *sched, EosNode *node,
                            const EosPackage *pkg) {
    EosBackend *be = eos_backend_find_by_type(node->build_type);
    if (!be) {
        EOS_ERROR("  No backend registered for %s",
                  eos_build_type_str(node->build_type));
        mark_failed(sched, node);
        return EOS_ERR_BUILD;
    }

    node->status = EOS_NODE_BUILDING;

    char src_dir[EOS_MAX_PATH];
    char build_dir[EOS_MAX_PATH];
    resolve_node_dirs(sched, node, pkg, src_dir, build_dir);
    MKDIR(build_dir);

    EOS_INFO("  Configure: %s -> %s", src_dir, build_dir);
    EosResult res = be->configure(be, src_dir, build_dir,
                                  sched->toolchain_target, pkg);
    if (res != EOS_OK) {
        EOS_ERROR("  Configure failed: %s (%s)", node->name, eos_error_str(res));
        mark_failed(sched, node);
        return res;
    }

    EOS_INFO("  Build: %s (jobs=%d)", build_dir, sched->parallel_jobs);
    res = be->build(be, build_dir, sched->parallel_jobs);
    if (res != EOS_OK) {
        EOS_ERROR("  Build failed: %s (%s)", node->name, eos_error_str(res));
        mark_failed(sched, node);
        return res;
    }

    /* Install to staging */
    char install_dir[EOS_MAX_PATH];
    snprintf(install_dir, sizeof(install_dir), "%s/staging", sched->build_dir);
    MKDIR(install_dir);

    EOS_INFO("  Install: %s -> %s", build_dir, install_dir);
    res = be->install(be, build_dir, install_dir);
    if (res != EOS_OK) {
        EOS_WARN("  Install returned non-zero (non-fatal): %s", node->name);
    }
    return EOS_OK;
}

EosResult eos_scheduler_execute(EosScheduler *sched) {
    EosGraph *g = sched->graph;

    EOS_CHECK(eos_graph_topological_sort(g));

    /* Initialize cache */
    char cache_dir[EOS_MAX_PATH];
    snprintf(cache_dir, sizeof(cache_dir), "%s/../cache",
             sched->build_dir);
    eos_cache_init(&sched->cache, cache_dir);

    EOS_INFO("=== Build Execution ===");
    EOS_INFO("  Targets:   %d", g->sorted_count);
    EOS_INFO("  Build dir: %s", sched->build_dir);
    EOS_INFO("  Jobs:      %d", sched->parallel_jobs);
    if (sched->toolchain_target && sched->toolchain_target[0])
        EOS_INFO("  Toolchain: %s", sched->toolchain_target);

    sched->built_count = 0;
    sched->cached_count = 0;
    sched->failed_count = 0;

    for (int i = 0; i < g->sorted_count; i++) {
        int idx = g->sorted_order[i];
        EosNode *node = &g->nodes[idx];

        EOS_INFO("[%d/%d] %s (%s)", i + 1, g->sorted_count,
                 node->name, eos_build_type_str(node->build_type));

        const EosPackage *pkg = find_package_by_name(sched->packages, node->name);

        /* Dry-run mode */
        if (sched->dry_run) {
            EOS_INFO("  (dry-run) backend=%s src=%s build=%s",
                     eos_build_type_str(node->build_type),
                     pkg ? pkg->src_dir : "(unknown)",
                     pkg ? pkg->build_dir : "(unknown)");
            node->status = EOS_NODE_DONE;
            sched->built_count++;
            continue;
        }

        if (pkg && cache_has_package(sched, pkg)) {
            node->status = EOS_NODE_DONE;
            sched->cached_count++;
            continue;
        }

        EosResult res = build_node(sched, node, pkg);
        if (res != EOS_OK) return res;

        node->status = EOS_NODE_DONE;
        sched->built_count++;

        if (pkg) cache_store_package(sched, pkg);

        EOS_INFO("  Done: %s", node->name);
    }

    EOS_INFO("=== Build Summary ===");
    EOS_INFO("  Built:  %d", sched->built_count);
    EOS_INFO("  Cached: %d", sched->cached_count);
    EOS_INFO("  Failed: %d", sched->failed_count);
    EOS_INFO("  Total:  %d", g->sorted_count);

    return (sched->failed_count == 0) ? EOS_OK : EOS_ERR_BUILD;
}
