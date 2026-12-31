// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_driver_registry.c
 * @brief Registration order in the EosDrvRegistry API (drivers/src/driver.c)
 *
 * Suspend and shutdown walk the registry backwards and resume walks it
 * forwards, so that a bus outlives the devices registered after it. These
 * tests check that the order survives eos_drv_unregister().
 */

#include "../drivers/src/driver.c"

#include <assert.h>

static char g_log[64];

static void log_driver(const EosDriver *drv)
{
    size_t len = strlen(g_log);
    assert(len + 1 < sizeof(g_log));
    g_log[len] = drv->name[0];
    g_log[len + 1] = '\0';
}

static int  on_suspend(EosDriver *drv) { log_driver(drv); return 0; }
static int  on_resume(EosDriver *drv)  { log_driver(drv); return 0; }
static void on_remove(EosDriver *drv)  { log_driver(drv); }

static EosDrvRegistry g_reg;
static EosDriver g_drv[EOS_DRV_MAX_DRIVERS];

/* Registers and binds one driver per character of @p names. */
static void setup(const char *names)
{
    memset(g_drv, 0, sizeof(g_drv));
    assert(eos_drv_init(&g_reg) == 0);
    for (int i = 0; names[i] != '\0'; i++) {
        g_drv[i].name[0]  = names[i];
        g_drv[i].class_id = EOS_DRV_CLASS_SENSOR;
        g_drv[i].suspend  = on_suspend;
        g_drv[i].resume   = on_resume;
        g_drv[i].remove   = on_remove;
        assert(eos_drv_register(&g_reg, &g_drv[i]) == 0);
        assert(eos_drv_probe(&g_reg, g_drv[i].name, NULL) == 0);
    }
    g_log[0] = '\0';
}

static void unregister(const char *name)
{
    assert(eos_drv_unregister(&g_reg, name) == 0);
    g_log[0] = '\0';
}

static void test_suspend_order_after_unregister(void)
{
    setup("abcd");
    unregister("a");
    assert(eos_drv_suspend_all(&g_reg) == 3);
    assert(strcmp(g_log, "dcb") == 0);
}

static void test_resume_order_after_unregister(void)
{
    setup("abcd");
    unregister("b");
    assert(eos_drv_resume_all(&g_reg) == 3);
    assert(strcmp(g_log, "acd") == 0);
}

static void test_shutdown_order_after_unregister(void)
{
    setup("abcd");
    unregister("a");
    eos_drv_shutdown(&g_reg);
    assert(strcmp(g_log, "dcb") == 0);
    assert(eos_drv_count(&g_reg) == 0);
}

static void test_class_index_after_unregister(void)
{
    setup("abcd");
    unregister("a");
    assert(eos_drv_find_by_class(&g_reg, EOS_DRV_CLASS_SENSOR, 0) == &g_drv[1]);
    assert(eos_drv_find_by_class(&g_reg, EOS_DRV_CLASS_SENSOR, 1) == &g_drv[2]);
    assert(eos_drv_find_by_class(&g_reg, EOS_DRV_CLASS_SENSOR, 2) == &g_drv[3]);
    assert(eos_drv_find_by_class(&g_reg, EOS_DRV_CLASS_SENSOR, 3) == NULL);
}

static void test_unregister_last_and_only(void)
{
    setup("ab");
    unregister("b");
    assert(g_drv[1].state == EOS_DRV_UNLOADED);
    assert(eos_drv_find(&g_reg, "b") == NULL);
    assert(eos_drv_find(&g_reg, "a") == &g_drv[0]);
    assert(eos_drv_unregister(&g_reg, "b") == -1);
    unregister("a");
    assert(eos_drv_count(&g_reg) == 0);
    assert(g_reg.drivers[0] == NULL);
}

static void on_remove_unregisters_a(EosDriver *drv)
{
    (void)drv;
    assert(eos_drv_unregister(&g_reg, "a") == 0);
}

/* remove() may unregister another driver, which moves the entries. */
static void test_unregister_from_remove_callback(void)
{
    setup("abcd");
    g_drv[1].remove = on_remove_unregisters_a;
    assert(eos_drv_unregister(&g_reg, "b") == 0);
    assert(eos_drv_count(&g_reg) == 2);
    assert(g_reg.drivers[0] == &g_drv[2]);
    assert(g_reg.drivers[1] == &g_drv[3]);
    assert(g_drv[1].state == EOS_DRV_UNLOADED);
}

/* A full table: the shift must stay inside drivers[], and the freed slot
 * must be usable again, at the end of the order. */
static void test_unregister_from_full_registry(void)
{
    memset(g_drv, 0, sizeof(g_drv));
    assert(eos_drv_init(&g_reg) == 0);
    for (int i = 0; i < EOS_DRV_MAX_DRIVERS; i++) {
        snprintf(g_drv[i].name, sizeof(g_drv[i].name), "drv%d", i);
        assert(eos_drv_register(&g_reg, &g_drv[i]) == 0);
    }
    assert(eos_drv_unregister(&g_reg, "drv0") == 0);
    assert(eos_drv_count(&g_reg) == EOS_DRV_MAX_DRIVERS - 1);
    assert(eos_drv_register(&g_reg, &g_drv[0]) == 0);
    for (int i = 0; i < EOS_DRV_MAX_DRIVERS; i++) {
        assert(g_reg.drivers[i] == &g_drv[(i + 1) % EOS_DRV_MAX_DRIVERS]);
    }
}

int main(void)
{
    test_suspend_order_after_unregister();
    test_resume_order_after_unregister();
    test_shutdown_order_after_unregister();
    test_class_index_after_unregister();
    test_unregister_last_and_only();
    test_unregister_from_remove_callback();
    test_unregister_from_full_registry();
    printf("test_driver_registry: all tests passed\n");
    return 0;
}
