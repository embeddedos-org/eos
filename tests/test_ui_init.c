// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_ui_init.c
 * @brief Unit tests for eos_ui_init() (ui.c)
 *
 * ui.c is compiled into this translation unit against a minimal fake LVGL.
 * The display and touch drivers' parameter setters are replaced by
 * recorders, so the test sees exactly what eos_ui_init() hands them.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

#include <eos/eos_config.h>
#include <eos/hal_extended.h>
#include <eos/ui.h>

/* ---- fake LVGL: only what ui.c calls -------------------------------- */

struct _lv_display_t { int unused; };
struct _lv_indev_t   { int unused; };
typedef void (*lv_display_flush_cb_t)(lv_display_t *, const void *, uint8_t *);
typedef void (*lv_indev_read_cb_t)(lv_indev_t *, void *);
#define LV_DISPLAY_RENDER_MODE_PARTIAL 0
#define LV_DISPLAY_RENDER_MODE_FULL    1
#define LV_INDEV_TYPE_POINTER          1

static lv_display_t s_disp;
static lv_indev_t   s_indev;

static void lv_init(void) {}
static void lv_deinit(void) {}
static uint32_t lv_tick_get(void) { return 0; }
static uint32_t lv_timer_handler(void) { return 5; }
static lv_display_t *lv_display_create(int32_t w, int32_t h)
{ (void)w; (void)h; return &s_disp; }
static void lv_display_delete(lv_display_t *d) { (void)d; }
static void lv_display_set_flush_cb(lv_display_t *d, lv_display_flush_cb_t cb)
{ (void)d; (void)cb; }
static void lv_display_set_buffers(lv_display_t *d, void *b1, void *b2,
                                   uint32_t size, int mode)
{ (void)d; (void)b1; (void)b2; (void)size; (void)mode; }
static void lv_display_set_dpi(lv_display_t *d, int32_t dpi) { (void)d; (void)dpi; }
static lv_indev_t *lv_indev_create(void) { return &s_indev; }
static void lv_indev_delete(lv_indev_t *i) { (void)i; }
static void lv_indev_set_type(lv_indev_t *i, int t) { (void)i; (void)t; }
static void lv_indev_set_read_cb(lv_indev_t *i, lv_indev_read_cb_t cb)
{ (void)i; (void)cb; }

/* ---- the drivers' callbacks and parameter setters ------------------- */

void eos_ui_display_flush_cb(lv_display_t *disp, const void *area,
                             uint8_t *px_map)
{ (void)disp; (void)area; (void)px_map; }

void eos_ui_touch_read_cb(lv_indev_t *indev, void *data)
{ (void)indev; (void)data; }

static int                 s_display_set_calls;
static uint8_t             s_display_id;
static eos_display_color_t s_display_mode;

void eos_ui_display_set_id(uint8_t id, eos_display_color_t mode)
{
    s_display_set_calls++;
    s_display_id   = id;
    s_display_mode = mode;
}

static int               s_touch_set_calls;
static uint8_t           s_touch_id;
static eos_ui_rotation_t s_touch_rot;
static uint16_t          s_touch_w, s_touch_h;

void eos_ui_touch_set_params(uint8_t id, eos_ui_rotation_t rot,
                             uint16_t w, uint16_t h)
{
    s_touch_set_calls++;
    s_touch_id  = id;
    s_touch_rot = rot;
    s_touch_w   = w;
    s_touch_h   = h;
}

/* The mock lvgl.h in tests/mocks/ satisfies ui.c's #include <lvgl.h>. */
#include "../services/ui/src/ui.c"

/* ==================================================================== */

static int failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

static void reset_recorders(void)
{
    s_display_set_calls = 0;
    s_display_id = 0xFF;
    s_display_mode = EOS_DISPLAY_COLOR_1BPP;
    s_touch_set_calls = 0;
    s_touch_id = 0xFF;
    s_touch_rot = EOS_UI_ROTATE_180;
    s_touch_w = s_touch_h = 0;
}

static eos_ui_config_t config(uint8_t display_id, uint8_t touch_id,
                              uint8_t depth)
{
    eos_ui_config_t c;
    memset(&c, 0, sizeof(c));
    c.screen_width  = 64;
    c.screen_height = 32;
    c.color_depth   = depth;
    c.display_id    = display_id;
    c.touch_id      = touch_id;
    c.fb_mode       = EOS_UI_FB_FULL;
    c.rotation      = EOS_UI_ROTATE_0;
    return c;
}

/* display_id and touch_id name the HAL devices the UI renders to and reads
 * from. eos_ui_init() kept them in its copy of the config and passed them
 * to neither driver, so both stayed on their zero-initialised id: a UI
 * configured for display 1 and touch panel 2 drew on display 0 and read
 * touch panel 0. */
static void test_init_passes_hal_ids_to_the_drivers(void)
{
    printf("  test_init_passes_hal_ids_to_the_drivers\n");
    reset_recorders();
    eos_ui_config_t c = config(1, 2, 16);
    CHECK(eos_ui_init(&c) == 0);

    CHECK(s_display_set_calls == 1);
    CHECK(s_display_id == 1);
    CHECK(s_display_mode == EOS_DISPLAY_COLOR_RGB565);

    CHECK(s_touch_set_calls == 1);
    CHECK(s_touch_id == 2);
    CHECK(s_touch_w == 64 && s_touch_h == 32);
    /* The display itself is not rotated by eos_ui_init(), so touch must
     * not be either, or the two would disagree. */
    CHECK(s_touch_rot == EOS_UI_ROTATE_0);

    eos_ui_deinit();
}

static void test_init_maps_color_depth(void)
{
    printf("  test_init_maps_color_depth\n");
    eos_ui_config_t c;

    reset_recorders();
    c = config(0, 0, 1);
    CHECK(eos_ui_init(&c) == 0);
    CHECK(s_display_mode == EOS_DISPLAY_COLOR_1BPP);
    eos_ui_deinit();

    reset_recorders();
    c = config(0, 0, 24);
    CHECK(eos_ui_init(&c) == 0);
    CHECK(s_display_mode == EOS_DISPLAY_COLOR_RGB888);
    eos_ui_deinit();
}

int main(void)
{
    printf("test_ui_init\n");
    test_init_passes_hal_ids_to_the_drivers();
    test_init_maps_color_depth();
    if (failures) {
        printf("test_ui_init: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_ui_init: all checks passed\n");
    return 0;
}
