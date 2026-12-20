/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#ifndef DFMAX_SPECTRUM_VIEW_H
#define DFMAX_SPECTRUM_VIEW_H

#include "ssd1309.h"
#include "spectrum.h"

void spectrum_draw(ssd1309_t *display, const spectrum_levels_t *levels, const char *volume);

#endif
