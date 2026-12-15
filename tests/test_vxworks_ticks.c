// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/*
 * A long VxWorks timeout stays long. Ticks were turned into milliseconds in 32
 * bits, so at 10 ms a tick a watchdog set for 429496730 ticks (about 50 days)
 * fired after 4 ms, and a wait that long timed out almost at once.
 *
 * The layer's sources are #included and the kernel calls stubbed to record
 * the milliseconds they are given.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>

#include <eos/kernel.h>
#include "../services/vxworks/src/vxworks_sem.c"
#include "../services/vxworks/src/vxworks_wd.c"

static uint32_t last_ms;

int eos_sem_create(eos_sem_handle_t *out, uint32_t initial, uint32_t max)
{ (void)initial; (void)max; *out = 0; return EOS_KERN_OK; }
int eos_sem_wait(eos_sem_handle_t h, uint32_t ms)
{ (void)h; last_ms = ms; return EOS_KERN_OK; }
int eos_sem_post(eos_sem_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_sem_delete(eos_sem_handle_t h) { (void)h; return EOS_KERN_OK; }
uint32_t eos_sem_get_count(eos_sem_handle_t h) { (void)h; return 0; }
int eos_mutex_create(eos_mutex_handle_t *out) { *out = 0; return EOS_KERN_OK; }
int eos_mutex_lock(eos_mutex_handle_t h, uint32_t ms)
{ (void)h; last_ms = ms; return EOS_KERN_OK; }
int eos_mutex_unlock(eos_mutex_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_mutex_delete(eos_mutex_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                       uint32_t period_ms, bool auto_reload,
                       eos_swtimer_callback_t cb, void *ctx)
{
    (void)name; (void)auto_reload; (void)cb; (void)ctx;
    *out = 0; last_ms = period_ms;
    return EOS_KERN_OK;
}
int eos_swtimer_start(eos_swtimer_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_swtimer_stop(eos_swtimer_handle_t h) { (void)h; return EOS_KERN_OK; }
int eos_swtimer_delete(eos_swtimer_handle_t h) { (void)h; return EOS_KERN_OK; }

static void expired(int parameter) { (void)parameter; }

static const struct { int ticks; uint32_t ms; } cases[] = {
    { 1,         10u },
    { 429496729, 4294967290u },        /* the most that fits */
    { 429496730, UINT32_MAX - 1u },    /* wrapped to 4 */
    { INT32_MAX, UINT32_MAX - 1u },
};

int main(void)
{
    SEM_ID sem = semMCreate(0);
    WDOG_ID wd = wdCreate();
    assert(sem != SEM_ID_NULL && wd != WDOG_ID_NULL);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        assert(semTake(sem, cases[i].ticks) == OK);
        assert(last_ms == cases[i].ms);
        assert(wdStart(wd, cases[i].ticks, expired, 0) == OK);
        assert(last_ms == cases[i].ms);
    }
    /* A long timeout is still not "forever", and the two markers hold. */
    assert(UINT32_MAX - 1u != EOS_WAIT_FOREVER);
    assert(semTake(sem, WAIT_FOREVER) == OK && last_ms == EOS_WAIT_FOREVER);
    assert(semTake(sem, NO_WAIT) == OK && last_ms == EOS_NO_WAIT);

    printf("test_vxworks_ticks: all checks passed\n");
    return 0;
}
