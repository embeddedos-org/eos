// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/motor_ctrl.h"
#include <string.h>

#if EOS_ENABLE_MOTOR_CTRL

/* eos_motor_ctrl_update() is called once per 1 ms control tick. */
#define MOTOR_CTRL_TICK_S (1.0f / 1000.0f)
/* Fraction of the speed PID output applied to current_speed per tick. */
#define MOTOR_CTRL_SPEED_GAIN 0.1f

typedef struct {
    eos_motor_ctrl_config_t cfg;
    eos_motor_ctrl_status_t status;
    uint8_t in_use;
    float pid_integral_s, pid_prev_err_s;
    float pid_integral_p, pid_prev_err_p;
    float pos_remainder;    /* steps travelled but not yet whole */
} motor_t;

static motor_t g_m[EOS_MOTOR_CTRL_MAX];
static int g_init = 0;

/* The configured motor with this id, or NULL if the service is not
 * initialised, the id is out of range or the slot is free. */
static motor_t *motor_get(uint8_t id) {
    if (!g_init || id >= EOS_MOTOR_CTRL_MAX || !g_m[id].in_use) return NULL;
    return &g_m[id];
}

static float pid_compute(const eos_pid_params_t *p, float error, float *integral, float *prev_err, float dt) {
    *integral += error * dt;
    if (*integral > p->integral_max) *integral = p->integral_max;
    if (*integral < -p->integral_max) *integral = -p->integral_max;
    float d = (dt > 0) ? (error - *prev_err) / dt : 0;
    *prev_err = error;
    float out = p->kp * error + p->ki * (*integral) + p->kd * d;
    if (out > p->output_max) out = p->output_max;
    if (out < p->output_min) out = p->output_min;
    return out;
}

int eos_motor_ctrl_init(void) { memset(g_m, 0, sizeof(g_m)); g_init = 1; return 0; }
void eos_motor_ctrl_deinit(void) { for (int i = 0; i < EOS_MOTOR_CTRL_MAX; i++) if (g_m[i].in_use) eos_motor_ctrl_stop(i); g_init = 0; }

int eos_motor_ctrl_configure(const eos_motor_ctrl_config_t *cfg) {
    if (!g_init || !cfg || cfg->motor_id >= EOS_MOTOR_CTRL_MAX) return -1;
    uint8_t id = cfg->motor_id;
    memset(&g_m[id], 0, sizeof(motor_t));
    g_m[id].cfg = *cfg; g_m[id].in_use = 1;
    return 0;
}

int eos_motor_ctrl_remove(uint8_t id) {
    motor_t *m = motor_get(id);
    if (!m) return -1;
    m->in_use = 0; return 0;
}

int eos_motor_ctrl_set_speed(uint8_t id, int16_t speed) {
    motor_t *m = motor_get(id);
    if (!m) return -1;
    m->status.target_speed = speed; m->status.in_motion = (speed != 0);
    return 0;
}

int eos_motor_ctrl_set_position(uint8_t id, int32_t pos) {
    motor_t *m = motor_get(id);
    if (!m) return -1;
    m->status.target_position = pos; m->status.in_motion = true;
    return 0;
}

int eos_motor_ctrl_move_relative(uint8_t id, int32_t delta) {
    motor_t *m = motor_get(id);
    if (!m) return -1;
    m->status.target_position += delta; m->status.in_motion = true;
    return 0;
}

int eos_motor_ctrl_run_trajectory(uint8_t id, const eos_trajectory_t *seg, size_t n) {
    motor_t *m = motor_get(id);
    if (!m || !seg || n == 0) return -1;
    m->status.target_position = seg[n-1].target_position;
    m->status.target_speed = seg[0].max_speed;
    m->status.in_motion = true;
    return 0;
}

int eos_motor_ctrl_stop(uint8_t id) {
    motor_t *m = motor_get(id);
    if (!m) return -1;
    m->status.target_speed = 0; m->status.in_motion = false;
    return 0;
}

int eos_motor_ctrl_emergency_stop(uint8_t id) {
    motor_t *m = motor_get(id);
    if (!m) return -1;
    m->status.target_speed = 0; m->status.current_speed = 0;
    m->status.in_motion = false; m->status.pid_output = 0;
    m->pid_integral_s = 0; m->pid_integral_p = 0;
    return 0;
}

int eos_motor_ctrl_reset_position(uint8_t id) {
    motor_t *m = motor_get(id);
    if (!m) return -1;
    m->status.current_position = 0; m->status.target_position = 0;
    m->pos_remainder = 0;
    return 0;
}

int eos_motor_ctrl_set_pid_speed(uint8_t id, const eos_pid_params_t *pid) {
    motor_t *m = motor_get(id);
    if (!m || !pid) return -1;
    m->cfg.pid_speed = *pid; return 0;
}

int eos_motor_ctrl_set_pid_position(uint8_t id, const eos_pid_params_t *pid) {
    motor_t *m = motor_get(id);
    if (!m || !pid) return -1;
    m->cfg.pid_position = *pid; return 0;
}

int eos_motor_ctrl_get_status(uint8_t id, eos_motor_ctrl_status_t *st) {
    motor_t *m = motor_get(id);
    if (!m || !st) return -1;
    *st = m->status; return 0;
}

void eos_motor_ctrl_update(void) {
    float dt = MOTOR_CTRL_TICK_S;
    for (int i = 0; i < EOS_MOTOR_CTRL_MAX; i++) {
        if (!g_m[i].in_use || !g_m[i].status.in_motion) continue;
        motor_t *m = &g_m[i];
        float speed_err = (float)(m->status.target_speed - m->status.current_speed);
        float out = pid_compute(&m->cfg.pid_speed, speed_err, &m->pid_integral_s, &m->pid_prev_err_s, dt);
        m->status.pid_output = out;
        m->status.current_speed += (int16_t)(out * MOTOR_CTRL_SPEED_GAIN);
        /* One tick moves current_speed * dt steps, which is less than one
         * step for any speed under 1/dt. Carry the fraction to the next
         * tick instead of truncating it, or a slow motor never moves. */
        m->pos_remainder += (float)m->status.current_speed * dt;
        int32_t whole = (int32_t)m->pos_remainder;
        m->status.current_position += whole;
        m->pos_remainder -= (float)whole;
    }
}

#endif /* EOS_ENABLE_MOTOR_CTRL */