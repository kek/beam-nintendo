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

/* -------------------------------------------------------------------------
 * Sprite sheet handles
 *
 * ctr:load_spritesheet/1 is the first :ctr NIF that hands Erlang something with
 * a lifetime. A C2D_SpriteSheet is a heap pointer, and Erlang is an untyped
 * caller: whatever integer or term it passes back to ctr:draw_sprite/4 is
 * attacker-grade input as far as this layer is concerned. Passing the pointer
 * itself out and casting it back would turn any stale, wrong or invented
 * integer into a use-after-free on hardware that no test on the build machine
 * can observe.
 *
 * So the pointer never leaves C. Sheets live in a fixed table here, and Erlang
 * gets an integer handle that encodes a slot index plus a generation counter:
 *
 *     handle = (generation << CTR_SHEET_SLOT_BITS) | slot
 *
 * The generation is what makes a *stale* handle detectable rather than merely
 * out of range. Freeing a sheet clears its slot; the next load into that slot
 * takes a fresh generation, so the old handle names a slot that exists and is
 * occupied but whose generation no longer matches — and is rejected. Without
 * it, "free then load" would silently revive the freed handle pointing at a
 * different sheet.
 *
 * Every check is bounds arithmetic on plain integers, which is the point: the
 * whole validity decision is in this file, compiles on the host, and is pinned
 * by test/host/test_ctr_convert.c. platform_nifs.c only supplies the citro2d
 * calls.
 *
 * A zero-initialised table is a valid empty table, so the static in
 * platform_nifs.c needs no init call and there is no forgot-to-initialise path;
 * ctr_sheet_table_init() exists for tests and for re-use.
 * ------------------------------------------------------------------------- */

/**
 * @brief How many sprite sheets can be loaded at once.
 *
 * Small on purpose. The 3DS has ~64 MB of usable linear memory for textures and
 * an app that wants more than a handful of atlases wants a different design; a
 * fixed table also means a leaked handle costs a bounded amount rather than
 * growing without limit.
 */
#define CTR_SHEET_SLOTS 8

/** @brief Bits of a handle that hold the slot index. 4 bits covers 8 slots. */
#define CTR_SHEET_SLOT_BITS 4
#define CTR_SHEET_SLOT_MASK ((int64_t) ((1 << CTR_SHEET_SLOT_BITS) - 1))

/**
 * @brief Largest generation a handle can carry.
 *
 * Chosen so a handle always fits AtomVM's immediate integer range on the 3DS's
 * 32-bit terms (AVM_INT_MAX >> 4, i.e. 2^27 - 1): 23 generation bits plus 4
 * slot bits is exactly 27. A handle is therefore never boxed, so returning one
 * costs no heap and cannot fail for want of memory.
 *
 * The counter wraps back to 1 at the top. A wrap could in principle revive a
 * stale handle, but only after 8388607 successful loads *and* the slot landing
 * on the same generation again; at one load per frame that is a day and a half
 * of doing nothing else. The alternative — refusing to load after 2^23 sheets —
 * is a worse failure for a real app.
 */
#define CTR_SHEET_GENERATION_MAX ((int64_t) 0x7FFFFF)

/** @brief The largest value a handle can take; see CTR_SHEET_GENERATION_MAX. */
#define CTR_SHEET_HANDLE_MAX \
    ((CTR_SHEET_GENERATION_MAX << CTR_SHEET_SLOT_BITS) | CTR_SHEET_SLOT_MASK)

/** @brief The value ctr_sheet_insert() returns when it cannot take the sheet. */
#define CTR_SHEET_NO_HANDLE ((int64_t) -1)

/** @brief One table entry. @c sheet is NULL exactly when the slot is free. */
typedef struct
{
    void *sheet;
    int64_t generation;
    uint32_t image_count;
} CtrSheetSlot;

/**
 * @brief The sheet table. Zero-initialised means empty; see the note above.
 *
 * @c last_generation is global rather than per-slot so that a generation is
 * never handed out twice in a row for the same slot even under load/free/load.
 */
typedef struct
{
    CtrSheetSlot slots[CTR_SHEET_SLOTS];
    int64_t last_generation;
} CtrSheetTable;

/** @brief Empty the table without freeing anything. Does not touch the sheets. */
void ctr_sheet_table_init(CtrSheetTable *table);

/**
 * @brief Take ownership of a loaded sheet and mint a handle for it.
 *
 * @param sheet the C2D_SpriteSheet, as an opaque pointer; NULL is rejected so a
 *        failed C2D_SpriteSheetLoad can never become a valid handle
 * @param image_count how many images the sheet holds, used to bound Index
 * @return a handle in 1..CTR_SHEET_HANDLE_MAX, or CTR_SHEET_NO_HANDLE when the
 *         table is full or @p sheet is NULL
 *
 * Loading the same file twice is two independent sheets with two handles: this
 * layer does not deduplicate by path, because it has no way to know whether the
 * caller wanted a second copy.
 */
int64_t ctr_sheet_insert(CtrSheetTable *table, void *sheet, uint32_t image_count);

/**
 * @brief Resolve a handle to the sheet it names.
 *
 * @param out_image_count receives the image count when non-NULL and the handle
 *        is valid; untouched otherwise
 * @return the sheet pointer, or NULL for *any* handle that is not currently
 *         live: zero, negative, out of range, naming a free slot, or naming an
 *         occupied slot whose generation has moved on.
 */
void *ctr_sheet_lookup(const CtrSheetTable *table, int64_t handle, uint32_t *out_image_count);

/**
 * @brief Resolve a handle and an image index together, for drawing.
 *
 * @param index the sprite index as it arrived from Erlang, unvalidated
 * @param out_sheet receives the sheet pointer on success
 * @param out_index receives @p index narrowed to the type citro2d wants
 * @return false — leaving the outputs alone — when the handle is not live or
 *         @p index is negative or >= the sheet's image count. C2D_SpriteSheetGetImage
 *         does not range-check, so this is the only thing standing between a
 *         wrong index and a read off the end of the sheet's image array.
 */
bool ctr_sheet_image(const CtrSheetTable *table, int64_t handle, int64_t index,
    void **out_sheet, uint32_t *out_index);

/**
 * @brief Remove the sheet a handle names and hand it back to be freed.
 *
 * @return the sheet pointer the caller must now pass to C2D_SpriteSheetFree, or
 *         NULL if the handle was not live — which is what makes a double free a
 *         detectable no-op here rather than a crash.
 *
 * The slot is cleared and its generation reset, so the handle just used, and
 * every copy of it Erlang still holds, stops resolving immediately.
 */
void *ctr_sheet_take(CtrSheetTable *table, int64_t handle);

/**
 * @brief Remove whatever is in @p slot, for draining the table at shutdown.
 *
 * @return the sheet pointer to free, or NULL if that slot was already free.
 *         Out-of-range slots return NULL rather than reading past the array.
 */
void *ctr_sheet_take_slot(CtrSheetTable *table, uint32_t slot);

#endif
