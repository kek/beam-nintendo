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

// --- sprite sheet handles ----------------------------------------------------
//
// This is the part of the port with a lifetime, and the only part where getting
// it wrong is a use-after-free on hardware nothing on the build machine can
// watch. So the whole validity decision was written as integer arithmetic over
// a table (ctr_convert.c) with the citro2d calls left in platform_nifs.c, and
// every path a wrong handle can take is pinned below.

static void expect_bool(const char *what, bool got, bool want)
{
    checks++;
    if (got != want) {
        failures++;
        printf("FAIL %s: got %d, want %d\n", what, (int) got, (int) want);
    }
}

static void expect_ptr(const char *what, const void *got, const void *want)
{
    checks++;
    if (got != want) {
        failures++;
        printf("FAIL %s: got %p, want %p\n", what, got, want);
    }
}

// Stand-ins for C2D_SpriteSheet. The table only ever compares and returns them,
// so their addresses are all that matters -- which is exactly why the lifetime
// logic can be tested without citro2d.
static int sheet_a;
static int sheet_b;
static int sheet_c;

static void test_sheet_insert_and_lookup(void)
{
    CtrSheetTable table;
    ctr_sheet_table_init(&table);

    expect_ptr("lookup in an empty table", ctr_sheet_lookup(&table, 16, NULL), NULL);

    int64_t a = ctr_sheet_insert(&table, &sheet_a, 2);
    int64_t b = ctr_sheet_insert(&table, &sheet_b, 5);
    checks++;
    if (a == CTR_SHEET_NO_HANDLE || b == CTR_SHEET_NO_HANDLE) {
        failures++;
        printf("FAIL insert into an empty table failed\n");
        return;
    }
    checks++;
    if (a == b) {
        failures++;
        printf("FAIL two sheets got the same handle (%" PRId64 ")\n", a);
    }
    checks++;
    if (a <= 0 || b <= 0) {
        failures++;
        printf("FAIL a handle must be positive: %" PRId64 ", %" PRId64 "\n", a, b);
    }

    uint32_t count = 0;
    expect_ptr("lookup a", ctr_sheet_lookup(&table, a, &count), &sheet_a);
    expect_i64("image count of a", count, 2);
    expect_ptr("lookup b", ctr_sheet_lookup(&table, b, &count), &sheet_b);
    expect_i64("image count of b", count, 5);

    // Loading the same file twice is deliberately two sheets, not one shared
    // one: this layer cannot know whether the caller wanted a second copy.
    int64_t again = ctr_sheet_insert(&table, &sheet_a, 2);
    checks++;
    if (again == a) {
        failures++;
        printf("FAIL loading the same sheet twice reused the handle\n");
    }
    expect_ptr("both handles to the same pointer resolve", ctr_sheet_lookup(&table, again, NULL),
        &sheet_a);
    expect_ptr("the first handle still resolves", ctr_sheet_lookup(&table, a, NULL), &sheet_a);
}

static void test_sheet_rejects_handles_it_never_minted(void)
{
    CtrSheetTable table;
    ctr_sheet_table_init(&table);
    int64_t a = ctr_sheet_insert(&table, &sheet_a, 4);

    // Zero is the value an uninitialised or defaulted Erlang variable is most
    // likely to hold, so it must never be live. Generations start at 1, so the
    // smallest handle the table can mint is 1 << CTR_SHEET_SLOT_BITS.
    expect_ptr("handle 0", ctr_sheet_lookup(&table, 0, NULL), NULL);
    expect_ptr("negative handle", ctr_sheet_lookup(&table, -1, NULL), NULL);
    expect_ptr("very negative handle", ctr_sheet_lookup(&table, -123456789, NULL), NULL);
    expect_ptr("handle past the encodable range",
        ctr_sheet_lookup(&table, CTR_SHEET_HANDLE_MAX + 1, NULL), NULL);
    expect_ptr("enormous handle", ctr_sheet_lookup(&table, 0x7FFFFFFFFFFFFFFFLL, NULL), NULL);

    // A handle naming a slot that exists but is free.
    expect_ptr("right generation, empty slot",
        ctr_sheet_lookup(&table, (a & ~CTR_SHEET_SLOT_MASK) | 3, NULL), NULL);
    // A handle naming a slot index the table does not have. CTR_SHEET_SLOTS is
    // 8 and the field holds 16 values, so slot 8..15 are encodable but invalid.
    expect_ptr("slot index past the table",
        ctr_sheet_lookup(&table, (a & ~CTR_SHEET_SLOT_MASK) | (CTR_SHEET_SLOTS + 1), NULL), NULL);
    // The right slot with the wrong generation: this is the check that a plain
    // integer table without generations would not have.
    expect_ptr("right slot, wrong generation",
        ctr_sheet_lookup(&table, a + (1 << CTR_SHEET_SLOT_BITS), NULL), NULL);
    // And the one that is right must still work, or the checks above prove
    // nothing.
    expect_ptr("the live handle still resolves", ctr_sheet_lookup(&table, a, NULL), &sheet_a);
}

static void test_sheet_freed_handle_dies(void)
{
    CtrSheetTable table;
    ctr_sheet_table_init(&table);
    int64_t a = ctr_sheet_insert(&table, &sheet_a, 3);

    expect_ptr("take returns the sheet to free", ctr_sheet_take(&table, a), &sheet_a);
    // The handle Erlang still holds is now dead. This is the use-after-free.
    expect_ptr("a freed handle no longer resolves", ctr_sheet_lookup(&table, a, NULL), NULL);
    expect_bool("a freed handle cannot draw",
        ctr_sheet_image(&table, a, 0, &(void *){ NULL }, &(uint32_t){ 0 }), false);
    // Freeing twice is a no-op that reports itself, so the NIF can raise badarg
    // rather than hand the same pointer to C2D_SpriteSheetFree twice.
    expect_ptr("double free returns nothing", ctr_sheet_take(&table, a), NULL);
}

static void test_sheet_reused_slot_kills_the_old_handle(void)
{
    CtrSheetTable table;
    ctr_sheet_table_init(&table);

    // Fill the table, then free one -- so the next insert is forced into the
    // slot that was just released. Without a generation counter the old handle
    // would come back to life pointing at a *different* sheet, which is worse
    // than a dangling pointer because it fails silently.
    int64_t handles[CTR_SHEET_SLOTS];
    for (int i = 0; i < CTR_SHEET_SLOTS; i++) {
        handles[i] = ctr_sheet_insert(&table, &sheet_a, 1);
    }
    int64_t freed = handles[3];
    expect_ptr("freed the middle slot", ctr_sheet_take(&table, freed), &sheet_a);

    int64_t reused = ctr_sheet_insert(&table, &sheet_b, 7);
    expect_i64("the new sheet took the freed slot",
        reused & CTR_SHEET_SLOT_MASK, freed & CTR_SHEET_SLOT_MASK);
    checks++;
    if (reused == freed) {
        failures++;
        printf("FAIL a reused slot minted the same handle as the sheet it replaced\n");
    }
    expect_ptr("the old handle does not resolve to the new sheet",
        ctr_sheet_lookup(&table, freed, NULL), NULL);
    expect_ptr("the new handle resolves to the new sheet",
        ctr_sheet_lookup(&table, reused, NULL), &sheet_b);
    // The untouched slots are unaffected by all of this.
    expect_ptr("a neighbouring handle is unaffected", ctr_sheet_lookup(&table, handles[2], NULL),
        &sheet_a);
}

static void test_sheet_table_full(void)
{
    CtrSheetTable table;
    ctr_sheet_table_init(&table);
    for (int i = 0; i < CTR_SHEET_SLOTS; i++) {
        checks++;
        if (ctr_sheet_insert(&table, &sheet_a, 1) == CTR_SHEET_NO_HANDLE) {
            failures++;
            printf("FAIL insert %d of %d failed\n", i + 1, CTR_SHEET_SLOTS);
        }
    }
    // One past the end reports failure rather than overwriting a live sheet.
    expect_i64("insert into a full table", ctr_sheet_insert(&table, &sheet_c, 1),
        CTR_SHEET_NO_HANDLE);
    expect_ptr("the sheet refused by a full table was never stored",
        ctr_sheet_lookup(&table, ((int64_t) CTR_SHEET_SLOTS + 1) << CTR_SHEET_SLOT_BITS, NULL),
        NULL);
    // A NULL sheet -- what a failed C2D_SpriteSheetLoad returns -- must never
    // become a handle, or draw_sprite would dereference it.
    ctr_sheet_table_init(&table);
    expect_i64("insert NULL", ctr_sheet_insert(&table, NULL, 4), CTR_SHEET_NO_HANDLE);
    expect_ptr("a NULL sheet took no slot", ctr_sheet_lookup(&table, 16, NULL), NULL);
}

static void expect_image(const char *what, const CtrSheetTable *table, int64_t handle,
    int64_t index, bool want_ok, const void *want_sheet, uint32_t want_index)
{
    // Poison both outputs: a false return must leave them alone.
    void *sheet = &sheet_c;
    uint32_t out = 0xDEADBEEFu;
    bool ok = ctr_sheet_image(table, handle, index, &sheet, &out);
    checks++;
    if (ok != want_ok) {
        failures++;
        printf("FAIL %s: ok %d, want %d\n", what, (int) ok, (int) want_ok);
        return;
    }
    if (!want_ok) {
        expect_ptr("... outputs untouched on failure", sheet, &sheet_c);
        return;
    }
    expect_ptr(what, sheet, want_sheet);
    expect_i64(what, out, want_index);
}

static void test_sheet_index_bounds(void)
{
    CtrSheetTable table;
    ctr_sheet_table_init(&table);
    int64_t three = ctr_sheet_insert(&table, &sheet_a, 3);
    int64_t empty = ctr_sheet_insert(&table, &sheet_b, 0);

    // C2D_SpriteSheetGetImage does no range checking of its own, so these are
    // the only bounds there are.
    expect_image("first image", &table, three, 0, true, &sheet_a, 0);
    expect_image("last image", &table, three, 2, true, &sheet_a, 2);
    expect_image("one past the last image", &table, three, 3, false, NULL, 0);
    expect_image("far past the last image", &table, three, 1000, false, NULL, 0);
    // A negative index must be rejected as negative, not wrapped into a huge
    // unsigned one -- the comparison is done in int64 for exactly this reason.
    expect_image("negative index", &table, three, -1, false, NULL, 0);
    expect_image("hugely negative index", &table, three, -2147483648LL, false, NULL, 0);
    expect_image("index past 32 bits", &table, three, 4294967296LL, false, NULL, 0);
    // A sheet with no images has no valid index at all.
    expect_image("index 0 of an empty sheet", &table, empty, 0, false, NULL, 0);
    // Bounds are per sheet, not shared: index 2 is fine for one and not the other.
    expect_image("index 2 of the three-image sheet", &table, three, 2, true, &sheet_a, 2);
    expect_image("index 2 of the empty sheet", &table, empty, 2, false, NULL, 0);
}

static void test_sheet_handle_fits_an_immediate(void)
{
    // Handles are returned with term_from_int, so they have to stay inside
    // AtomVM's 32-bit immediate range (AVM_INT_MAX >> 4). ctr_convert.c
    // static-asserts the same bound; assert it at runtime too, on a handle from
    // the highest generation the counter can reach.
    const int64_t max_immediate = 0x07FFFFFF;
    expect_bool("CTR_SHEET_HANDLE_MAX fits an immediate",
        CTR_SHEET_HANDLE_MAX <= max_immediate, true);

    CtrSheetTable table;
    ctr_sheet_table_init(&table);
    table.last_generation = CTR_SHEET_GENERATION_MAX - 1;
    int64_t top = ctr_sheet_insert(&table, &sheet_a, 1);
    expect_i64("the highest generation's handle",
        top, (CTR_SHEET_GENERATION_MAX << CTR_SHEET_SLOT_BITS) | 0);
    expect_bool("the highest handle fits an immediate", top <= max_immediate, true);
    expect_ptr("and still resolves", ctr_sheet_lookup(&table, top, NULL), &sheet_a);
}

static void test_sheet_generation_wraps(void)
{
    CtrSheetTable table;
    ctr_sheet_table_init(&table);
    table.last_generation = CTR_SHEET_GENERATION_MAX;

    int64_t wrapped = ctr_sheet_insert(&table, &sheet_a, 1);
    // Wrapping to 1 rather than to 0 keeps handle 0 impossible, and keeps the
    // handle inside the immediate range instead of refusing to load.
    expect_i64("generation after the wrap", table.last_generation, 1);
    expect_i64("the wrapped handle", wrapped, (1 << CTR_SHEET_SLOT_BITS) | 0);
    expect_ptr("the wrapped handle resolves", ctr_sheet_lookup(&table, wrapped, NULL), &sheet_a);
    checks++;
    if (wrapped <= 0) {
        failures++;
        printf("FAIL a wrapped generation produced a non-positive handle\n");
    }
}

static void test_sheet_take_slot_drains_the_table(void)
{
    // What ctr_sheets_free() does at shutdown: hand back everything still held,
    // without needing the handles, and without freeing anything twice.
    CtrSheetTable table;
    ctr_sheet_table_init(&table);
    int64_t a = ctr_sheet_insert(&table, &sheet_a, 1);
    ctr_sheet_insert(&table, &sheet_b, 1);

    expect_ptr("drain slot 0", ctr_sheet_take_slot(&table, 0), &sheet_a);
    expect_ptr("drain slot 1", ctr_sheet_take_slot(&table, 1), &sheet_b);
    expect_ptr("draining slot 0 again frees nothing", ctr_sheet_take_slot(&table, 0), NULL);
    expect_ptr("draining an empty slot frees nothing", ctr_sheet_take_slot(&table, 5), NULL);
    // Reading past the array would be the bug this guards.
    expect_ptr("draining a slot the table does not have",
        ctr_sheet_take_slot(&table, CTR_SHEET_SLOTS), NULL);
    expect_ptr("draining a wildly out-of-range slot",
        ctr_sheet_take_slot(&table, 0xFFFFFFFFu), NULL);
    expect_ptr("a drained handle is dead", ctr_sheet_lookup(&table, a, NULL), NULL);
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
    test_sheet_insert_and_lookup();
    test_sheet_rejects_handles_it_never_minted();
    test_sheet_freed_handle_dies();
    test_sheet_reused_slot_kills_the_old_handle();
    test_sheet_table_full();
    test_sheet_index_bounds();
    test_sheet_handle_fits_an_immediate();
    test_sheet_generation_wraps();
    test_sheet_take_slot_drains_the_table();

    if (failures == 0) {
        printf("ok: %d checks passed\n", checks);
        return 0;
    }
    printf("FAILED: %d of %d checks\n", failures, checks);
    return 1;
}
