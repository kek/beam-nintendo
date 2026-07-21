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
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include "platform_nifs.h"

#include <3ds.h>

#include <defaultatoms.h>
#include <nifs.h>
#include <term.h>

#include "ctr_sys.h"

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
    return nif_collection_resolve_nif(nifname);
}
