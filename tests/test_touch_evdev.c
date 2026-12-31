// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/* The evdev touch backend tracks 10 slots. A panel with more must not stop it
 * from following the ones it tracks. The backend is included with open(),
 * read(), ioctl() and close() replaced, so no input device is needed. */

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/input.h>
#include <eos/hal_extended.h>

static struct input_event queue[32];
static int q_len, q_pos;

static int fake_open(const char *path, int flags) { (void)path; (void)flags; return 3; }
static int fake_close(int fd) { (void)fd; return 0; }

static ssize_t fake_read(int fd, void *buf, size_t len)
{
    (void)fd;
    if (q_pos == q_len || len < sizeof queue[0]) return -1;
    memcpy(buf, &queue[q_pos++], sizeof queue[0]);
    return (ssize_t)sizeof queue[0];
}

static int fake_ioctl(int fd, unsigned long req, struct input_absinfo *info)
{
    (void)fd; (void)req;
    memset(info, 0, sizeof *info);
    info->maximum = 1000;
    return 0;
}

#define open  fake_open
#define close fake_close
#define read  fake_read
#define ioctl fake_ioctl
#include "../hal/src/backends/touch_evdev_linux.c"

static void push(int code, int value)
{
    memset(&queue[q_len], 0, sizeof queue[0]);
    queue[q_len].type = EV_ABS;
    queue[q_len].code = (unsigned short)code;
    queue[q_len].value = value;
    q_len++;
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    eos_touch_config_t cfg;
    eos_touch_point_t pts[EOS_EVDEV_MAX_SLOTS];
    uint8_t n = 0;

    memset(&cfg, 0, sizeof cfg);
    cfg.width = 1000;
    cfg.height = 1000;
    CHECK(evdev_touch_init(&cfg) == 0);

    /* An eleventh finger: slot 10 is past the ones tracked, so it is ignored. */
    push(ABS_MT_SLOT, EOS_EVDEV_MAX_SLOTS);
    push(ABS_MT_TRACKING_ID, 77);
    push(ABS_MT_POSITION_X, 5);
    CHECK(evdev_touch_read(0, pts, EOS_EVDEV_MAX_SLOTS, &n) == 0);
    CHECK(n == 0);

    /* Then a finger in slot 2 must still be reported. */
    push(ABS_MT_SLOT, 2);
    push(ABS_MT_TRACKING_ID, 78);
    push(ABS_MT_POSITION_X, 300);
    push(ABS_MT_POSITION_Y, 400);
    CHECK(evdev_touch_read(0, pts, EOS_EVDEV_MAX_SLOTS, &n) == 0);
    CHECK(n == 1);
    if (n == 1) CHECK(pts[0].id == 2 && pts[0].x == 300 && pts[0].y == 400);

    /* And its release. */
    push(ABS_MT_TRACKING_ID, -1);
    CHECK(evdev_touch_read(0, pts, EOS_EVDEV_MAX_SLOTS, &n) == 0);
    CHECK(n == 0);

    evdev_touch_deinit(0);
    printf("%s\n", fails ? "FAILED" : "PASSED");
    return fails != 0;
}
