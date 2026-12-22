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

void eos_scheduler_init(EosScheduler *sched, EosGraph *graph) {
    memset(sched, 0, sizeof(*sched));
    sched->graph = graph;
    sched->build_dir = ".eos/build";
    sched->parallel_jobs = 4;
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

/* Cache key of each graph node visited in the current run, by node index.
 * Empty for a node that has no package (so no key) or has not been reached. */
static char g_node_keys[EOS_MAX_NODES][EOS_MAX_PATH];

/**
 * The cache key a package is stored under: its own key, folded together with
 * the keys of the packages it depends on.
 *
 * compute_cache_key() covers only the package's own identity. A package built
 * against a dependency is a product of that dependency too, so with its own
 * key alone, bumping a library's version rebuilt the library and then took
 * every package linking it from the cache -- built against the old one. The
 * dependencies' keys already include *their* dependencies, so the fold is
 * transitive. Nodes are visited in topological order, so every dependency's
 * key is in g_node_keys before its dependents ask for it.
 */
static void package_cache_key(const EosScheduler *sched, const EosPackage *pkg,
                              char *key, size_t key_sz) {
    char own[EOS_MAX_PATH];
    compute_cache_key(pkg, sched->toolchain_target, own, sizeof(own));
    if (pkg->dep_count == 0) {
        snprintf(key, key_sz, "%s", own);
        return;
    }

    char digest[EOS_HASH_LEN];
    eos_cache_compute_hash(own, strlen(own), digest, sizeof(digest));
    for (int d = 0; d < pkg->dep_count; d++) {
        int idx = eos_graph_find_node(sched->graph, pkg->deps[d]);
        const char *dep_key = (idx >= 0 && g_node_keys[idx][0])
                            ? g_node_keys[idx] : pkg->deps[d];
        char input[EOS_HASH_LEN + 1 + EOS_MAX_PATH];
        snprintf(input, sizeof(input), "%s:%s", digest, dep_key);
        eos_cache_compute_hash(input, strlen(input), digest, sizeof(digest));
    }
    snprintf(key, key_sz, "%s-%s", pkg->name, digest);
}

EosResult eos_scheduler_execute(EosScheduler *sched) {
    EosGraph *g = sched->graph;

    EOS_CHECK(eos_graph_topological_sort(g));
    memset(g_node_keys, 0, sizeof(g_node_keys));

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

        /* Dry-run mode */
        if (sched->dry_run) {
            const EosPackage *pkg = find_package_by_name(sched->packages, node->name);
            EOS_INFO("  (dry-run) backend=%s src=%s build=%s",
                     eos_build_type_str(node->build_type),
                     pkg ? pkg->src_dir : "(unknown)",
                     pkg ? pkg->build_dir : "(unknown)");
            node->status = EOS_NODE_DONE;
            sched->built_count++;
            continue;
        }

        /* Find package metadata */
        const EosPackage *pkg = find_package_by_name(sched->packages, node->name);

        /* Check cache */
        if (pkg) {
            char cache_key[EOS_MAX_PATH];
            package_cache_key(sched, pkg, cache_key, sizeof(cache_key));
            snprintf(g_node_keys[idx], sizeof(g_node_keys[idx]), "%s", cache_key);

            int hit = 0;
            eos_cache_check(&sched->cache, cache_key, &hit);
            if (hit) {
                EOS_INFO("  Cache hit: %s — skipping build", cache_key);
                node->status = EOS_NODE_DONE;
                sched->cached_count++;
                continue;
            }
        }

        /* Look up backend */
        EosBackend *be = eos_backend_find_by_type(node->build_type);
        if (!be) {
            EOS_ERROR("  No backend registered for %s",
                      eos_build_type_str(node->build_type));
            node->status = EOS_NODE_FAILED;
            sched->failed_count++;
            return EOS_ERR_BUILD;
        }

        node->status = EOS_NODE_BUILDING;

        /* Resolve directories */
        char src_dir[EOS_MAX_PATH];
        char build_dir[EOS_MAX_PATH];

        if (pkg) {
            strncpy(src_dir, pkg->src_dir, EOS_MAX_PATH - 1);
            strncpy(build_dir, pkg->build_dir, EOS_MAX_PATH - 1);
            src_dir[EOS_MAX_PATH - 1] = '\0';
            build_dir[EOS_MAX_PATH - 1] = '\0';
        } else {
            snprintf(src_dir, sizeof(src_dir), "%s/src/%s",
                     sched->build_dir, node->name);
            snprintf(build_dir, sizeof(build_dir), "%s/build/%s",
                     sched->build_dir, node->name);
        }

        MKDIR(build_dir);

        /* Configure */
        EOS_INFO("  Configure: %s -> %s", src_dir, build_dir);
        EosResult res = be->configure(be, src_dir, build_dir,
                                      sched->toolchain_target, pkg);
        if (res != EOS_OK) {
            EOS_ERROR("  Configure failed: %s (%s)", node->name, eos_error_str(res));
            node->status = EOS_NODE_FAILED;
            sched->failed_count++;
            return res;
        }

        /* Build */
        EOS_INFO("  Build: %s (jobs=%d)", build_dir, sched->parallel_jobs);
        res = be->build(be, build_dir, sched->parallel_jobs);
        if (res != EOS_OK) {
            EOS_ERROR("  Build failed: %s (%s)", node->name, eos_error_str(res));
            node->status = EOS_NODE_FAILED;
            sched->failed_count++;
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

        node->status = EOS_NODE_DONE;
        sched->built_count++;

        /* Store in cache */
        if (pkg) {
            const char *cache_key = g_node_keys[idx];

            char hash[EOS_HASH_LEN];
            char hash_input[512];
            snprintf(hash_input, sizeof(hash_input), "%s:built", cache_key);
            eos_cache_compute_hash(hash_input, strlen(hash_input), hash, sizeof(hash));
            eos_cache_store(&sched->cache, cache_key, hash);
            EOS_DEBUG("  Cached: %s", cache_key);
        }

        EOS_INFO("  Done: %s", node->name);
    }

    EOS_INFO("=== Build Summary ===");
    EOS_INFO("  Built:  %d", sched->built_count);
    EOS_INFO("  Cached: %d", sched->cached_count);
    EOS_INFO("  Failed: %d", sched->failed_count);
    EOS_INFO("  Total:  %d", g->sorted_count);

    return (sched->failed_count == 0) ? EOS_OK : EOS_ERR_BUILD;
}
