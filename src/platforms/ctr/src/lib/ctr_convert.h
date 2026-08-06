/*
 * ctr platform value conversions.
 *
 * Pure functions translating between the 3DS hardware representations and the
 * values handed to (or received from) Erlang. Deliberately free of libctru,
 * citro2d and libAtomVM so they can be compiled and unit-tested on the host
 * (see test/host/test_ctr_convert.c, run by tools/test_host.sh).
 *
 * Copyright 2026 Karl Eklund
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#ifndef _CTR_CONVERT_H_
#define _CTR_CONVERT_H_

#include <stdint.h>

/**
 * @brief The integer value Erlang should see for a raw 32-bit HID key bitmask.
 *
 * Every HID bit is kept. An earlier implementation masked with 0xFFFF to hold
 * the result inside AtomVM's immediate-integer range, which silently dropped
 * the Circle Pad (KEY_CPAD_*, bits 28-31), the C-Stick (bits 24-27) and touch
 * (bit 20) — analog input never reached Erlang at all.
 *
 * The return type is signed 64-bit so KEY_CPAD_DOWN (bit 31) arrives as the
 * positive 2147483648 rather than wrapping to a negative int32 on this 32-bit
 * target. Values outside the immediate range are boxed by the caller.
 */
int64_t ctr_keys_value(uint32_t raw_keys);

/**
 * @brief Pack a 0xRRGGBB colour, as passed from Erlang, into the ABGR8888 word
 * citro2d wants, with opaque alpha.
 *
 * Equivalent to C2D_Color32(r, g, b, 0xFF); kept here so the channel order is
 * pinned by a host test instead of only by a device that cannot be inspected.
 */
uint32_t ctr_rgb888_to_abgr8888(uint32_t rgb);

#endif
