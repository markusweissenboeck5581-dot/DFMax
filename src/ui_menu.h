/* SPDX-FileCopyrightText: 2026 Markus Weissenböck */
/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */

#ifndef DFMAX_UI_MENU_H
#define DFMAX_UI_MENU_H

#include <stdbool.h>
#include "ssd1309.h"
#include "rotary_encoder.h"
#include "volume_pot.h"
#include "uart_parser.h"

/* ============================================================================
 * DFMax - Source -> Target (DAC) -> DSP & Audio -> System UI State Machine
 * ============================================================================ */

typedef enum {
    MENU_STATE_IDLE = 0,        /* Audio summary or spectrum */
    MENU_STATE_MAIN,            /* Source, Target (DAC), DSP & Audio, System, Visualizer, Signal Generator */
    MENU_STATE_SOURCE,          /* I2S Slave / S/PDIF / Signal Generator */
    MENU_STATE_SRC_I2S,         /* I2S settings: Activate, Auto-Fs, Fs, FIFO */
    MENU_STATE_SAMPLERATE,      /* 44.1 .. 192 kHz, manual selection */
    MENU_STATE_SIGGEN,          /* Signal Generator main */
    MENU_STATE_SIGGEN_WAVE,     /* Signal Generator waveform selector */
    MENU_STATE_SIGGEN_PARAMS,   /* Signal Generator presets */
    MENU_STATE_TARGET,          /* Select DAC / Target Options / Target Pinout */
    MENU_STATE_TARGET_VENDOR,   /* 5 Multibit vendors */
    MENU_STATE_TARGET_CHIP,     /* Chips for selected vendor */
    MENU_STATE_TARGET_OPTS,     /* Context-sensitive legal options for active DAC */
    MENU_STATE_TARGET_PINOUT,   /* Live Pico 2 wiring for active DAC + options */
    MENU_STATE_DSP,             /* Volume / Digital Filter / Oversampling / Quantizer */
    MENU_STATE_VOLUME,          /* Level, Mute, Dim, Src, Curve, Pot Flt, Ramp */
    MENU_STATE_FILTER,          /* All 7 audiophile FIR profiles */
    MENU_STATE_OSR,             /* Strictly filtered legal OSRs for active DAC + Fs */
    MENU_STATE_QUANT,           /* Word Width (legal only), Dither, Shaper, Mute */
    MENU_STATE_SYSTEM,          /* Clocking, Full Pinout, Events, Save, Factory, Perf */
    MENU_STATE_DISPLAY,
    MENU_STATE_STATUS,          /* Performance and clock diagnostics */
    MENU_STATE_CLOCKING,        /* Clock source, mode, VCXO BW, FIFO, MCLK, Rescan */
    MENU_STATE_DEM,             /* Dual DEM clock (TDA1540 / TDA1541 / TDA1541A only) */
    MENU_STATE_PINOUT,          /* Full 5-page Pico 2 header reference */
    MENU_STATE_EVENTS           /* 32-entry SRAM Event / Error Log viewer */
} menu_state_t;

void ui_menu_init(ssd1309_t *oled, rotary_encoder_t *enc,
                  volume_pot_t *vol_pot, uart_parser_t *uart);

void ui_menu_poll(void);

#endif /* DFMAX_UI_MENU_H */
