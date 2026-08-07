/*
 * AtomVM on the Nintendo 3DS (ctr platform).
 *
 * Boots libctru, loads a PackBEAM (.avm) from RomFS, and runs its start module.
 * Modeled on AtomVM's rp2040 port (context_new + context_execute_loop).
 *
 * Copyright 2026 Karl Eklund
 * Copyright 2022 Paul Guyot <pguyot@kallisys.net>
 *
 * Derived from AtomVM's rp2040 port (src/platforms/rp2040/src/main.c).
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include <stdio.h>
#include <stdlib.h>

#include <3ds.h>
#include <citro2d.h>

#include <avmpack.h>
#include <context.h>
#include <defaultatoms.h>
#include <globalcontext.h>
#include <module.h>
#include <sys.h>

#include "ctr_sys.h"
#include "platform_nifs.h"

#define APP_AVM_PATH "romfs:/app.avm"

// citro2d render target for the top screen, shared with the :ctr graphics NIFs
// (see platform_nifs.c). NULL until graphics are initialized.
C3D_RenderTarget *ctr_gfx_top = NULL;

#define ATOMVM_BANNER \
    "\n" \
    "  A T O M V M   x   N I N T E N D O   3 D S\n" \
    "  -----------------------------------------\n" \
    "  A real BEAM running Elixir/Erlang bytecode\n\n"

// Keep the last screen up so the user can read output before exit.
static void wait_for_exit(void)
{
    printf("\n[ press START to exit ]\n");
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) {
            break;
        }
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
}

static int run_app(GlobalContext *glb)
{
    struct AVMPackData *avmpack_data = NULL;
    enum OpenAVMResult open_res = sys_open_avm_from_file(glb, APP_AVM_PATH, &avmpack_data);
    if (open_res != AVM_OPEN_OK) {
        printf("No application loaded (%s not found / invalid).\n", APP_AVM_PATH);
        printf("This is a bare AtomVM boot (milestone M0).\n");
        return 0;
    }

    avmpack_data->in_use = true;
    synclist_append(&glb->avmpack_data, &avmpack_data->avmpack_head);

    const void *startup_beam = NULL;
    uint32_t startup_beam_size = 0;
    const char *startup_module_name = NULL;
    if (!avmpack_find_section_by_flag(avmpack_data->data, BEAM_START_FLAG,
            &startup_beam, &startup_beam_size, &startup_module_name)) {
        printf("Fatal: no start module in %s.\n", APP_AVM_PATH);
        return 1;
    }

    printf("Starting module: %s\n---\n", startup_module_name);

    Module *mod = module_new_from_iff_binary(glb, startup_beam, startup_beam_size);
    if (IS_NULL_PTR(mod)) {
        printf("Fatal: cannot load startup module %s.\n", startup_module_name);
        return 1;
    }
    globalcontext_insert_module(glb, mod);
    mod->module_platform_data = NULL;

    Context *ctx = context_new(glb);
    ctx->leader = 1;

    context_execute_loop(ctx, mod, "start", 0);
    term ret_value = ctx->x[0];

    printf("---\nAtomVM finished, return value: ");
    term_display(stdout, ret_value, ctx);
    printf("\n");

    int result = (ret_value != OK_ATOM);
    context_destroy(ctx);
    return result;
}

int main(int argc, char *argv[])
{
    (void) argc;
    (void) argv;

    gfxInitDefault();
    // citro2d on the top screen; text console on the bottom (order per the
    // devkitPro 2d_shapes example, which mixes console + citro2d).
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    consoleInit(GFX_BOTTOM, NULL);
    ctr_gfx_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);

    printf("%s", ATOMVM_BANNER);

    bool have_romfs = (romfsInit() == 0);
    if (!have_romfs) {
        printf("Note: no RomFS bundled.\n");
    }

    GlobalContext *glb = globalcontext_new();
    nif_collection_init_all(glb);

    int result = run_app(glb);

    nif_collection_destroy_all(glb);
    globalcontext_destroy(glb);
    if (have_romfs) {
        romfsExit();
    }

    wait_for_exit();

    // Both release citro2d objects the NIFs own, so they run after the VM has
    // stopped (nothing can name a sheet any more) and before C2D_Fini().
    ctr_text_free();
    ctr_sheets_free();
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return result;
}
