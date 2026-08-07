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

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief libctru's KEY_TOUCH bit (3ds/services/hid.h, BIT(20)).
 *
 * Repeated here because this header must build on the host, where 3ds.h does
 * not exist. platform_nifs.c static-asserts it against the real KEY_TOUCH, so
 * the copy cannot drift.
 */
#define CTR_KEY_TOUCH 0x00100000u

/** @brief Bottom (touch) screen size in pixels, the space touches are reported in. */
#define CTR_TOUCH_W 320
#define CTR_TOUCH_H 240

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

/**
 * @brief Decide whether the bottom screen is being touched, and where.
 *
 * @param raw_keys the HID bitmask latched by the last hidScanInput()
 * @param px, py the touchPosition filled in by hidTouchRead()
 * @param out_x, out_y receive the touch point, clamped to 0..319 / 0..239;
 *        untouched when the function returns false
 * @return true while the screen is touched
 *
 * Contact is decided by KEY_TOUCH alone, never by the coordinates. libctru
 * derives KEY_TOUCH from a separate validity word in HID shared memory, and
 * copies the position unconditionally — so a released screen keeps reporting
 * whatever was last there. Two traps follow, and both are pinned by tests:
 * (0, 0) is the top-left corner, a perfectly legitimate touch, so `px || py`
 * would drop it; and a stale position must not be mistaken for a live one.
 */
bool ctr_touch_position(uint32_t raw_keys, uint16_t px, uint16_t py, int32_t *out_x, int32_t *out_y);

#endif
