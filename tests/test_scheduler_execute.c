// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_scheduler_execute.c
 * @brief eos_scheduler_execute() against a recording fake backend.
 *
 * Pins what the scheduler does for each node: the dry-run path, the cache
 * hit path, the directories and job count it hands the backend, which
 * failures stop the run and which do not, and the counters it leaves.
 * Every log record of each scenario is printed, so two builds of the
 * scheduler can be compared line by line.
 *
 * The file #includes scheduler.c to reach its static compute_cache_key(),
 * which it needs to clear the cache entry a run leaves behind -- the same
 * way test_scheduler_cache_key.c does.
 */

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../core/src/scheduler.c"

#define TMP_ROOT  "test_sched_exec_tmp"
#define BUILD_DIR TMP_ROOT "/b"

static char g_trace[4096];
static EosResult g_configure_rc, g_build_rc, g_install_rc;

static void trace(const char *fmt, ...)
{
    size_t len = strlen(g_trace);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_trace + len, sizeof(g_trace) - len, fmt, ap);
    va_end(ap);
}

static EosResult fake_configure(EosBackend *self, const char *src_dir,
                                const char *build_dir, const char *toolchain,
                                const EosPackage *pkg)
{
    (void)self;
    trace("configure(%s,%s,%s,%s);", src_dir, build_dir,
          toolchain ? toolchain : "-", pkg ? pkg->name : "-");
    return g_configure_rc;
}

static EosResult fake_build(EosBackend *self, const char *build_dir, int jobs)
{
    (void)self;
    trace("build(%s,%d);", build_dir, jobs);
    return g_build_rc;
}

static EosResult fake_install(EosBackend *self, const char *build_dir,
                              const char *install_dir)
{
    (void)self;
    trace("install(%s,%s);", build_dir, install_dir);
    return g_install_rc;
}

static EosBackend g_fake;
static EosGraph g_graph;
static EosPackageSet g_pkgs;
static EosScheduler g_sched;

static void dump_log(const char *scenario)
{
    printf("--- %s\n", scenario);
    for (int i = 0; i < eos_log_ring_count(); i++) {
        const EosLogEntry *e = eos_log_ring_get(i);
        printf("%d %s\n", (int)e->level, e->message);
    }
    eos_log_ring_clear();
}

/* Graph of "withpkg" (has package metadata) then "nopkg", both built by
 * the fake backend unless `type` says otherwise. */
static void setup(EosBuildType type)
{
    int id;
    eos_graph_init(&g_graph);
    assert(eos_graph_add_node(&g_graph, "withpkg", EOS_NODE_PACKAGE, type, &id) == EOS_OK);
    assert(eos_graph_add_node(&g_graph, "nopkg", EOS_NODE_PACKAGE, type, &id) == EOS_OK);

    memset(&g_pkgs, 0, sizeof(g_pkgs));
    EosPackage *p = &g_pkgs.packages[0];
    snprintf(p->name, sizeof(p->name), "%s", "withpkg");
    snprintf(p->version, sizeof(p->version), "%s", "1.0");
    snprintf(p->hash, sizeof(p->hash), "%s", "srchash");
    snprintf(p->src_dir, sizeof(p->src_dir), "%s", TMP_ROOT "/psrc");
    snprintf(p->build_dir, sizeof(p->build_dir), "%s", TMP_ROOT "/pbuild");
    p->build_type = type;
    g_pkgs.count = 1;

    eos_scheduler_init(&g_sched, &g_graph);
    g_sched.build_dir = BUILD_DIR;
    g_sched.packages = &g_pkgs;
    g_sched.parallel_jobs = 3;

    g_trace[0] = '\0';
    g_configure_rc = g_build_rc = g_install_rc = EOS_OK;
}

static void clear_cache_entry(void)
{
    char key[EOS_MAX_PATH];
    EosCache cache;
    eos_cache_init(&cache, BUILD_DIR "/../cache");
    compute_cache_key(&g_pkgs.packages[0], NULL, key, sizeof(key));
    eos_cache_invalidate(&cache, key);
}

static EosNodeStatus status_of(const char *name)
{
    return g_graph.nodes[eos_graph_find_node(&g_graph, name)].status;
}

static void test_defaults(void)
{
    EosGraph g;
    EosScheduler s;
    eos_scheduler_init(&s, &g);
    assert(s.graph == &g);
    assert(strcmp(s.build_dir, ".eos/build") == 0);
    assert(s.parallel_jobs == 4);
    assert(s.packages == NULL && !s.dry_run);
}

static void test_dry_run(void)
{
    setup(EOS_BUILD_CUSTOM);
    g_sched.dry_run = 1;
    assert(eos_scheduler_execute(&g_sched) == EOS_OK);
    assert(g_trace[0] == '\0');
    assert(g_sched.built_count == 2 && g_sched.cached_count == 0);
    assert(status_of("withpkg") == EOS_NODE_DONE);
    assert(status_of("nopkg") == EOS_NODE_DONE);
    dump_log("dry run");
}

static void test_build_then_cache_hit(void)
{
    setup(EOS_BUILD_CUSTOM);
    clear_cache_entry();
    g_sched.toolchain_target = "tc";
    assert(eos_scheduler_execute(&g_sched) == EOS_OK);
    puts(g_trace);
    assert(g_sched.built_count == 2 && g_sched.cached_count == 0);
    assert(g_sched.failed_count == 0);
    assert(status_of("withpkg") == EOS_NODE_DONE);
    assert(status_of("nopkg") == EOS_NODE_DONE);
    /* The package's own directories, or ones under build_dir without it. */
    assert(strstr(g_trace, "configure(" TMP_ROOT "/psrc," TMP_ROOT "/pbuild,tc,withpkg);"
                           "build(" TMP_ROOT "/pbuild,3);"
                           "install(" TMP_ROOT "/pbuild," BUILD_DIR "/staging);"));
    assert(strstr(g_trace, "configure(" BUILD_DIR "/src/nopkg," BUILD_DIR "/build/nopkg,tc,-);"
                           "build(" BUILD_DIR "/build/nopkg,3);"
                           "install(" BUILD_DIR "/build/nopkg," BUILD_DIR "/staging);"));
    dump_log("first build");

    /* The second run finds the package in the cache; the node without
     * metadata has no cache key and is built again. A different toolchain
     * would be a different key, so keep the same one. */
    setup(EOS_BUILD_CUSTOM);
    g_sched.toolchain_target = "tc";
    assert(eos_scheduler_execute(&g_sched) == EOS_OK);
    assert(g_sched.built_count == 1 && g_sched.cached_count == 1);
    assert(strstr(g_trace, "withpkg") == NULL);
    assert(strstr(g_trace, "nopkg") != NULL);
    assert(status_of("withpkg") == EOS_NODE_DONE);
    dump_log("cache hit");

    {
        char key[EOS_MAX_PATH];
        compute_cache_key(&g_pkgs.packages[0], "tc", key, sizeof(key));
        eos_cache_invalidate(&g_sched.cache, key);
    }
}

static void test_failures(void)
{
    /* A failing configure stops the run with its own code. */
    setup(EOS_BUILD_CUSTOM);
    clear_cache_entry();
    g_configure_rc = EOS_ERR_IO;
    assert(eos_scheduler_execute(&g_sched) == EOS_ERR_IO);
    assert(g_sched.failed_count == 1 && g_sched.built_count == 0);
    assert(strstr(g_trace, "build(") == NULL);
    assert(status_of("withpkg") == EOS_NODE_FAILED);
    assert(status_of("nopkg") == EOS_NODE_PENDING);
    dump_log("configure fails");

    /* So does a failing build, before install. */
    setup(EOS_BUILD_CUSTOM);
    clear_cache_entry();
    g_build_rc = EOS_ERR_SYSTEM;
    assert(eos_scheduler_execute(&g_sched) == EOS_ERR_SYSTEM);
    assert(g_sched.failed_count == 1 && g_sched.built_count == 0);
    assert(strstr(g_trace, "install(") == NULL);
    dump_log("build fails");

    /* A failing install is only a warning. */
    setup(EOS_BUILD_CUSTOM);
    clear_cache_entry();
    g_install_rc = EOS_ERR_IO;
    assert(eos_scheduler_execute(&g_sched) == EOS_OK);
    assert(g_sched.failed_count == 0 && g_sched.built_count == 2);
    dump_log("install fails");
    clear_cache_entry();

    /* No backend for the node's type stops the run. */
    setup(EOS_BUILD_ZEPHYR);
    clear_cache_entry();
    assert(eos_scheduler_execute(&g_sched) == EOS_ERR_BUILD);
    assert(g_sched.failed_count == 1 && g_sched.built_count == 0);
    assert(g_trace[0] == '\0');
    assert(status_of("withpkg") == EOS_NODE_FAILED);
    assert(status_of("nopkg") == EOS_NODE_PENDING);
    dump_log("no backend");
}

int main(void)
{
    MKDIR(TMP_ROOT);
    MKDIR(BUILD_DIR);

    eos_log_set_level(EOS_LOG_DEBUG);
    eos_log_set_output(EOS_LOG_OUTPUT_RING);

    eos_backend_registry_init();
    memset(&g_fake, 0, sizeof(g_fake));
    snprintf(g_fake.name, sizeof(g_fake.name), "%s", "fake");
    g_fake.type = EOS_BUILD_CUSTOM;
    g_fake.configure = fake_configure;
    g_fake.build = fake_build;
    g_fake.install = fake_install;
    assert(eos_backend_register(&g_fake) == EOS_OK);
    eos_log_ring_clear();

    test_defaults();
    test_dry_run();
    test_build_then_cache_hit();
    test_failures();

    printf("test_scheduler_execute: all passed\n");
    return 0;
}
