// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_hal_ext_backend.c
 * @brief Extended HAL calls reach a backend registered with
 *        eos_hal_register_ext_backend()
 *
 * hal_extended.h and docs/adding-hardware.md describe the extended backend
 * as the way a vendor plugs in a driver without editing EoS: fill the
 * entries you implement, "leave others as NULL -- stubs will be used", and
 * later registrations override earlier ones for the same peripheral. The
 * stubs never looked at the registered backend, so every eos_display_*,
 * eos_audio_*, eos_ble_* ... call returned -1 whatever was registered.
 *
 * Uses the display and audio entries, which the vbox_test product enables.
 */

#include <eos/hal_extended.h>
#include <stdio.h>
#include <stdlib.h>

#define ASSERT(cond) do { \
    if (!(cond)) { \
        printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#if EOS_ENABLE_DISPLAY && EOS_ENABLE_AUDIO

static int a_flush_calls, a_deinit_calls, a_play_calls, b_flush_calls;
static const eos_display_config_t *a_init_cfg;

static int a_display_init(const eos_display_config_t *cfg) { a_init_cfg = cfg; return 0; }
static void a_display_deinit(uint8_t id) { (void)id; a_deinit_calls++; }
static int a_display_flush(uint8_t id) { a_flush_calls++; return id == 3U ? 0 : -5; }
static int a_audio_play(uint8_t id, const uint8_t *data, size_t len)
{
    (void)id; (void)data;
    a_play_calls++;
    return (int)len;
}
static int b_display_flush(uint8_t id) { (void)id; b_flush_calls++; return 0; }

static const eos_hal_ext_backend_t backend_a = {
    .name           = "vendor-a",
    .display_init   = a_display_init,
    .display_deinit = a_display_deinit,
    .display_flush  = a_display_flush,
    .audio_play     = a_audio_play,
};

/* Implements only display flush. */
static const eos_hal_ext_backend_t backend_b = {
    .name          = "vendor-b",
    .display_flush = b_display_flush,
};

int main(void)
{
    eos_display_config_t cfg = { 0 };
    const uint8_t pcm[4] = { 0 };

    /* Nothing registered: the stubs answer. */
    ASSERT(eos_hal_get_ext_backend() == NULL);
    ASSERT(eos_display_flush(3) == -1);

    /* A registered backend serves the entries it fills... */
    ASSERT(eos_hal_register_ext_backend(&backend_a) == 0);
    ASSERT(eos_hal_get_ext_backend() == &backend_a);
    ASSERT(eos_display_init(&cfg) == 0);
    ASSERT(a_init_cfg == &cfg);
    ASSERT(eos_display_flush(3) == 0);
    ASSERT(eos_display_flush(4) == -5);      /* its own result comes back */
    ASSERT(a_flush_calls == 2);
    eos_display_deinit(3);
    ASSERT(a_deinit_calls == 1);
    ASSERT(eos_audio_play(0, pcm, sizeof pcm) == (int)sizeof pcm);
    ASSERT(a_play_calls == 1);

    /* ...and the stub still answers for an entry left NULL. */
    ASSERT(eos_display_clear(3, 0) == -1);
    ASSERT(eos_audio_mute(0, true) == -1);

    /* A later backend overrides the earlier one only where it fills an
     * entry: flush moves to B, audio stays with A. */
    ASSERT(eos_hal_register_ext_backend(&backend_b) == 0);
    ASSERT(eos_hal_get_ext_backend() == &backend_b);
    ASSERT(eos_display_flush(4) == 0);
    ASSERT(b_flush_calls == 1 && a_flush_calls == 2);
    ASSERT(eos_audio_play(0, pcm, sizeof pcm) == (int)sizeof pcm);
    ASSERT(a_play_calls == 2);

    /* Registering A again makes it the newest. */
    ASSERT(eos_hal_register_ext_backend(&backend_a) == 0);
    ASSERT(eos_hal_get_ext_backend() == &backend_a);
    ASSERT(eos_display_flush(3) == 0);
    ASSERT(a_flush_calls == 3 && b_flush_calls == 1);

    ASSERT(eos_hal_register_ext_backend(NULL) == -1);

    printf("PASS: extended HAL dispatches to registered backends\n");
    return 0;
}

#else

int main(void)
{
    printf("SKIP: needs EOS_ENABLE_DISPLAY and EOS_ENABLE_AUDIO\n");
    return 0;
}

#endif
