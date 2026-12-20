/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#ifndef DFMAX_OLED_SAVER_H
#define DFMAX_OLED_SAVER_H

#include <stdint.h>
#include <stdbool.h>

enum { OLED_BRIGHT, OLED_DIM_TIME, OLED_DIM_LEVEL, OLED_WAVE_TIME,
       OLED_WAVE_LEVEL, OLED_SPEED, OLED_SHIFT, OLED_VISUALIZER, OLED_OPTIONS };

typedef struct { uint8_t choice[OLED_OPTIONS]; } oled_settings_t;
#define OLED_DEFAULTS { .choice = { 4, 2, 2, 2, 1, 1, 1, 0 } }

typedef enum { OLED_ACTIVE, OLED_DIM, OLED_WAVE } oled_mode_t;

typedef struct {
    oled_mode_t mode;
    uint8_t contrast;
    uint8_t start_line;
    uint8_t head, phase, offset;
} oled_frame_t;

#define OLED_WAVE_LENGTH 80u
void oled_draw_wave(const oled_frame_t *frame, uint8_t fb[1024]);

bool oled_settings_valid(const oled_settings_t *s);
void oled_step(oled_settings_t *s, unsigned option, int direction);
void oled_cycle(oled_settings_t *s, unsigned option);
void oled_label(const oled_settings_t *s, unsigned option, char *buf, unsigned len);
oled_frame_t oled_frame(const oled_settings_t *s, uint64_t idle_ms, bool home);

#endif
