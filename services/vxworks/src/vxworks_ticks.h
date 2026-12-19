// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
/**
 * @file vxworks_ticks.h
 * @brief Tick-to-millisecond conversion shared by the VxWorks layer
 *
 * Internal. Include after the public header that defines
 * EOS_VXWORKS_TICK_PERIOD_MS.
 */

#ifndef EOS_VXWORKS_TICKS_H
#define EOS_VXWORKS_TICKS_H

#include <stdint.h>

/* Milliseconds for a tick count, or 0 for none. Saturates below
 * EOS_WAIT_FOREVER. In 32 bits the product wrapped: at 10 ms a tick,
 * 429496730 ticks (about 50 days) became 4 ms. */
static inline uint32_t vxw_ticks_to_ms_sat(int ticks)
{
    if (ticks <= 0) return 0;
    uint64_t ms = (uint64_t)ticks * EOS_VXWORKS_TICK_PERIOD_MS;
    return ms < UINT32_MAX ? (uint32_t)ms : UINT32_MAX - 1u;
}

#endif /* EOS_VXWORKS_TICKS_H */
