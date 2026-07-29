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

#endif
