// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file ui_gesture.c
 * @brief EoS UI — Gesture recognition engine
 *
 * State-machine that analyses sequences of touch-down / move / touch-up
 * events to detect:
 *   tap, double-tap, long-press, swipe (4 directions), pinch in/out
 *
 * Works through the HAL touch abstraction — agnostic to the underlying
 * touch controller IC (FT5x06, GT911, CST816, TSC2046, …).
 */

#include <eos/ui.h>

#if EOS_ENABLE_UI && EOS_ENABLE_TOUCH

#include <eos/hal_extended.h>
#include <lvgl.h>
#include <stdlib.h>
#include <string.h>

/* ---- configuration defaults ------------------------------------------ */

static eos_gesture_config_t s_gesture_cfg = {
    .swipe_min_distance = 50,
    .long_press_time_ms = 400,
    .double_tap_time_ms = 300,
    .pinch_ratio_pct    = 20,
};

/* ---- callback registry ----------------------------------------------- */

#define MAX_GESTURE_CBS 8

typedef struct {
    uint32_t               mask;
    eos_gesture_callback_t cb;
    void                  *ctx;
} gesture_cb_entry_t;

static gesture_cb_entry_t s_cbs[MAX_GESTURE_CBS];
static uint8_t            s_cb_count;

int eos_ui_on_gesture(uint32_t types, eos_gesture_callback_t cb, void *ctx)
{
    if (!cb || s_cb_count >= MAX_GESTURE_CBS) return -1;
    s_cbs[s_cb_count].mask = types;
    s_cbs[s_cb_count].cb   = cb;
    s_cbs[s_cb_count].ctx  = ctx;
    s_cb_count++;
    return 0;
}

int eos_ui_configure_gestures(const eos_gesture_config_t *cfg)
{
    if (!cfg) return -1;
    s_gesture_cfg = *cfg;
    return 0;
}

/* ---- state machine --------------------------------------------------- */

typedef enum {
    GS_IDLE,
    GS_TOUCH_DOWN,
    GS_MOVING,
    GS_WAIT_DOUBLE,
    /* Wait-for-release. Two causes, one meaning: a long press has been
     * reported, or two fingers are down. In both cases the gesture is
     * already decided and nothing more is emitted until every finger
     * is off the glass. (Named for the first cause it had.) */
    GS_LONG_HELD,
} gesture_state_t;

static struct {
    gesture_state_t state;
    int16_t         start_x;
    int16_t         start_y;
    int16_t         cur_x;
    int16_t         cur_y;
    uint32_t        down_tick;
    uint32_t        last_tap_tick;
    bool            was_pressed;

    /* pinch tracking (two-finger) */
    int32_t         initial_dist2;
    /* touch-point id of the finger the current pinch started on, so the
     * endpoint follows that finger rather than whichever one the
     * controller happens to report first. */
    uint8_t         pinch_id;
} s_gs;

static void emit(eos_gesture_type_t type)
{
    eos_gesture_event_t ev = {
        .type        = type,
        .start_x     = s_gs.start_x,
        .start_y     = s_gs.start_y,
        .end_x       = s_gs.cur_x,
        .end_y       = s_gs.cur_y,
        .duration_ms = lv_tick_get() - s_gs.down_tick,
    };
    for (uint8_t i = 0; i < s_cb_count; i++) {
        if (s_cbs[i].mask & (uint32_t)type)
            s_cbs[i].cb(&ev, s_cbs[i].ctx);
    }
}

static int32_t dist2(int16_t x1, int16_t y1, int16_t x2, int16_t y2)
{
    int32_t dx = x2 - x1;
    int32_t dy = y2 - y1;
    return dx * dx + dy * dy;
}

/* Called from eos_ui_deinit(). The callbacks belong to the application that is
 * shutting the UI down: kept, they ran again after the next eos_ui_init() with
 * a context that may be gone, and each cycle used up more of the table. A
 * half-finished touch goes too. The thresholds are settings and stay. */
void eos_ui_gesture_reset(void)
{
    memset(s_cbs, 0, sizeof(s_cbs));
    s_cb_count = 0;
    memset(&s_gs, 0, sizeof(s_gs));
}

/* Called from ui_touch_drv.c every time touch data arrives. */
void eos_ui_gesture_feed(const eos_touch_point_t *pts, uint8_t count)
{
    /* An empty sample is the end of the gesture, not a sample to ignore.
     * A controller that reports the final lift as "no points" would
     * otherwise leave the machine parked in GS_LONG_HELD, and the whole
     * of the next touch would be swallowed. */
    if (count == 0) {
        s_gs.initial_dist2 = 0;
        /* No points means no finger is on the glass, whatever state we
         * were in -- not just GS_LONG_HELD. Leaving GS_TOUCH_DOWN or
         * GS_MOVING standing kept the finished touch's start_x/start_y
         * and down_tick, and the next gesture (a pinch especially, which
         * only initialises them when it finds GS_IDLE) then reported the
         * PREVIOUS touch's origin and a duration measured from it. */
        s_gs.state = GS_IDLE;
        s_gs.was_pressed = false;
        return;
    }

    bool pressed = pts[0].pressed;
    /* The pinch branch below needs pts[0] down, so a sample in which the
     * first finger has lifted while another is still on the glass reaches
     * the single-finger machine with pressed == false. Ending the
     * wait-for-lift on that would take the finger still down as a new
     * touch, and its release would emit a spurious TAP. */
    bool any_pressed = false;
    for (uint8_t i = 0; i < count; i++) {
        if (pts[i].pressed) { any_pressed = true; break; }
    }
    int16_t x = (int16_t)pts[0].x;
    int16_t y = (int16_t)pts[0].y;
    uint32_t now = lv_tick_get();

    /* ---- two-finger pinch detection ---------------------------------- */
    if (count >= 2 && pressed && pts[1].pressed) {
        /* emit() reports start, end and duration from these. A pinch that
         * begins a touch starts here; one that joins a finger already down
         * keeps that finger's touch-down. */
        if (s_gs.state == GS_IDLE) {
            s_gs.start_x   = x;
            s_gs.start_y   = y;
            s_gs.down_tick = now;
            s_gs.pinch_id  = pts[0].id;
        }
        /* Follow the finger the pinch STARTED on, by its touch-point id.
         * A controller may report the same two fingers in either order
         * from one sample to the next, and tracking pts[0] positionally
         * then moved start_x/start_y and cur_x/cur_y onto different
         * fingers, so the emitted event combined one finger's origin with
         * the other's endpoint. If that id is absent from this sample
         * (the anchor finger lifted), keep the endpoint we already have
         * rather than silently adopting the other finger's. */
        for (uint8_t i = 0; i < count; i++) {
            if (pts[i].pressed && pts[i].id == s_gs.pinch_id) {
                s_gs.cur_x = (int16_t)pts[i].x;
                s_gs.cur_y = (int16_t)pts[i].y;
                break;
            }
        }
        int32_t d = dist2(x, y, (int16_t)pts[1].x, (int16_t)pts[1].y);
        if (s_gs.initial_dist2 == 0) {
            s_gs.initial_dist2 = d;
        } else {
            /* pinch_ratio_pct is a change in distance, and d is a squared
             * distance: compare d * 100^2 with initial * (100 +/- pct)^2.
             *
             * Unsigned 64-bit, not signed. eos_ui_configure_gestures()
             * validates nothing, so pinch_ratio_pct can be any uint16_t,
             * and at its maximum with initial_dist2 just under INT32_MAX
             * the signed form overflowed: 2147352578 * 65635 * 65635 is
             * 9.25e18, past INT64_MAX (9.22e18) but far inside UINT64_MAX
             * (1.84e19). Both operands are squared distances and so are
             * non-negative; the guard keeps a negative value -- which only
             * a dist2() overflow could produce -- from being reinterpreted
             * as an enormous unsigned one. */
            if (d >= 0 && s_gs.initial_dist2 >= 0) {
                uint64_t pct  = (uint64_t)s_gesture_cfg.pinch_ratio_pct;
                uint64_t d_sc = (uint64_t)(uint32_t)d * 100u * 100u;
                uint64_t init = (uint64_t)(uint32_t)s_gs.initial_dist2;
                if (d_sc > init * (100u + pct) * (100u + pct)) {
                    emit(EOS_GESTURE_PINCH_OUT);
                    s_gs.initial_dist2 = d;
                } else if (pct < 100u &&
                           d_sc < init * (100u - pct) * (100u - pct)) {
                    emit(EOS_GESTURE_PINCH_IN);
                    s_gs.initial_dist2 = d;
                }
            }
        }
        /* A two-finger touch is not a tap or a swipe: wait for the fingers
         * to lift, as after a long press. Without this the one finger left
         * down when the other lifted started a new touch, and its release
         * emitted a TAP. */
        s_gs.state = GS_LONG_HELD;
        s_gs.last_tap_tick = 0;
        return;
    }
    s_gs.initial_dist2 = 0;

    /* ---- single-finger state machine --------------------------------- */
    switch (s_gs.state) {
        case GS_IDLE:
            if (pressed) {
                s_gs.state   = GS_TOUCH_DOWN;
                s_gs.start_x = x;
                s_gs.start_y = y;
                s_gs.cur_x   = x;
                s_gs.cur_y   = y;
                s_gs.down_tick = now;
            }
            break;

        case GS_TOUCH_DOWN:
            s_gs.cur_x = x;
            s_gs.cur_y = y;

            if (!pressed) {
                /* Finger lifted — could be tap or double-tap */
                if (s_gs.last_tap_tick != 0 &&
                    now - s_gs.last_tap_tick < s_gesture_cfg.double_tap_time_ms) {
                    emit(EOS_GESTURE_DOUBLE_TAP);
                    s_gs.state = GS_IDLE;
                    s_gs.last_tap_tick = 0;
                } else {
                    emit(EOS_GESTURE_TAP);
                    s_gs.last_tap_tick = now;
                    s_gs.state = GS_IDLE;
                }
            } else {
                int32_t dx = x - s_gs.start_x;
                int32_t dy = y - s_gs.start_y;
                int32_t d2 = dx * dx + dy * dy;
                int32_t threshold = (int32_t)s_gesture_cfg.swipe_min_distance *
                                    s_gesture_cfg.swipe_min_distance;
                if (d2 > threshold / 4)
                    s_gs.state = GS_MOVING;

                if (now - s_gs.down_tick >= s_gesture_cfg.long_press_time_ms) {
                    emit(EOS_GESTURE_LONG_PRESS);
                    /* Wait for the finger to lift: going to IDLE here
                     * restarted the touch on the next sample, so a held
                     * finger gave a long press every long_press_time_ms
                     * and a tap on release. */
                    s_gs.state = GS_LONG_HELD;
                    s_gs.last_tap_tick = 0;
                }
            }
            break;

        case GS_MOVING:
            s_gs.cur_x = x;
            s_gs.cur_y = y;

            if (!pressed) {
                int32_t dx = s_gs.cur_x - s_gs.start_x;
                int32_t dy = s_gs.cur_y - s_gs.start_y;
                int32_t adx = dx < 0 ? -dx : dx;
                int32_t ady = dy < 0 ? -dy : dy;
                int32_t min_d = (int32_t)s_gesture_cfg.swipe_min_distance;

                if (adx > ady && adx >= min_d) {
                    emit(dx > 0 ? EOS_GESTURE_SWIPE_RIGHT
                                : EOS_GESTURE_SWIPE_LEFT);
                } else if (ady >= adx && ady >= min_d) {
                    emit(dy > 0 ? EOS_GESTURE_SWIPE_DOWN
                                : EOS_GESTURE_SWIPE_UP);
                }
                /* A drag is not a tap: the tap before it must not pair
                 * with the tap after it as a double tap. */
                s_gs.last_tap_tick = 0;
                s_gs.state = GS_IDLE;
            }
            break;

        case GS_LONG_HELD:
            s_gs.cur_x = x;
            s_gs.cur_y = y;
            if (!any_pressed)
                s_gs.state = GS_IDLE;
            break;

        case GS_WAIT_DOUBLE:
            /* Not actively used — handled inline in TOUCH_DOWN release */
            s_gs.state = GS_IDLE;
            break;
    }

    s_gs.was_pressed = pressed;
}

#endif /* EOS_ENABLE_UI && EOS_ENABLE_TOUCH */
