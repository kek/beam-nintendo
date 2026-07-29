/*
 * ctr platform NIFs for AtomVM.
 *
 * The :ctr module bridges Elixir/Erlang to the 3DS: input (buttons) and frame
 * pacing (vblank). Console output already works via erlang:display/1 and
 * io:format (stdout is wired to the bottom-screen console in main.c).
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
#include <nifs.h>
#include <term.h>

#include "ctr_sys.h"

// Top-screen render target, created in main.c.
extern C3D_RenderTarget *ctr_gfx_top;

// Colors are passed from Erlang as a 0xRRGGBB integer (fits an immediate);
// alpha is forced opaque.
static inline u32 ctr_rgb(avm_int_t rgb)
{
    return C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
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

// Physical buttons occupy the low bits; masking keeps the returned bitmask a
// small immediate integer (drops high C-stick/touch/gyro bits).
#define CTR_BUTTON_MASK 0xFFFF

// ctr:keys_down/0 -> integer(). Bitmask of keys pressed this frame.
static term nif_ctr_keys_down(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    UNUSED(argv);
    return term_from_int((avm_int_t) (hidKeysDown() & CTR_BUTTON_MASK));
}

// ctr:keys_held/0 -> integer(). Bitmask of keys currently held.
static term nif_ctr_keys_held(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    UNUSED(argv);
    return term_from_int((avm_int_t) (hidKeysHeld() & CTR_BUTTON_MASK));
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

// ctr:frame_begin/1 -> ok. Start a top-screen frame and clear it to the given
// 0xRRGGBB color. Draw calls must happen between frame_begin and frame_end.
static term nif_ctr_frame_begin(Context *ctx, int argc, term argv[])
{
    UNUSED(ctx);
    UNUSED(argc);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TargetClear(ctr_gfx_top, ctr_rgb(term_to_int(argv[0])));
    C2D_SceneBegin(ctr_gfx_top);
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
    return nif_collection_resolve_nif(nifname);
}
