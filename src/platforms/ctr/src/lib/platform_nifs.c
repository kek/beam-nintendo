/*
 * ctr platform NIFs for AtomVM.
 *
 * M0: no platform-specific NIFs yet; the :ctr module (console/buttons/draw)
 * arrives with M1/M2. Unknown names fall through to registered NIF collections.
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#include "platform_nifs.h"

#include "ctr_sys.h"

const struct Nif *platform_nifs_get_nif(const char *nifname)
{
    return nif_collection_resolve_nif(nifname);
}
