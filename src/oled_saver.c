/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#include "oled_saver.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *name, *unit;
    uint16_t values[10];
    uint8_t count;
} option_t;

static const option_t options[OLED_OPTIONS] = {
    [OLED_BRIGHT]      = {"Brightness", "%", {10,20,30,40,50,60,70,80,90,100}, 10},
    [OLED_DIM_TIME]    = {"Dim after", "s", {0,15,30,60,120}, 5},
    [OLED_DIM_LEVEL]   = {"Dim level", "%", {5,10,20,30,40}, 5},
    [OLED_WAVE_TIME]  = {"Wave after", "s", {0,60,120,300,600,1800}, 6},
    [OLED_WAVE_LEVEL] = {"Wave level", "%", {1,2,3,5,10}, 5},
    [OLED_SPEED]       = {"Sweep", "s", {3,5,8,10}, 4},
    [OLED_SHIFT]       = {"Home shift", "", {0,1}, 2},
    [OLED_VISUALIZER]  = {"Visualizer", "", {0,1}, 2}
};

bool oled_settings_valid(const oled_settings_t *s) {
    for (unsigned i = 0; i < OLED_OPTIONS; ++i)
        if (s->choice[i] >= options[i].count) return false;
    return true;
}

static unsigned value(const oled_settings_t *s, unsigned i) {
    return options[i].values[s->choice[i]];
}

void oled_step(oled_settings_t *s, unsigned i, int direction) {
    if (i >= OLED_OPTIONS) return;
    unsigned n = options[i].count;
    s->choice[i] = (s->choice[i] + (direction < 0 ? n-1u : 1u)) % n;
}

void oled_cycle(oled_settings_t *s, unsigned i) {
    oled_step(s, i, 1);
}

void oled_label(const oled_settings_t *s, unsigned i, char *buf, unsigned len) {
    if (i >= OLED_OPTIONS) return;
    unsigned v = value(s, i);
    if (i == OLED_VISUALIZER)
        snprintf(buf, len, " Visualizer: %s", v ? "FFT" : "Off");
    else if (!v || i == OLED_SHIFT)
        snprintf(buf, len, " %s: %s", options[i].name, v ? "On" : "Off");
    else
        snprintf(buf, len, " %s: %u%s", options[i].name, v, options[i].unit);
}

oled_frame_t oled_frame(const oled_settings_t *s, uint64_t idle_ms, bool home) {
    const unsigned dim = value(s, OLED_DIM_TIME) * 1000u;
    const unsigned wave = value(s, OLED_WAVE_TIME) * 1000u;
    unsigned pct = value(s, OLED_BRIGHT);
    oled_frame_t f = { .mode = OLED_ACTIVE };
    if (dim && idle_ms >= dim) {
        f.mode = OLED_DIM;
        if (value(s, OLED_DIM_LEVEL) < pct) pct = value(s, OLED_DIM_LEVEL);
    }
    if (wave && idle_ms >= wave) {
        f.mode = OLED_WAVE;
        if (value(s, OLED_WAVE_LEVEL) < pct) pct = value(s, OLED_WAVE_LEVEL);
        /* Derive position from elapsed time so a delayed poll never slows
         * the sweep. The baseline moves one row per pass, then reverses. */
        const unsigned period = value(s, OLED_SPEED) * 1000u;
        const uint64_t elapsed = idle_ms - wave;
        const uint64_t pass = elapsed / period;
        const unsigned shift = pass % 12u;
        f.offset = shift <= 6u ? shift : 12u - shift;
        f.head = ((elapsed % period) * 128u) / period;
        f.phase = (pass * 128u + f.head) % OLED_WAVE_LENGTH;
    } else if (home && value(s, OLED_SHIFT)) {
        /* Only the home pages have spare scan lines at both edges. */
        static const uint8_t lines[] = {0,1,0,63};
        f.start_line = lines[(idle_ms / 60000u) % 4u];
    }
    f.contrast = (pct * 255u + 50u) / 100u;
    return f;
}

/* One full sine period in 58 rows. The leading column advances right,
 * with the previous 79 columns wrapping around the opposite edge. */
void oled_draw_wave(const oled_frame_t *f, uint8_t fb[1024]) {
    static const uint8_t sine[OLED_WAVE_LENGTH] = {
        28, 31, 33, 35, 37, 39, 41, 43, 45, 47, 49, 50, 52, 53, 54, 55,
        56, 56, 57, 57, 57, 57, 57, 56, 56, 55, 54, 53, 52, 50, 49, 47,
        45, 43, 41, 39, 37, 35, 33, 31, 29, 26, 24, 22, 20, 18, 16, 14,
        12, 10, 8, 7, 5, 4, 3, 2, 1, 1, 0, 0, 0, 0, 0, 1,
        1, 2, 3, 4, 5, 7, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26,
    };
    memset(fb, 0, 1024);
    unsigned prev = sine[f->phase] + f->offset;
    for (unsigned i = 0; i < OLED_WAVE_LENGTH; ++i) {
        const unsigned x = (f->head + 128u - i) % 128u;
        const unsigned phase = (f->phase + OLED_WAVE_LENGTH - i) % OLED_WAVE_LENGTH;
        const unsigned y = sine[phase] + f->offset;
        /* Fill steep slopes so the trace stays connected. */
        unsigned top = y < prev ? y : prev;
        unsigned bottom = y > prev ? y : prev;
        for (unsigned row = top; row <= bottom; ++row)
            fb[(row / 8u) * 128u + x] |= 1u << (row % 8u);
        prev = y;
    }
}
