/*
 * ctr platform NIFs for AtomVM.
 * Copyright 2026 Karl Eklund
 *
 * SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
 */

#ifndef _PLATFORM_NIFS_H_
#define _PLATFORM_NIFS_H_

#include <nifs.h>

const struct Nif *platform_nifs_get_nif(const char *nifname);

/**
 * @brief Release the citro2d text buffer owned by the :ctr NIFs.
 *
 * A no-op unless ctr:draw_text/5 was called. Must run before C2D_Fini().
 */
void ctr_text_free(void);

#endif
