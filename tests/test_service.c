// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eos/service.h"

static int g_svc_started = 0;
static int svc_start(void *ctx) { g_svc_started++; (void)ctx; return 0; }
static void svc_stop(void *ctx) { g_svc_started--; (void)ctx; }
static int svc_health(void *ctx) { (void)ctx; return 0; }
static int svc_fail_start(void *ctx) { (void)ctx; return -1; }

static void test_svc_init(void) {
    EosSvcManager mgr;
    assert(eos_svc_init(&mgr) == 0);
    assert(eos_svc_init(NULL) == -1);
    printf("[PASS] service init\n");
}

static void test_svc_register(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    EosSvcOps ops = { .start = svc_start, .stop = svc_stop, .health = svc_health };
    assert(eos_svc_register(&mgr, "svc1", &ops) == 0);
    assert(eos_svc_register(&mgr, "svc1", &ops) == -1);  /* dup */
    assert(eos_svc_find(&mgr, "svc1") != NULL);
    assert(eos_svc_find(&mgr, "nope") == NULL);
    printf("[PASS] service register\n");
}

static void test_svc_start_stop(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    EosSvcOps ops = { .start = svc_start, .stop = svc_stop };
    eos_svc_register(&mgr, "test", &ops);
    g_svc_started = 0;
    assert(eos_svc_start(&mgr, "test") == 0);
    assert(g_svc_started == 1);
    assert(eos_svc_get_state(&mgr, "test") == EOS_SVC_RUNNING);
    assert(eos_svc_stop(&mgr, "test") == 0);
    assert(g_svc_started == 0);
    assert(eos_svc_get_state(&mgr, "test") == EOS_SVC_STOPPED);
    printf("[PASS] service start/stop\n");
}

static void test_svc_dependencies(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    EosSvcOps ops = { .start = svc_start, .stop = svc_stop };
    eos_svc_register(&mgr, "db", &ops);
    eos_svc_register(&mgr, "app", &ops);
    eos_svc_add_dependency(&mgr, "app", "db");
    /* app can't start without db */
    assert(eos_svc_start(&mgr, "app") == -1);
    eos_svc_start(&mgr, "db");
    assert(eos_svc_start(&mgr, "app") == 0);
    printf("[PASS] service dependencies\n");
}

static void test_svc_start_all(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    EosSvcOps ops = { .start = svc_start, .stop = svc_stop };
    eos_svc_register(&mgr, "a", &ops);
    eos_svc_register(&mgr, "b", &ops);
    eos_svc_register(&mgr, "c", &ops);
    g_svc_started = 0;
    eos_svc_start_all(&mgr);
    assert(g_svc_started == 3);
    eos_svc_stop_all(&mgr);
    assert(g_svc_started == 0);
    printf("[PASS] service start_all/stop_all\n");
}

static void test_svc_restart(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    EosSvcOps ops = { .start = svc_start, .stop = svc_stop };
    eos_svc_register(&mgr, "rs", &ops);
    g_svc_started = 0;
    eos_svc_start(&mgr, "rs");
    assert(g_svc_started == 1);
    eos_svc_restart(&mgr, "rs");
    assert(g_svc_started == 1);
    printf("[PASS] service restart\n");
}

/* svc_fail_start was defined but never used, so the failure path of
 * eos_svc_start() had no coverage at all — GCC flagged the dead helper with
 * -Wunused-function. EOS_SVC_FAILED exists in the state enum; nothing checked
 * that the manager ever reaches it. */
static void test_svc_start_failure(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    EosSvcOps ops = { .start = svc_fail_start, .stop = svc_stop };
    eos_svc_register(&mgr, "broken", &ops);
    g_svc_started = 0;

    /* A start callback returning -1 must be reported as failure... */
    assert(eos_svc_start(&mgr, "broken") == -1);
    /* ...and must leave the service marked FAILED, not RUNNING. */
    assert(eos_svc_get_state(&mgr, "broken") == EOS_SVC_FAILED);
    /* The failing callback never incremented the counter. */
    assert(g_svc_started == 0);

    /* A dependent service must not start behind a failed one. */
    EosSvcOps good = { .start = svc_start, .stop = svc_stop };
    eos_svc_register(&mgr, "needs-broken", &good);
    eos_svc_add_dependency(&mgr, "needs-broken", "broken");
    assert(eos_svc_start(&mgr, "needs-broken") == -1);
    assert(g_svc_started == 0);

    printf("[PASS] service start failure\n");
}

/* A service whose dependency is down when its auto-restart comes due cannot
 * start yet. eos_svc_tick() used to mark it RESTARTING before calling
 * eos_svc_start(), which refuses without touching the state while a
 * dependency is not running. The service was left in RESTARTING, a state
 * the tick never revisits, so it was not restarted even after the
 * dependency came back. */
static int svc_health_flag(void *ctx) { return *(int *)ctx; }

static void test_svc_restart_waits_for_dependency(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    int db_health = 0, app_health = 0;
    EosSvcOps db_ops  = { .start = svc_start, .stop = svc_stop,
                          .health = svc_health_flag, .ctx = &db_health };
    EosSvcOps app_ops = { .start = svc_start, .stop = svc_stop,
                          .health = svc_health_flag, .ctx = &app_health };
    assert(eos_svc_register(&mgr, "db", &db_ops) == 0);
    assert(eos_svc_register(&mgr, "app", &app_ops) == 0);
    assert(eos_svc_add_dependency(&mgr, "app", "db") == 0);
    assert(eos_svc_set_restart_policy(&mgr, "db", EOS_SVC_RESTART_NEVER, 0, 0) == 0);
    assert(eos_svc_start_all(&mgr) == 0);
    assert(eos_svc_get_state(&mgr, "db") == EOS_SVC_RUNNING);
    assert(eos_svc_get_state(&mgr, "app") == EOS_SVC_RUNNING);

    /* Both health checks fail on the same tick: db stays down (NEVER),
     * and app's restart comes due while db is not running. */
    db_health = -1; app_health = -1;
    eos_svc_tick(&mgr, mgr.health_interval_ms);
    assert(eos_svc_get_state(&mgr, "db") == EOS_SVC_FAILED);
    assert(eos_svc_get_state(&mgr, "app") == EOS_SVC_FAILED);

    /* Once db is back, the next tick after app's restart delay (the
     * default, 1000 ms) restarts app. */
    db_health = 0; app_health = 0;
    assert(eos_svc_start(&mgr, "db") == 0);
    eos_svc_tick(&mgr, mgr.health_interval_ms + 1000);
    assert(eos_svc_get_state(&mgr, "app") == EOS_SVC_RUNNING);

    eos_svc_stop_all(&mgr);
    printf("[PASS] service restart waits for its dependency\n");
}

/* eos_svc_set_restart_policy() takes a delay_ms, and every service is
 * registered with a 1000 ms restart_delay_ms, but eos_svc_tick() never read
 * it: a service whose health check failed was restarted within the same
 * tick, and one whose start keeps failing was retried on every tick, as
 * fast as the caller ticks. */
static int g_flaky_starts;
static int svc_flaky_start(void *ctx) { (void)ctx; g_flaky_starts++; return -1; }

static void test_svc_restart_waits_for_restart_delay(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    int health = 0;
    EosSvcOps ops = { .start = svc_start, .stop = svc_stop,
                      .health = svc_health_flag, .ctx = &health };
    assert(eos_svc_register(&mgr, "net", &ops) == 0);
    assert(eos_svc_set_restart_policy(&mgr, "net", EOS_SVC_RESTART_ALWAYS,
                                      0, 2000) == 0);
    assert(eos_svc_start_all(&mgr) == 0);
    EosService *net = eos_svc_find(&mgr, "net");
    assert(net->start_count == 1);

    /* The health check fails at t = 5000: no restart before t = 7000. */
    uint32_t t = mgr.health_interval_ms;
    health = -1;
    eos_svc_tick(&mgr, t);
    assert(eos_svc_get_state(&mgr, "net") == EOS_SVC_FAILED);
    assert(net->start_count == 1);
    health = 0;
    eos_svc_tick(&mgr, t + 1);
    eos_svc_tick(&mgr, t + 1999);
    assert(eos_svc_get_state(&mgr, "net") == EOS_SVC_FAILED);
    assert(net->start_count == 1);
    eos_svc_tick(&mgr, t + 2000);
    assert(eos_svc_get_state(&mgr, "net") == EOS_SVC_RUNNING);
    assert(net->start_count == 2);
    eos_svc_stop_all(&mgr);

    /* A start that keeps failing is retried once per delay, not per tick. */
    EosSvcManager m2; eos_svc_init(&m2);
    EosSvcOps flaky = { .start = svc_flaky_start, .stop = svc_stop };
    assert(eos_svc_register(&m2, "flaky", &flaky) == 0);
    assert(eos_svc_set_restart_policy(&m2, "flaky", EOS_SVC_RESTART_ALWAYS,
                                      0, 100) == 0);
    g_flaky_starts = 0;
    assert(eos_svc_start(&m2, "flaky") == -1);
    m2.running = 1;
    for (uint32_t now = 1000; now < 2000; now++)   /* 1 s of 1 ms ticks */
        eos_svc_tick(&m2, now);
    assert(g_flaky_starts >= 9 && g_flaky_starts <= 11);

    printf("[PASS] service restart waits for its restart delay\n");
}

/* Names were copied with strncpy() into EOS_SVC_NAME_MAX bytes and accepted
 * whatever their length, but every lookup compares the whole name. A service
 * registered under a name that did not fit could never be found by it, and
 * the duplicate check missed it, so the same name registered again and
 * again; a dependency name that did not fit never matched, so the dependent
 * service could never start. */
static void test_svc_rejects_names_that_do_not_fit(void) {
    EosSvcManager mgr; eos_svc_init(&mgr);
    EosSvcOps ops = { .start = svc_start, .stop = svc_stop };
    char longest[EOS_SVC_NAME_MAX];          /* fits: MAX - 1 characters */
    char too_long[EOS_SVC_NAME_MAX + 1];     /* one character more */
    memset(longest, 'a', sizeof(longest) - 1);
    longest[sizeof(longest) - 1] = '\0';
    memset(too_long, 'a', sizeof(too_long) - 1);
    too_long[sizeof(too_long) - 1] = '\0';

    assert(eos_svc_register(&mgr, too_long, &ops) == -1);
    assert(eos_svc_register(&mgr, too_long, &ops) == -1);
    assert(mgr.count == 0);

    assert(eos_svc_register(&mgr, longest, &ops) == 0);
    assert(eos_svc_find(&mgr, longest) != NULL);

    assert(eos_svc_register(&mgr, "app", &ops) == 0);
    EosService *app = eos_svc_find(&mgr, "app");
    assert(app != NULL);

    /* The rejected dependency must not be RECORDED, not merely reported.
     * Truncated to EOS_SVC_NAME_MAX - 1 bytes it is exactly `longest`, so
     * a stored copy would quietly resolve to a real service and satisfy
     * the dependency rather than block it. */
    assert(eos_svc_add_dependency(&mgr, "app", too_long) == -1);
    assert(app->dep_count == 0);

    assert(eos_svc_add_dependency(&mgr, "app", longest) == 0);
    assert(app->dep_count == 1);

    /* And the accepted one must really gate the start: without this the
     * test would pass even if the dependency had never been stored,
     * because `longest` is started first and an empty dependency list is
     * trivially satisfied. */
    assert(eos_svc_start(&mgr, "app") == -1);
    assert(eos_svc_start(&mgr, longest) == 0);
    assert(eos_svc_start(&mgr, "app") == 0);

    eos_svc_stop_all(&mgr);
    printf("[PASS] service rejects names that do not fit\n");
}

int main(void) {
    printf("=== EoS Service Manager Tests ===\n");
    test_svc_init();
    test_svc_register();
    test_svc_start_stop();
    test_svc_start_failure();
    test_svc_dependencies();
    test_svc_start_all();
    test_svc_restart();
    test_svc_restart_waits_for_dependency();
    test_svc_restart_waits_for_restart_delay();
    test_svc_rejects_names_that_do_not_fit();
    printf("=== ALL SERVICE TESTS PASSED ===\n");
    return 0;
}
