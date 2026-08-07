/*
 * Host unit tests for the ctr platform's pure value conversions.
 *
 * These run on the build machine, not the 3DS: ctr_convert.c deliberately has
 * no libctru / libAtomVM dependency so the traps below can be pinned by a test
 * rather than by a device whose screen no background job can inspect.
 *
 * Run with tools/test_host.sh.
 *
 * Copyright 2026 Karl Eklund
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "ctr_convert.h"

// libctru's key bits (3ds/services/hid.h), repeated here because 3ds.h cannot
// be included on the host. Kept in the same order as the enum upstream.
#define KEY_A 0x00000001u
#define KEY_START 0x00000008u
#define KEY_DRIGHT 0x00000010u
#define KEY_DLEFT 0x00000020u
#define KEY_DUP 0x00000040u
#define KEY_DDOWN 0x00000080u
#define KEY_ZR 0x00008000u
#define KEY_TOUCH 0x00100000u
#define KEY_CSTICK_RIGHT 0x01000000u
#define KEY_CPAD_RIGHT 0x10000000u
#define KEY_CPAD_LEFT 0x20000000u
#define KEY_CPAD_UP 0x40000000u
#define KEY_CPAD_DOWN 0x80000000u

// The mask the port used before the Circle Pad was supported.
#define OLD_BUTTON_MASK 0xFFFFu

static int failures = 0;
static int checks = 0;

static void expect_i64(const char *what, int64_t got, int64_t want)
{
    checks++;
    if (got != want) {
        failures++;
        printf("FAIL %s: got %" PRId64 ", want %" PRId64 "\n", what, got, want);
    }
}

static void expect_u32(const char *what, uint32_t got, uint32_t want)
{
    checks++;
    if (got != want) {
        failures++;
        printf("FAIL %s: got 0x%08" PRIx32 ", want 0x%08" PRIx32 "\n", what, got, want);
    }
}

static void test_keys_value_keeps_buttons(void)
{
    expect_i64("no keys", ctr_keys_value(0), 0);
    expect_i64("KEY_A", ctr_keys_value(KEY_A), 1);
    expect_i64("KEY_START", ctr_keys_value(KEY_START), 8);
    expect_i64("D-pad up+right", ctr_keys_value(KEY_DUP | KEY_DRIGHT), 0x50);
    // Everything the old mask let through must be unchanged.
    expect_i64("low 16 bits", ctr_keys_value(OLD_BUTTON_MASK), 0xFFFF);
    expect_i64("KEY_ZR", ctr_keys_value(KEY_ZR), 0x8000);
}

static void test_keys_value_reaches_circle_pad(void)
{
    // The bug: these bits were all above the old 0xFFFF mask, so the Circle Pad
    // was invisible to Erlang. Assert both the old loss and the new value.
    expect_u32("KEY_CPAD_RIGHT was masked away", KEY_CPAD_RIGHT & OLD_BUTTON_MASK, 0);
    expect_i64("KEY_CPAD_RIGHT", ctr_keys_value(KEY_CPAD_RIGHT), 0x10000000);
    expect_i64("KEY_CPAD_LEFT", ctr_keys_value(KEY_CPAD_LEFT), 0x20000000);
    expect_i64("KEY_CPAD_UP", ctr_keys_value(KEY_CPAD_UP), 0x40000000);
    expect_i64("KEY_CSTICK_RIGHT", ctr_keys_value(KEY_CSTICK_RIGHT), 0x01000000);
    expect_i64("KEY_TOUCH", ctr_keys_value(KEY_TOUCH), 0x00100000);
    // A button and a stick direction at once, which is the normal case in a game.
    expect_i64("KEY_A | KEY_CPAD_LEFT", ctr_keys_value(KEY_A | KEY_CPAD_LEFT), 0x20000001);
}

static void test_keys_value_bit31_stays_positive(void)
{
    // KEY_CPAD_DOWN is bit 31: a cast through the 32-bit signed word of the
    // target would hand Erlang -2147483648 and every `band` against the libctru
    // constant would then have to reason about an infinite sign extension.
    expect_i64("KEY_CPAD_DOWN", ctr_keys_value(KEY_CPAD_DOWN), 2147483648LL);
    checks++;
    if (ctr_keys_value(KEY_CPAD_DOWN) < 0) {
        failures++;
        printf("FAIL KEY_CPAD_DOWN is negative\n");
    }
    expect_i64("every key at once", ctr_keys_value(0xFFFFFFFFu), 4294967295LL);
    expect_i64("KEY_CPAD_DOWN | KEY_A", ctr_keys_value(KEY_CPAD_DOWN | KEY_A), 2147483649LL);
}

static void test_keys_value_exceeds_immediate_range(void)
{
    // AtomVM's immediate integers on a 32-bit term are AVM_INT_MAX >> 4, i.e.
    // 2^27 - 1. Anything the Circle Pad or C-Stick sets is above that, which is
    // why the NIF has to reserve heap for a boxed term.
    const int64_t max_not_boxed = (int64_t) 0x07FFFFFF;
    checks++;
    if (ctr_keys_value(KEY_CPAD_DOWN) <= max_not_boxed) {
        failures++;
        printf("FAIL KEY_CPAD_DOWN unexpectedly fits a 32-bit immediate\n");
    }
    checks++;
    if (ctr_keys_value(OLD_BUTTON_MASK) > max_not_boxed) {
        failures++;
        printf("FAIL plain buttons no longer fit a 32-bit immediate\n");
    }
}

static void expect_touch(const char *what, uint32_t keys, uint16_t px, uint16_t py,
    bool want_touched, int32_t want_x, int32_t want_y)
{
    // Poison the outputs: a false return must leave them alone, and a true one
    // must not leave a stale value behind either.
    int32_t x = -999;
    int32_t y = -999;
    bool touched = ctr_touch_position(keys, px, py, &x, &y);
    checks++;
    if (touched != want_touched) {
        failures++;
        printf("FAIL %s: touched %d, want %d\n", what, (int) touched, (int) want_touched);
        return;
    }
    if (!want_touched) {
        return;
    }
    checks++;
    if (x != want_x || y != want_y) {
        failures++;
        printf("FAIL %s: got (%" PRId32 ", %" PRId32 "), want (%" PRId32 ", %" PRId32 ")\n",
            what, x, y, want_x, want_y);
    }
}

static void test_touch_requires_key_touch(void)
{
    // The bit the host copy has to agree with libctru on; platform_nifs.c
    // static-asserts the same equality against the real 3ds.h.
    expect_u32("CTR_KEY_TOUCH is bit 20", CTR_KEY_TOUCH, KEY_TOUCH);

    expect_touch("no keys at all", 0, 0, 0, false, 0, 0);
    // The trap: libctru copies the touch position out of shared memory whether
    // or not a finger is down, so a plausible-looking pair with KEY_TOUCH clear
    // is a *stale* reading and must not be reported as a touch.
    expect_touch("stale position without KEY_TOUCH", KEY_A, 160, 120, false, 0, 0);
    expect_touch("other buttons held, screen untouched",
        KEY_START | KEY_CPAD_DOWN, 42, 99, false, 0, 0);
    // And the mirror image: KEY_TOUCH set is a touch even at the origin.
    expect_touch("touch at the top-left corner", KEY_TOUCH, 0, 0, true, 0, 0);
    expect_touch("touch with other keys held", KEY_TOUCH | KEY_A, 10, 20, true, 10, 20);
}

static void test_touch_is_in_bottom_screen_space(void)
{
    expect_touch("centre of the bottom screen", KEY_TOUCH, 160, 120, true, 160, 120);
    expect_touch("bottom-right pixel", KEY_TOUCH, 319, 239, true, 319, 239);
    // Both axes are clamped into the panel: a user-calibrated digitiser can read
    // past the edge, and Erlang is promised a point on the 320x240 screen.
    expect_touch("x past the right edge", KEY_TOUCH, 400, 100, true, 319, 100);
    expect_touch("y past the bottom edge", KEY_TOUCH, 100, 260, true, 100, 239);
    expect_touch("both axes past the edge", KEY_TOUCH, 5000, 5000, true, 319, 239);
    // The axes must not be swapped -- 240 is a legal x but not a legal y, so a
    // transposed implementation clamps this one and shows up.
    expect_touch("x=240 is inside, y=200 is inside", KEY_TOUCH, 240, 200, true, 240, 200);
}

static void test_rgb_packing(void)
{
    // citro2d wants ABGR8888; Erlang passes 0xRRGGBB.
    expect_u32("black", ctr_rgb888_to_abgr8888(0x000000), 0xFF000000);
    expect_u32("white", ctr_rgb888_to_abgr8888(0xFFFFFF), 0xFFFFFFFF);
    expect_u32("pure red", ctr_rgb888_to_abgr8888(0xFF0000), 0xFF0000FF);
    expect_u32("pure green", ctr_rgb888_to_abgr8888(0x00FF00), 0xFF00FF00);
    expect_u32("pure blue", ctr_rgb888_to_abgr8888(0x0000FF), 0xFFFF0000);
    // The demo's palette, the values a reviewer can compare against by eye.
    expect_u32("demo background", ctr_rgb888_to_abgr8888(0x101828), 0xFF281810);
    expect_u32("demo foreground", ctr_rgb888_to_abgr8888(0x68B0D8), 0xFFD8B068);
    // High bytes beyond 0xRRGGBB are ignored rather than corrupting alpha.
    expect_u32("ignores bits above 24", ctr_rgb888_to_abgr8888(0xAB68B0D8), 0xFFD8B068);
}

int main(void)
{
    test_keys_value_keeps_buttons();
    test_keys_value_reaches_circle_pad();
    test_keys_value_bit31_stays_positive();
    test_keys_value_exceeds_immediate_range();
    test_touch_requires_key_touch();
    test_touch_is_in_bottom_screen_space();
    test_rgb_packing();

    if (failures == 0) {
        printf("ok: %d checks passed\n", checks);
        return 0;
    }
    printf("FAILED: %d of %d checks\n", failures, checks);
    return 1;
}
