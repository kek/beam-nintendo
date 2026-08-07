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
