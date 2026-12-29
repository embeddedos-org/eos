// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_ui_gesture.c
 * @brief Unit tests for the EoS UI gesture recognition state machine
 *
 * Exercises every gesture path: tap, double-tap, long-press, swipe
 * (4 directions), pinch-in/out, threshold configuration, callback
 * masking, and edge cases.
 *
 * The gesture source is compiled directly into this translation unit so
 * we can control the mock tick counter and inspect file-scope statics.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

/* ---- compile guards --------------------------------------------------
 * When no EOS_PRODUCT_* is defined, eos_config.h enables everything
 * (development build), including EOS_ENABLE_DISPLAY, EOS_ENABLE_TOUCH,
 * and EOS_ENABLE_UI.  No manual overrides needed here.
 * ------------------------------------------------------------------- */

/* ---- mock LVGL types & functions ------------------------------------- */

typedef struct { int32_t x1, y1, x2, y2; } lv_area_t;
typedef struct _lv_display_t lv_display_t;
typedef struct _lv_indev_t   lv_indev_t;

static uint32_t s_mock_tick = 0;
static uint32_t lv_tick_get(void) { return s_mock_tick; }

/* stub — the gesture code never calls these directly */
#define LV_DISPLAY_RENDER_MODE_FULL    0
#define LV_DISPLAY_RENDER_MODE_PARTIAL 1

/* ---- pull in the public header (types only) -------------------------- */
#include <eos/eos_config.h>
#include <eos/hal_extended.h>
#include <eos/ui.h>

/* ---- include the source under test directly -------------------------- */
/* The mock lvgl.h in tests/mocks/ satisfies the #include <lvgl.h> inside
   ui_gesture.c without pulling in the real LVGL library. */
#include "../../services/ui/src/ui_gesture.c"

/* ==================================================================== */
/*  Test framework (matches project conventions)                        */
/* ==================================================================== */

static int tests_run    = 0;
static int tests_passed = 0;

#define TEST(name) \
    static void name(void); \
    static void run_##name(void) { \
        printf("  %-55s ", #name); \
        name(); \
        tests_passed++; \
        printf("[PASS]\n"); \
    } \
    static void name(void)

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while(0)

/* ==================================================================== */
/*  Helper: capture emitted gestures                                    */
/* ==================================================================== */

#define MAX_CAPTURED 16

static eos_gesture_event_t captured[MAX_CAPTURED];
static int                 capture_count;

static void capture_cb(const eos_gesture_event_t *ev, void *ctx)
{
    (void)ctx;
    if (capture_count < MAX_CAPTURED)
        captured[capture_count++] = *ev;
}

/* Reset all static state between tests */
static void reset(void)
{
    memset(&s_gs,  0, sizeof(s_gs));
    memset(s_cbs,  0, sizeof(s_cbs));
    s_cb_count = 0;
    s_gesture_cfg = (eos_gesture_config_t){
        .swipe_min_distance = 50,
        .long_press_time_ms = 400,
        .double_tap_time_ms = 300,
        .pinch_ratio_pct    = 20,
    };
    s_mock_tick   = 0;
    capture_count = 0;
    memset(captured, 0, sizeof(captured));
}

/* Convenience: build a single-finger touch point */
static eos_touch_point_t pt(uint16_t x, uint16_t y, bool pressed)
{
    eos_touch_point_t p = {0};
    p.x = x;
    p.y = y;
    p.pressed = pressed;
    return p;
}

/* ==================================================================== */
/*  Tests                                                               */
/* ==================================================================== */

/* ---- callback registration ------------------------------------------ */

TEST(test_on_gesture_registers_callback)
{
    reset();
    int rc = eos_ui_on_gesture(EOS_GESTURE_TAP, capture_cb, NULL);
    ASSERT(rc == 0);
    ASSERT(s_cb_count == 1);
}

/* eos_ui_deinit() calls this. The callbacks used to stay, so an application
 * that registered its own after each eos_ui_init() was called twice, then
 * three times, and was refused once the table was full. */
TEST(test_reset_drops_callbacks_and_touch_state)
{
    reset();
    for (int cycle = 0; cycle < 2 * MAX_GESTURE_CBS; cycle++) {
        capture_count = 0;
        ASSERT(eos_ui_on_gesture(EOS_GESTURE_TAP, capture_cb, NULL) == 0);
        eos_touch_point_t p = pt(10, 10, true);
        s_mock_tick += 1000;
        eos_ui_gesture_feed(&p, 1);
        p = pt(10, 10, false);
        s_mock_tick += 10;
        eos_ui_gesture_feed(&p, 1);
        ASSERT(capture_count == 1);

        /* Shut down with a finger on the glass. */
        p = pt(200, 200, true);
        s_mock_tick += 1000;
        eos_ui_gesture_feed(&p, 1);
        eos_ui_gesture_reset();
        ASSERT(s_cb_count == 0);
        ASSERT(s_gs.state == GS_IDLE);
    }
    /* Settings are not the application's callbacks: they stay. */
    ASSERT(s_gesture_cfg.swipe_min_distance == 50);
}

TEST(test_on_gesture_null_cb_rejected)
{
    reset();
    int rc = eos_ui_on_gesture(EOS_GESTURE_TAP, NULL, NULL);
    ASSERT(rc == -1);
    ASSERT(s_cb_count == 0);
}

TEST(test_on_gesture_max_callbacks)
{
    reset();
    for (int i = 0; i < MAX_GESTURE_CBS; i++) {
        ASSERT(eos_ui_on_gesture(EOS_GESTURE_TAP, capture_cb, NULL) == 0);
    }
    ASSERT(eos_ui_on_gesture(EOS_GESTURE_TAP, capture_cb, NULL) == -1);
    ASSERT(s_cb_count == MAX_GESTURE_CBS);
}

/* ---- configuration -------------------------------------------------- */

TEST(test_configure_gestures_null_rejected)
{
    reset();
    ASSERT(eos_ui_configure_gestures(NULL) == -1);
}

TEST(test_configure_gestures_applies)
{
    reset();
    eos_gesture_config_t cfg = {
        .swipe_min_distance = 100,
        .long_press_time_ms = 800,
        .double_tap_time_ms = 200,
        .pinch_ratio_pct    = 30,
    };
    ASSERT(eos_ui_configure_gestures(&cfg) == 0);
    ASSERT(s_gesture_cfg.swipe_min_distance == 100);
    ASSERT(s_gesture_cfg.long_press_time_ms == 800);
    ASSERT(s_gesture_cfg.double_tap_time_ms == 200);
    ASSERT(s_gesture_cfg.pinch_ratio_pct    == 30);
}

/* ---- tap ------------------------------------------------------------ */

TEST(test_tap_basic)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 100;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);                       /* touch down */

    s_mock_tick = 120;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);                       /* release */

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_TAP);
    ASSERT(captured[0].start_x == 100);
    ASSERT(captured[0].start_y == 100);
}

TEST(test_tap_callback_mask_filters)
{
    reset();
    /* Register only for swipe-left — tap should NOT be delivered */
    eos_ui_on_gesture(EOS_GESTURE_SWIPE_LEFT, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(50, 50, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 10;
    p = pt(50, 50, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 0);
}

/* ---- double tap ----------------------------------------------------- */

TEST(test_double_tap)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* First tap */
    s_mock_tick = 100;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 120;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_TAP);

    /* Second tap within double_tap_time_ms (300 default) */
    s_mock_tick = 200;
    p = pt(105, 105, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 220;
    p = pt(105, 105, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 2);
    ASSERT(captured[1].type == EOS_GESTURE_DOUBLE_TAP);
}

TEST(test_double_tap_too_slow_becomes_two_taps)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* First tap */
    s_mock_tick = 100;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 120;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);
    ASSERT(captured[0].type == EOS_GESTURE_TAP);

    /* Second tap after 500ms — outside double-tap window */
    s_mock_tick = 620;
    p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 640;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 2);
    ASSERT(captured[1].type == EOS_GESTURE_TAP);
}

/* ---- long press ----------------------------------------------------- */

TEST(test_long_press)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(200, 200, true);
    eos_ui_gesture_feed(&p, 1);

    /* Hold — still pressed, tick advances past 400ms threshold */
    s_mock_tick = 450;
    p = pt(200, 200, true);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_LONG_PRESS);
    ASSERT(captured[0].duration_ms == 450);
}

TEST(test_long_press_hold_then_release_emits_nothing_more)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* A touch controller keeps reporting the finger while it is held. */
    eos_touch_point_t p = pt(200, 200, true);
    for (s_mock_tick = 0; s_mock_tick <= 1000; s_mock_tick += 50)
        eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 1050;
    p = pt(200, 200, false);
    eos_ui_gesture_feed(&p, 1);

    /* One hold is one long press: no second long press while held,
       and no tap when the finger lifts. */
    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_LONG_PRESS);

    /* The next quick touch is a plain tap, not a double tap. */
    s_mock_tick = 1100;
    p = pt(200, 200, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 1150;
    p = pt(200, 200, false);
    eos_ui_gesture_feed(&p, 1);
    ASSERT(capture_count == 2);
    ASSERT(captured[1].type == EOS_GESTURE_TAP);
}

/* ---- swipe left ----------------------------------------------------- */

TEST(test_swipe_left)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(200, 100, true);
    eos_ui_gesture_feed(&p, 1);

    /* Drag left by 80px (> swipe_min_distance / 2 to enter MOVING) */
    s_mock_tick = 50;
    p = pt(120, 100, true);
    eos_ui_gesture_feed(&p, 1);

    /* Release */
    s_mock_tick = 100;
    p = pt(120, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_SWIPE_LEFT);
    ASSERT(captured[0].start_x == 200);
    ASSERT(captured[0].end_x   == 120);
}

/* ---- swipe right ---------------------------------------------------- */

TEST(test_swipe_right)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 50;
    p = pt(200, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 100;
    p = pt(200, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_SWIPE_RIGHT);
}

/* ---- swipe up ------------------------------------------------------- */

TEST(test_swipe_up)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 200, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 50;
    p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 100;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_SWIPE_UP);
}

/* ---- swipe down ----------------------------------------------------- */

TEST(test_swipe_down)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 50;
    p = pt(100, 200, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 100;
    p = pt(100, 200, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_SWIPE_DOWN);
}

/* ---- a swipe between two taps does not make them a double tap ------- */

TEST(test_swipe_between_taps_is_not_double_tap)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Tap */
    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 50;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);

    /* Swipe right */
    s_mock_tick = 100;
    p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 150;
    p = pt(200, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 200;
    p = pt(200, 100, false);
    eos_ui_gesture_feed(&p, 1);

    /* Tap again, within double_tap_time_ms of the first tap */
    s_mock_tick = 250;
    p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 280;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 3);
    ASSERT(captured[0].type == EOS_GESTURE_TAP);
    ASSERT(captured[1].type == EOS_GESTURE_SWIPE_RIGHT);
    ASSERT(captured[2].type == EOS_GESTURE_TAP);
}

/* ---- movement below threshold → tap, not swipe ---------------------- */

TEST(test_small_movement_is_tap_not_swipe)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);

    /* Move only 5px — well below swipe threshold */
    s_mock_tick = 30;
    p = pt(105, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 60;
    p = pt(105, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_TAP);
}

/* ---- pinch out ------------------------------------------------------ */

TEST(test_pinch_out)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Two fingers close together (100px apart) */
    s_mock_tick = 0;
    eos_touch_point_t pts[2];
    pts[0] = pt(100, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);              /* establishes initial_dist2 */

    /* Spread apart (250px apart — >20% increase from 100) */
    s_mock_tick = 50;
    pts[0] = pt(75, 100, true);
    pts[1] = pt(325, 100, true);
    eos_ui_gesture_feed(pts, 2);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_OUT);

    /* Lifting the fingers ends the pinch and nothing else. The second
     * finger going first left one finger down, which the single-finger
     * machine took as a new touch, so the final release emitted a TAP. */
    s_mock_tick = 80;
    eos_ui_gesture_feed(&pts[0], 1);
    s_mock_tick = 100;
    pts[0] = pt(75, 100, false);
    eos_ui_gesture_feed(&pts[0], 1);

    ASSERT(capture_count == 1);
}

/* ---- a pinch between two taps does not make a double tap ------------ */

/* The sibling of test_swipe_between_taps_is_not_double_tap: a pinch is
 * not a tap either, so the tap before it must not pair with the tap
 * after it. The two-finger branch returns early, so this is cleared
 * there rather than in the single-finger machine. */
TEST(test_pinch_between_taps_is_not_double_tap)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Tap */
    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 50;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);

    /* Pinch out */
    s_mock_tick = 100;
    eos_touch_point_t pts[2];
    pts[0] = pt(100, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);
    s_mock_tick = 150;
    pts[0] = pt(75, 100, true);
    pts[1] = pt(325, 100, true);
    eos_ui_gesture_feed(pts, 2);

    /* Fingers off */
    s_mock_tick = 180;
    pts[0] = pt(75, 100, false);
    eos_ui_gesture_feed(&pts[0], 1);

    /* Tap again, within double_tap_time_ms of the FIRST tap */
    s_mock_tick = 200;
    p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 230;
    p = pt(100, 100, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 3);
    ASSERT(captured[0].type == EOS_GESTURE_TAP);
    ASSERT(captured[1].type == EOS_GESTURE_PINCH_OUT);
    ASSERT(captured[2].type == EOS_GESTURE_TAP);
}

/* ---- the first finger of a pinch lifting first ---------------------- */

/* The pinch branch needs pts[0].pressed, so a sample in which the FIRST
 * point has lifted while the second is still down falls through to the
 * single-finger machine with pressed=false. That released GS_LONG_HELD
 * while a finger was still on the glass, and the finger still down was
 * then taken as a new touch whose release emitted a spurious TAP. */
TEST(test_pinch_first_finger_lifting_first_is_not_a_tap)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t pts[2];
    pts[0] = pt(100, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);

    s_mock_tick = 50;
    pts[0] = pt(75, 100, true);
    pts[1] = pt(325, 100, true);
    eos_ui_gesture_feed(pts, 2);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_OUT);

    /* First point lifts, second is still pressed. */
    s_mock_tick = 80;
    pts[0] = pt(75, 100, false);
    pts[1] = pt(325, 100, true);
    eos_ui_gesture_feed(pts, 2);

    /* The controller now reports only the remaining finger. */
    s_mock_tick = 100;
    eos_touch_point_t rem = pt(325, 100, true);
    eos_ui_gesture_feed(&rem, 1);
    s_mock_tick = 120;
    rem = pt(325, 100, false);
    eos_ui_gesture_feed(&rem, 1);

    ASSERT(capture_count == 1);
}

/* ---- a zero-point sample is the end of the gesture ------------------ */

/* A controller that reports the final lift as "no points" left the
 * machine parked in GS_LONG_HELD, because feed() returned on count == 0
 * before the state machine ran. The next whole touch was then swallowed:
 * it emitted no gesture at all. */
TEST(test_zero_point_sample_ends_a_pinch)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    eos_touch_point_t pts[2];
    pts[0] = pt(100, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);

    s_mock_tick = 50;
    pts[0] = pt(75, 100, true);
    pts[1] = pt(325, 100, true);
    eos_ui_gesture_feed(pts, 2);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_OUT);

    /* Both fingers gone, reported as an empty sample. */
    s_mock_tick = 80;
    eos_ui_gesture_feed(pts, 0);

    /* A perfectly ordinary tap afterwards must still be a tap. */
    s_mock_tick = 400;
    eos_touch_point_t p = pt(10, 10, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 430;
    p = pt(10, 10, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 2);
    ASSERT(captured[1].type == EOS_GESTURE_TAP);
}

/* ---- pinch in ------------------------------------------------------- */


TEST(test_pinch_in)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Two fingers 200px apart */
    s_mock_tick = 0;
    eos_touch_point_t pts[2];
    pts[0] = pt(100, 100, true);
    pts[1] = pt(300, 100, true);
    eos_ui_gesture_feed(pts, 2);

    /* Pinch together (100px apart — >20% decrease from 200) */
    s_mock_tick = 50;
    pts[0] = pt(150, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_IN);
}

/* ---- pinch within threshold → no event ------------------------------ */

TEST(test_pinch_below_threshold_no_event)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Two fingers 200px apart */
    s_mock_tick = 0;
    eos_touch_point_t pts[2];
    pts[0] = pt(100, 100, true);
    pts[1] = pt(300, 100, true);
    eos_ui_gesture_feed(pts, 2);

    /* Move only 5px closer — well within 20% threshold */
    s_mock_tick = 50;
    pts[0] = pt(102, 100, true);
    pts[1] = pt(298, 100, true);
    eos_ui_gesture_feed(pts, 2);

    ASSERT(capture_count == 0);
}

/* A controller may report the final lift of a touch as an empty sample.
 * That ends the touch from ANY state, not only GS_LONG_HELD: if
 * GS_TOUCH_DOWN or GS_MOVING were left standing, the finished touch's
 * start point and down tick survived into the next gesture, and a pinch
 * (which only initialises them when it finds GS_IDLE) reported the
 * previous touch's origin and a duration measured from it. */
TEST(test_empty_sample_ends_a_touch_from_any_state)
{
    eos_touch_point_t pts[2];

    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    pts[0] = pt(10, 10, true);
    eos_ui_gesture_feed(pts, 1);            /* GS_TOUCH_DOWN at (10,10) */
    ASSERT(s_gs.state == GS_TOUCH_DOWN);

    eos_ui_gesture_feed(pts, 0);            /* lift reported as no points */
    ASSERT(s_gs.state == GS_IDLE);

    /* A new, unrelated pinch 500 ticks later. */
    s_mock_tick = 500;
    pts[0] = pt(100, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);
    ASSERT(s_gs.start_x == 100);
    ASSERT(s_gs.start_y == 100);
    ASSERT(s_gs.down_tick == 500);

    s_mock_tick = 600;
    pts[1] = pt(300, 100, true);
    eos_ui_gesture_feed(pts, 2);            /* widen -> PINCH_OUT */
    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_OUT);
    ASSERT(captured[0].start_x == 100);     /* not the old touch's (10,10) */
    ASSERT(captured[0].start_y == 100);
    ASSERT(captured[0].duration_ms == 100); /* 600 - 500, not 600 - 0 */
}

/* The endpoint must follow the finger the pinch started on, identified by
 * its touch-point id. A controller may report the same two fingers in
 * either order between samples; tracking pts[0] positionally combined one
 * finger's origin with the other's endpoint in a single event. */
TEST(test_pinch_endpoint_follows_its_own_finger)
{
    eos_touch_point_t pts[2];

    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 0;
    pts[0] = pt(100, 100, true); pts[0].id = 1;
    pts[1] = pt(200, 100, true); pts[1].id = 2;
    eos_ui_gesture_feed(pts, 2);
    ASSERT(s_gs.start_x == 100);

    /* Same two fingers, reported in the OTHER order. Finger 1 -- the one
     * the pinch started on -- has not moved; finger 2 has moved out. */
    s_mock_tick = 100;
    pts[0] = pt(300, 100, true); pts[0].id = 2;
    pts[1] = pt(100, 100, true); pts[1].id = 1;
    eos_ui_gesture_feed(pts, 2);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_OUT);
    ASSERT(captured[0].start_x == 100);
    /* The anchor finger did not move, so start and end coincide. Before
     * this fix the end was 300 -- the OTHER finger's position. */
    ASSERT(captured[0].end_x == 100);
}

/* ---- pinch_ratio_pct is a change in distance ------------------------ */

/* ui.h documents pinch_ratio_pct as "% distance change". It was applied
 * to the squared distance, so the default 20% fired at about +9.5% and
 * -10.6% in distance. A 10% change must stay quiet; 25% must fire. */
TEST(test_pinch_ratio_is_a_distance_ratio)
{
    eos_touch_point_t pts[2];

    /* 100px -> 110px (+10%): no event. 100px -> 125px (+25%): out. */
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);
    pts[0] = pt(100, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);
    pts[1] = pt(210, 100, true);
    eos_ui_gesture_feed(pts, 2);
    ASSERT(capture_count == 0);
    pts[1] = pt(225, 100, true);
    eos_ui_gesture_feed(pts, 2);
    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_OUT);

    /* 200px -> 178px (-11%): no event. 200px -> 150px (-25%): in. */
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);
    pts[0] = pt(100, 100, true);
    pts[1] = pt(300, 100, true);
    eos_ui_gesture_feed(pts, 2);
    pts[1] = pt(278, 100, true);
    eos_ui_gesture_feed(pts, 2);
    ASSERT(capture_count == 0);
    pts[1] = pt(250, 100, true);
    eos_ui_gesture_feed(pts, 2);
    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_PINCH_IN);
}

/* An extreme-but-legal configuration must not make stationary fingers
 * emit a pinch. eos_ui_configure_gestures() validates nothing, so
 * pinch_ratio_pct may be any uint16_t; at 65535, with the fingers far
 * enough apart that initial_dist2 approaches INT32_MAX, the threshold
 * comparison used to overflow int64_t (UBSan: "140941486457030 * 65635
 * cannot be represented in type 'long int'"), and an overflowed compare
 * can report any answer at all -- including a pinch nobody performed. */
TEST(test_extreme_ratio_does_not_overflow_the_threshold)
{
    eos_touch_point_t pts[2];
    eos_gesture_config_t cfg = {
        .swipe_min_distance = 50,
        .long_press_time_ms = 400,
        .double_tap_time_ms = 300,
        .pinch_ratio_pct    = 65535,   /* uint16_t max */
    };

    reset();
    eos_ui_configure_gestures(&cfg);
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* dx = dy = 32767 -> dist2 = 2 * 32767^2 = 2147352578, just under
     * INT32_MAX and reached without dist2() itself overflowing. */
    pts[0] = pt(0, 0, true);
    pts[1] = pt(32767, 32767, true);
    eos_ui_gesture_feed(pts, 2);       /* seeds initial_dist2 */
    ASSERT(s_gs.initial_dist2 == 2147352578);

    /* The identical sample again: the fingers have not moved at all. */
    eos_ui_gesture_feed(pts, 2);
    ASSERT(capture_count == 0);
}

/* ---- zero-count feed is no-op --------------------------------------- */

TEST(test_zero_count_noop)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 0);

    ASSERT(capture_count == 0);
}

/* ---- custom thresholds ---------------------------------------------- */

TEST(test_custom_swipe_threshold)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Set swipe threshold to 200px */
    eos_gesture_config_t cfg = {
        .swipe_min_distance = 200,
        .long_press_time_ms = 400,
        .double_tap_time_ms = 300,
        .pinch_ratio_pct    = 20,
    };
    eos_ui_configure_gestures(&cfg);

    /* Move 80px — would be a swipe with default 50, but not with 200 */
    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 50;
    p = pt(180, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 100;
    p = pt(180, 100, false);
    eos_ui_gesture_feed(&p, 1);

    /* Should NOT have emitted a swipe */
    for (int i = 0; i < capture_count; i++) {
        ASSERT(captured[i].type != EOS_GESTURE_SWIPE_RIGHT);
        ASSERT(captured[i].type != EOS_GESTURE_SWIPE_LEFT);
    }
}

TEST(test_custom_long_press_threshold)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Set long-press to 1000ms */
    eos_gesture_config_t cfg = {
        .swipe_min_distance = 50,
        .long_press_time_ms = 1000,
        .double_tap_time_ms = 300,
        .pinch_ratio_pct    = 20,
    };
    eos_ui_configure_gestures(&cfg);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);

    /* 500ms is not enough for a 1000ms threshold */
    s_mock_tick = 500;
    p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    ASSERT(capture_count == 0);

    /* 1100ms is enough */
    s_mock_tick = 1100;
    p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);
    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_LONG_PRESS);
}

/* ---- event fields populated correctly ------------------------------- */

TEST(test_event_fields_swipe)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 1000;
    eos_touch_point_t p = pt(50, 150, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 1050;
    p = pt(250, 150, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 1200;
    p = pt(250, 150, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type     == EOS_GESTURE_SWIPE_RIGHT);
    ASSERT(captured[0].start_x  == 50);
    ASSERT(captured[0].start_y  == 150);
    ASSERT(captured[0].end_x    == 250);
    ASSERT(captured[0].end_y    == 150);
    ASSERT(captured[0].duration_ms == 200);   /* 1200 - 1000 */
}

/* A pinch's event describes the pinch. The pinch branch never set the
 * start point, end point or touch-down tick, so a pinch after a tap was
 * reported with the tap's coordinates and a duration that began at the
 * tap's touch-down. */
TEST(test_event_fields_pinch_after_tap)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    s_mock_tick = 100;
    eos_touch_point_t p = pt(10, 10, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 120;
    p = pt(10, 10, false);
    eos_ui_gesture_feed(&p, 1);
    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_TAP);

    s_mock_tick = 5000;
    eos_touch_point_t pts[2];
    pts[0] = pt(100, 100, true);
    pts[1] = pt(200, 100, true);
    eos_ui_gesture_feed(pts, 2);
    s_mock_tick = 5050;
    pts[0] = pt(75, 100, true);
    pts[1] = pt(325, 100, true);
    eos_ui_gesture_feed(pts, 2);

    ASSERT(capture_count == 2);
    ASSERT(captured[1].type     == EOS_GESTURE_PINCH_OUT);
    ASSERT(captured[1].start_x  == 100);
    ASSERT(captured[1].start_y  == 100);
    ASSERT(captured[1].end_x    == 75);
    ASSERT(captured[1].end_y    == 100);
    ASSERT(captured[1].duration_ms == 50);    /* 5050 - 5000 */
}

/* ---- callback context pointer forwarded ----------------------------- */

static int    s_ctx_val = 42;
static void  *s_received_ctx = NULL;

static void ctx_capture_cb(const eos_gesture_event_t *ev, void *ctx)
{
    (void)ev;
    s_received_ctx = ctx;
}

TEST(test_callback_context_forwarded)
{
    reset();
    s_received_ctx = NULL;

    eos_ui_on_gesture(EOS_GESTURE_TAP, ctx_capture_cb, &s_ctx_val);

    s_mock_tick = 0;
    eos_touch_point_t p = pt(10, 10, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 10;
    p = pt(10, 10, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(s_received_ctx == &s_ctx_val);
}

/* ---- multiple callbacks with different masks ------------------------ */

static int s_tap_only_count  = 0;
static int s_swipe_only_count = 0;

static void tap_only_cb(const eos_gesture_event_t *ev, void *ctx)
{
    (void)ctx;
    if (ev->type == EOS_GESTURE_TAP) s_tap_only_count++;
}

static void swipe_only_cb(const eos_gesture_event_t *ev, void *ctx)
{
    (void)ctx;
    if (ev->type == EOS_GESTURE_SWIPE_RIGHT) s_swipe_only_count++;
}

TEST(test_multiple_callbacks_selective_delivery)
{
    reset();
    s_tap_only_count  = 0;
    s_swipe_only_count = 0;

    eos_ui_on_gesture(EOS_GESTURE_TAP, tap_only_cb, NULL);
    eos_ui_on_gesture(EOS_GESTURE_SWIPE_RIGHT, swipe_only_cb, NULL);

    /* Generate a tap */
    s_mock_tick = 0;
    eos_touch_point_t p = pt(50, 50, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 10;
    p = pt(50, 50, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(s_tap_only_count   == 1);
    ASSERT(s_swipe_only_count == 0);

    /* Generate a swipe right */
    s_mock_tick = 500;
    p = pt(50, 50, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 520;
    p = pt(200, 50, true);
    eos_ui_gesture_feed(&p, 1);
    s_mock_tick = 550;
    p = pt(200, 50, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(s_tap_only_count   == 1);
    ASSERT(s_swipe_only_count == 1);
}

/* ---- diagonal movement: dominant axis wins -------------------------- */

TEST(test_diagonal_dominant_axis)
{
    reset();
    eos_ui_on_gesture(0xFFFFFFFF, capture_cb, NULL);

    /* Move diagonally with more X than Y */
    s_mock_tick = 0;
    eos_touch_point_t p = pt(100, 100, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 50;
    p = pt(220, 130, true);
    eos_ui_gesture_feed(&p, 1);

    s_mock_tick = 100;
    p = pt(220, 130, false);
    eos_ui_gesture_feed(&p, 1);

    ASSERT(capture_count == 1);
    ASSERT(captured[0].type == EOS_GESTURE_SWIPE_RIGHT);  /* X dominant */
}

/* ==================================================================== */
/*  main                                                                */
/* ==================================================================== */

int main(void)
{
    printf("=== EoS: UI Gesture State Machine Unit Tests ===\n\n");

    run_test_on_gesture_registers_callback();
    run_test_reset_drops_callbacks_and_touch_state();
    run_test_on_gesture_null_cb_rejected();
    run_test_on_gesture_max_callbacks();
    run_test_configure_gestures_null_rejected();
    run_test_configure_gestures_applies();
    run_test_tap_basic();
    run_test_tap_callback_mask_filters();
    run_test_double_tap();
    run_test_double_tap_too_slow_becomes_two_taps();
    run_test_long_press();
    run_test_long_press_hold_then_release_emits_nothing_more();
    run_test_swipe_left();
    run_test_swipe_right();
    run_test_swipe_up();
    run_test_swipe_down();
    run_test_swipe_between_taps_is_not_double_tap();
    run_test_small_movement_is_tap_not_swipe();
    run_test_pinch_out();
    run_test_pinch_between_taps_is_not_double_tap();
    run_test_pinch_first_finger_lifting_first_is_not_a_tap();
    run_test_zero_point_sample_ends_a_pinch();
    run_test_pinch_in();
    run_test_pinch_below_threshold_no_event();
    run_test_empty_sample_ends_a_touch_from_any_state();
    run_test_pinch_endpoint_follows_its_own_finger();
    run_test_pinch_ratio_is_a_distance_ratio();
    run_test_extreme_ratio_does_not_overflow_the_threshold();
    run_test_zero_count_noop();
    run_test_custom_swipe_threshold();
    run_test_custom_long_press_threshold();
    run_test_event_fields_swipe();
    run_test_event_fields_pinch_after_tap();
    run_test_callback_context_forwarded();
    run_test_multiple_callbacks_selective_delivery();
    run_test_diagonal_dominant_axis();

    tests_run = 36;
    printf("\n%d/%d tests passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
