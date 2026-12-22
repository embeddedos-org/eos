// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/*
 * 64-bit time (T64 slice 1, #269): the RTC timestamp and the EoS POSIX
 * timespec are 64-bit.
 *
 * Two boundaries are pinned here:
 *   - 2038: the RTC conversion for 2038-01-19 03:14:07/08 passes INT32_MAX
 *     (2148693247 under the formula), which still fits the old uint32_t
 *     return, so the old 32-bit eos_rtc_get_unix_timestamp() would NOT
 *     have wrapped there; it would have wrapped only at 2107-01-01,
 *     which passes the old UINT32_MAX return.
 *   - 49.7 days: the full 32-bit millisecond tick range (0xFFFFFFFF ms)
 *     round-trips through clock_gettime()/timespec exactly, and a timespec
 *     past 49.7 days is representable — the tick counter itself stays
 *     32-bit in this slice, so the ms conversion is still its consumer.
 *
 * posix_time.c is #included with its POSIX names renamed (it defines
 * clock_gettime/sleep/usleep/nanosleep/timer_*, which would otherwise
 * replace the host libc's), the way test_posix_io.c does. The kernel/HAL
 * calls it needs are stubbed below, so the tick is under test control
 * and eos_posix — off by default — is not needed. The RTC conversion is
 * tested through the static-inline eos_rtc_time_to_unix() in
 * hal_extended.h; EOS_ENABLE_RTC is defined here because it defaults off.
 */

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

/* RTC is off by default (eos_config.h); the conversion helper lives in the
 * #if EOS_ENABLE_RTC section of hal_extended.h. */
#define EOS_ENABLE_RTC 1
#include <eos/hal_extended.h>

#define clock_gettime eos_test_clock_gettime
#define timer_create  eos_test_timer_create
#define timer_settime eos_test_timer_settime
#define timer_delete  eos_test_timer_delete
#define sleep         eos_test_sleep
#define usleep        eos_test_usleep
#define nanosleep     eos_test_nanosleep
#include "../services/posix/src/posix_time.c"

/* ---- Stubs for the kernel/HAL calls posix_time.c needs ---- */

static uint32_t stub_tick_ms = 0;
static uint32_t stub_last_delay_ms = 0;
static uint32_t stub_last_period_ms = 0;
static bool stub_last_auto_reload = false;
static int stub_creates = 0;
static eos_swtimer_callback_t stub_last_callback = NULL;
static void *stub_last_ctx = NULL;

uint32_t eos_get_tick_ms(void) { return stub_tick_ms; }

void eos_task_delay_ms(uint32_t ms) { stub_last_delay_ms = ms; }

int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                       uint32_t period_ms, bool auto_reload,
                       eos_swtimer_callback_t callback, void *ctx) {
    (void)name;
    stub_last_period_ms = period_ms;
    stub_last_auto_reload = auto_reload;
    stub_last_callback = callback;
    stub_last_ctx = ctx;
    *out = (eos_swtimer_handle_t)stub_creates++;
    return EOS_KERN_OK;
}

int eos_swtimer_start(eos_swtimer_handle_t handle) {
    (void)handle; return EOS_KERN_OK;
}

int eos_swtimer_stop(eos_swtimer_handle_t handle) {
    (void)handle; return EOS_KERN_OK;
}

int eos_swtimer_delete(eos_swtimer_handle_t handle) {
    (void)handle; return EOS_KERN_OK;
}

/* ---- timespec width ---- */

static void test_timespec_is_64_bit(void) {
    assert(sizeof(struct timespec) == 16);
    assert(sizeof(((struct timespec){0}).tv_sec) == 8);
    assert(sizeof(((struct timespec){0}).tv_nsec) == 8);

    /* 5,000,000,000 s is the year 2128: past the old uint32_t tv_sec, which
     * would have truncated this to 705032704. */
    struct timespec ts = { .tv_sec = 5000000000LL, .tv_nsec = 999999999 };
    assert(ts.tv_sec == 5000000000LL);
    assert(ts.tv_nsec == 999999999);
    struct timespec copy = ts;
    assert(copy.tv_sec == ts.tv_sec && copy.tv_nsec == ts.tv_nsec);
    printf("[PASS] timespec is 64-bit\n");
}

/* ---- RTC conversion: 2038 and 2106 boundaries ---- */

static void test_rtc_2038_boundary(void) {
    /* True Unix time (#316): 2000-01-01T00:00:00Z is 946684800. */
    eos_rtc_time_t t2000 = { .year = 2000, .month = 1, .day = 1,
                             .hour = 0, .minute = 0, .second = 0, .weekday = 6 };
    assert(eos_rtc_time_to_unix(&t2000) == 946684800ULL);

    /* 2038-01-19 03:14:07 is INT32_MAX: the last second a signed 32-bit
     * time_t can hold. */
    eos_rtc_time_t t2038 = { .year = 2038, .month = 1, .day = 19,
                             .hour = 3, .minute = 14, .second = 7, .weekday = 2 };
    assert(eos_rtc_time_to_unix(&t2038) == 2147483647ULL);

    /* One second past the 2038 wall. */
    t2038.second = 8;
    assert(eos_rtc_time_to_unix(&t2038) == 2147483648ULL);

    /* 2106-02-07 06:28:15 is UINT32_MAX: the old uint32_t return type
     * wrapped one second later. */
    eos_rtc_time_t t2106 = { .year = 2106, .month = 2, .day = 7,
                             .hour = 6, .minute = 28, .second = 15, .weekday = 0 };
    assert(eos_rtc_time_to_unix(&t2106) == 4294967295ULL);
    t2106.second = 16;
    assert(eos_rtc_time_to_unix(&t2106) == 4294967296ULL);

    eos_rtc_time_t t2107 = { .year = 2107, .month = 1, .day = 1,
                             .hour = 0, .minute = 0, .second = 0, .weekday = 6 };
    assert(eos_rtc_time_to_unix(&t2107) == 4323283200ULL);
    printf("[PASS] RTC conversion passes the 2038 and 2106 boundaries\n");
}

/* ---- RTC conversion: the calendar (#316) ---- */

static uint64_t unix_of(uint16_t y, uint8_t mo, uint8_t d,
                        uint8_t h, uint8_t mi, uint8_t s) {
    eos_rtc_time_t t = { .year = y, .month = mo, .day = d,
                         .hour = h, .minute = mi, .second = s, .weekday = 0 };
    return eos_rtc_time_to_unix(&t);
}

static void test_rtc_month_and_year_ends(void) {
    /* The cases the old formula got wrong: the 31st and the 1st shared a
     * value, and the value jumped at the end of February and of the year. */
    assert(unix_of(2026, 1, 31, 0, 0, 0) == 1769817600ULL);
    assert(unix_of(2026, 2, 1, 0, 0, 0) == 1769904000ULL);
    assert(unix_of(2026, 3, 1, 0, 0, 0) - unix_of(2026, 2, 28, 23, 59, 59) == 1);
    assert(unix_of(2027, 1, 1, 0, 0, 0) - unix_of(2026, 12, 31, 23, 59, 59) == 1);
    assert(unix_of(2026, 11, 28, 0, 0, 0) == 1795824000ULL);

    /* Leap day: 2028 has one, 2100 does not, 2000 did. */
    assert(unix_of(2028, 2, 29, 12, 0, 0) == 1835438400ULL);
    assert(unix_of(2028, 3, 1, 0, 0, 0) - unix_of(2028, 2, 29, 23, 59, 59) == 1);
    assert(unix_of(2099, 12, 31, 23, 59, 59) == 4102444799ULL);
    assert(unix_of(2100, 3, 1, 0, 0, 0) == 4107542400ULL);
    assert(unix_of(2100, 3, 1, 0, 0, 0) - unix_of(2100, 2, 28, 23, 59, 59) == 1);
    assert(unix_of(2000, 2, 29, 0, 0, 0) == 951782400ULL);
    printf("[PASS] RTC conversion handles month ends, year ends and leap days\n");
}

static void test_rtc_every_day_is_one_day_after_the_last(void) {
    /* Walk every calendar day from the epoch to the end of 2199 with a
     * month table written here, not shared with the header. Each valid day
     * is exactly 86400 s after the one before; each day past the end of a
     * month is refused. 84006 days: a repeat or a jump anywhere fails. */
    static const uint8_t len[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    uint64_t expected = 0;
    uint32_t days = 0;
    for (uint16_t y = 1970; y < 2200; y++) {
        int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
        for (uint8_t mo = 1; mo <= 12; mo++) {
            uint8_t last = (uint8_t)(len[mo - 1] + (mo == 2 && leap ? 1 : 0));
            for (uint8_t d = 1; d <= last; d++) {
                assert(unix_of(y, mo, d, 0, 0, 0) == expected);
                assert(unix_of(y, mo, d, 23, 59, 59) == expected + 86399ULL);
                expected += 86400ULL;
                days++;
            }
            eos_rtc_time_t past = { .year = y, .month = mo,
                                    .day = (uint8_t)(last + 1) };
            assert(!eos_rtc_time_is_valid(&past));
        }
    }
    assert(days == 84006U);
    printf("[PASS] RTC conversion: every day 1970-2199 follows the last by 86400 s\n");
}

static void test_rtc_refuses_what_is_not_a_calendar_time(void) {
    eos_rtc_time_t ok = { .year = 2026, .month = 11, .day = 29,
                          .hour = 23, .minute = 59, .second = 59 };
    assert(eos_rtc_time_is_valid(&ok));

    /* No time at all is not a date either, and is not dereferenced. */
    assert(!eos_rtc_time_is_valid(NULL));
    assert(eos_rtc_time_to_unix(NULL) == 0);

    /* All-zero fields are not a date. */
    eos_rtc_time_t zero = { 0 };
    assert(!eos_rtc_time_is_valid(&zero));
    assert(eos_rtc_time_to_unix(&zero) == 0);

    eos_rtc_time_t t;
    t = ok; t.month = 0;   assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.month = 13;  assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    /* Month 13 with a day every month has: only the month bound refuses it. */
    t = ok; t.month = 13; t.day = 1;  assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.month = 255; t.day = 1; assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.day = 0;     assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.day = 31;    assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.hour = 24;   assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.minute = 60; assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.second = 60; assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);
    t = ok; t.year = 1969; assert(!eos_rtc_time_is_valid(&t) && eos_rtc_time_to_unix(&t) == 0);

    /* 29 February exists only in a leap year. */
    t = ok; t.month = 2; t.day = 29;
    t.year = 2028; assert(eos_rtc_time_is_valid(&t));
    t.year = 2026; assert(!eos_rtc_time_is_valid(&t));
    t.year = 2100; assert(!eos_rtc_time_is_valid(&t));
    t.year = 2000; assert(eos_rtc_time_is_valid(&t));

    /* The epoch itself is valid and is 0: is_valid tells it from a refusal. */
    eos_rtc_time_t epoch = { .year = 1970, .month = 1, .day = 1 };
    assert(eos_rtc_time_is_valid(&epoch));
    assert(eos_rtc_time_to_unix(&epoch) == 0);
    printf("[PASS] RTC conversion refuses fields that are not a calendar time\n");
}

/* ---- clock_gettime over the full 32-bit tick range ---- */

static void test_clock_gettime_full_tick_range(void) {
    struct timespec ts;

    /* The largest tick value: 0xFFFFFFFF ms = 49.71 days. */
    stub_tick_ms = 0xFFFFFFFFU;
    assert(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    assert(ts.tv_sec == 4294967);
    assert(ts.tv_nsec == 295000000);
    assert(timespec_to_ms(&ts) == 0xFFFFFFFFU);

    /* Just short of the wrap. */
    stub_tick_ms = 0xFFFFFF00U;
    assert(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    assert(ts.tv_sec == 4294967);
    assert(ts.tv_nsec == 40000000);
    assert(timespec_to_ms(&ts) == 0xFFFFFF00U);

    stub_tick_ms = 0;
    assert(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    assert(ts.tv_sec == 0 && ts.tv_nsec == 0);
    printf("[PASS] clock_gettime round-trips the full 32-bit tick range\n");
}

/* ---- a timespec past the 49.7-day tick is representable ---- */

static void test_timespec_beyond_tick_range(void) {
    /* 5,000,000 s is ~57.9 days — past the tick's 49.7-day wrap. The type
     * now holds it; the millisecond conversion is still the tick-domain
     * consumer (its wrap is the later T64 tick slice, not this one). */
    struct timespec ts = { .tv_sec = 5000000, .tv_nsec = 0 };
    assert(ts.tv_sec == 5000000);
    assert(ts.tv_nsec == 0);
    /* The ms conversion wraps, definedly: 5,000,000,000 ms mod 2^32. */
    assert(timespec_to_ms(&ts) == 705032704U);
    printf("[PASS] timespec holds values past the 49.7-day tick\n");
}

/* ---- sleeps and timers take the widened timespec ---- */

static void test_sleep_and_timer_take_64bit_timespec(void) {
    struct timespec req = { .tv_sec = 5, .tv_nsec = 500000000 };
    struct timespec rem;
    assert(nanosleep(&req, &rem) == 0);
    assert(stub_last_delay_ms == 5500);
    assert(rem.tv_sec == 0 && rem.tv_nsec == 0);

    assert(sleep(2) == 0);
    assert(stub_last_delay_ms == 2000);
    assert(usleep(1500) == 0);
    assert(stub_last_delay_ms == 1);
    assert(usleep(500) == 0);
    assert(stub_last_delay_ms == 1); /* minimum 1 ms granularity */

    /* A negative timespec is not a delay: it clamps to 0 ms, never a
     * huge wrapped delay. */
    struct timespec neg = { .tv_sec = -1, .tv_nsec = 0 };
    assert(timespec_to_ms(&neg) == 0);
    assert(nanosleep(&neg, &rem) == 0);
    assert(stub_last_delay_ms == 0);

    timer_t id;
    assert(timer_create(CLOCK_MONOTONIC, NULL, &id) == 0);
    struct itimerspec spec = { .it_interval = { .tv_sec = 2, .tv_nsec = 0 },
                               .it_value = { .tv_sec = 5, .tv_nsec = 0 } };
    assert(timer_settime(id, 0, &spec, NULL) == 0);
    assert(stub_last_period_ms == 5000);
    assert(!stub_last_auto_reload);
    assert(timer_delete(id) == 0);
    printf("[PASS] sleep and timers take the 64-bit timespec\n");
}

/* POSIX: the first expiry is it_value from now, every later one it_interval
 * after the last. The timer was armed with it_interval as its only period,
 * so { it_value = 5 s, it_interval = 2 s } first fired after 2 s. */
static void test_timer_first_expiry_is_it_value(void) {
    timer_t id;
    assert(timer_create(CLOCK_MONOTONIC, NULL, &id) == 0);
    struct itimerspec spec = { .it_interval = { .tv_sec = 2, .tv_nsec = 0 },
                               .it_value = { .tv_sec = 5, .tv_nsec = 0 } };
    assert(timer_settime(id, 0, &spec, NULL) == 0);
    assert(stub_last_period_ms == 5000);
    assert(!stub_last_auto_reload);

    /* The first expiry re-arms the timer as periodic at it_interval. */
    int creates = stub_creates;
    stub_last_callback((eos_swtimer_handle_t)(stub_creates - 1), stub_last_ctx);
    assert(stub_creates == creates + 1);
    assert(stub_last_period_ms == 2000);
    assert(stub_last_auto_reload);

    /* Later expiries leave the periodic timer alone. */
    stub_last_callback((eos_swtimer_handle_t)(stub_creates - 1), stub_last_ctx);
    assert(stub_creates == creates + 1);

    /* Equal value and interval need no re-arm: periodic from the start. */
    spec.it_value.tv_sec = 2;
    assert(timer_settime(id, 0, &spec, NULL) == 0);
    assert(stub_last_period_ms == 2000);
    assert(stub_last_auto_reload);
    creates = stub_creates;
    stub_last_callback((eos_swtimer_handle_t)(stub_creates - 1), stub_last_ctx);
    assert(stub_creates == creates);
    assert(timer_delete(id) == 0);
    printf("[PASS] a timer first expires after it_value, then every it_interval\n");
}

int main(void) {
    test_timespec_is_64_bit();
    test_rtc_2038_boundary();
    test_rtc_month_and_year_ends();
    test_rtc_every_day_is_one_day_after_the_last();
    test_rtc_refuses_what_is_not_a_calendar_time();
    test_clock_gettime_full_tick_range();
    test_timespec_beyond_tick_range();
    test_sleep_and_timer_take_64bit_timespec();
    test_timer_first_expiry_is_it_value();
    printf("All test_posix_time tests passed.\n");
    return 0;
}
