/*
 * ctr platform default atoms for AtomVM.
 *
 * M0 registers no platform-specific atoms. The :ctr NIF module (M1/M2) can add
 * its own atoms here later.
 *
 * Copyright 2026 Karl Eklund
 * Copyright 2022 Paul Guyot <pguyot@kallisys.net>
 *
 * Derived from AtomVM's rp2040 port (src/platforms/rp2040/src/lib/platform_defaultatoms.c).
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include "platform_defaultatoms.h"

#include <globalcontext.h>

void platform_defaultatoms_init(GlobalContext *glb)
{
    (void) glb;
}
