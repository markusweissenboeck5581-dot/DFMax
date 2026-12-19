/* SPDX-FileCopyrightText: 2026 Markus Weissenböck */
/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "dac_targets.h"

int main(void) {
    assert(DAC_TARGET_COUNT == 30);

    /* 1. Validate every catalog entry */
    for (uint32_t i = 0; i < DAC_TARGET_COUNT; ++i) {
        const dac_target_desc_t *d = &g_dac_targets[i];
        assert(d->id == i);
        assert(d->vendor < DAC_VENDOR_COUNT);
        assert(d->cli_name != NULL && strlen(d->cli_name) > 0);
        assert(d->oled_name != NULL && strlen(d->oled_name) > 0 && strlen(d->oled_name) <= 15);
        assert(dac_target_find_by_cli(d->cli_name) == d);
        assert(d->min_bits >= 14 && d->min_bits <= d->native_bits && d->native_bits <= 24);
        assert(d->default_shaper <= 2);
        assert(dac_is_interface_allowed(d, d->default_bus));
        assert(dac_is_topology_allowed(d, d->default_bus, d->default_top));
        assert(d->max_fs_std_hz >= 48000u && d->max_fs_oc_hz >= d->max_fs_std_hz);

        /* Ensure unique CLI names */
        for (uint32_t j = i + 1; j < DAC_TARGET_COUNT; ++j) {
            assert(strcmp(d->cli_name, g_dac_targets[j].cli_name) != 0);
        }

        /* Validate spec enforcement across all 6 rates & 4 OSRs */
        const uint32_t rates[6] = {44100u, 48000u, 88200u, 96000u, 176400u, 192000u};
        for (uint32_t r = 0; r < 6; ++r) {
            dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
            cfg.sample_rate_hz = rates[r];
            (void)dac_apply_target_defaults(&cfg, d->id);
            assert(cfg.target_dac_id == d->id);
            assert(cfg.output_bits == d->native_bits);
            assert(cfg.shaper_order == d->default_shaper);
            if (d->cap_flags & DAC_CAP_MCLK_REQ) assert(cfg.mclk_out_enabled);
            if (!(d->cap_flags & DAC_CAP_DEM)) assert(cfg.dem_mode == DSPMAX_DEM_OFF);
            assert(dac_is_osr_allowed(d, cfg.target_bus_fmt, cfg.target_topology,
                                      cfg.target_flags, cfg.output_bits,
                                      cfg.sample_rate_hz, cfg.osr_factor));
        }
    }

    /* 2. DEM lock check: TDA1541A allows DEM, PCM1704 forces it OFF */
    {
        dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
        (void)dac_apply_target_defaults(&cfg, DAC_TARGET_TDA1541A);
        cfg.dem_mode = DSPMAX_DEM_3X;
        cfg.dem_spread = DSPMAX_DEM_SPREAD_SIN;
        assert(dac_enforce_spec(&cfg) == 0u);
        assert(cfg.dem_mode == DSPMAX_DEM_3X);

        (void)dac_apply_target_defaults(&cfg, DAC_TARGET_PCM1704);
        assert(cfg.dem_mode == DSPMAX_DEM_OFF && cfg.dem_spread == DSPMAX_DEM_SPREAD_OFF);
        cfg.dem_mode = DSPMAX_DEM_1X;
        assert((dac_enforce_spec(&cfg) & DAC_ADJ_DEM) != 0u);
        assert(cfg.dem_mode == DSPMAX_DEM_OFF);
    }

    /* 3. TDA1541A Staggered Balanced & 8x Overclock check */
    {
        dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
        cfg.sample_rate_hz = 44100u;
        (void)dac_apply_target_defaults(&cfg, DAC_TARGET_TDA1541A);
        assert(cfg.osr_factor == 4u); /* 4x datasheet max without OC8x */
        cfg.target_flags |= TARGET_FLAG_OC8X;
        cfg.osr_factor = 8u;
        assert(dac_enforce_spec(&cfg) == 0u);
        assert(cfg.osr_factor == 8u);

        cfg.target_bus_fmt = DAC_BUS_TDA_STAG;
        cfg.target_topology = DAC_TOP_STAG_BAL;
        assert(dac_enforce_spec(&cfg) == 0u);
        assert(dac_resolve_transport(&cfg) == TX_TDA_STAG_BAL);
        assert(dac_transport_uses_inv_sm1(TX_TDA_STAG_BAL));
    }

    /* 4. Balanced Burr-Brown (PCM1704) & MCLK lock (SM5865CM) */
    {
        dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
        (void)dac_apply_target_defaults(&cfg, DAC_TARGET_PCM1704);
        cfg.target_topology = DAC_TOP_BAL;
        assert(dac_enforce_spec(&cfg) == 0u);
        assert(dac_resolve_transport(&cfg) == TX_BB_RJ_BAL);
        assert(dac_transport_uses_inv_sm1(TX_BB_RJ_BAL));

        (void)dac_apply_target_defaults(&cfg, DAC_TARGET_SM5865CM);
        assert(cfg.mclk_out_enabled);
        cfg.mclk_out_enabled = false;
        assert((dac_enforce_spec(&cfg) & DAC_ADJ_MCLK) != 0u);
        assert(cfg.mclk_out_enabled);
    }

    /* 5. Legacy mode migration */
    for (unsigned m = 0; m < 9; ++m) {
        dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
        cfg.dac_mode = (dspmax_dac_mode_t)m;
        dac_migrate_legacy_mode(&cfg);
        assert(cfg.target_dac_id < DAC_TARGET_COUNT);
    }

    /* 6. Vendor counts sum to total */
    uint32_t total = 0;
    for (uint8_t v = 0; v < DAC_VENDOR_COUNT; ++v) {
        total += dac_vendor_count_targets(v);
    }
    assert(total == DAC_TARGET_COUNT);

    puts("PASS: 30 Multibit DAC targets, spec engine, DEM/MCLK locks, STAG_BAL and migration");
    return 0;
}
