/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#ifndef DFMAX_OLED_SAVER_H
#define DFMAX_OLED_SAVER_H

#include <stdint.h>
#include <stdbool.h>

enum { OLED_BRIGHT, OLED_DIM_TIME, OLED_DIM_LEVEL, OLED_PIXEL_TIME,
       OLED_PIXEL_LEVEL, OLED_SPEED, OLED_SHIFT, OLED_OPTIONS };

typedef struct { uint8_t choice[OLED_OPTIONS]; } oled_settings_t;
#define OLED_DEFAULTS { .choice = { 4, 2, 2, 2, 1, 1, 1 } }

typedef enum { OLED_ACTIVE, OLED_DIM, OLED_PIXEL } oled_mode_t;

typedef struct {
    oled_mode_t mode;
    uint8_t contrast;
    uint8_t start_line;
    uint16_t pixel;
} oled_frame_t;

bool oled_settings_valid(const oled_settings_t *s);
void oled_cycle(oled_settings_t *s, unsigned option);
void oled_label(const oled_settings_t *s, unsigned option, char *buf, unsigned len);
oled_frame_t oled_frame(const oled_settings_t *s, uint64_t idle_ms, bool home);

#endif
