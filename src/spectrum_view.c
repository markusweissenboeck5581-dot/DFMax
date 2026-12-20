/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#include "spectrum_view.h"

static unsigned pixels(float db, unsigned span) {
    if (db <= SPECTRUM_FLOOR_DB) return 0;
    if (db >= 0.0f) return span;
    return (unsigned)((db - SPECTRUM_FLOOR_DB) * span / -SPECTRUM_FLOOR_DB + 0.5f);
}

void spectrum_draw(ssd1309_t *d, const spectrum_levels_t *s, const char *volume) {
    ssd1309_clear(d);
    /* Leave the outer scan lines clear for the home-screen shift. */
    for (unsigned ch = 0; ch < 2; ++ch) {
        unsigned y = 1u + 8u*ch;
        ssd1309_draw_str(d, 0, y, ch ? "R" : "L", false);
        unsigned length = pixels(s->rms[ch], 76);
        ssd1309_fill_rect(d, 8, y+1, length, 4, true);
        for (unsigned x = 8; x < 84; x += 19)
            ssd1309_set_pixel(d, x, y+5, true);
    }
    ssd1309_draw_str(d, 92, 1, "FFT", false);
    ssd1309_draw_str(d, 92, 9, volume, false);
    for (unsigned i = 0; i < SPECTRUM_BANDS; ++i) {
        unsigned x = 4*i;
        unsigned height = pixels(s->db[i], 36);
        unsigned peak = pixels(s->peak[i], 36);
        if (height) ssd1309_fill_rect(d, x, 54-height, 3, height, true);
        if (peak) ssd1309_draw_hline(d, x, 54-peak, 3, true);
    }
    ssd1309_draw_str(d, 7, 55, "100", false);
    ssd1309_draw_str(d, 66, 55, "1k", false);
    ssd1309_draw_str(d, 106, 55, "10k", false);
}
