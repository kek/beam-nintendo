/*
 * ctr platform NIFs for AtomVM.
 *
 * The :ctr module bridges Elixir/Erlang to the 3DS: input (buttons, Circle Pad
 * and the bottom-screen touch panel) and frame pacing (vblank), plus citro2d
 * shapes, text and sprites on the top screen. Console output already works via
 * erlang:display/1 and io:format
 * (stdout is wired to the bottom-screen console in main.c).
 *
 * NIF names are "module:function/arity" strings resolved by
 * platform_nifs_get_nif; unknown names fall through to NIF collections.
 *
 * Copyright 2026 Karl Eklund
 * Copyright 2022 Paul Guyot <pguyot@kallisys.net>
 *
 * Derived from AtomVM's rp2040 port (src/platforms/rp2040/src/lib/platform_nifs.c).
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include "platform_nifs.h"

#include <3ds.h>
#include <citro2d.h>

#include <defaultatoms.h>
#include <interop.h>
#include <memory.h>
#include <nifs.h>
#include <term.h>

#include "ctr_convert.h"
#include "ctr_sys.h"

// Top-screen render target, created in main.c.
extern C3D_RenderTarget *ctr_gfx_top;

// ctr_convert.h has to build on the host, where 3ds.h does not exist, so it
// keeps its own copies of these. Pin them to libctru's here, where both are
// visible: a drift would otherwise only show up as a NIF that never reports a
// touch, on hardware. (The 3DS framebuffers are rotated, hence libctru's
// "height" being the touch panel's width.)
_Static_assert(CTR_KEY_TOUCH == KEY_TOUCH, "CTR_KEY_TOUCH must match libctru's KEY_TOUCH");
_Static_assert(CTR_TOUCH_W == GSP_SCREEN_HEIGHT_BOTTOM, "bottom screen is 320 wide");
_Static_assert(CTR_TOUCH_H == GSP_SCREEN_WIDTH, "bottom screen is 240 tall");

// Colors are passed from Erlang as a 0xRRGGBB integer (fits an immediate);
// alpha is forced opaque. The packing lives in ctr_convert.c so a host test can
// pin the channel order.
static inline u32 ctr_rgb(avm_int_t rgb)
{
    return (u32) ctr_rgb888_to_abgr8888((uint32_t) rgb);
}

// ctr:main_loop/0 -> boolean(). true while the app should keep running
// (HOME/power not requested).
static term nif_ctr_main_loop(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    UNUSED(argv);
    return aptMainLoop() ? TRUE_ATOM : FALSE_ATOM;
}

// ctr:scan_input/0 -> ok. Latch the current pad/button state for this frame.
static term nif_ctr_scan_input(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    UNUSED(argv);
    hidScanInput();
    return OK_ATOM;
}

// The full 32-bit HID bitmask reaches Erlang, KEY_CPAD_* (bits 28-31) included.
// Bit 31 pushes the value past AtomVM's immediate-integer range on this 32-bit
// target, so the term may have to be boxed — reserve for the widest case.
//
// MEMORY_NO_SHRINK, not MEMORY_CAN_SHRINK: these NIFs run once per frame, and
// MEMORY_CAN_SHRINK collects whenever there is *ample* free space, which would
// mean a GC every frame to save three words.
static term ctr_keys_term(Context *ctx, u32 raw_keys)
{
    if (UNLIKELY(memory_ensure_free_opt(ctx, BOXED_INT64_SIZE, MEMORY_NO_SHRINK) != MEMORY_GC_OK)) {
        RAISE_ERROR(OUT_OF_MEMORY_ATOM);
    }
    return term_make_maybe_boxed_int64(ctr_keys_value(raw_keys), &ctx->heap);
}

// ctr:keys_down/0 -> integer(). Bitmask of keys pressed this frame.
static term nif_ctr_keys_down(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);
    UNUSED(argv);
    return ctr_keys_term(ctx, hidKeysDown());
}

// ctr:keys_held/0 -> integer(). Bitmask of keys currently held.
static term nif_ctr_keys_held(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);
    UNUSED(argv);
    return ctr_keys_term(ctx, hidKeysHeld());
}

// ctr:circle_pad/0 -> {DX, DY}. Analog Circle Pad offsets from the last
// ctr:scan_input/0, roughly -156..156 per axis; DY is positive upwards, i.e.
// opposite to screen coordinates. Both axes fit an immediate integer.
static term nif_ctr_circle_pad(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);
    UNUSED(argv);
    circlePosition pad;
    hidCircleRead(&pad);
    if (UNLIKELY(memory_ensure_free_opt(ctx, TUPLE_SIZE(2), MEMORY_NO_SHRINK) != MEMORY_GC_OK)) {
        RAISE_ERROR(OUT_OF_MEMORY_ATOM);
    }
    term pos = term_alloc_tuple(2, &ctx->heap);
    term_put_tuple_element(pos, 0, term_from_int(pad.dx));
    term_put_tuple_element(pos, 1, term_from_int(pad.dy));
    return pos;
}

// ctr:touch/0 -> {X, Y} | none. Where the bottom screen is being touched, in
// its own 320x240 space, or none when it is not. Reads the state latched by the
// last ctr:scan_input/0, like the key and Circle Pad NIFs.
//
// The touched/not-touched decision and the clamp live in ctr_convert.c so a
// host test can pin them; see ctr_touch_position() for why KEY_TOUCH rather
// than the coordinates is what answers "is a finger down". Both axes fit an
// immediate integer.
static term nif_ctr_touch(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);
    UNUSED(argv);
    touchPosition touch;
    hidTouchRead(&touch);
    int32_t x;
    int32_t y;
    if (!ctr_touch_position(hidKeysHeld(), touch.px, touch.py, &x, &y)) {
        return NONE_ATOM;
    }
    if (UNLIKELY(memory_ensure_free_opt(ctx, TUPLE_SIZE(2), MEMORY_NO_SHRINK) != MEMORY_GC_OK)) {
        RAISE_ERROR(OUT_OF_MEMORY_ATOM);
    }
    term pos = term_alloc_tuple(2, &ctx->heap);
    term_put_tuple_element(pos, 0, term_from_int(x));
    term_put_tuple_element(pos, 1, term_from_int(y));
    return pos;
}

// ctr:wait_vblank/0 -> ok. Flush/swap framebuffers and wait for vertical blank.
static term nif_ctr_wait_vblank(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    UNUSED(argv);
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
    return OK_ATOM;
}

// The citro2d text buffer belongs to this layer: allocated once on the first
// ctr:draw_text/5, emptied at the start of every frame, released by
// ctr_text_free(). Its unit is glyphs, not characters — whitespace is free.
#define CTR_TEXT_MAX_GLYPHS 1024

// Strings up to this length are staged on the C stack; longer ones malloc, so
// the common per-frame label costs no allocator traffic.
#define CTR_TEXT_INLINE_LEN 256

static C2D_TextBuf ctr_text_buf = NULL;

// Stage an Erlang iodata argument as a NUL-terminated C string.
//
// Strings shorter than inline_len are copied into the caller's stack buffer;
// longer ones are malloc'd, in which case *out differs from inline_buf and the
// caller must free it. Returns false when the term is not iodata, or when the
// allocation failed -- the caller decides which Erlang error that becomes.
static bool ctr_iolist_cstr(term iodata, char *inline_buf, size_t inline_len, char **out)
{
    size_t len;
    if (UNLIKELY(interop_iolist_size(iodata, &len) != InteropOk)) {
        return false;
    }
    char *str = inline_buf;
    if (len >= inline_len) {
        str = malloc(len + 1);
        if (IS_NULL_PTR(str)) {
            return false;
        }
    }
    if (UNLIKELY(interop_write_iolist(iodata, str) != InteropOk)) {
        if (str != inline_buf) {
            free(str);
        }
        return false;
    }
    str[len] = '\0';
    *out = str;
    return true;
}

void ctr_text_free(void)
{
    if (ctr_text_buf != NULL) {
        C2D_TextBufDelete(ctr_text_buf);
        ctr_text_buf = NULL;
    }
}

// ctr:frame_begin/1 -> ok. Start a top-screen frame and clear it to the given
// 0xRRGGBB color. Draw calls must happen between frame_begin and frame_end.
static term nif_ctr_frame_begin(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TargetClear(ctr_gfx_top, ctr_rgb(term_to_int(argv[0])));
    C2D_SceneBegin(ctr_gfx_top);
    // Last frame's glyphs have already been turned into vertices, so the buffer
    // starts empty every frame and cannot fill up over time.
    if (ctr_text_buf != NULL) {
        C2D_TextBufClear(ctr_text_buf);
    }
    return OK_ATOM;
}

// ctr:frame_end/0 -> ok. Present the top-screen frame (waits for vblank).
static term nif_ctr_frame_end(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    UNUSED(argv);
    C3D_FrameEnd(0);
    return OK_ATOM;
}

// ctr:draw_rect/5 (X, Y, W, H, RGB) -> ok.
static term nif_ctr_draw_rect(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    C2D_DrawRectSolid(
        (float) term_to_int(argv[0]), (float) term_to_int(argv[1]), 0.0f,
        (float) term_to_int(argv[2]), (float) term_to_int(argv[3]),
        ctr_rgb(term_to_int(argv[4])));
    return OK_ATOM;
}

// ctr:draw_circle/4 (X, Y, Radius, RGB) -> ok.
static term nif_ctr_draw_circle(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    C2D_DrawCircleSolid(
        (float) term_to_int(argv[0]), (float) term_to_int(argv[1]), 0.0f,
        (float) term_to_int(argv[2]), ctr_rgb(term_to_int(argv[3])));
    return OK_ATOM;
}

// ctr:draw_text/5 (X, Y, Scale, RGB, IoData) -> ok | error. Draw a string on the
// top screen, between frame_begin/1 and frame_end/0. Scale may be an integer or
// a float; 1.0 is the system font's native size (30px glyph height, baseline at
// 25px). Returns error if the frame's text buffer is full.
static term nif_ctr_draw_text(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);

    if (UNLIKELY(!term_is_number(argv[2]))) {
        RAISE_ERROR(BADARG_ATOM);
    }

    if (ctr_text_buf == NULL) {
        ctr_text_buf = C2D_TextBufNew(CTR_TEXT_MAX_GLYPHS);
        if (IS_NULL_PTR(ctr_text_buf)) {
            RAISE_ERROR(OUT_OF_MEMORY_ATOM);
        }
    }

    char inline_str[CTR_TEXT_INLINE_LEN];
    char *str;
    if (UNLIKELY(!ctr_iolist_cstr(argv[4], inline_str, sizeof(inline_str), &str))) {
        RAISE_ERROR(BADARG_ATOM);
    }

    // C2D_Text only indexes into the buffer, so it may live on the stack: the
    // glyphs it points at stay valid until the next frame_begin/1.
    C2D_Text text;
    bool parsed = C2D_TextParse(&text, ctr_text_buf, str) != NULL;
    if (str != inline_str) {
        free(str);
    }
    // A full buffer is the one failure the caller can act on (draw less text, or
    // raise CTR_TEXT_MAX_GLYPHS), so report it instead of drawing nothing.
    if (!parsed) {
        return ERROR_ATOM;
    }

    C2D_TextOptimize(&text);
    float scale = (float) term_conv_to_float(argv[2]);
    C2D_DrawText(&text, C2D_WithColor,
        (float) term_to_int(argv[0]), (float) term_to_int(argv[1]), 0.0f,
        scale, scale, ctr_rgb(term_to_int(argv[3])));
    return OK_ATOM;
}

// A RomFS path like "romfs:/sprites.t3x" is far shorter than this; the limit is
// only here so a pathological term cannot be staged on the C stack.
#define CTR_PATH_INLINE_LEN 256

// Every loaded sprite sheet lives here, and the C2D_SpriteSheet pointer never
// leaves this file -- Erlang only ever sees the integer handle the table mints.
// See the note above CtrSheetTable in ctr_convert.h for why, and for what
// happens to a stale one. A zero-initialised table is already a valid empty
// table, so there is no initialisation step to forget.
static CtrSheetTable ctr_sheets;

// Free every sheet still loaded, at shutdown. main.c calls this alongside
// ctr_text_free() after the VM has stopped, so nothing can be holding a handle
// any more; an app that never calls ctr:free_spritesheet/1 still gives its
// textures back to the system here.
void ctr_sheets_free(void)
{
    for (uint32_t slot = 0; slot < CTR_SHEET_SLOTS; slot++) {
        C2D_SpriteSheet sheet = (C2D_SpriteSheet) ctr_sheet_take_slot(&ctr_sheets, slot);
        if (sheet != NULL) {
            C2D_SpriteSheetFree(sheet);
        }
    }
}

// {error, Reason} without touching the caller's heap twice.
static term ctr_error_tuple(Context *ctx, term reason)
{
    if (UNLIKELY(memory_ensure_free_opt(ctx, TUPLE_SIZE(2), MEMORY_NO_SHRINK) != MEMORY_GC_OK)) {
        RAISE_ERROR(OUT_OF_MEMORY_ATOM);
    }
    term result = term_alloc_tuple(2, &ctx->heap);
    term_put_tuple_element(result, 0, ERROR_ATOM);
    term_put_tuple_element(result, 1, reason);
    return result;
}

// ctr:load_spritesheet(Path) -> {ok, Sheet} | {error, Reason}. Load a tex3ds
// .t3x atlas, normally from RomFS ("romfs:/sprites.t3x"); tools/build.sh builds
// one from assets/sprites.t3s and embeds it next to app.avm.
//
// Sheet is an opaque integer handle, not a pointer -- see ctr_convert.h. Reason
// is enoent when the file is missing or is not a readable .t3x (citro2d does
// not distinguish the two), or emfile when CTR_SHEET_SLOTS sheets are already
// loaded. Loading the same path twice yields two independent sheets and two
// handles; freeing one leaves the other valid.
static term nif_ctr_load_spritesheet(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);

    char inline_path[CTR_PATH_INLINE_LEN];
    char *path;
    if (UNLIKELY(!ctr_iolist_cstr(argv[0], inline_path, sizeof(inline_path), &path))) {
        RAISE_ERROR(BADARG_ATOM);
    }
    C2D_SpriteSheet sheet = C2D_SpriteSheetLoad(path);
    if (path != inline_path) {
        free(path);
    }
    if (sheet == NULL) {
        return ctr_error_tuple(ctx, globalcontext_make_atom(ctx->global, ATOM_STR("\x6", "enoent")));
    }

    // The count is read once, here, and the table keeps it: ctr:draw_sprite/4
    // then bounds-checks Index without calling back into citro2d.
    size_t count = C2D_SpriteSheetCount(sheet);
    int64_t handle = ctr_sheet_insert(&ctr_sheets, sheet, (uint32_t) count);
    if (handle == CTR_SHEET_NO_HANDLE) {
        // Nothing took ownership, so this function still owns the sheet and has
        // to give it back -- otherwise a full table would leak a texture per
        // attempt.
        C2D_SpriteSheetFree(sheet);
        return ctr_error_tuple(ctx, globalcontext_make_atom(ctx->global, ATOM_STR("\x6", "emfile")));
    }

    if (UNLIKELY(memory_ensure_free_opt(ctx, TUPLE_SIZE(2), MEMORY_NO_SHRINK) != MEMORY_GC_OK)) {
        RAISE_ERROR(OUT_OF_MEMORY_ATOM);
    }
    term result = term_alloc_tuple(2, &ctx->heap);
    term_put_tuple_element(result, 0, OK_ATOM);
    // CTR_SHEET_HANDLE_MAX is static_asserted to fit an immediate integer, so
    // this never needs a boxed term.
    term_put_tuple_element(result, 1, term_from_int(handle));
    return result;
}

// ctr:sheet_count(Sheet) -> integer(). How many sprites the sheet holds, so an
// app can pick a valid Index without guessing. Raises badarg on a dead handle.
static term nif_ctr_sheet_count(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);
    if (UNLIKELY(!term_is_any_integer(argv[0]))) {
        RAISE_ERROR(BADARG_ATOM);
    }
    uint32_t count = 0;
    if (ctr_sheet_lookup(&ctr_sheets, term_maybe_unbox_int64(argv[0]), &count) == NULL) {
        RAISE_ERROR(BADARG_ATOM);
    }
    return term_from_int(count);
}

// ctr:draw_sprite(Sheet, Index, X, Y) -> ok. Draw sprite Index of Sheet with its
// top-left corner at (X, Y), between frame_begin/1 and frame_end/0.
//
// A handle that is not live, or an Index outside the sheet, raises badarg
// rather than drawing nothing: both are programming errors, and the whole point
// of the handle table is that they surface as a bad argument instead of a
// dereference of freed memory on a screen no one here can watch.
static term nif_ctr_draw_sprite(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);
    for (int i = 0; i < 4; i++) {
        if (UNLIKELY(!term_is_any_integer(argv[i]))) {
            RAISE_ERROR(BADARG_ATOM);
        }
    }
    void *sheet;
    uint32_t index;
    if (UNLIKELY(!ctr_sheet_image(&ctr_sheets, term_maybe_unbox_int64(argv[0]),
            term_maybe_unbox_int64(argv[1]), &sheet, &index))) {
        RAISE_ERROR(BADARG_ATOM);
    }
    C2D_Image image = C2D_SpriteSheetGetImage((C2D_SpriteSheet) sheet, index);
    // Unbox rather than term_to_int: a coordinate is normally an immediate, but
    // arithmetic in the app can hand one over boxed, and term_to_int would then
    // read the pointer as a value.
    float x = (float) term_maybe_unbox_int64(argv[2]);
    float y = (float) term_maybe_unbox_int64(argv[3]);
    // C2D_DrawImageAt's trailing arguments are C++ defaults, so C has to spell
    // them out: no tint, no scaling.
    C2D_DrawImageAt(image, x, y, 0.0f, NULL, 1.0f, 1.0f);
    return OK_ATOM;
}

// ctr:free_spritesheet(Sheet) -> ok. Give the sheet's texture memory back.
//
// Every copy of the handle dies with it: the slot is cleared and its generation
// reset, so a later ctr:draw_sprite/4 with the old handle raises badarg, and so
// does freeing it a second time. Not calling this is safe -- ctr_sheets_free()
// sweeps at shutdown -- but a sheet dropped by Erlang without being freed keeps
// its slot until then.
static term nif_ctr_free_spritesheet(Context *ctx, int argc, term argv[])
{
    UNUSED(argc);
    if (UNLIKELY(!term_is_any_integer(argv[0]))) {
        RAISE_ERROR(BADARG_ATOM);
    }
    C2D_SpriteSheet sheet
        = (C2D_SpriteSheet) ctr_sheet_take(&ctr_sheets, term_maybe_unbox_int64(argv[0]));
    if (sheet == NULL) {
        RAISE_ERROR(BADARG_ATOM);
    }
    C2D_SpriteSheetFree(sheet);
    return OK_ATOM;
}

static const struct Nif ctr_frame_begin_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_frame_begin
};
static const struct Nif ctr_frame_end_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_frame_end
};
static const struct Nif ctr_draw_rect_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_draw_rect
};
static const struct Nif ctr_draw_circle_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_draw_circle
};
static const struct Nif ctr_draw_text_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_draw_text
};
static const struct Nif ctr_load_spritesheet_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_load_spritesheet
};
static const struct Nif ctr_sheet_count_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_sheet_count
};
static const struct Nif ctr_draw_sprite_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_draw_sprite
};
static const struct Nif ctr_free_spritesheet_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_free_spritesheet
};

static const struct Nif ctr_main_loop_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_main_loop
};
static const struct Nif ctr_scan_input_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_scan_input
};
static const struct Nif ctr_keys_down_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_keys_down
};
static const struct Nif ctr_keys_held_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_keys_held
};
static const struct Nif ctr_circle_pad_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_circle_pad
};
static const struct Nif ctr_touch_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_touch
};
static const struct Nif ctr_wait_vblank_nif = {
    .base.type = NIFFunctionType, .nif_ptr = nif_ctr_wait_vblank
};

const struct Nif *platform_nifs_get_nif(const char *nifname)
{
    if (strcmp("ctr:main_loop/0", nifname) == 0) {
        return &ctr_main_loop_nif;
    }
    if (strcmp("ctr:scan_input/0", nifname) == 0) {
        return &ctr_scan_input_nif;
    }
    if (strcmp("ctr:keys_down/0", nifname) == 0) {
        return &ctr_keys_down_nif;
    }
    if (strcmp("ctr:keys_held/0", nifname) == 0) {
        return &ctr_keys_held_nif;
    }
    if (strcmp("ctr:circle_pad/0", nifname) == 0) {
        return &ctr_circle_pad_nif;
    }
    if (strcmp("ctr:touch/0", nifname) == 0) {
        return &ctr_touch_nif;
    }
    if (strcmp("ctr:wait_vblank/0", nifname) == 0) {
        return &ctr_wait_vblank_nif;
    }
    if (strcmp("ctr:frame_begin/1", nifname) == 0) {
        return &ctr_frame_begin_nif;
    }
    if (strcmp("ctr:frame_end/0", nifname) == 0) {
        return &ctr_frame_end_nif;
    }
    if (strcmp("ctr:draw_rect/5", nifname) == 0) {
        return &ctr_draw_rect_nif;
    }
    if (strcmp("ctr:draw_circle/4", nifname) == 0) {
        return &ctr_draw_circle_nif;
    }
    if (strcmp("ctr:draw_text/5", nifname) == 0) {
        return &ctr_draw_text_nif;
    }
    if (strcmp("ctr:load_spritesheet/1", nifname) == 0) {
        return &ctr_load_spritesheet_nif;
    }
    if (strcmp("ctr:sheet_count/1", nifname) == 0) {
        return &ctr_sheet_count_nif;
    }
    if (strcmp("ctr:draw_sprite/4", nifname) == 0) {
        return &ctr_draw_sprite_nif;
    }
    if (strcmp("ctr:free_spritesheet/1", nifname) == 0) {
        return &ctr_free_spritesheet_nif;
    }
    return nif_collection_resolve_nif(nifname);
}
