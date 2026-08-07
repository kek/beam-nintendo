/*
 * ctr platform value conversions (see ctr_convert.h).
 *
 * Copyright 2026 Karl Eklund
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include "ctr_convert.h"

#include <string.h>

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

/* --- sprite sheet handles (see the long note in ctr_convert.h) ------------ */

// The slot field has to be able to hold every slot index, or handles would
// alias and a stale handle could resolve to a live sheet.
_Static_assert(CTR_SHEET_SLOTS <= CTR_SHEET_SLOT_MASK + 1,
    "CTR_SHEET_SLOT_BITS must cover CTR_SHEET_SLOTS");
// And the whole handle has to stay inside AtomVM's 32-bit immediate integer
// range (AVM_INT_MAX >> 4), or returning one would need a boxed term.
_Static_assert(CTR_SHEET_HANDLE_MAX <= 0x07FFFFFF,
    "a sheet handle must fit a 32-bit immediate integer");

void ctr_sheet_table_init(CtrSheetTable *table)
{
    memset(table, 0, sizeof(*table));
}

// The one place a handle is taken apart. Returns the slot, or -1 if the handle
// could not have been minted by ctr_sheet_insert() at all — which covers 0
// (never issued, since generations start at 1), negatives, and anything above
// the encodable range.
static int32_t handle_slot(int64_t handle)
{
    if (handle <= 0 || handle > CTR_SHEET_HANDLE_MAX) {
        return -1;
    }
    int32_t slot = (int32_t) (handle & CTR_SHEET_SLOT_MASK);
    if (slot >= CTR_SHEET_SLOTS) {
        return -1;
    }
    return slot;
}

// Resolve to the live slot a handle names, or NULL. Both halves of the handle
// have to agree with the table: the slot must be occupied *and* hold the
// generation the handle was minted with.
static const CtrSheetSlot *live_slot(const CtrSheetTable *table, int64_t handle)
{
    int32_t slot = handle_slot(handle);
    if (slot < 0) {
        return NULL;
    }
    const CtrSheetSlot *entry = &table->slots[slot];
    if (entry->sheet == NULL) {
        return NULL;
    }
    if (entry->generation != (handle >> CTR_SHEET_SLOT_BITS)) {
        return NULL;
    }
    return entry;
}

int64_t ctr_sheet_insert(CtrSheetTable *table, void *sheet, uint32_t image_count)
{
    // A NULL sheet is what a failed C2D_SpriteSheetLoad hands back. Refusing it
    // here means the "load failed" path cannot mint a handle that later
    // dereferences to nothing.
    if (sheet == NULL) {
        return CTR_SHEET_NO_HANDLE;
    }
    for (int32_t slot = 0; slot < CTR_SHEET_SLOTS; slot++) {
        CtrSheetSlot *entry = &table->slots[slot];
        if (entry->sheet != NULL) {
            continue;
        }
        // Generations are handed out from one counter for the whole table, so
        // a slot reused immediately after being freed still gets a value its
        // previous occupant's handle cannot match.
        table->last_generation++;
        if (table->last_generation > CTR_SHEET_GENERATION_MAX) {
            table->last_generation = 1;
        }
        entry->sheet = sheet;
        entry->generation = table->last_generation;
        entry->image_count = image_count;
        return (entry->generation << CTR_SHEET_SLOT_BITS) | slot;
    }
    return CTR_SHEET_NO_HANDLE;
}

void *ctr_sheet_lookup(const CtrSheetTable *table, int64_t handle, uint32_t *out_image_count)
{
    const CtrSheetSlot *entry = live_slot(table, handle);
    if (entry == NULL) {
        return NULL;
    }
    if (out_image_count != NULL) {
        *out_image_count = entry->image_count;
    }
    return entry->sheet;
}

bool ctr_sheet_image(const CtrSheetTable *table, int64_t handle, int64_t index,
    void **out_sheet, uint32_t *out_index)
{
    const CtrSheetSlot *entry = live_slot(table, handle);
    if (entry == NULL) {
        return false;
    }
    // Compare as int64: a negative index from Erlang must not become a huge
    // unsigned one, and image_count is widened rather than the index narrowed.
    if (index < 0 || index >= (int64_t) entry->image_count) {
        return false;
    }
    *out_sheet = entry->sheet;
    *out_index = (uint32_t) index;
    return true;
}

void *ctr_sheet_take(CtrSheetTable *table, int64_t handle)
{
    const CtrSheetSlot *entry = live_slot(table, handle);
    if (entry == NULL) {
        return NULL;
    }
    // live_slot() proved the handle names this entry, so the index is sound.
    CtrSheetSlot *mutable_entry = &table->slots[handle_slot(handle)];
    void *sheet = mutable_entry->sheet;
    mutable_entry->sheet = NULL;
    // Reset rather than leave behind: a free slot's generation is never
    // compared, and zero is not a value any handle carries.
    mutable_entry->generation = 0;
    mutable_entry->image_count = 0;
    return sheet;
}

void *ctr_sheet_take_slot(CtrSheetTable *table, uint32_t slot)
{
    if (slot >= CTR_SHEET_SLOTS) {
        return NULL;
    }
    CtrSheetSlot *entry = &table->slots[slot];
    void *sheet = entry->sheet;
    entry->sheet = NULL;
    entry->generation = 0;
    entry->image_count = 0;
    return sheet;
}
