/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#ifndef DFMAX_SPECTRUM_H
#define DFMAX_SPECTRUM_H

#include <stdbool.h>
#include <stdint.h>

#define SPECTRUM_N 2048u
#define SPECTRUM_BANDS 32u
#define SPECTRUM_FLOOR_DB (-80.0f)

typedef struct {
    float db[SPECTRUM_BANDS];
    float peak[SPECTRUM_BANDS];
    float rms[2];
} spectrum_levels_t;

/* Configure while TX is stopped. Enable and process only from Core 0 foreground. */
void spectrum_configure(uint32_t output_hz);
void spectrum_enable(bool enabled);
bool spectrum_poll(uint64_t now_us);
const spectrum_levels_t *spectrum_levels(void);

/* Core 0 audio producer. NULL channels mean the DAC silence path. */
void spectrum_capture(const int32_t *left, const int32_t *right, uint32_t count);

#endif
