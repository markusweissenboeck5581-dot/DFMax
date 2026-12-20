/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#include "oled_saver.h"
#include <stdio.h>

typedef struct {
    const char *name, *unit;
    uint16_t values[10];
    uint8_t count;
} option_t;

static const option_t options[OLED_OPTIONS] = {
    [OLED_BRIGHT]      = {"Brightness", "%", {10,20,30,40,50,60,70,80,90,100}, 10},
    [OLED_DIM_TIME]    = {"Dim after", "s", {0,15,30,60,120}, 5},
    [OLED_DIM_LEVEL]   = {"Dim level", "%", {5,10,20,30,40}, 5},
    [OLED_PIXEL_TIME]  = {"Pixel after", "s", {0,60,120,300,600,1800}, 6},
    [OLED_PIXEL_LEVEL] = {"Pixel level", "%", {1,2,3,5,10}, 5},
    [OLED_SPEED]       = {"Pixel step", "ms", {125,250,500,1000}, 4},
    [OLED_SHIFT]       = {"Home shift", "", {0,1}, 2}
};

bool oled_settings_valid(const oled_settings_t *s) {
    for (unsigned i = 0; i < OLED_OPTIONS; ++i)
        if (s->choice[i] >= options[i].count) return false;
    return true;
}

static unsigned value(const oled_settings_t *s, unsigned i) {
    return options[i].values[s->choice[i]];
}

void oled_cycle(oled_settings_t *s, unsigned i) {
    if (i < OLED_OPTIONS)
        s->choice[i] = (s->choice[i] + 1u) % options[i].count;
}

void oled_label(const oled_settings_t *s, unsigned i, char *buf, unsigned len) {
    if (i >= OLED_OPTIONS) return;
    unsigned v = value(s, i);
    if (!v || i == OLED_SHIFT)
        snprintf(buf, len, " %s: %s", options[i].name, v ? "On" : "Off");
    else
        snprintf(buf, len, " %s: %u%s", options[i].name, v, options[i].unit);
}

oled_frame_t oled_frame(const oled_settings_t *s, uint64_t idle_ms, bool home) {
    const unsigned dim = value(s, OLED_DIM_TIME) * 1000u;
    const unsigned pixel = value(s, OLED_PIXEL_TIME) * 1000u;
    unsigned pct = value(s, OLED_BRIGHT);
    oled_frame_t f = { .mode = OLED_ACTIVE };
    if (dim && idle_ms >= dim) {
        f.mode = OLED_DIM;
        if (value(s, OLED_DIM_LEVEL) < pct) pct = value(s, OLED_DIM_LEVEL);
    }
    if (pixel && idle_ms >= pixel) {
        f.mode = OLED_PIXEL;
        if (value(s, OLED_PIXEL_LEVEL) < pct) pct = value(s, OLED_PIXEL_LEVEL);
        /* Diagonal passes, each offset by a row. Visit every pixel once
         * per 8192 steps, starting near the middle of the panel. */
        unsigned step = ((idle_ms - pixel) / value(s, OLED_SPEED)) % 8192u;
        unsigned x = (step + 64u) % 128u;
        unsigned y = (step + step / 128u + 32u) % 64u;
        f.pixel = y * 128u + x;
    } else if (home && value(s, OLED_SHIFT)) {
        /* Only the home pages have spare scan lines at both edges. */
        static const uint8_t lines[] = {0,1,0,63};
        f.start_line = lines[(idle_ms / 60000u) % 4u];
    }
    f.contrast = (pct * 255u + 50u) / 100u;
    return f;
}
