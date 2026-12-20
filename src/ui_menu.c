/* SPDX-FileCopyrightText: 2026 Markus Weissenböck */
/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */

/* ============================================================================
 * DFMax - Source -> Target (Multibit DAC) -> DSP & Audio -> System UI
 *
 * Driven synchronously by SSD1309 128x64 OLED + Rotary Encoder + USART CLI.
 * Every Target Options, Oversampling and Quantizer entry is dynamically
 * filtered against the active DAC's datasheet specification (dac_targets.h).
 * ============================================================================ */

#include "ui_menu.h"
#include "spectrum_view.h"
#include "filter_profiles.h"
#include "dac_targets.h"
#include <stdio.h>
#include <string.h>
#include "pico/time.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/regs/addressmap.h"
#include "dspmax_config.h"
#include "audio_engine.h"
#include "event_log.h"
#include "config_store.h"
#include "perf_diag.h"

extern char __bss_end__[];

#define OLED_VISIBLE_ROWS   5u
#define OLED_ROW_START_Y    13u
#define OLED_ROW_PITCH_Y    10u

static ssd1309_t        *g_oled           = NULL;
static rotary_encoder_t *g_enc            = NULL;
static volume_pot_t     *g_vol_pot        = NULL;
static uart_parser_t    *g_uart           = NULL;
static bool              g_ui_initialized = false;

static menu_state_t      g_state             = MENU_STATE_IDLE;
/* The same submenu can have multiple callers. Store the actual path. */
typedef struct {
    menu_state_t state;
    uint8_t cursor, scroll;
} menu_location_t;
static menu_location_t g_parents[8];
static unsigned g_depth;
static bool g_editing;
static uint8_t           g_cursor            = 0u;
static uint8_t           g_scroll            = 0u;
static uint8_t           g_pinout_page       = 0u;
static uint8_t           g_selected_vendor   = 0u;
static bool              g_vol_dim_active    = false;
static uint8_t           g_vol_dim_prev_step = DSPMAX_VOL_DEFAULT_STEP;
static siggen_wave_t     g_siggen_last_wave  = SIGGEN_WAVE_SINE;
static bool              g_oled_dirty        = true;
static bool              g_diag_enabled      = false;
static absolute_time_t   g_next_oled_refresh;
static absolute_time_t   g_next_saver_poll;
static oled_settings_t   g_display;
static oled_frame_t      g_shown;
static bool              g_frame_valid;
static uint64_t          g_activity_us;

static void display_activity(void) {
    g_activity_us = time_us_64();
    g_next_saver_poll = get_absolute_time();
    g_oled_dirty = true;
}
static absolute_time_t   g_next_uart_diag;

static const uint32_t k_sample_rates[6] = {
    44100u, 48000u, 88200u, 96000u, 176400u, 192000u
};
static const uint8_t k_osr_factors[4] = { 8u, 4u, 2u, 1u };
static const uint8_t k_word_bits[5]   = { 24u, 20u, 18u, 16u, 14u };

typedef struct {
    const char *label;
    uint8_t     kind; /* 0 = Freq, 1 = Level */
    float       fval;
} siggen_preset_t;

static const siggen_preset_t k_siggen_presets[13] = {
    { " Freq 20 Hz",      0u,    20.0f },
    { " Freq 100 Hz",     0u,   100.0f },
    { " Freq 440 Hz",     0u,   440.0f },
    { " Freq 997 Hz",     0u,   997.0f },
    { " Freq 1000 Hz",    0u,  1000.0f },
    { " Freq 10000 Hz",   0u, 10000.0f },
    { " Freq 19000 Hz",   0u, 19000.0f },
    { " Freq 20000 Hz",   0u, 20000.0f },
    { " Level 0 dBFS",    1u,     0.0f },
    { " Level -3 dBFS",   1u,    -3.0f },
    { " Level -20 dBFS",  1u,   -20.0f },
    { " Level -60 dBFS",  1u,   -60.0f },
    { " Level -90 dBFS",  1u,   -90.0f }
};

/* Dynamic Target Options item IDs (only legal rows are populated) */
typedef enum {
    TOPT_IF = 0,
    TOPT_TOP,
    TOPT_BCK,
    TOPT_OC8X,
    TOPT_DEM,
    TOPT_PHASE,
    TOPT_MCLK,
    TOPT_SLEW
} target_opt_id_t;

static uint8_t build_target_opts(const dspmax_runtime_config_t *cfg, uint8_t *out, uint8_t max_n) {
    const dac_target_desc_t *d = dac_target_find(cfg->target_dac_id);
    uint8_t n = 0u;
    if (n < max_n && dac_count_interfaces(d) > 1u) out[n++] = TOPT_IF;
    if (n < max_n && dac_count_topologies(d, cfg->target_bus_fmt) > 1u) out[n++] = TOPT_TOP;
    if (n < max_n && (d->cap_flags & DAC_CAP_B32_OPT) != 0u &&
        (cfg->target_bus_fmt == DAC_BUS_I2S || cfg->target_bus_fmt == DAC_BUS_RJ) &&
        cfg->target_topology == DAC_TOP_SE) {
        out[n++] = TOPT_BCK;
    }
    if (n < max_n && (d->cap_flags & DAC_CAP_OC_8X) != 0u) out[n++] = TOPT_OC8X;
    if (n < max_n && (d->cap_flags & DAC_CAP_DEM) != 0u)   out[n++] = TOPT_DEM;
    if (n < max_n) out[n++] = TOPT_PHASE;
    if (n < max_n) out[n++] = TOPT_MCLK;
    if (n < max_n) out[n++] = TOPT_SLEW;
    return n;
}

static uint8_t build_valid_osrs(const dspmax_runtime_config_t *cfg, uint8_t *out) {
    const dac_target_desc_t *d = dac_target_find(cfg->target_dac_id);
    uint8_t n = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        if (dac_is_osr_allowed(d, cfg->target_bus_fmt, cfg->target_topology,
                               cfg->target_flags, cfg->output_bits,
                               cfg->sample_rate_hz, k_osr_factors[i])) {
            out[n++] = k_osr_factors[i];
        }
    }
    if (n == 0u) out[n++] = 1u;
    return n;
}

static uint8_t build_valid_bits(const dspmax_runtime_config_t *cfg, uint8_t *out) {
    const dac_target_desc_t *d = dac_target_find(cfg->target_dac_id);
    uint8_t n = 0u;
    for (uint32_t i = 0u; i < 5u; ++i) {
        if (dac_is_bits_allowed(d, k_word_bits[i]) &&
            ((cfg->target_flags & TARGET_FLAG_B32) == 0u || k_word_bits[i] <= 16u)) {
            out[n++] = k_word_bits[i];
        }
    }
    if (n == 0u) out[n++] = d->native_bits;
    return n;
}

/* ============================================================================
 * Human-readable labels
 * ============================================================================ */
static const char *source_name(dspmax_input_source_t s) {
    if (s == DSPMAX_INPUT_SPDIF)  return "S/PDIF";
    if (s == DSPMAX_INPUT_SIGGEN) return "SigGen";
    return "I2S-Slave";
}

static const char *filter_short(dspmax_filter_mode_t f) {
    const filter_profile_t *p = filter_profile(f);
    return p ? p->label : "Unknown";
}

static const char *shaper_short(uint8_t order) {
    if (order == DSPMAX_SHAPER_AUTO) return "Auto";
    if (order == DSPMAX_SHAPER_2ND) return "2nd";
    if (order == DSPMAX_SHAPER_1ST) return "1st";
    return "OFF";
}

static const char *siggen_wave_short(siggen_wave_t w) {
    switch (w) {
        case SIGGEN_WAVE_SINE:    return "Sine";
        case SIGGEN_WAVE_SWEEP:   return "Log-Sweep";
        case SIGGEN_WAVE_WHITE:   return "White Noise";
        case SIGGEN_WAVE_IMPULSE: return "Dirac 50ms";
        case SIGGEN_WAVE_SQUARE:  return "Square";
        case SIGGEN_WAVE_IMD:     return "CCIF 19+20k";
        case SIGGEN_WAVE_JTEST:   return "J-Test";
        default:                  return "OFF";
    }
}

static const char *siggen_ch_short(siggen_channel_t ch) {
    switch (ch) {
        case SIGGEN_CH_LEFT:   return "L";
        case SIGGEN_CH_RIGHT:  return "R";
        case SIGGEN_CH_INVERT: return "L/-R";
        default:               return "L+R";
    }
}

static const char *dem_short(dspmax_dem_mode_t m) {
    switch (m) {
        case DSPMAX_DEM_DIV8: return "1/8 Fs";
        case DSPMAX_DEM_DIV4: return "1/4 Fs";
        case DSPMAX_DEM_DIV2: return "1/2 Fs";
        case DSPMAX_DEM_1X:   return "1x Fs";
        case DSPMAX_DEM_2X:   return "2x Fs";
        case DSPMAX_DEM_3X:   return "3x Fs";
        default:              return "OFF";
    }
}

static const char *dem_spread_short(dspmax_dem_spread_t s) {
    if (s == DSPMAX_DEM_SPREAD_SIN) return "SIN";
    if (s == DSPMAX_DEM_SPREAD_COS) return "COS";
    return "OFF";
}

static const char *clk_src_short(dspmax_clk_source_t s) {
    if (s == DSPMAX_CLK_SRC_INTERNAL) return "INT PLL";
    if (s == DSPMAX_CLK_SRC_EXT_TCXO) return "EXT TCXO";
    return "AUTO";
}

static const char *vcxo_bw_short(dspmax_vcxo_bw_t b) {
    if (b == DSPMAX_VCXO_BW_SLOW) return "Slow";
    if (b == DSPMAX_VCXO_BW_FAST) return "Fast";
    return "Normal";
}

static const char *vol_curve_short(dspmax_vol_curve_t c) {
    if (c == DSPMAX_VOL_CURVE_LOG) return "Log";
    if (c == DSPMAX_VOL_CURVE_LIN) return "Lin";
    return "Perc";
}

static const char *pot_flt_short(dspmax_pot_flt_t f) {
    if (f == DSPMAX_POT_FLT_OFF) return "Off";
    if (f == DSPMAX_POT_FLT_MED) return "Med";
    return "Steep";
}

static void format_vol_short(char *buf, size_t len) {
    audio_engine_status_t st;
    audio_engine_get_status(&st);
    const uint8_t step = audio_engine_get_volume_step();
    if (st.muted || step == 0u) {
        snprintf(buf, len, "MUTE");
    } else {
        snprintf(buf, len, "%.0fdB", (double)audio_engine_get_volume_db());
    }
}

static const char *menu_title(menu_state_t s) {
    switch (s) {
        case MENU_STATE_MAIN:          return "DFMax";
        case MENU_STATE_SOURCE:        return "Source";
        case MENU_STATE_SRC_I2S:       return "I2S Slave";
        case MENU_STATE_SAMPLERATE:    return "Sample Rate";
        case MENU_STATE_SIGGEN:        return "Signal Gen";
        case MENU_STATE_SIGGEN_WAVE:   return "Waveform";
        case MENU_STATE_SIGGEN_PARAMS: return "SG Presets";
        case MENU_STATE_TARGET:        return "Target DAC";
        case MENU_STATE_TARGET_VENDOR: return "Select Vendor";
        case MENU_STATE_TARGET_CHIP:   return dac_vendor_name(g_selected_vendor);
        case MENU_STATE_TARGET_OPTS: {
            dspmax_runtime_config_t cfg;
            audio_engine_get_config(&cfg);
            return dac_target_find(cfg.target_dac_id)->oled_name;
        }
        case MENU_STATE_TARGET_PINOUT: return "Target Pins";
        case MENU_STATE_DSP:           return "DSP & Audio";
        case MENU_STATE_VOLUME:        return "Volume";
        case MENU_STATE_FILTER:        return "FIR Filter";
        case MENU_STATE_OSR:           return "Oversampling";
        case MENU_STATE_QUANT:         return "Quantizer";
        case MENU_STATE_DISPLAY:       return "Display";
        case MENU_STATE_STATUS:        return "Status / Perf";
        case MENU_STATE_SYSTEM:        return "System";
        case MENU_STATE_CLOCKING:      return "Clocking";
        case MENU_STATE_DEM:           return "DEM Clock";
        case MENU_STATE_PINOUT:        return "Full Pinout";
        case MENU_STATE_EVENTS:        return "Event Log";
        default:                       return "DFMax";
    }
}

static uint8_t menu_item_count(menu_state_t s) {
    dspmax_runtime_config_t cfg;
    switch (s) {
        case MENU_STATE_MAIN:          return 7u;  /* Source, Target, DSP, System, FFT, Generator, Close */
        case MENU_STATE_SOURCE:        return 4u;  /* I2S, S/PDIF, SigGen, Back */
        case MENU_STATE_SRC_I2S:       return 5u;  /* Activate, Auto-Fs, rate, FIFO, Back */
        case MENU_STATE_SAMPLERATE:    return 7u;  /* Six manual rates + Back */
        case MENU_STATE_SIGGEN:        return 8u;  /* State, Wave, Freq, Level, Ch, Fs, Presets, Back */
        case MENU_STATE_SIGGEN_WAVE:   return 8u;  /* 7 waves + Back. State controls output. */
        case MENU_STATE_SIGGEN_PARAMS: return 14u; /* 13 presets + Back */
        case MENU_STATE_TARGET:        return 4u;  /* Select DAC, Options, Pinout, Back */
        case MENU_STATE_TARGET_VENDOR: return (uint8_t)(DAC_VENDOR_COUNT + 1u);
        case MENU_STATE_TARGET_CHIP:   return (uint8_t)(dac_vendor_count_targets(g_selected_vendor) + 1u);
        case MENU_STATE_TARGET_OPTS: {
            audio_engine_get_config(&cfg);
            uint8_t opts[8];
            return (uint8_t)(build_target_opts(&cfg, opts, 8u) + 1u);
        }
        case MENU_STATE_DSP:           return 5u;  /* Volume, Filter, OSR, Quantizer, Back */
        case MENU_STATE_VOLUME:        return 8u;  /* 7 options + Back */
        case MENU_STATE_FILTER:        return (uint8_t)(FILTER_PROFILE_COUNT + 1u);
        case MENU_STATE_OSR: {
            audio_engine_get_config(&cfg);
            uint8_t osrs[4];
            return (uint8_t)(build_valid_osrs(&cfg, osrs) + 1u);
        }
        case MENU_STATE_QUANT:         return 5u;  /* Bits, Dither, Shaper, Mute, Back */
        case MENU_STATE_DISPLAY:       return OLED_VISUALIZER + 1u; /* Saver settings and Back */
        case MENU_STATE_SYSTEM:        return 8u;
        case MENU_STATE_CLOCKING:      return 8u;  /* Src, Mode, BW, FIFO, MCLK, Auto-Fs, Rescan, Back */
        case MENU_STATE_DEM:           return 3u;  /* Mode, Spread, Back */
        default:                       return 0u;
    }
}

static void format_item_label(menu_state_t s, uint8_t idx, char *buf, size_t len) {
    dspmax_runtime_config_t cfg;
    audio_engine_status_t   st;
    siggen_config_t         sg;
    audio_engine_get_config(&cfg);
    audio_engine_get_status(&st);
    audio_engine_get_siggen_config(&sg);
    const dac_target_desc_t *td = dac_target_find(cfg.target_dac_id);

    const uint8_t last = (uint8_t)(menu_item_count(s) - 1u);
    if (idx == last) {
        snprintf(buf, len, (s == MENU_STATE_MAIN) ? "< Close" : "< Back");
        return;
    }

    switch (s) {
        case MENU_STATE_MAIN: {
            static const char *const k_main[] = {
                " Source", " Target (DAC)", " DSP & Audio", " System"
            };
            if (idx == 4u) oled_label(&g_display, OLED_VISUALIZER, buf, len);
            else if (idx == 5u) snprintf(buf, len, " Signal Generator");
            else snprintf(buf, len, "%s", k_main[idx]);
            break;
        }
        case MENU_STATE_SOURCE: {
            if (idx == 0u) snprintf(buf, len, "%cI2S Slave", cfg.input_source == DSPMAX_INPUT_I2S_SLAVE ? '*' : ' ');
            else if (idx == 1u) snprintf(buf, len, "%cS/PDIF (rsv)", cfg.input_source == DSPMAX_INPUT_SPDIF ? '*' : ' ');
            else snprintf(buf, len, "%cSignal Gen", cfg.input_source == DSPMAX_INPUT_SIGGEN ? '*' : ' ');
            break;
        }
        case MENU_STATE_SRC_I2S: {
            if (idx == 0u) snprintf(buf, len, "%cUse I2S (%s)", cfg.input_source == DSPMAX_INPUT_I2S_SLAVE ? '*' : ' ', st.rx_locked ? "Lock" : "Wait");
            else if (idx == 1u) snprintf(buf, len, " Auto-Fs: %s", cfg.auto_fs ? "ON" : "OFF");
            else if (idx == 2u) snprintf(buf, len, " Rate: %.1fk", (double)cfg.sample_rate_hz / 1000.0);
            else snprintf(buf, len, " FIFO: %u fr", (unsigned)cfg.fifo_target_frames);
            break;
        }
        case MENU_STATE_SAMPLERATE: {
            const uint32_t fs = k_sample_rates[idx];
            snprintf(buf, len, "%c%.1f kHz", (cfg.sample_rate_hz == fs) ? '*' : ' ', (double)fs / 1000.0);
            break;
        }
        case MENU_STATE_SIGGEN: {
            const bool on = (cfg.input_source == DSPMAX_INPUT_SIGGEN && sg.wave != SIGGEN_WAVE_OFF);
            if (idx == 0u)      snprintf(buf, len, " State: %s", on ? "ON" : "OFF");
            else if (idx == 1u) snprintf(buf, len, " Wave: %s", siggen_wave_short(on ? sg.wave : g_siggen_last_wave));
            else if (idx == 2u) snprintf(buf, len, " Freq: %.0fHz", (double)sg.freq_hz);
            else if (idx == 3u) snprintf(buf, len, " Lvl: %.0fdB", (double)sg.level_dbfs);
            else if (idx == 4u) snprintf(buf, len, " Ch: %s", siggen_ch_short(sg.channel));
            else if (idx == 5u) snprintf(buf, len, " Rate: %.1fk", (double)cfg.sample_rate_hz / 1000.0);
            else                snprintf(buf, len, " Presets >");
            break;
        }
        case MENU_STATE_SIGGEN_WAVE: {
            const siggen_wave_t w = (siggen_wave_t)(idx+1u);
            const bool on = cfg.input_source == DSPMAX_INPUT_SIGGEN && sg.wave != SIGGEN_WAVE_OFF;
            snprintf(buf, len, "%c%s", ((on ? sg.wave : g_siggen_last_wave) == w) ? '*' : ' ', siggen_wave_short(w));
            break;
        }
        case MENU_STATE_SIGGEN_PARAMS:
            snprintf(buf, len, "%s", k_siggen_presets[idx].label);
            break;
        case MENU_STATE_TARGET: {
            if (idx == 0u)      snprintf(buf, len, " Select: %s", td->oled_name);
            else if (idx == 1u) snprintf(buf, len, " Options (%s)", dac_top_short(cfg.target_topology));
            else                snprintf(buf, len, " Target Pinout");
            break;
        }
        case MENU_STATE_TARGET_VENDOR: {
            snprintf(buf, len, "%c%s", (td->vendor == idx) ? '*' : ' ', dac_vendor_name(idx));
            break;
        }
        case MENU_STATE_TARGET_CHIP: {
            const dac_target_desc_t *c = dac_vendor_target_at(g_selected_vendor, idx);
            if (c) {
                snprintf(buf, len, "%c%-11s %2ub", (cfg.target_dac_id == c->id) ? '*' : ' ',
                         c->oled_name, (unsigned)c->native_bits);
            } else {
                snprintf(buf, len, " -");
            }
            break;
        }
        case MENU_STATE_TARGET_OPTS: {
            uint8_t opts[8];
            const uint8_t n = build_target_opts(&cfg, opts, 8u);
            if (idx >= n) { snprintf(buf, len, " -"); break; }
            switch ((target_opt_id_t)opts[idx]) {
                case TOPT_IF:    snprintf(buf, len, " IF: %s", dac_bus_short(cfg.target_bus_fmt)); break;
                case TOPT_TOP:   snprintf(buf, len, " Mode: %s", dac_top_short(cfg.target_topology)); break;
                case TOPT_BCK:   snprintf(buf, len, " BCK: %s", (cfg.target_flags & TARGET_FLAG_B32) ? "32-BCK" : "64-BCK"); break;
                case TOPT_OC8X:  snprintf(buf, len, " 8x OC: %s", (cfg.target_flags & TARGET_FLAG_OC8X) ? "ON !OC" : "OFF"); break;
                case TOPT_DEM:   snprintf(buf, len, " DEM: %s", dem_short(cfg.dem_mode)); break;
                case TOPT_PHASE: snprintf(buf, len, " Phase: %s", (cfg.target_flags & TARGET_FLAG_PHASE_INV) ? "180 deg" : "0 deg"); break;
                case TOPT_MCLK:
                    snprintf(buf, len, " MCLK: %s",
                             ((td->cap_flags & DAC_CAP_MCLK_REQ) != 0u) ? "ON (req)" :
                             (cfg.mclk_out_enabled ? "ON" : "OFF"));
                    break;
                case TOPT_SLEW:  snprintf(buf, len, " Slew: %s", cfg.slew_limit ? "LIM" : "FAST"); break;
            }
            break;
        }
        case MENU_STATE_DSP: {
            if (idx == 0u)      snprintf(buf, len, " Volume");
            else if (idx == 1u) snprintf(buf, len, " Filter: %s", filter_short(cfg.filter_mode));
            else if (idx == 2u) snprintf(buf, len, " OSR: %ux", (unsigned)cfg.osr_factor);
            else                snprintf(buf, len, " Quant: %ub/%s", (unsigned)cfg.output_bits, shaper_short(cfg.shaper_order));
            break;
        }
        case MENU_STATE_VOLUME: {
            const uint8_t step = audio_engine_get_volume_step();
            if (idx == 0u)      snprintf(buf, len, " Level: %3u%%", (unsigned)step);
            else if (idx == 1u) snprintf(buf, len, " Mute: %s", st.muted ? "ON" : "OFF");
            else if (idx == 2u) snprintf(buf, len, " Dim -20dB: %s", g_vol_dim_active ? "ON" : "OFF");
            else if (idx == 3u) snprintf(buf, len, " Src: %s", cfg.vol_pot_enabled ? "Pot+Enc" : "Enc");
            else if (idx == 4u) snprintf(buf, len, " Curve: %s", vol_curve_short(cfg.vol_curve));
            else if (idx == 5u) snprintf(buf, len, " PotFlt: %s", pot_flt_short(cfg.vol_pot_filter));
            else                snprintf(buf, len, " Ramp: %ums", (unsigned)cfg.vol_ramp_ms);
            break;
        }
        case MENU_STATE_FILTER: {
            const filter_profile_t *p = &filter_profiles[idx];
            snprintf(buf, len, "%c%s", (cfg.filter_mode == p->id) ? '*' : ' ', p->label);
            break;
        }
        case MENU_STATE_OSR: {
            uint8_t osrs[4];
            build_valid_osrs(&cfg, osrs);
            const uint8_t o = osrs[idx];
            if (o == 1u) snprintf(buf, len, "%c1x NOS (bypass)", (cfg.osr_factor == 1u) ? '*' : ' ');
            else         snprintf(buf, len, "%c%ux (%.1fk)", (cfg.osr_factor == o) ? '*' : ' ',
                                  (unsigned)o, ((double)cfg.sample_rate_hz * (double)o) / 1000.0);
            break;
        }
        case MENU_STATE_QUANT: {
            if (idx == 0u)      snprintf(buf, len, " Bits: %u (max %u)", (unsigned)cfg.output_bits, (unsigned)td->native_bits);
            else if (idx == 1u) snprintf(buf, len, " Dither: %s", cfg.dither_enabled ? (cfg.shaper_order == 2u ? "ON*" : "ON") : "OFF");
            else if (idx == 2u) snprintf(buf, len, " Shaper: %s", shaper_short(cfg.shaper_order));
            else                snprintf(buf, len, " Soft-Mute: %s", st.muted ? "ON" : "OFF");
            break;
        }
        case MENU_STATE_DISPLAY: oled_label(&g_display, idx, buf, len); break;
        case MENU_STATE_SYSTEM: {
            if (idx == 0u)      snprintf(buf, len, " Clocking");
            else if (idx == 1u) snprintf(buf, len, " Full Pinout");
            else if (idx == 2u) snprintf(buf, len, " Events (%lu%s)", (unsigned long)event_log_count(),
                                         event_log_has_alert() ? "!" : "");
            else if (idx == 3u) snprintf(buf, len, " Save Config");
            else if (idx == 4u) snprintf(buf, len, " Factory Reset");
            else if (idx == 5u) snprintf(buf, len, " Status / Perf");
            else                snprintf(buf, len, " Display");
            break;
        }
        case MENU_STATE_CLOCKING: {
            if (idx == 0u)      snprintf(buf, len, " Src: %s", clk_src_short(cfg.clk_source));
            else if (idx == 1u) snprintf(buf, len, " Mode: %s", (cfg.clk_mode == DSPMAX_CLK_SYNC_SLAVE) ? "SYNC" : "ASYNC");
            else if (idx == 2u) snprintf(buf, len, " VCXO BW: %s", vcxo_bw_short(cfg.vcxo_bw));
            else if (idx == 3u) snprintf(buf, len, " FIFO: %u fr", (unsigned)cfg.fifo_target_frames);
            else if (idx == 4u) snprintf(buf, len, " MCLK: %s", ((td->cap_flags & DAC_CAP_MCLK_REQ) != 0u) ? "ON(r)" : (cfg.mclk_out_enabled ? "ON" : "OFF"));
            else if (idx == 5u) snprintf(buf, len, " Auto-Fs: %s", cfg.auto_fs ? "ON" : "OFF");
            else                snprintf(buf, len, " Rescan TCXO");
            break;
        }
        case MENU_STATE_DEM: {
            if (idx == 0u) {
                snprintf(buf, len, " Mode: %s", dem_short(cfg.dem_mode));
            } else {
                snprintf(buf, len, " Spread: %s", dem_spread_short(cfg.dem_spread));
            }
            break;
        }
        default:
            snprintf(buf, len, " -");
            break;
    }
}

/* ============================================================================
 * Rendering
 * ============================================================================ */
static void draw_header(const char *title) {
    char vol[12];
    format_vol_short(vol, sizeof(vol));
    ssd1309_draw_str(g_oled, 0, 1, title, false);
    const int vx = 128 - (int)strlen(vol) * 6;
    ssd1309_draw_str(g_oled, (vx > 70) ? vx : 70, 1, vol, false);
    ssd1309_draw_hline(g_oled, 0, 10, 128, true);
}

static void render_home(void) {
    dspmax_runtime_config_t cfg;
    audio_engine_status_t   st;
    audio_engine_get_config(&cfg);
    audio_engine_get_status(&st);
    const dac_target_desc_t *td = dac_target_find(cfg.target_dac_id);
    char line[32];

    if (g_state == MENU_STATE_IDLE) {
        draw_header(event_log_has_alert() ? "DFMax !" : "DFMax");
        snprintf(line, sizeof(line), "In: %s %.1fk", source_name(cfg.input_source),
                 (double)cfg.sample_rate_hz / 1000.0);
        ssd1309_draw_str(g_oled, 0, 14, line, false);
        snprintf(line, sizeof(line), "%ux %s", (unsigned)cfg.osr_factor, filter_short(cfg.filter_mode));
        ssd1309_draw_str(g_oled, 0, 26, line, false);
        snprintf(line, sizeof(line), "-> %s", td->oled_name);
        ssd1309_draw_str(g_oled, 0, 38, line, false);
        snprintf(line, sizeof(line), "%s %s %ub",
                 dac_bus_short(cfg.target_bus_fmt),
                 dac_top_short(cfg.target_topology),
                 (unsigned)cfg.output_bits);
        ssd1309_draw_str(g_oled, 0, 50, line, false);
    } else if (g_cursor == 1u) {
        draw_header("Clock 2/2");
        snprintf(line, sizeof(line), "Clk:%s %s", clk_src_short(cfg.clk_source),
                 st.ext_tcxo_detected ? "TCXO" : "PLL");
        ssd1309_draw_str(g_oled, 0, 14, line, false);
        snprintf(line, sizeof(line), "Lock:%s FIFO:%lu/%u",
                 st.rx_locked ? "YES" : "NO",
                 (unsigned long)st.dma_rx_level, (unsigned)cfg.fifo_target_frames);
        ssd1309_draw_str(g_oled, 0, 26, line, false);
        snprintf(line, sizeof(line), "Lat:%.2fms Sh:%s",
                 (double)st.latency_ms, shaper_short(cfg.shaper_order));
        ssd1309_draw_str(g_oled, 0, 38, line, false);
        snprintf(line, sizeof(line), "MCLK:%s DEM:%s R:%s",
                 cfg.mclk_out_enabled ? "ON" : "OF",
                 (cfg.dem_mode != DSPMAX_DEM_OFF) ? "ON" : "OF",
                 st.relay_on ? "ON" : "MU");
        ssd1309_draw_str(g_oled, 0, 50, line, false);
    } else {
        draw_header("Perf 1/2");
        const uint32_t clk_mhz = clock_get_hz(clk_sys) / 1000000u;
        const uint32_t qmi_div = (qmi_hw->m[0].timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
        const uint32_t sram_kb = ((uintptr_t)__bss_end__ - (uintptr_t)SRAM_BASE) / 1024u;
        snprintf(line, sizeof(line), "CPU:%luMHz QMI:/%lu", (unsigned long)clk_mhz, (unsigned long)qmi_div);
        ssd1309_draw_str(g_oled, 0, 14, line, false);
        snprintf(line, sizeof(line), "Load:%u%% SRAM:%luK", (unsigned)st.cpu_load_pct, (unsigned long)sram_kb);
        ssd1309_draw_str(g_oled, 0, 26, line, false);
        snprintf(line, sizeof(line), "C1TO:%lu LR:%lu",
                 (unsigned long)st.core1_timeouts, (unsigned long)st.late_refills);
        ssd1309_draw_str(g_oled, 0, 38, line, false);
        snprintf(line, sizeof(line), "Up:%lus UR:%lu OR:%lu",
                 (unsigned long)(to_ms_since_boot(get_absolute_time()) / 1000u),
                 (unsigned long)st.dma_rx_underruns, (unsigned long)st.dma_rx_overruns);
        ssd1309_draw_str(g_oled, 0, 50, line, false);
    }
}

static void render_target_pinout(void) {
    dspmax_runtime_config_t cfg;
    audio_engine_get_config(&cfg);
    const dac_target_desc_t *td = dac_target_find(cfg.target_dac_id);
    const dac_tx_transport_t tr = dac_resolve_transport(&cfg);
    const bool inv = dac_transport_uses_inv_sm1(tr);
    const bool two_wire = (tr != TX_STD_I2S_32 && tr != TX_STD_I2S_64 &&
                           tr != TX_STD_LJ_64 && tr != TX_STD_RJ_32 && tr != TX_STD_RJ_48 && tr != TX_STD_RJ_64);
    char line[32];
    draw_header(td->oled_name);
    snprintf(line, sizeof(line), "P09/GP6 : %s", two_wire ? "DATA_L+" : "DATA");
    ssd1309_draw_str(g_oled, 0, 13, line, false);
    snprintf(line, sizeof(line), "P10/GP7 : %s", two_wire ? "DATA_R+" : "(LOW)");
    ssd1309_draw_str(g_oled, 0, 23, line, false);
    snprintf(line, sizeof(line), "P19/20  : BCK/WS");
    ssd1309_draw_str(g_oled, 0, 33, line, false);
    snprintf(line, sizeof(line), "P31/32  : %s", inv ? "!DL/!DR" : "(LOW)");
    ssd1309_draw_str(g_oled, 0, 43, line, false);
    snprintf(line, sizeof(line), "GP13:%s GP10/11:%s",
             cfg.mclk_out_enabled ? "MCK" : "off",
             cfg.dem_mode != DSPMAX_DEM_OFF ? "DEM" : "off");
    ssd1309_draw_str(g_oled, 0, 53, line, false);
}

static void render_full_pinout(void) {
    static const char *const k_pages[5][5] = {
        { "P01 GP0 : TCXO44 OE", "P02 GP1 : I2S IN DAT", "P04 GP2 : I2S IN BCK", "P05 GP3 : I2S IN WS",  "P06 GP4 : TCXO48 OE" },
        { "P07 GP5 : SPDIF (rsv)", "P09 GP6 : DAC DL+",   "P10 GP7 : DAC DR+",    "P11 GP8 : OLED SDA",   "P12 GP9 : OLED SCL" },
        { "P14 GP10: DEM1 CLK",    "P15 GP11: DEM2 CLK",   "P16 GP12: MUTE RELAY", "P17 GP13: MCLK OUT",   "P19 GP14: DAC BCK" },
        { "P20 GP15: DAC WS/LE",   "P21 GP16: UART0 TX",   "P22 GP17: UART0 RX",   "P24 GP18: ENC A",      "P25 GP19: ENC B" },
        { "P26 GP20: GPIN0 TCXO",  "P27 GP21: ENC BTN",    "P29 GP22: FREE",       "P31/32  : !DL/!DR",    "P34 GP28: VOL POT" }
    };
    char hdr[20];
    snprintf(hdr, sizeof(hdr), "Pinout %u/5", (unsigned)(g_pinout_page + 1u));
    draw_header(hdr);
    for (uint8_t r = 0u; r < 5u; ++r) {
        ssd1309_draw_str(g_oled, 0, (int)(OLED_ROW_START_Y + r * OLED_ROW_PITCH_Y), k_pages[g_pinout_page][r], false);
    }
}

static void render_events(void) {
    char hdr[20];
    const uint32_t total = event_log_count();
    snprintf(hdr, sizeof(hdr), "Events (%lu)", (unsigned long)total);
    draw_header(hdr);
    if (total == 0u) {
        ssd1309_draw_str(g_oled, 2, 26, "No events logged.", false);
        return;
    }
    for (uint8_t r = 0u; r < OLED_VISIBLE_ROWS; ++r) {
        event_entry_t e;
        if (!event_log_get_recent((uint32_t)(g_scroll + r), &e)) break;
        char line[24];
        event_log_format_short(&e, line, sizeof(line));
        ssd1309_draw_str(g_oled, 0, (int)(OLED_ROW_START_Y + r * OLED_ROW_PITCH_Y), line, false);
    }
}

static bool oled_render_now(void) {
    g_oled_dirty = false;
    ssd1309_clear(g_oled);

    if (g_state == MENU_STATE_IDLE || g_state == MENU_STATE_STATUS) render_home();
    else if (g_state == MENU_STATE_TARGET_PINOUT) render_target_pinout();
    else if (g_state == MENU_STATE_PINOUT)   render_full_pinout();
    else if (g_state == MENU_STATE_EVENTS)   render_events();
    else {
        draw_header(menu_title(g_state));
        const uint8_t count = menu_item_count(g_state);
        if (count && g_cursor >= count) { g_cursor = count - 1u; g_editing = false; }
        if (g_cursor < g_scroll) g_scroll = g_cursor;
        if (g_cursor >= g_scroll + OLED_VISIBLE_ROWS) g_scroll = (uint8_t)(g_cursor - OLED_VISIBLE_ROWS + 1u);
        for (uint8_t r = 0u; r < OLED_VISIBLE_ROWS; ++r) {
            const uint8_t idx = (uint8_t)(g_scroll + r);
            if (idx >= count) break;
            char line[32];
            format_item_label(g_state, idx, line, sizeof(line));
            const int y = (int)(OLED_ROW_START_Y + r * OLED_ROW_PITCH_Y);
            if (idx == g_cursor) {
                if (g_editing) line[0] = '>';
                ssd1309_fill_rect(g_oled, 0, y - 1, 128, 10, true);
                ssd1309_draw_str(g_oled, 1, y, line, true);
            } else {
                ssd1309_draw_str(g_oled, 1, y, line, false);
            }
        }
    }
    return ssd1309_flush(g_oled);
}

/* Update at most one 128-byte page per foreground pass, leaving
 * opportunities for encoder, UART and supervisor work between transfers. */
static bool spectrum_display_poll(bool entering) {
    static uint8_t page = SSD1309_PAGES;
    if (entering) page = SSD1309_PAGES;
    if (page == SSD1309_PAGES) {
        const bool fresh = spectrum_poll(time_us_64());
        if (!fresh && !entering && !g_oled_dirty) return true;
        char volume[12];
        format_vol_short(volume, sizeof(volume));
        spectrum_draw(g_oled, spectrum_levels(), volume);
        g_oled_dirty = false;
        page = 0;
    }
    return ssd1309_flush_page(g_oled, page++);
}

static void display_poll(void) {
    static bool showing_fft;
    if (!g_oled || !g_oled->present || !time_reached(g_next_saver_poll)) return;
    const bool home = g_state == MENU_STATE_IDLE;
    const oled_frame_t next = oled_frame(&g_display, (time_us_64() - g_activity_us) / 1000u, home);
    const bool fft = home && g_display.choice[OLED_VISUALIZER] &&
                     next.mode != OLED_WAVE;
    g_next_saver_poll = make_timeout_time_ms(fft ? 1 : 25);
    spectrum_enable(fft);
    bool ok = true;
    if (!g_frame_valid || next.contrast != g_shown.contrast || next.start_line != g_shown.start_line)
        ok = ssd1309_view(g_oled, next.contrast, next.start_line);
    if (ok && fft) {
        ok = spectrum_display_poll(!showing_fft || !g_frame_valid);
    } else if (ok && next.mode == OLED_WAVE) {
        if (!g_frame_valid || g_shown.mode != OLED_WAVE) {
            oled_draw_wave(&next, g_oled->fb);
            ok = ssd1309_flush(g_oled);
        } else if (next.head != g_shown.head || next.phase != g_shown.phase ||
                   next.offset != g_shown.offset) {
            static uint8_t wave_fb[SSD1309_WIDTH * SSD1309_PAGES];
            oled_draw_wave(&next, wave_fb);
            ok = ssd1309_update_frame(g_oled, wave_fb);
        }
    } else if (ok && (!g_frame_valid || g_shown.mode == OLED_WAVE || g_oled_dirty ||
                      ((home || g_state == MENU_STATE_STATUS) && time_reached(g_next_oled_refresh)))) {
        g_next_oled_refresh = make_timeout_time_ms(250);
        ok = oled_render_now();
    }
    showing_fft = fft && ok;
    if (!ok) spectrum_enable(false);
    g_frame_valid = ok;
    if (ok) g_shown = next;
    else g_next_saver_poll = make_timeout_time_ms(1000); /* Retry with a full frame. */
}

/* ============================================================================
 * UART Output Helpers
 * ============================================================================ */
static void print_uart_status(void) {
    dspmax_runtime_config_t cfg;
    audio_engine_status_t   st;
    siggen_config_t         sg;
    audio_engine_get_config(&cfg);
    audio_engine_get_status(&st);
    audio_engine_get_siggen_config(&sg);
    const dac_target_desc_t *td = dac_target_find(cfg.target_dac_id);

    printf("\n=== DFMax Status ===\n");
    if (!audio_engine_is_osr_valid_active(cfg.osr_factor))
        printf("  Output disabled: rate exceeds target limits even at 1x.\n");
    printf("  Source : %s | Fs=%lu Hz | Auto-Fs=%s | Lock=%s | FIFO=%lu/%u\n",
           source_name(cfg.input_source), (unsigned long)cfg.sample_rate_hz,
           cfg.auto_fs ? "ON" : "OFF", st.rx_locked ? "YES" : "NO",
           (unsigned long)st.dma_rx_level, (unsigned)cfg.fifo_target_frames);
    printf("  Target : %s (%s) | IF=%s | Mode=%s | %u-bit | BCK=%u | OC8x=%s | Phase=%s\n",
           td->oled_name, dac_vendor_name(td->vendor),
           dac_bus_short(cfg.target_bus_fmt), dac_top_short(cfg.target_topology),
           (unsigned)cfg.output_bits,
           (unsigned)dac_effective_bck_per_sample(td, cfg.target_bus_fmt, cfg.target_topology,
                                                  cfg.target_flags, cfg.output_bits),
           (cfg.target_flags & TARGET_FLAG_OC8X) ? "ON" : "OFF",
           (cfg.target_flags & TARGET_FLAG_PHASE_INV) ? "180" : "0");
    printf("  DSP    : %s | OSR=%ux | Dither=%s | Shaper=%s | Vol=%u%% (%.1f dB)\n",
           filter_short(cfg.filter_mode), (unsigned)cfg.osr_factor,
           cfg.dither_enabled ? "ON" : "OFF", shaper_short(cfg.shaper_order),
           (unsigned)audio_engine_get_volume_step(), (double)audio_engine_get_volume_db());
    printf("  Clock  : %s (%s) | MCLK=%s | DEM=%s/%s | CPU=%u%% | Lat=%.2f ms | Relay=%s\n",
           clk_src_short(cfg.clk_source),
           (cfg.clk_mode == DSPMAX_CLK_SYNC_SLAVE) ? "SYNC" : "ASYNC",
           cfg.mclk_out_enabled ? "ON" : "OFF",
           dem_short(cfg.dem_mode), dem_spread_short(cfg.dem_spread),
           (unsigned)st.cpu_load_pct, (double)st.latency_ms, st.relay_on ? "ON" : "MUTE");
}

static void print_target_pinout_uart(void) {
    dspmax_runtime_config_t cfg;
    audio_engine_get_config(&cfg);
    const dac_target_desc_t *td = dac_target_find(cfg.target_dac_id);
    const dac_tx_transport_t tr = dac_resolve_transport(&cfg);
    const bool inv = dac_transport_uses_inv_sm1(tr);
    const bool two = (tr != TX_STD_I2S_32 && tr != TX_STD_I2S_64 &&
                      tr != TX_STD_LJ_64 && tr != TX_STD_RJ_32 && tr != TX_STD_RJ_48 && tr != TX_STD_RJ_64);
    printf("\n--- DFMax Target Pinout: %s (%s / %s) ---\n",
           td->oled_name, dac_bus_short(cfg.target_bus_fmt), dac_top_short(cfg.target_topology));
    printf("  P09 GP6  : %s\n", two ? "DATA_L+" : "DATA");
    printf("  P10 GP7  : %s\n", two ? "DATA_R+" : "(unused, LOW)");
    printf("  P19 GP14 : BCKO / BCK / CL\n");
    printf("  P20 GP15 : WCKO / WS / LE\n");
    printf("  P31 GP26 : %s\n", inv ? "!DATA_L" : "(unused, LOW)");
    printf("  P32 GP27 : %s\n", inv ? "!DATA_R" : "(unused, LOW)");
    printf("  P14/P15  : GP10/GP11 DEM (%s)\n", (td->cap_flags & DAC_CAP_DEM) ? "supported" : "off/unsupported");
    printf("  P17 GP13 : MCLK_OUT (%s)\n", cfg.mclk_out_enabled ? "ON" : "OFF");
}

static void print_target_list(uint8_t vendor_filter) {
    printf("\n--- DFMax Multibit Target DAC Catalog (%u chips) ---\n", (unsigned)DAC_TARGET_COUNT);
    for (uint8_t v = 0u; v < (uint8_t)DAC_VENDOR_COUNT; ++v) {
        if (vendor_filter != 0xFFu && vendor_filter != v) continue;
        printf("[%s]\n", g_dac_vendor_names[v]);
        const uint8_t n = dac_vendor_count_targets(v);
        for (uint8_t i = 0u; i < n; ++i) {
            const dac_target_desc_t *d = dac_vendor_target_at(v, i);
            printf("  %-10s (%2ub, max %luk%s%s)\n", d->cli_name, (unsigned)d->native_bits,
                   (unsigned long)(d->max_fs_std_hz / 1000u),
                   (d->cap_flags & DAC_CAP_DEM) ? ", DEM" : "",
                   (d->cap_flags & DAC_CAP_MCLK_REQ) ? ", MCLK req" : "");
        }
    }
}

static void print_adj_note(uint32_t adj) {
    if (!adj) return;
    printf("  Spec adjusted:%s%s%s%s%s%s%s\n",
           (adj & DAC_ADJ_BUS) ? " IF" : "",
           (adj & DAC_ADJ_TOP) ? " Mode" : "",
           (adj & DAC_ADJ_BITS) ? " Bits" : "",
           (adj & DAC_ADJ_OSR) ? " OSR" : "",
           (adj & DAC_ADJ_MCLK) ? " MCLK=ON" : "",
           (adj & DAC_ADJ_DEM) ? " DEM=OFF" : "",
           (adj & DAC_ADJ_RATE_OVER) ? " RATE_OVER!" : "");
}

static void do_save_config(void) {
    dspmax_runtime_config_t cfg;
    volume_pot_cal_t        cal;
    audio_engine_get_config(&cfg);
    if (g_vol_pot) volume_pot_get_cal(g_vol_pot, &cal);
    else memset(&cal, 0, sizeof(cal));
    const bool ready = audio_engine_flash_guard(true);
    const bool ok    = ready && config_store_save(&cfg, &cal, &g_display);
    (void)audio_engine_flash_guard(false);
    event_log_push(ok ? EVT_INFO : EVT_ERR, EVT_CFG_SAVED, ok ? 0u : 1u);
    printf("%s\n", ok ? "OK: Config saved to Flash." : "ERR: Flash save failed.");
}

static void do_factory_reset(void) {
    const bool ready = audio_engine_flash_guard(true);
    const bool ok    = ready && config_store_factory_reset();
    (void)audio_engine_flash_guard(false);
    event_log_push(EVT_WARN, EVT_CFG_RESET, 0u);
    printf("%s\n", ok ? "OK: Factory reset complete (reboot to reload defaults)." : "ERR: Factory reset failed.");
}

/* ============================================================================
 * Navigation & Item Activation
 * ============================================================================ */
static void print_uart_menu(menu_state_t s) {
    printf("\n[%s]\n", menu_title(s));
    const uint8_t count = menu_item_count(s);
    for (uint8_t i = 0u; i < count; ++i) {
        char line[32];
        format_item_label(s, i, line, sizeof(line));
        printf("  %u) %s\n", (unsigned)((i + 1u == count) ? 0u : (i + 1u)), line);
    }
}

static uint8_t current_choice(menu_state_t next) {
    dspmax_runtime_config_t cfg;
    audio_engine_get_config(&cfg);
    switch (next) {
        case MENU_STATE_SAMPLERATE:
            for (unsigned i = 0; i < 6; ++i)
                if (k_sample_rates[i] == cfg.sample_rate_hz) return i;
            break;
        case MENU_STATE_FILTER:
            for (unsigned i = 0; i < FILTER_PROFILE_COUNT; ++i)
                if (filter_profiles[i].id == cfg.filter_mode) return i;
            break;
        case MENU_STATE_OSR: {
            uint8_t osrs[4];
            unsigned n = build_valid_osrs(&cfg, osrs);
            for (unsigned i = 0; i < n; ++i)
                if (osrs[i] == cfg.osr_factor) return i;
            break;
        }
        case MENU_STATE_SIGGEN_WAVE: {
            siggen_config_t sg;
            audio_engine_get_siggen_config(&sg);
            const bool on = cfg.input_source == DSPMAX_INPUT_SIGGEN && sg.wave != SIGGEN_WAVE_OFF;
            return (on ? sg.wave : g_siggen_last_wave) - 1u;
        }

        default: break;
    }
    return 0;
}

static void menu_show(menu_location_t loc, bool echo) {
    g_state = loc.state;
    g_cursor = loc.cursor;
    g_scroll = loc.scroll;
    g_editing = false;
    g_oled_dirty = true;
    if (echo && g_state != MENU_STATE_IDLE) print_uart_menu(g_state);
}

static void menu_transition(menu_state_t next, bool echo) {
    if (next == MENU_STATE_IDLE || next == MENU_STATE_MAIN) g_depth = 0;
    else {
        if (g_depth >= sizeof(g_parents)/sizeof(g_parents[0])) return;
        g_parents[g_depth++] = (menu_location_t){g_state, g_cursor, g_scroll};
    }
    if (next == MENU_STATE_EVENTS) event_log_clear_alert();
    if (next == MENU_STATE_PINOUT) g_pinout_page = 0u;
    menu_show((menu_location_t){next, current_choice(next), 0}, echo);
}

static void menu_go_back(bool echo) {
    if (g_depth) menu_show(g_parents[--g_depth], echo);
    else menu_transition(MENU_STATE_IDLE, echo);
}

static unsigned step_index(unsigned value, unsigned count, int dir) {
    return (value + (dir < 0 ? count-1u : 1u)) % count;
}

static uint16_t step_value(uint16_t value, const uint16_t *choices, unsigned n, int dir) {
    for (unsigned i = 0; i < n; ++i)
        if (value == choices[i]) return choices[step_index(i,n,dir)];
    return choices[0];
}

static void adjust_fifo(const dspmax_runtime_config_t *cfg, int dir) {
    static const uint16_t frames[] = {64,128,256,1024,2048};
    (void)audio_engine_set_fifo_target(step_value(cfg->fifo_target_frames, frames, 5, dir));
}

static void cycle_target_if(const dspmax_runtime_config_t *cfg, int dir) {
    const dac_target_desc_t *d = dac_target_find(cfg->target_dac_id);
    for (uint8_t k = 1u; k <= 6u; ++k) {
        const uint8_t next = (uint8_t)((cfg->target_bus_fmt + (dir < 0 ? 6u-k : k)) % 6u);
        if (dac_is_interface_allowed(d, next)) {
            const uint32_t adj = audio_engine_set_target_bus(next);
            printf("OK: Interface = %s\n", dac_bus_short(next));
            print_adj_note(adj);
            return;
        }
    }
}

static void cycle_target_top(const dspmax_runtime_config_t *cfg, int dir) {
    const dac_target_desc_t *d = dac_target_find(cfg->target_dac_id);
    for (uint8_t k = 1u; k <= 5u; ++k) {
        const uint8_t next = (uint8_t)((cfg->target_topology + (dir < 0 ? 5u-k : k)) % 5u);
        if (dac_is_topology_allowed(d, cfg->target_bus_fmt, next)) {
            const uint32_t adj = audio_engine_set_target_topology(next);
            printf("OK: Mode = %s\n", dac_top_short(next));
            print_adj_note(adj);
            return;
        }
    }
}

/* Dedicated choice lists apply on rotation. Commands, presets and DAC
 * selection still require an explicit press, never just navigation. */
static bool live_choice(menu_state_t state) {
    return state == MENU_STATE_FILTER || state == MENU_STATE_OSR ||
           state == MENU_STATE_SIGGEN_WAVE || state == MENU_STATE_SAMPLERATE;
}

static bool editable(const dspmax_runtime_config_t *cfg, uint8_t idx) {
    const dac_target_desc_t *d = dac_target_find(cfg->target_dac_id);
    switch (g_state) {
        case MENU_STATE_SRC_I2S: return idx == 1 || idx == 3;
        case MENU_STATE_SIGGEN: return idx >= 2 && idx <= 4;
        case MENU_STATE_VOLUME: return idx == 0 || idx >= 3;
        case MENU_STATE_DISPLAY: return true;
        case MENU_STATE_QUANT: return idx < 3 && !(idx == 1 && cfg->shaper_order == DSPMAX_SHAPER_2ND);
        case MENU_STATE_CLOCKING: return idx < 6 && !(idx == 4 && (d->cap_flags & DAC_CAP_MCLK_REQ));
        case MENU_STATE_DEM: return true;
        case MENU_STATE_TARGET_OPTS: {
            uint8_t opts[8];
            return idx < build_target_opts(cfg, opts, 8) && opts[idx] != TOPT_DEM &&
                   !(opts[idx] == TOPT_MCLK && (d->cap_flags & DAC_CAP_MCLK_REQ));
        }
        default: return false;
    }
}

static void menu_activate_item(uint8_t idx, bool echo, int dir) {
    const uint8_t count = menu_item_count(g_state);
    if (idx >= count) return;
    if (idx == count-1u) { if (!dir) menu_go_back(echo); return; }
    g_cursor = idx;

    dspmax_runtime_config_t cfg;
    audio_engine_status_t   st;
    siggen_config_t         sg;
    audio_engine_get_config(&cfg);
    audio_engine_get_status(&st);
    audio_engine_get_siggen_config(&sg);

    if (!echo && !dir && editable(&cfg, idx)) {
        g_editing = true;
        g_oled_dirty = true;
        return;
    }
    if (dir && !live_choice(g_state) && !editable(&cfg, idx)) {
        g_editing = false;
        return;
    }
    if (echo) g_editing = false;
    switch (g_state) {
        case MENU_STATE_MAIN:
            if (idx == 0u)      menu_transition(MENU_STATE_SOURCE, echo);
            else if (idx == 1u) menu_transition(MENU_STATE_TARGET, echo);
            else if (idx == 2u) menu_transition(MENU_STATE_DSP, echo);
            else if (idx == 3u) menu_transition(MENU_STATE_SYSTEM, echo);
            else if (idx == 5u) menu_transition(MENU_STATE_SIGGEN, echo);
            else {
                oled_cycle(&g_display, OLED_VISUALIZER);
                if (echo) printf("Visualizer: %s\n", g_display.choice[OLED_VISUALIZER] ? "FFT" : "Off");
                menu_transition(MENU_STATE_IDLE, echo);
            }
            break;

        case MENU_STATE_SOURCE:
            if (idx == 0u)      menu_transition(MENU_STATE_SRC_I2S, echo);
            else if (idx == 1u) { audio_engine_set_input(DSPMAX_INPUT_SPDIF); printf("OK: Source = S/PDIF (reserved)\n"); g_oled_dirty = true; }
            else                menu_transition(MENU_STATE_SIGGEN, echo);
            break;

        case MENU_STATE_SRC_I2S:
            if (idx == 0u)      { audio_engine_set_input(DSPMAX_INPUT_I2S_SLAVE); printf("OK: Source = I2S Slave\n"); }
            else if (idx == 1u) { audio_engine_set_auto_fs(!cfg.auto_fs); }
            else if (idx == 2u) { menu_transition(MENU_STATE_SAMPLERATE, echo); return; }
            else if (idx == 3u) {
                adjust_fifo(&cfg, dir);
            }
            g_oled_dirty = true;
            break;

        case MENU_STATE_SAMPLERATE:
            if (cfg.input_source == DSPMAX_INPUT_I2S_SLAVE && cfg.auto_fs)
                audio_engine_set_auto_fs(false);
            if (cfg.sample_rate_hz != k_sample_rates[idx])
                audio_engine_set_sample_rate(k_sample_rates[idx]);
            g_oled_dirty = true;
            break;

        case MENU_STATE_SIGGEN:
            if (idx == 0u) {
                const bool on = (cfg.input_source == DSPMAX_INPUT_SIGGEN && sg.wave != SIGGEN_WAVE_OFF);
                if (on) g_siggen_last_wave = sg.wave;
                audio_engine_set_siggen_wave(on ? SIGGEN_WAVE_OFF : g_siggen_last_wave);
            } else if (idx == 1u) {
                menu_transition(MENU_STATE_SIGGEN_WAVE, echo);
                return;
            } else if (idx == 2u || idx == 3u) {
                if (!dir) { g_editing = true; break; }
                if (idx == 2u) {
                    const float f = sg.freq_hz;
                    const float ref = dir < 0 ? f - 1.0f : f;
                    const float step = ref < 100 ? 10 : ref < 1000 ? 50 : ref < 10000 ? 250 : 500;
                    audio_engine_set_siggen_freq(f + dir*step);
                } else audio_engine_set_siggen_level_db(sg.level_dbfs + dir);
            } else if (idx == 4u) audio_engine_set_siggen_channel((siggen_channel_t)step_index(sg.channel,4,dir));
            else if (idx == 5u)   { menu_transition(MENU_STATE_SAMPLERATE, echo); return; }
            else                  { menu_transition(MENU_STATE_SIGGEN_PARAMS, echo); return; }
            g_oled_dirty = true;
            break;

        case MENU_STATE_SIGGEN_WAVE:
            g_siggen_last_wave = (siggen_wave_t)(idx + 1u);
            if (cfg.input_source == DSPMAX_INPUT_SIGGEN && sg.wave != SIGGEN_WAVE_OFF)
                audio_engine_set_siggen_wave(g_siggen_last_wave);
            g_oled_dirty = true;
            break;

        case MENU_STATE_SIGGEN_PARAMS:
            if (k_siggen_presets[idx].kind == 0u) audio_engine_set_siggen_freq(k_siggen_presets[idx].fval);
            else                                  audio_engine_set_siggen_level_db(k_siggen_presets[idx].fval);
            g_oled_dirty = true;
            break;

        case MENU_STATE_TARGET:
            if (idx == 0u)      menu_transition(MENU_STATE_TARGET_VENDOR, echo);
            else if (idx == 1u) menu_transition(MENU_STATE_TARGET_OPTS, echo);
            else                menu_transition(MENU_STATE_TARGET_PINOUT, echo);
            break;

        case MENU_STATE_TARGET_VENDOR:
            g_selected_vendor = idx;
            menu_transition(MENU_STATE_TARGET_CHIP, echo);
            break;

        case MENU_STATE_TARGET_CHIP: {
            const dac_target_desc_t *c = dac_vendor_target_at(g_selected_vendor, idx);
            if (c) {
                const uint32_t adj = audio_engine_set_target_dac(c->id);
                printf("OK: Target DAC = %s (%s)\n", c->oled_name, dac_vendor_name(c->vendor));
                print_adj_note(adj);
                menu_transition(MENU_STATE_TARGET_OPTS, echo);
            }
            break;
        }

        case MENU_STATE_TARGET_OPTS: {
            uint8_t opts[8];
            const uint8_t n = build_target_opts(&cfg, opts, 8u);
            if (idx >= n) break;
            switch ((target_opt_id_t)opts[idx]) {
                case TOPT_IF:    cycle_target_if(&cfg, dir); break;
                case TOPT_TOP:   cycle_target_top(&cfg, dir); break;
                case TOPT_BCK:   (void)audio_engine_set_target_flags(cfg.target_flags ^ TARGET_FLAG_B32); break;
                case TOPT_OC8X:  (void)audio_engine_set_target_flags(cfg.target_flags ^ TARGET_FLAG_OC8X); break;
                case TOPT_DEM:   menu_transition(MENU_STATE_DEM, echo); return;
                case TOPT_PHASE: (void)audio_engine_set_target_flags(cfg.target_flags ^ TARGET_FLAG_PHASE_INV); break;
                case TOPT_MCLK:  audio_engine_set_mclk_out(!cfg.mclk_out_enabled); break;
                case TOPT_SLEW:  audio_engine_set_slew_limit(!cfg.slew_limit); break;
            }
            g_oled_dirty = true;
            break;
        }

        case MENU_STATE_DSP:
            if (idx == 0u)      menu_transition(MENU_STATE_VOLUME, echo);
            else if (idx == 1u) menu_transition(MENU_STATE_FILTER, echo);
            else if (idx == 2u) menu_transition(MENU_STATE_OSR, echo);
            else                menu_transition(MENU_STATE_QUANT, echo);
            break;

        case MENU_STATE_VOLUME:
            if (idx == 0u) {
                if (!dir) g_editing = true;
                else {
                    g_vol_dim_active = false;
                    audio_engine_adjust_volume(dir);
                }
            }
            else if (idx == 1u) audio_engine_set_mute(!st.muted);
            else if (idx == 2u) {
                if (g_vol_dim_active) {
                    g_vol_dim_active = false;
                    audio_engine_set_volume_step(g_vol_dim_prev_step);
                } else {
                    g_vol_dim_prev_step = audio_engine_get_volume_step();
                    g_vol_dim_active = true;
                    audio_engine_set_volume_step(DSPMAX_VOL_DIM_STEP);
                }
            } else if (idx == 3u) {
                const bool next = !cfg.vol_pot_enabled;
                audio_engine_set_vol_pot_enabled(next);
                if (g_vol_pot) volume_pot_set_enabled(g_vol_pot, next);
            } else if (idx == 4u) {
                audio_engine_set_vol_curve((dspmax_vol_curve_t)(step_index(cfg.vol_curve, 3, dir)));
            } else if (idx == 5u) {
                const dspmax_pot_flt_t next = (dspmax_pot_flt_t)(step_index(cfg.vol_pot_filter, 3, dir));
                audio_engine_set_vol_pot_filter(next);
                if (g_vol_pot) volume_pot_set_filter_mode(g_vol_pot, (uint8_t)next);
            } else {
                static const uint16_t ramps[] = {12,25,50};
                const uint8_t next = step_value(cfg.vol_ramp_ms, ramps, 3, dir);
                (void)audio_engine_set_vol_ramp_ms(next);
            }
            g_oled_dirty = true;
            break;

        case MENU_STATE_FILTER:
            audio_engine_set_filter(filter_profiles[idx].id);
            printf("OK: Filter = %s\n", filter_profiles[idx].label);
            g_oled_dirty = true;
            break;

        case MENU_STATE_OSR: {
            uint8_t osrs[4];
            build_valid_osrs(&cfg, osrs);
            if (osrs[idx] != cfg.osr_factor && audio_engine_set_osr(osrs[idx])) {
                printf("OK: OSR = %ux\n", (unsigned)osrs[idx]);
            }
            g_oled_dirty = true;
            break;
        }

        case MENU_STATE_QUANT:
            if (idx == 0u) {
                uint8_t bits[5];
                const uint8_t n = build_valid_bits(&cfg, bits);
                uint8_t next = bits[0];
                for (uint8_t i = 0u; i < n; ++i) {
                    if (bits[i] == cfg.output_bits) { next = bits[step_index(i,n,dir > 0 ? -1 : 1)]; break; }
                }
                (void)audio_engine_set_output_bits(next);
            } else if (idx == 1u) {
                audio_engine_set_dither(!cfg.dither_enabled);
            } else if (idx == 2u) {
                audio_engine_set_shaper_order((uint8_t)(step_index(cfg.shaper_order, 4, dir)));
            } else {
                audio_engine_set_mute(!st.muted);
            }
            g_oled_dirty = true;
            break;

        case MENU_STATE_DISPLAY:
            oled_step(&g_display, idx, dir);
            g_oled_dirty = true;
            break;

        case MENU_STATE_SYSTEM:
            if (idx == 0u)      menu_transition(MENU_STATE_CLOCKING, echo);
            else if (idx == 1u) menu_transition(MENU_STATE_PINOUT, echo);
            else if (idx == 2u) menu_transition(MENU_STATE_EVENTS, echo);
            else if (idx == 3u) do_save_config();
            else if (idx == 4u) do_factory_reset();
            else if (idx == 6u) menu_transition(MENU_STATE_DISPLAY, echo);
            else { print_uart_status(); perf_diag_print_uart(); menu_transition(MENU_STATE_STATUS, false); }
            break;

        case MENU_STATE_CLOCKING:
            if (idx == 0u)      audio_engine_set_clk_source((dspmax_clk_source_t)(step_index(cfg.clk_source, 3, dir)));
            else if (idx == 1u) audio_engine_set_clk_mode((cfg.clk_mode == DSPMAX_CLK_SYNC_SLAVE) ? DSPMAX_CLK_ASYNC_VCXO : DSPMAX_CLK_SYNC_SLAVE);
            else if (idx == 2u) audio_engine_set_vcxo_bw((dspmax_vcxo_bw_t)(step_index(cfg.vcxo_bw, 3, dir)));
            else if (idx == 3u) {
                adjust_fifo(&cfg, dir);
            } else if (idx == 4u) audio_engine_set_mclk_out(!cfg.mclk_out_enabled);
            else if (idx == 5u)   audio_engine_set_auto_fs(!cfg.auto_fs);
            else                  (void)audio_engine_rescan_tcxo();
            g_oled_dirty = true;
            break;

        case MENU_STATE_DEM:
            if (idx == 0u) audio_engine_set_dem_mode((dspmax_dem_mode_t)step_index(cfg.dem_mode, 7, dir));
            else          audio_engine_set_dem_spread((dspmax_dem_spread_t)(step_index(cfg.dem_spread, 3, dir)));
            g_oled_dirty = true;
            break;

        default:
            break;
    }
}

/* ============================================================================
 * Encoder & UART Handlers
 * ============================================================================ */
static void handle_encoder_event(rotary_event_t ev) {
    if (g_state == MENU_STATE_IDLE) {
        if (ev == ENC_EVENT_CW || ev == ENC_EVENT_CCW) {
            g_vol_dim_active = false;
            audio_engine_adjust_volume(ev == ENC_EVENT_CW ? 1 : -1);
            g_oled_dirty = true;
        } else if (ev == ENC_EVENT_PRESS_SHORT) menu_transition(MENU_STATE_MAIN, false);
        else if (ev == ENC_EVENT_PRESS_LONG) {
            audio_engine_status_t st;
            audio_engine_get_status(&st);
            audio_engine_set_mute(!st.muted);
            g_oled_dirty = true;
        }
        return;
    }
    if (g_state == MENU_STATE_STATUS) {
        if (ev == ENC_EVENT_CW || ev == ENC_EVENT_CCW) {
            g_cursor ^= 1u;
            g_oled_dirty = true;
        } else if (ev == ENC_EVENT_PRESS_SHORT || ev == ENC_EVENT_PRESS_LONG) menu_go_back(false);
        return;
    }
    if (g_state == MENU_STATE_TARGET_PINOUT) {
        if (ev == ENC_EVENT_PRESS_SHORT || ev == ENC_EVENT_PRESS_LONG) menu_go_back(false);
        return;
    }
    if (g_state == MENU_STATE_PINOUT) {
        if (ev == ENC_EVENT_CW)        { g_pinout_page = (uint8_t)((g_pinout_page + 1u) % 5u); g_oled_dirty = true; }
        else if (ev == ENC_EVENT_CCW)  { g_pinout_page = (g_pinout_page == 0u) ? 4u : (uint8_t)(g_pinout_page - 1u); g_oled_dirty = true; }
        else if (ev == ENC_EVENT_PRESS_SHORT || ev == ENC_EVENT_PRESS_LONG) menu_go_back(false);
        return;
    }
    if (g_state == MENU_STATE_EVENTS) {
        const uint32_t total = event_log_count();
        if (total > OLED_VISIBLE_ROWS) {
            const uint8_t max_sc = (uint8_t)(total - OLED_VISIBLE_ROWS);
            if (ev == ENC_EVENT_CW)       { g_scroll = (g_scroll >= max_sc) ? 0u : (uint8_t)(g_scroll + 1u); g_oled_dirty = true; }
            else if (ev == ENC_EVENT_CCW) { g_scroll = (g_scroll == 0u) ? max_sc : (uint8_t)(g_scroll - 1u); g_oled_dirty = true; }
        }
        if (ev == ENC_EVENT_PRESS_SHORT || ev == ENC_EVENT_PRESS_LONG) menu_go_back(false);
        return;
    }
    const uint8_t count = menu_item_count(g_state);
    if (!count) return;
    if (g_cursor >= count) { g_cursor = count-1u; g_editing = false; }
    if (ev == ENC_EVENT_PRESS_LONG) { menu_go_back(false); return; }
    if (ev == ENC_EVENT_PRESS_SHORT) {
        if (g_editing) { g_editing = false; g_oled_dirty = true; }
        else if (live_choice(g_state)) menu_go_back(false);
        else menu_activate_item(g_cursor, false, 0);
        return;
    }
    if (ev != ENC_EVENT_CW && ev != ENC_EVENT_CCW) return;
    const int dir = ev == ENC_EVENT_CW ? 1 : -1;
    if (g_editing) menu_activate_item(g_cursor, false, dir);
    else {
        g_cursor = step_index(g_cursor, count, dir);
        if (g_cursor < count-1u && live_choice(g_state))
            menu_activate_item(g_cursor, false, dir);
    }
    g_oled_dirty = true;
}

static void handle_uart_cmd(const uart_cmd_t *cmd) {
    dspmax_runtime_config_t cfg;
    audio_engine_get_config(&cfg);
    const dac_target_desc_t *td = dac_target_find(cfg.target_dac_id);

    switch (cmd->id) {
        case UART_CMD_HELP:   uart_parser_print_help(); break;
        case UART_CMD_MENU:   menu_transition(MENU_STATE_MAIN, true); break;
        case UART_CMD_BACK:   menu_go_back(true); break;
        case UART_CMD_EXIT:   menu_transition(MENU_STATE_IDLE, true); break;
        case UART_CMD_STATUS: print_uart_status(); break;
        case UART_CMD_PERF:   perf_diag_print_uart(); break;
        case UART_CMD_PERF_RESET: perf_diag_reset(); printf("OK: RT-01 stats reset.\n"); break;
        case UART_CMD_PINOUT:
        case UART_CMD_TARGET_PINOUT: print_target_pinout_uart(); break;
        case UART_CMD_LOG:    event_log_clear_alert(); event_log_print_uart(); g_oled_dirty = true; break;
        case UART_CMD_SAVE_CFG: do_save_config(); break;
        case UART_CMD_FACTORY_RESET: do_factory_reset(); break;
        case UART_CMD_MENU_DIGIT:
            if (g_state == MENU_STATE_IDLE) break;
            if (cmd->arg.digit == 0u) menu_go_back(true);
            else if (cmd->arg.digit < menu_item_count(g_state))
                menu_activate_item((uint8_t)(cmd->arg.digit - 1u), true, 0);
            break;
        case UART_CMD_SET_INPUT:
            audio_engine_set_input(cmd->arg.input_src);
            printf("OK: Source = %s\n", source_name(cmd->arg.input_src));
            g_oled_dirty = true;
            break;
        case UART_CMD_TARGET_LIST:
            print_target_list(cmd->arg.target_val);
            break;
        case UART_CMD_TARGET_SET_CHIP: {
            const uint32_t adj = audio_engine_set_target_dac(cmd->arg.target_id);
            const dac_target_desc_t *nd = dac_target_find(cmd->arg.target_id);
            printf("OK: Target DAC = %s (%s)\n", nd->oled_name, dac_vendor_name(nd->vendor));
            print_adj_note(adj);
            g_oled_dirty = true;
            break;
        }
        case UART_CMD_TARGET_SET_IF:
            if (!dac_is_interface_allowed(td, cmd->arg.target_val)) {
                printf("ERR: %s does not support IF=%s\n", td->oled_name, dac_bus_short(cmd->arg.target_val));
            } else {
                const uint32_t adj = audio_engine_set_target_bus(cmd->arg.target_val);
                printf("OK: IF = %s\n", dac_bus_short(cmd->arg.target_val));
                print_adj_note(adj);
                g_oled_dirty = true;
            }
            break;
        case UART_CMD_TARGET_SET_TOP:
            if (!dac_is_topology_allowed(td, cfg.target_bus_fmt, cmd->arg.target_val)) {
                printf("ERR: %s (%s) does not support Mode=%s\n", td->oled_name,
                       dac_bus_short(cfg.target_bus_fmt), dac_top_short(cmd->arg.target_val));
            } else {
                const uint32_t adj = audio_engine_set_target_topology(cmd->arg.target_val);
                printf("OK: Mode = %s\n", dac_top_short(cmd->arg.target_val));
                print_adj_note(adj);
                g_oled_dirty = true;
            }
            break;
        case UART_CMD_TARGET_SET_BCK: {
            if (!dac_can_select_b32(td, cfg.target_bus_fmt, cfg.target_topology)) {
                printf("ERR: %s has fixed frame BCK.\n", td->oled_name);
                break;
            }
            const uint8_t nf = cmd->arg.flag ? (uint8_t)(cfg.target_flags | TARGET_FLAG_B32)
                                             : (uint8_t)(cfg.target_flags & ~TARGET_FLAG_B32);
            const uint32_t adj = audio_engine_set_target_flags(nf);
            audio_engine_get_config(&cfg);
            printf("OK: BCK = %s\n", (cfg.target_flags & TARGET_FLAG_B32) ? "32" : "64");
            print_adj_note(adj);
            g_oled_dirty = true;
            break;
        }
        case UART_CMD_TARGET_SET_OC: {
            if ((td->cap_flags & DAC_CAP_OC_8X) == 0u) {
                printf("ERR: %s does not use 8x OC unlock.\n", td->oled_name);
                break;
            }
            const uint8_t nf = cmd->arg.flag ? (uint8_t)(cfg.target_flags | TARGET_FLAG_OC8X)
                                             : (uint8_t)(cfg.target_flags & ~TARGET_FLAG_OC8X);
            (void)audio_engine_set_target_flags(nf);
            printf("OK: 8x OC = %s\n", cmd->arg.flag ? "ON" : "OFF");
            g_oled_dirty = true;
            break;
        }
        case UART_CMD_TARGET_SET_PHASE: {
            const uint8_t nf = cmd->arg.flag ? (uint8_t)(cfg.target_flags | TARGET_FLAG_PHASE_INV)
                                             : (uint8_t)(cfg.target_flags & ~TARGET_FLAG_PHASE_INV);
            (void)audio_engine_set_target_flags(nf);
            printf("OK: Phase = %s\n", cmd->arg.flag ? "180 deg" : "0 deg");
            g_oled_dirty = true;
            break;
        }
        case UART_CMD_SET_DAC:
            audio_engine_set_dac_mode(cmd->arg.dac_mode);
            printf("OK: Legacy DAC alias applied.\n");
            g_oled_dirty = true;
            break;
        case UART_CMD_SET_FILTER:
            audio_engine_set_filter(cmd->arg.filter_mode);
            printf("OK: Filter = %s\n", filter_short(cmd->arg.filter_mode));
            g_oled_dirty = true;
            break;
        case UART_CMD_SET_OSR:
            if (audio_engine_set_osr(cmd->arg.osr)) printf("OK: OSR = %ux\n", (unsigned)cmd->arg.osr);
            else printf("ERR: OSR %ux violates %s spec at %lu Hz.\n",
                        (unsigned)cmd->arg.osr, td->oled_name, (unsigned long)cfg.sample_rate_hz);
            g_oled_dirty = true;
            break;
        case UART_CMD_SET_BITS:
            if (audio_engine_set_output_bits(cmd->arg.bits)) printf("OK: Bits = %u\n", (unsigned)cmd->arg.bits);
            else printf("ERR: %u-bit not allowed for %s (range %u..%u).\n",
                        (unsigned)cmd->arg.bits, td->oled_name, (unsigned)td->min_bits, (unsigned)td->native_bits);
            g_oled_dirty = true;
            break;
        case UART_CMD_SET_DITHER: audio_engine_set_dither(cmd->arg.flag); g_oled_dirty = true; break;
        case UART_CMD_SET_SHAPER: audio_engine_set_shaper_order(cmd->arg.shaper); g_oled_dirty = true; break;
        case UART_CMD_SET_SLEW:   audio_engine_set_slew_limit(cmd->arg.flag); g_oled_dirty = true; break;
        case UART_CMD_SET_DEM:
            if ((td->cap_flags & DAC_CAP_DEM) == 0u) printf("ERR: DEM only supported on TDA1540/TDA1541.\n");
            else { audio_engine_set_dem_mode(cmd->arg.dem_mode); g_oled_dirty = true; }
            break;
        case UART_CMD_SET_DEM_SPREAD:
            if ((td->cap_flags & DAC_CAP_DEM) == 0u) printf("ERR: DEM only supported on TDA1540/TDA1541.\n");
            else { audio_engine_set_dem_spread(cmd->arg.dem_spread); g_oled_dirty = true; }
            break;
        case UART_CMD_SET_FS:     audio_engine_set_sample_rate(cmd->arg.fs_hz); g_oled_dirty = true; break;
        case UART_CMD_SET_AUTO_FS: audio_engine_set_auto_fs(cmd->arg.flag); g_oled_dirty = true; break;
        case UART_CMD_SET_CLK_MODE: audio_engine_set_clk_mode(cmd->arg.clk_mode); g_oled_dirty = true; break;
        case UART_CMD_SET_CLK_SOURCE: audio_engine_set_clk_source(cmd->arg.clk_source); g_oled_dirty = true; break;
        case UART_CMD_SET_VCXO_BW: audio_engine_set_vcxo_bw(cmd->arg.vcxo_bw); g_oled_dirty = true; break;
        case UART_CMD_SET_MCLK_OUT:
            if (!cmd->arg.flag && (td->cap_flags & DAC_CAP_MCLK_REQ) != 0u)
                printf("ERR: MCLK is mandatory for %s.\n", td->oled_name);
            else { audio_engine_set_mclk_out(cmd->arg.flag); g_oled_dirty = true; }
            break;
        case UART_CMD_SET_FIFO_TARGET: (void)audio_engine_set_fifo_target(cmd->arg.fifo_frames); g_oled_dirty = true; break;
        case UART_CMD_TCXO_RESCAN: (void)audio_engine_rescan_tcxo(); g_oled_dirty = true; break;
        case UART_CMD_SET_VOL_STEP: g_vol_dim_active = false; audio_engine_set_volume_step(cmd->arg.vol_step); g_oled_dirty = true; break;
        case UART_CMD_SET_VOL_DB:   g_vol_dim_active = false; audio_engine_set_volume_db(cmd->arg.fval); g_oled_dirty = true; break;
        case UART_CMD_SET_VOL_CURVE: audio_engine_set_vol_curve(cmd->arg.vol_curve); g_oled_dirty = true; break;
        case UART_CMD_SET_VOL_POT:
            audio_engine_set_vol_pot_enabled(cmd->arg.flag);
            if (g_vol_pot) volume_pot_set_enabled(g_vol_pot, cmd->arg.flag);
            g_oled_dirty = true;
            break;
        case UART_CMD_SET_VOL_FILTER:
            audio_engine_set_vol_pot_filter(cmd->arg.pot_filter);
            if (g_vol_pot) volume_pot_set_filter_mode(g_vol_pot, (uint8_t)cmd->arg.pot_filter);
            g_oled_dirty = true;
            break;
        case UART_CMD_SET_VOL_RAMP: (void)audio_engine_set_vol_ramp_ms(cmd->arg.vol_ramp_ms); g_oled_dirty = true; break;
        case UART_CMD_POT_CAL:
            if (g_vol_pot) {
                if (cmd->arg.pot_op == 1u) (void)volume_pot_cal_min(g_vol_pot);
                else if (cmd->arg.pot_op == 2u) (void)volume_pot_cal_max(g_vol_pot);
                else if (cmd->arg.pot_op == 3u) (void)volume_pot_cal_mid(g_vol_pot);
                else if (cmd->arg.pot_op == 4u) volume_pot_cal_reset(g_vol_pot);
                printf("Pot ADC2: raw=%.0f min=%.0f max=%.0f gamma=%.3f\n",
                       (double)g_vol_pot->ema_raw, (double)g_vol_pot->cal_min_raw,
                       (double)g_vol_pot->cal_max_raw, (double)g_vol_pot->curve_gamma);
            }
            break;
        case UART_CMD_SET_MUTE: audio_engine_set_mute(cmd->arg.flag); g_oled_dirty = true; break;
        case UART_CMD_SET_DIAG: g_diag_enabled = cmd->arg.flag; break;
        case UART_CMD_GEN_WAVE:
            if (cmd->arg.gen_wave != SIGGEN_WAVE_OFF) g_siggen_last_wave = cmd->arg.gen_wave;
            audio_engine_set_siggen_wave(cmd->arg.gen_wave);
            g_oled_dirty = true;
            break;
        case UART_CMD_GEN_FREQ:  audio_engine_set_siggen_freq(cmd->arg.fval); g_oled_dirty = true; break;
        case UART_CMD_GEN_LEVEL: audio_engine_set_siggen_level_db(cmd->arg.fval); g_oled_dirty = true; break;
        case UART_CMD_GEN_CH:    audio_engine_set_siggen_channel(cmd->arg.gen_ch); g_oled_dirty = true; break;
        case UART_CMD_UNKNOWN:   printf("Unknown command: '%s' ('help')\n", cmd->raw_line); break;
        default: break;
    }
}

void ui_menu_init(ssd1309_t *oled, rotary_encoder_t *enc,
                  volume_pot_t *vol_pot, uart_parser_t *uart) {
    g_oled              = oled;
    g_enc               = enc;
    g_vol_pot           = vol_pot;
    g_uart              = uart;
    g_state             = MENU_STATE_IDLE;
    g_depth = 0;
    g_editing = false;
    g_cursor            = 0u;
    g_scroll            = 0u;
    g_oled_dirty        = true;
    g_next_oled_refresh = make_timeout_time_ms(250);
    g_next_uart_diag    = make_timeout_time_ms(2000);
    g_ui_initialized    = true;
    g_display = config_store_display();
    g_frame_valid = false;
    display_activity();
    display_poll();
}

void ui_menu_poll(void) {
    if (!g_ui_initialized) return;
    if (audio_engine_poll_control()) g_oled_dirty = true;
    if (g_enc) {
        const rotary_event_t ev = rotary_encoder_poll(g_enc);
        if (ev != ENC_EVENT_NONE) {
            const bool home_turn = g_state == MENU_STATE_IDLE &&
                                   (ev == ENC_EVENT_CW || ev == ENC_EVENT_CCW);
            const bool wake_only = g_frame_valid && g_shown.mode == OLED_WAVE && !home_turn;
            display_activity();
            if (!wake_only) handle_encoder_event(ev);
        }
    }
    if (g_vol_pot) {
        uint8_t step = 0u;
        if (volume_pot_poll(g_vol_pot, &step)) {
            display_activity();
            g_vol_dim_active = false;
            audio_engine_set_volume_step(step);
            g_oled_dirty = true;
        }
    }
    if (g_uart) {
        uart_cmd_t cmd;
        if (uart_parser_poll(g_uart, &cmd)) {
            switch (cmd.id) {
                case UART_CMD_NONE: case UART_CMD_UNKNOWN: case UART_CMD_HELP:
                case UART_CMD_STATUS: case UART_CMD_PERF: case UART_CMD_PINOUT:
                case UART_CMD_TARGET_LIST: case UART_CMD_TARGET_PINOUT: case UART_CMD_LOG:
                    break;
                case UART_CMD_POT_CAL:
                    if (cmd.arg.pot_op != 0u) display_activity();
                    break;
                default: display_activity(); break;
            }
            handle_uart_cmd(&cmd);
        }
    }
    display_poll();
    if (g_diag_enabled && time_reached(g_next_uart_diag)) {
        g_next_uart_diag = make_timeout_time_ms(2000);
        audio_engine_status_t st;
        audio_engine_get_status(&st);
        printf("[DFMax] %s | RX=%lu/%u | VCXO=%.2fppm | UR=%lu OR=%lu\n",
               st.rx_locked ? "LOCKED" : "WAIT",
               (unsigned long)st.dma_rx_level, (unsigned)st.dma_rx_capacity,
               (double)st.vcxo_trim_ppm,
               (unsigned long)st.dma_rx_underruns, (unsigned long)st.dma_rx_overruns);
    }
}
