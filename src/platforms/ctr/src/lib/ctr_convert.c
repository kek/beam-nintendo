/*
 * ctr platform value conversions (see ctr_convert.h).
 *
 * Copyright 2026 Karl Eklund
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include "ctr_convert.h"

int64_t ctr_keys_value(uint32_t raw_keys)
{
    // Widen through an unsigned type: a plain cast of the u32 to the target's
    // signed word would turn bit 31 (KEY_CPAD_DOWN) into a negative number.
    return (int64_t) (uint64_t) raw_keys;
}

uint32_t ctr_rgb888_to_abgr8888(uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 0xFF;
    uint32_t g = (rgb >> 8) & 0xFF;
    uint32_t b = rgb & 0xFF;
    return r | (g << 8) | (b << 16) | (0xFFu << 24);
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

bool ctr_touch_position(uint32_t raw_keys, uint16_t px, uint16_t py, int32_t *out_x, int32_t *out_y)
{
    // KEY_TOUCH is the only witness of contact; the coordinates say nothing.
    if ((raw_keys & CTR_KEY_TOUCH) == 0) {
        return false;
    }
    // Clamp rather than trust: the digitiser is calibrated by the user and can
    // report a pixel or two off the panel near the bezel, and the promise made
    // to Erlang is a point inside the bottom screen.
    *out_x = clamp_i32((int32_t) px, 0, CTR_TOUCH_W - 1);
    *out_y = clamp_i32((int32_t) py, 0, CTR_TOUCH_H - 1);
    return true;
}
