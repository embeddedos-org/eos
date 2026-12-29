// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/sensor.h"
#include <string.h>

#if EOS_ENABLE_SENSOR

/* Raw readings averaged by eos_sensor_auto_calibrate(). */
#define SENSOR_AUTO_CALIB_SAMPLES 16
/* Weight of the newest sample in the low-pass filter. */
#define SENSOR_LOWPASS_ALPHA 0.2f

typedef struct {
    eos_sensor_config_t cfg;
    eos_sensor_calib_t  calib;
    uint8_t  in_use;
    float    filter_buf[EOS_SENSOR_FILTER_MAX_WINDOW];
    int      filter_idx;
    int      filter_count;
    float    last_filtered;
    uint32_t read_count;
} sensor_ctx_t;

static sensor_ctx_t g_s[EOS_SENSOR_MAX];
static int g_count = 0;
static int g_init = 0;

static int filter_requires_window(eos_filter_type_t filter) {
    return filter == EOS_FILTER_AVERAGE || filter == EOS_FILTER_MEDIAN;
}

static int is_valid_filter(eos_filter_type_t filter) {
    return filter >= EOS_FILTER_NONE && filter <= EOS_FILTER_KALMAN;
}

static int is_valid_filter_window(eos_filter_type_t filter, uint8_t window_size) {
    if (!filter_requires_window(filter)) return 1;
    return window_size <= EOS_SENSOR_FILTER_MAX_WINDOW;
}

static uint8_t normalize_filter_window(eos_filter_type_t filter, uint8_t window_size) {
    if (!filter_requires_window(filter)) return 0;
    return window_size == 0 ? EOS_SENSOR_FILTER_MAX_WINDOW : window_size;
}

static uint8_t active_filter_window(const sensor_ctx_t *s) {
    return s->cfg.filter_window == 0 ? EOS_SENSOR_FILTER_MAX_WINDOW : s->cfg.filter_window;
}

/* The registered sensor with this id, or NULL if the service is not
 * initialised, the id is out of range or the slot is free. */
static sensor_ctx_t *sensor_get(uint8_t id) {
    if (!g_init || id >= EOS_SENSOR_MAX || !g_s[id].in_use) return NULL;
    return &g_s[id];
}

int eos_sensor_init(void) { memset(g_s, 0, sizeof(g_s)); g_count = 0; g_init = 1; return 0; }
void eos_sensor_deinit(void) { g_init = 0; g_count = 0; }

int eos_sensor_register(const eos_sensor_config_t *cfg) {
    if (!g_init || !cfg || cfg->id >= EOS_SENSOR_MAX || g_s[cfg->id].in_use) return -1;
    if (!is_valid_filter(cfg->filter) || !is_valid_filter_window(cfg->filter, cfg->filter_window)) return -1;
    memset(&g_s[cfg->id], 0, sizeof(sensor_ctx_t));
    g_s[cfg->id].cfg = *cfg;
    g_s[cfg->id].cfg.filter_window = normalize_filter_window(cfg->filter, cfg->filter_window);
    g_s[cfg->id].calib.scale = 1.0f;
    g_s[cfg->id].in_use = 1;
    g_count++;
    return 0;
}

int eos_sensor_unregister(uint8_t id) {
    sensor_ctx_t *s = sensor_get(id);
    if (!s) return -1;
    s->in_use = 0; g_count--;
    return 0;
}

int eos_sensor_read(uint8_t id, eos_sensor_reading_t *r) {
    sensor_ctx_t *s = sensor_get(id);
    if (!s || !r) return -1;
    float raw = 0;
    if (s->cfg.read_fn) {
        if (s->cfg.read_fn(id, &raw) != 0) {
            r->valid = false;
            return -1;
        }
    } else raw = (float)s->read_count;
    r->value = (raw + s->calib.offset) * s->calib.scale;
    r->timestamp_ms = s->read_count++;
    r->valid = true;
    return 0;
}

/* Store v in the ring buffer shared by the average and median filters. */
static void filter_push(sensor_ctx_t *s, float v) {
    const int window = active_filter_window(s);
    s->filter_buf[s->filter_idx] = v;
    s->filter_idx = (s->filter_idx + 1) % window;
    if (s->filter_count < window) s->filter_count++;
}

static float do_avg(sensor_ctx_t *s, float v) {
    filter_push(s, v);
    float sum = 0; for (int i = 0; i < s->filter_count; i++) sum += s->filter_buf[i];
    return sum / (float)s->filter_count;
}

static float do_median(sensor_ctx_t *s, float v) {
    filter_push(s, v);
    float sorted[EOS_SENSOR_FILTER_MAX_WINDOW];
    memcpy(sorted, s->filter_buf, sizeof(float) * (size_t)s->filter_count);
    for (int i = 0; i < s->filter_count - 1; i++)
        for (int j = i + 1; j < s->filter_count; j++)
            if (sorted[j] < sorted[i]) { float t = sorted[i]; sorted[i] = sorted[j]; sorted[j] = t; }
    return sorted[s->filter_count / 2];
}

static float do_lowpass(sensor_ctx_t *s, float v) {
    if (s->filter_count == 0) { s->last_filtered = v; s->filter_count = 1; return v; }
    s->last_filtered = SENSOR_LOWPASS_ALPHA * v +
                       (1.0f - SENSOR_LOWPASS_ALPHA) * s->last_filtered;
    return s->last_filtered;
}

int eos_sensor_read_filtered(uint8_t id, eos_sensor_reading_t *r) {
    int ret = eos_sensor_read(id, r);
    if (ret != 0) return ret;
    sensor_ctx_t *s = &g_s[id];
    switch (s->cfg.filter) {
    case EOS_FILTER_AVERAGE: r->value = do_avg(s, r->value); break;
    case EOS_FILTER_MEDIAN:  r->value = do_median(s, r->value); break;
    case EOS_FILTER_LOWPASS: r->value = do_lowpass(s, r->value); break;
    default: break;
    }
    return 0;
}

int eos_sensor_calibrate(uint8_t id, const eos_sensor_calib_t *c) {
    sensor_ctx_t *s = sensor_get(id);
    if (!s || !c) return -1;
    s->calib = *c; return 0;
}

int eos_sensor_get_calibration(uint8_t id, eos_sensor_calib_t *c) {
    sensor_ctx_t *s = sensor_get(id);
    if (!s || !c) return -1;
    *c = s->calib; return 0;
}

int eos_sensor_auto_calibrate(uint8_t id) {
    sensor_ctx_t *s = sensor_get(id);
    if (!s) return -1;
    /* Average the raw readings: eos_sensor_read() applies the stored offset
     * and scale, and the new offset replaces the old one rather than adding
     * to it. The scale is kept. */
    const eos_sensor_calib_t saved = s->calib;
    s->calib.offset = 0.0f;
    s->calib.scale = 1.0f;
    float sum = 0;
    for (int i = 0; i < SENSOR_AUTO_CALIB_SAMPLES; i++) {
        eos_sensor_reading_t r;
        if (eos_sensor_read(id, &r) != 0) {
            s->calib = saved;
            return -1;
        }
        sum += r.value;
    }
    s->calib.scale = saved.scale;
    s->calib.offset = -(sum / (float)SENSOR_AUTO_CALIB_SAMPLES);
    s->calib.calibrated = true;
    return 0;
}

int eos_sensor_set_filter(uint8_t id, eos_filter_type_t f, uint8_t window_size) {
    sensor_ctx_t *s = sensor_get(id);
    if (!s) return -1;
    if (!is_valid_filter(f) || !is_valid_filter_window(f, window_size)) return -1;
    s->cfg.filter = f;
    s->cfg.filter_window = normalize_filter_window(f, window_size);
    s->filter_idx = 0;
    s->filter_count = 0;
    s->last_filtered = 0.0f;
    return 0;
}

int eos_sensor_get_count(void) { return g_count; }
int eos_sensor_get_info(uint8_t id, eos_sensor_config_t *cfg) {
    sensor_ctx_t *s = sensor_get(id);
    if (!s || !cfg) return -1;
    *cfg = s->cfg; return 0;
}

#endif /* EOS_ENABLE_SENSOR */
