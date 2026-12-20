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
    const char *limit = "FFT";
    switch (s->nyquist_hz) {
        case 22050: limit = "22.05k"; break;
        case 24000: limit = "24k"; break;
        case 44100: limit = "44.1k"; break;
        case 48000: limit = "48k"; break;
        case 88200: limit = "88.2k"; break;
        case 96000: limit = "96k"; break;
    }
    ssd1309_draw_str(d, 92, 1, limit, false);
    ssd1309_draw_str(d, 92, 9, volume, false);
    for (unsigned i = 0; i < SPECTRUM_BANDS; ++i) {
        unsigned x = 4*i;
        unsigned height = pixels(s->db[i], 36);
        unsigned peak = pixels(s->peak[i], 36);
        if (height) ssd1309_fill_rect(d, x, 54-height, 3, height, true);
        if (peak) ssd1309_draw_hline(d, x, 54-peak, 3, true);
    }
    if (s->tick_band[2]) {
        static const char *const labels[] = {"100", "1k", "10k"};
        for (unsigned i = 0; i < 3; ++i) {
            int x = 4*s->tick_band[i] + 1 - (i == 1 ? 6 : 9);
            ssd1309_draw_str(d, x < 0 ? 0 : (x > 110 ? 110 : x), 55, labels[i], false);
        }
    }
}
