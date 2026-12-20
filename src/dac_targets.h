/* SPDX-FileCopyrightText: 2026 Markus Weissenböck */
/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */

#ifndef DFMAX_DAC_TARGETS_H
#define DFMAX_DAC_TARGETS_H

/* ============================================================================
 * DFMax - Heritage Multibit / R-2R Target DAC Catalog & Spec Constraint Engine
 *
 * Pure const Flash (.rodata) catalog (0 B real-time SRAM) driving:
 *   - Vendor -> Chip Target selection on OLED & USART CLI
 *   - Strictly filtered Target Options (Interface, Topology, BCK, OC8x, DEM, MCLK)
 *   - Physics-based OSR/sample-rate/bit-depth clamping via dac_enforce_spec()
 *   - Deterministic mapping to physical PIO1 transport (dac_resolve_transport())
 * ============================================================================ */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include "dspmax_config.h"
#include "dac_pack.h"

/* Interface capability bits */
#define DAC_CAP_BUS_BB_RJ      (1u << 0)
#define DAC_CAP_BUS_TDA_SIM    (1u << 1)
#define DAC_CAP_BUS_TDA_STAG   (1u << 2)
#define DAC_CAP_BUS_I2S        (1u << 3)
#define DAC_CAP_BUS_LJ         (1u << 4)
#define DAC_CAP_BUS_RJ         (1u << 5)

/* Topology capability bits */
#define DAC_CAP_TOP_SE         (1u << 8)
#define DAC_CAP_TOP_SIM        (1u << 9)
#define DAC_CAP_TOP_BAL        (1u << 10)
#define DAC_CAP_TOP_STAG       (1u << 11)
#define DAC_CAP_TOP_STAG_BAL   (1u << 12)

/* Hardware feature & safety lock bits */
#define DAC_CAP_B32_OPT        (1u << 16) /* Optional 32-BCK frame (16-bit slots) */
#define DAC_CAP_DEM            (1u << 17) /* Supports external Dual DEM clock (GP10/11) */
#define DAC_CAP_OC_8X          (1u << 18) /* Unlocks 8x OC above 4x datasheet rating */
#define DAC_CAP_MCLK_REQ       (1u << 19) /* MCLK (GP13) mandatory for operation */

/* Adjustment mask returned by dac_enforce_spec() */
#define DAC_ADJ_TARGET         (1u << 0)
#define DAC_ADJ_BUS            (1u << 1)
#define DAC_ADJ_TOP            (1u << 2)
#define DAC_ADJ_BITS           (1u << 3)
#define DAC_ADJ_OSR            (1u << 4)
#define DAC_ADJ_MCLK           (1u << 5)
#define DAC_ADJ_DEM            (1u << 6)
#define DAC_ADJ_OC             (1u << 7)
#define DAC_ADJ_B32            (1u << 8)
#define DAC_ADJ_DITHER         (1u << 9)
#define DAC_ADJ_RATE_OVER      (1u << 10)

typedef struct {
    uint16_t       id;             /* dac_target_id_t */
    uint8_t        vendor;         /* dac_vendor_t */
    const char    *cli_name;       /* lowercase CLI identifier */
    const char    *oled_name;      /* <= 15 chars for 128px OLED */
    uint8_t        min_bits;       /* 14, 16, 18, 20, or 24 */
    uint8_t        native_bits;    /* 14, 16, 18, 20, or 24 */
    uint8_t        default_shaper; /* 0, 1, or 2 */
    uint8_t        default_bus;    /* dac_bus_fmt_t */
    uint8_t        default_top;    /* dac_topology_t */
    uint16_t       min_mclk_ratio; /* e.g. 32 for NPC 8x, 0 if optional/none */
    uint32_t       max_fs_std_hz;  /* datasheet max Fs_out */
    uint32_t       max_fs_oc_hz;   /* max Fs_out when TARGET_FLAG_OC8X set */
    uint32_t       max_bck_hz;     /* datasheet max BCK */
    uint32_t       cap_flags;      /* DAC_CAP_* bitmask */
} dac_target_desc_t;

static const char *const g_dac_vendor_names[DAC_VENDOR_COUNT] = {
    "Philips",
    "Burr-Brown",
    "Analog Dev",
    "NPC",
    "Other / R-2R"
};

static const char *const g_dac_vendor_cli[DAC_VENDOR_COUNT] = {
    "philips",
    "burrbrown",
    "ad",
    "npc",
    "other"
};

static const dac_target_desc_t g_dac_targets[DAC_TARGET_COUNT] = {
    /* --- Philips (8) --- */
    { DAC_TARGET_TDA1540,  DAC_VENDOR_PHILIPS, "tda1540",  "TDA1540",
      14u, 14u, 2u, DAC_BUS_TDA_SIM, DAC_TOP_SIM, 0u, 192000u, 384000u, 12500000u,
      DAC_CAP_BUS_TDA_SIM | DAC_CAP_TOP_SIM | DAC_CAP_TOP_BAL | DAC_CAP_DEM | DAC_CAP_OC_8X },
    { DAC_TARGET_TDA1541,  DAC_VENDOR_PHILIPS, "tda1541",  "TDA1541",
      14u, 16u, 2u, DAC_BUS_TDA_SIM, DAC_TOP_SIM, 0u, 192000u, 384000u, 12500000u,
      DAC_CAP_BUS_TDA_SIM | DAC_CAP_BUS_TDA_STAG | DAC_CAP_BUS_I2S |
      DAC_CAP_TOP_SIM | DAC_CAP_TOP_BAL | DAC_CAP_TOP_STAG | DAC_CAP_TOP_STAG_BAL | DAC_CAP_TOP_SE |
      DAC_CAP_B32_OPT | DAC_CAP_DEM | DAC_CAP_OC_8X },
    { DAC_TARGET_TDA1541A, DAC_VENDOR_PHILIPS, "tda1541a", "TDA1541A",
      14u, 16u, 2u, DAC_BUS_TDA_SIM, DAC_TOP_SIM, 0u, 192000u, 384000u, 12500000u,
      DAC_CAP_BUS_TDA_SIM | DAC_CAP_BUS_TDA_STAG | DAC_CAP_BUS_I2S |
      DAC_CAP_TOP_SIM | DAC_CAP_TOP_BAL | DAC_CAP_TOP_STAG | DAC_CAP_TOP_STAG_BAL | DAC_CAP_TOP_SE |
      DAC_CAP_B32_OPT | DAC_CAP_DEM | DAC_CAP_OC_8X },
    { DAC_TARGET_TDA1387,  DAC_VENDOR_PHILIPS, "tda1387",  "TDA1387",
      14u, 16u, 2u, DAC_BUS_I2S, DAC_TOP_BAL, 0u, 384000u, 384000u, 18400000u,
      DAC_CAP_BUS_I2S | DAC_CAP_BUS_TDA_STAG |
      DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL | DAC_CAP_TOP_STAG | DAC_CAP_TOP_STAG_BAL |
      DAC_CAP_B32_OPT },
    { DAC_TARGET_TDA1543,  DAC_VENDOR_PHILIPS, "tda1543",  "TDA1543",
      14u, 16u, 2u, DAC_BUS_I2S, DAC_TOP_SE, 0u, 192000u, 192000u, 9200000u,
      DAC_CAP_BUS_I2S | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL | DAC_CAP_B32_OPT },
    { DAC_TARGET_TDA1543A, DAC_VENDOR_PHILIPS, "tda1543a", "TDA1543A",
      14u, 16u, 2u, DAC_BUS_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 18400000u,
      DAC_CAP_BUS_RJ | DAC_CAP_TOP_SE | DAC_CAP_B32_OPT },
    { DAC_TARGET_TDA1545A, DAC_VENDOR_PHILIPS, "tda1545a", "TDA1545A",
      14u, 16u, 2u, DAC_BUS_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 18400000u,
      DAC_CAP_BUS_RJ | DAC_CAP_TOP_SE | DAC_CAP_B32_OPT },
    { DAC_TARGET_TDA1549,  DAC_VENDOR_PHILIPS, "tda1549",  "TDA1549",
      16u, 18u, 1u, DAC_BUS_RJ, DAC_TOP_SE, 0u, 192000u, 192000u, 9216000u,
      DAC_CAP_BUS_RJ | DAC_CAP_TOP_SE },

    /* --- Burr-Brown (8) --- */
    { DAC_TARGET_PCM56P,  DAC_VENDOR_BURRBROWN, "pcm56p",  "PCM56P",
      14u, 16u, 2u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_PCM58P,  DAC_VENDOR_BURRBROWN, "pcm58p",  "PCM58P",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_PCM61P,  DAC_VENDOR_BURRBROWN, "pcm61p",  "PCM61P",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_PCM63P,  DAC_VENDOR_BURRBROWN, "pcm63p",  "PCM63P",
      16u, 20u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_PCM1700, DAC_VENDOR_BURRBROWN, "pcm1700", "PCM1700",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_PCM1701, DAC_VENDOR_BURRBROWN, "pcm1701", "PCM1701",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_PCM1702, DAC_VENDOR_BURRBROWN, "pcm1702", "PCM1702",
      16u, 20u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_PCM1704, DAC_VENDOR_BURRBROWN, "pcm1704", "PCM1704",
      16u, 24u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },

    /* --- Analog Devices (7) --- */
    { DAC_TARGET_AD1851, DAC_VENDOR_ANALOG_DEV, "ad1851", "AD1851",
      14u, 16u, 2u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_AD1856, DAC_VENDOR_ANALOG_DEV, "ad1856", "AD1856",
      14u, 16u, 2u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_AD1860, DAC_VENDOR_ANALOG_DEV, "ad1860", "AD1860",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_AD1861, DAC_VENDOR_ANALOG_DEV, "ad1861", "AD1861",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_AD1862, DAC_VENDOR_ANALOG_DEV, "ad1862", "AD1862",
      16u, 20u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_AD1864, DAC_VENDOR_ANALOG_DEV, "ad1864", "AD1864",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_AD1865, DAC_VENDOR_ANALOG_DEV, "ad1865", "AD1865",
      16u, 18u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 20000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },

    /* --- NPC (3, HW-strapped 8x PCM DACs) --- */
    { DAC_TARGET_SM5861AP, DAC_VENDOR_NPC, "sm5861", "SM5861AP",
      16u, 18u, 1u, DAC_BUS_RJ, DAC_TOP_SE, 32u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_RJ | DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_MCLK_REQ },
    { DAC_TARGET_SM5864AP, DAC_VENDOR_NPC, "sm5864", "SM5864AP",
      16u, 20u, 1u, DAC_BUS_RJ, DAC_TOP_SE, 32u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_RJ | DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_MCLK_REQ },
    { DAC_TARGET_SM5865CM, DAC_VENDOR_NPC, "sm5865", "SM5865CM",
      16u, 24u, 0u, DAC_BUS_RJ, DAC_TOP_SE, 32u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_RJ | DAC_CAP_BUS_LJ | DAC_CAP_BUS_BB_RJ |
      DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL | DAC_CAP_MCLK_REQ },

    /* --- Other / Discrete R-2R (4) --- */
    { DAC_TARGET_D20400A, DAC_VENDOR_OTHER, "d20400a", "D20400A",
      16u, 20u, 1u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL },
    { DAC_TARGET_LC78815, DAC_VENDOR_OTHER, "lc78815", "LC78815",
      14u, 16u, 2u, DAC_BUS_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 18400000u,
      DAC_CAP_BUS_RJ | DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE | DAC_CAP_B32_OPT },
    { DAC_TARGET_UPD6376, DAC_VENDOR_OTHER, "upd6376", "uPD6376",
      14u, 16u, 2u, DAC_BUS_BB_RJ, DAC_TOP_SE, 0u, 384000u, 384000u, 10000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_TOP_SE },
    { DAC_TARGET_GENERIC, DAC_VENDOR_OTHER, "generic", "Generic R-2R",
      14u, 24u, 1u, DAC_BUS_I2S, DAC_TOP_SE, 0u, 384000u, 384000u, 25000000u,
      DAC_CAP_BUS_BB_RJ | DAC_CAP_BUS_I2S | DAC_CAP_BUS_LJ | DAC_CAP_BUS_RJ |
      DAC_CAP_TOP_SE | DAC_CAP_TOP_BAL | DAC_CAP_B32_OPT }
};

static inline const dac_target_desc_t *dac_target_find(uint16_t id) {
    if (id < (uint16_t)DAC_TARGET_COUNT) {
        return &g_dac_targets[id];
    }
    return &g_dac_targets[DAC_TARGET_PCM1704];
}

static inline const char *dac_vendor_name(uint8_t vendor) {
    if (vendor < (uint8_t)DAC_VENDOR_COUNT) return g_dac_vendor_names[vendor];
    return "Other";
}

static inline const char *dac_bus_short(uint8_t bus) {
    switch ((dac_bus_fmt_t)bus) {
        case DAC_BUS_BB_RJ:    return "BB-RJ";
        case DAC_BUS_TDA_SIM:  return "SIM OB";
        case DAC_BUS_TDA_STAG: return "STAG";
        case DAC_BUS_I2S:      return "I2S";
        case DAC_BUS_LJ:       return "LJ";
        case DAC_BUS_RJ:       return "RJ";
        default:               return "BB-RJ";
    }
}

static inline const char *dac_top_short(uint8_t top) {
    switch ((dac_topology_t)top) {
        case DAC_TOP_SE:       return "Normal";
        case DAC_TOP_SIM:      return "SIM";
        case DAC_TOP_BAL:      return "Balanced";
        case DAC_TOP_STAG:     return "Stag";
        case DAC_TOP_STAG_BAL: return "Stag Bal";
        default:               return "Normal";
    }
}

static inline uint8_t dac_vendor_count_targets(uint8_t vendor) {
    uint8_t n = 0u;
    for (uint32_t i = 0u; i < DAC_TARGET_COUNT; ++i) {
        if (g_dac_targets[i].vendor == vendor) ++n;
    }
    return n;
}

static inline const dac_target_desc_t *dac_vendor_target_at(uint8_t vendor, uint8_t idx) {
    uint8_t n = 0u;
    for (uint32_t i = 0u; i < DAC_TARGET_COUNT; ++i) {
        if (g_dac_targets[i].vendor == vendor) {
            if (n == idx) return &g_dac_targets[i];
            ++n;
        }
    }
    return NULL;
}

static inline const dac_target_desc_t *dac_target_find_by_cli(const char *name) {
    if (!name || !name[0]) return NULL;
    char low[24];
    size_t i = 0u;
    for (; i < sizeof(low) - 1u && name[i] != '\0'; ++i) {
        low[i] = (char)tolower((unsigned char)name[i]);
    }
    low[i] = '\0';
    for (uint32_t t = 0u; t < DAC_TARGET_COUNT; ++t) {
        if (strcmp(g_dac_targets[t].cli_name, low) == 0) {
            return &g_dac_targets[t];
        }
    }
    return NULL;
}

static inline uint32_t dac_bus_cap_bit(uint8_t bus) {
    switch ((dac_bus_fmt_t)bus) {
        case DAC_BUS_BB_RJ:    return DAC_CAP_BUS_BB_RJ;
        case DAC_BUS_TDA_SIM:  return DAC_CAP_BUS_TDA_SIM;
        case DAC_BUS_TDA_STAG: return DAC_CAP_BUS_TDA_STAG;
        case DAC_BUS_I2S:      return DAC_CAP_BUS_I2S;
        case DAC_BUS_LJ:       return DAC_CAP_BUS_LJ;
        case DAC_BUS_RJ:       return DAC_CAP_BUS_RJ;
        default:               return 0u;
    }
}

static inline bool dac_is_interface_allowed(const dac_target_desc_t *d, uint8_t bus) {
    if (!d) return false;
    return (d->cap_flags & dac_bus_cap_bit(bus)) != 0u;
}

static inline uint8_t dac_count_interfaces(const dac_target_desc_t *d) {
    uint8_t n = 0u;
    for (uint8_t b = 0u; b <= (uint8_t)DAC_BUS_RJ; ++b) {
        if (dac_is_interface_allowed(d, b)) ++n;
    }
    return n;
}

static inline bool dac_is_topology_allowed(const dac_target_desc_t *d, uint8_t bus, uint8_t top) {
    if (!d) return false;
    switch ((dac_bus_fmt_t)bus) {
        case DAC_BUS_TDA_SIM:
            if (top == DAC_TOP_SIM) return (d->cap_flags & DAC_CAP_TOP_SIM) != 0u;
            if (top == DAC_TOP_BAL) return (d->cap_flags & DAC_CAP_TOP_BAL) != 0u;
            return false;
        case DAC_BUS_TDA_STAG:
            if (top == DAC_TOP_STAG)     return (d->cap_flags & DAC_CAP_TOP_STAG) != 0u;
            if (top == DAC_TOP_STAG_BAL) return (d->cap_flags & DAC_CAP_TOP_STAG_BAL) != 0u;
            return false;
        case DAC_BUS_BB_RJ:
            if (top == DAC_TOP_SE)  return (d->cap_flags & DAC_CAP_TOP_SE) != 0u;
            if (top == DAC_TOP_BAL) return (d->cap_flags & DAC_CAP_TOP_BAL) != 0u;
            return false;
        case DAC_BUS_I2S:
        case DAC_BUS_LJ:
        case DAC_BUS_RJ:
            if (top == DAC_TOP_SE)       return (d->cap_flags & DAC_CAP_TOP_SE) != 0u;
            if (top == DAC_TOP_BAL)      return (d->cap_flags & DAC_CAP_TOP_BAL) != 0u;
            if (bus == DAC_BUS_I2S && top == DAC_TOP_STAG)
                return (d->cap_flags & DAC_CAP_TOP_STAG) != 0u;
            if (bus == DAC_BUS_I2S && top == DAC_TOP_STAG_BAL)
                return (d->cap_flags & DAC_CAP_TOP_STAG_BAL) != 0u;
            return false;
        default:
            return false;
    }
}

static inline uint8_t dac_default_top_for_bus(const dac_target_desc_t *d, uint8_t bus) {
    if (dac_is_topology_allowed(d, bus, d->default_top)) return d->default_top;
    if (bus == DAC_BUS_TDA_STAG && dac_is_topology_allowed(d, bus, DAC_TOP_STAG)) return DAC_TOP_STAG;
    if (bus == DAC_BUS_TDA_SIM && dac_is_topology_allowed(d, bus, DAC_TOP_SIM)) return DAC_TOP_SIM;
    for (uint8_t t = 0u; t <= (uint8_t)DAC_TOP_STAG_BAL; ++t) {
        if (dac_is_topology_allowed(d, bus, t)) return t;
    }
    return d->default_top;
}

static inline uint8_t dac_count_topologies(const dac_target_desc_t *d, uint8_t bus) {
    uint8_t n = 0u;
    for (uint8_t t = 0u; t <= (uint8_t)DAC_TOP_STAG_BAL; ++t) {
        if (dac_is_topology_allowed(d, bus, t)) ++n;
    }
    return n;
}

static inline bool dac_is_bits_allowed(const dac_target_desc_t *d, uint8_t bits) {
    if (!d) return false;
    if (bits != 14u && bits != 16u && bits != 18u && bits != 20u && bits != 24u) return false;
    return (bits >= d->min_bits) && (bits <= d->native_bits);
}

static inline dac_tx_transport_t dac_resolve_transport(const dspmax_runtime_config_t *cfg) {
    const uint8_t bus   = cfg->target_bus_fmt;
    const uint8_t top   = cfg->target_topology;
    const bool    b32   = (cfg->target_flags & TARGET_FLAG_B32) != 0u;
    const bool    is_bal = (top == DAC_TOP_BAL);

    if (top == DAC_TOP_STAG_BAL) return TX_TDA_STAG_BAL;
    if (top == DAC_TOP_STAG || bus == DAC_BUS_TDA_STAG) return TX_TDA_STAG;

    switch ((dac_bus_fmt_t)bus) {
        case DAC_BUS_BB_RJ:
            return is_bal ? TX_BB_RJ_BAL : TX_BB_RJ;
        case DAC_BUS_TDA_SIM:
            return is_bal ? TX_TDA_SIM_BAL : TX_TDA_SIM;
        case DAC_BUS_I2S:
            if (is_bal) {
                if (cfg->target_dac_id == DAC_TARGET_TDA1387) return TX_TDA1387_BAL;
                return TX_STD_I2S_64_BAL;
            }
            return b32 ? TX_STD_I2S_32 : TX_STD_I2S_64;
        case DAC_BUS_LJ:
            return is_bal ? TX_STD_LJ_64_BAL : TX_STD_LJ_64;
        case DAC_BUS_RJ:
            if (cfg->target_dac_id == DAC_TARGET_TDA1549) return TX_STD_RJ_48;
            if (is_bal) return TX_STD_RJ_64_BAL;
            return b32 ? TX_STD_RJ_32 : TX_STD_RJ_64;
        default:
            return TX_BB_RJ;
    }
}

static inline bool dac_can_select_b32(const dac_target_desc_t *d, uint8_t bus, uint8_t top) {
    return (d->cap_flags & DAC_CAP_B32_OPT) && top == DAC_TOP_SE &&
           (bus == DAC_BUS_I2S || bus == DAC_BUS_RJ);
}

/* Quantizer precision can be lower than the DAC input register width.
 * Generic R-2R has a selectable width. BB PIO always shifts at least 16. */
static inline uint8_t dac_wire_bits(const dac_target_desc_t *d, uint8_t bus, uint8_t bits) {
    if (d->id != DAC_TARGET_GENERIC) return d->native_bits;
    return bus == DAC_BUS_BB_RJ && bits < 16u ? 16u : bits;
}

/* Check peak BCK during shifting, including frames with a latch gap. */
static inline uint8_t dac_effective_bck_per_sample(const dac_target_desc_t *d,
                                                   uint8_t bus, uint8_t top,
                                                   uint8_t flags, uint8_t bits) {
    const dspmax_runtime_config_t cfg = {
        .target_dac_id = d->id, .target_bus_fmt = bus, .target_topology = top,
        .target_flags = dac_can_select_b32(d, bus, top) ? flags : 0u
    };
    return dac_transport_cycles_per_sample(dac_resolve_transport(&cfg), dac_wire_bits(d, bus, bits)) / 2u;
}

static inline bool dac_is_osr_allowed(const dac_target_desc_t *d,
                                      uint8_t bus, uint8_t top,
                                      uint8_t flags, uint8_t bits,
                                      uint32_t fs_hz, uint8_t osr) {
    if (!d || fs_hz == 0u) return false;
    if (osr != DSPMAX_OSR_1X && osr != DSPMAX_OSR_2X &&
        osr != DSPMAX_OSR_4X && osr != DSPMAX_OSR_8X) return false;

    const uint64_t fs_out = (uint64_t)fs_hz * (uint32_t)osr;
    const bool oc_on = ((flags & TARGET_FLAG_OC8X) != 0u) && ((d->cap_flags & DAC_CAP_OC_8X) != 0u);
    const uint32_t max_fs = oc_on ? d->max_fs_oc_hz : d->max_fs_std_hz;
    if (fs_out > max_fs) return false;

    const uint32_t bck = (uint32_t)dac_effective_bck_per_sample(d, bus, top, flags, bits);
    /* Retain the original overclock ceiling only with explicit OC8X. */
    const uint32_t limit = (d->id == DAC_TARGET_TDA1541A && !oc_on)
                               ? 6400000u : d->max_bck_hz;
    if (fs_out * bck > limit) return false;

    if ((d->cap_flags & DAC_CAP_MCLK_REQ) != 0u && d->min_mclk_ratio > 0u) {
        const uint32_t mclk_hz = ((fs_hz % 44100u) == 0u) ? 11289600u : 12288000u;
        if ((mclk_hz / fs_out) < (uint32_t)d->min_mclk_ratio) return false;
    }
    return true;
}

static inline uint8_t dac_max_osr_for_cfg(const dspmax_runtime_config_t *cfg) {
    const dac_target_desc_t *d = dac_target_find(cfg->target_dac_id);
    const uint8_t cands[4] = { 8u, 4u, 2u, 1u };
    for (uint32_t i = 0u; i < 4u; ++i) {
        if (dac_is_osr_allowed(d, cfg->target_bus_fmt, cfg->target_topology,
                               cfg->target_flags, cfg->output_bits,
                               cfg->sample_rate_hz, cands[i])) {
            return cands[i];
        }
    }
    return 1u;
}

static inline dspmax_dac_mode_t dac_sync_legacy_mode(const dspmax_runtime_config_t *cfg) {
    const uint8_t bus = cfg->target_bus_fmt;
    const uint8_t top = cfg->target_topology;
    if (top == DAC_TOP_STAG || top == DAC_TOP_STAG_BAL) return DSPMAX_DAC_TDA1541_STAG;
    if (bus == DAC_BUS_TDA_SIM) {
        if (cfg->target_dac_id == DAC_TARGET_TDA1540) return DSPMAX_DAC_TDA1540;
        return (top == DAC_TOP_BAL) ? DSPMAX_DAC_TDA1541_SIM_BAL : DSPMAX_DAC_TDA1541_SIM;
    }
    if (cfg->target_dac_id == DAC_TARGET_TDA1387 && top == DAC_TOP_BAL) {
        return DSPMAX_DAC_TDA1387_BAL;
    }
    if (cfg->output_bits >= 24u) return DSPMAX_DAC_BURRBROWN_24;
    if (cfg->output_bits >= 20u) return DSPMAX_DAC_BURRBROWN_20;
    if (cfg->output_bits >= 18u) return DSPMAX_DAC_BURRBROWN_18;
    return DSPMAX_DAC_BURRBROWN_16;
}

static inline uint32_t dac_enforce_spec(dspmax_runtime_config_t *cfg) {
    uint32_t adj = 0u;
    if (!cfg) return adj;

    if (cfg->target_dac_id >= (uint16_t)DAC_TARGET_COUNT) {
        cfg->target_dac_id = DAC_TARGET_PCM1704;
        adj |= DAC_ADJ_TARGET;
    }
    const dac_target_desc_t *d = &g_dac_targets[cfg->target_dac_id];

    if (!dac_is_interface_allowed(d, cfg->target_bus_fmt)) {
        cfg->target_bus_fmt = d->default_bus;
        adj |= DAC_ADJ_BUS;
    }
    if (!dac_is_topology_allowed(d, cfg->target_bus_fmt, cfg->target_topology)) {
        cfg->target_topology = dac_default_top_for_bus(d, cfg->target_bus_fmt);
        adj |= DAC_ADJ_TOP;
    }
    if ((cfg->target_flags & TARGET_FLAG_OC8X) != 0u && (d->cap_flags & DAC_CAP_OC_8X) == 0u) {
        cfg->target_flags &= (uint8_t)~TARGET_FLAG_OC8X;
        adj |= DAC_ADJ_OC;
    }
    if ((cfg->target_flags & TARGET_FLAG_B32) != 0u &&
        !dac_can_select_b32(d, cfg->target_bus_fmt, cfg->target_topology)) {
        cfg->target_flags &= (uint8_t)~TARGET_FLAG_B32;
        adj |= DAC_ADJ_B32;
    }
    if (!dac_is_bits_allowed(d, cfg->output_bits)) {
        cfg->output_bits = d->native_bits;
        adj |= DAC_ADJ_BITS;
    }
    if ((cfg->target_flags & TARGET_FLAG_B32) != 0u && cfg->output_bits > 16u) {
        cfg->output_bits = 16u;
        adj |= DAC_ADJ_BITS;
    }
    if ((d->cap_flags & DAC_CAP_MCLK_REQ) != 0u && !cfg->mclk_out_enabled) {
        cfg->mclk_out_enabled = true;
        adj |= DAC_ADJ_MCLK;
    }
    if ((d->cap_flags & DAC_CAP_DEM) == 0u &&
        (cfg->dem_mode != DSPMAX_DEM_OFF || cfg->dem_spread != DSPMAX_DEM_SPREAD_OFF)) {
        cfg->dem_mode   = DSPMAX_DEM_OFF;
        cfg->dem_spread = DSPMAX_DEM_SPREAD_OFF;
        adj |= DAC_ADJ_DEM;
    }
    if (cfg->shaper_order == DSPMAX_SHAPER_2ND && !cfg->dither_enabled) {
        cfg->dither_enabled = true;
        adj |= DAC_ADJ_DITHER;
    }

    /* Keep a legal 1x path for high-rate single-ended inputs. */
    if (cfg->output_bits <= 16u && dac_can_select_b32(d, cfg->target_bus_fmt, cfg->target_topology) &&
        !(cfg->target_flags & TARGET_FLAG_B32) &&
        !dac_is_osr_allowed(d, cfg->target_bus_fmt, cfg->target_topology, cfg->target_flags,
                            cfg->output_bits, cfg->sample_rate_hz, 1u) &&
        dac_is_osr_allowed(d, cfg->target_bus_fmt, cfg->target_topology, cfg->target_flags | TARGET_FLAG_B32,
                           cfg->output_bits, cfg->sample_rate_hz, 1u)) {
        cfg->target_flags |= TARGET_FLAG_B32;
        adj |= DAC_ADJ_B32;
    }
    const uint8_t max_osr = dac_max_osr_for_cfg(cfg);
    if (cfg->osr_factor > max_osr ||
        (cfg->osr_factor != 1u && cfg->osr_factor != 2u &&
         cfg->osr_factor != 4u && cfg->osr_factor != 8u)) {
        cfg->osr_factor = max_osr;
        adj |= DAC_ADJ_OSR;
    }
    if (!dac_is_osr_allowed(d, cfg->target_bus_fmt, cfg->target_topology,
                            cfg->target_flags, cfg->output_bits,
                            cfg->sample_rate_hz, cfg->osr_factor)) {
        adj |= DAC_ADJ_RATE_OVER;
    }

    cfg->dac_mode = dac_sync_legacy_mode(cfg);
    return adj;
}

static inline uint32_t dac_apply_target_defaults(dspmax_runtime_config_t *cfg, uint16_t id) {
    if (!cfg) return 0u;
    const dac_target_desc_t *d = dac_target_find(id);
    cfg->target_dac_id    = d->id;
    cfg->target_bus_fmt   = d->default_bus;
    cfg->target_topology  = d->default_top;
    cfg->target_flags     = 0u;
    cfg->output_bits      = d->native_bits;
    cfg->shaper_order     = d->default_shaper;
    cfg->dither_enabled   = (d->default_shaper >= DSPMAX_SHAPER_2ND) ? true : cfg->dither_enabled;
    cfg->mclk_out_enabled = ((d->cap_flags & DAC_CAP_MCLK_REQ) != 0u);
    if ((d->cap_flags & DAC_CAP_DEM) == 0u) {
        cfg->dem_mode   = DSPMAX_DEM_OFF;
        cfg->dem_spread = DSPMAX_DEM_SPREAD_OFF;
    }
    cfg->osr_factor = dac_max_osr_for_cfg(cfg);
    return dac_enforce_spec(cfg);
}

static inline void dac_migrate_legacy_mode(dspmax_runtime_config_t *cfg) {
    if (!cfg) return;
    switch (cfg->dac_mode) {
        case DSPMAX_DAC_BURRBROWN_24:    cfg->target_dac_id = DAC_TARGET_PCM1704;  cfg->target_bus_fmt = DAC_BUS_BB_RJ;    cfg->target_topology = DAC_TOP_SE;   break;
        case DSPMAX_DAC_BURRBROWN_20:    cfg->target_dac_id = DAC_TARGET_PCM1702;  cfg->target_bus_fmt = DAC_BUS_BB_RJ;    cfg->target_topology = DAC_TOP_SE;   break;
        case DSPMAX_DAC_BURRBROWN_18:    cfg->target_dac_id = DAC_TARGET_AD1865;   cfg->target_bus_fmt = DAC_BUS_BB_RJ;    cfg->target_topology = DAC_TOP_SE;   break;
        case DSPMAX_DAC_BURRBROWN_16:    cfg->target_dac_id = DAC_TARGET_PCM56P;   cfg->target_bus_fmt = DAC_BUS_BB_RJ;    cfg->target_topology = DAC_TOP_SE;   break;
        case DSPMAX_DAC_TDA1387_BAL:     cfg->target_dac_id = DAC_TARGET_TDA1387;  cfg->target_bus_fmt = DAC_BUS_I2S;      cfg->target_topology = DAC_TOP_BAL;  break;
        case DSPMAX_DAC_TDA1541_SIM:     cfg->target_dac_id = DAC_TARGET_TDA1541A; cfg->target_bus_fmt = DAC_BUS_TDA_SIM;  cfg->target_topology = DAC_TOP_SIM;  break;
        case DSPMAX_DAC_TDA1541_SIM_BAL: cfg->target_dac_id = DAC_TARGET_TDA1541A; cfg->target_bus_fmt = DAC_BUS_TDA_SIM;  cfg->target_topology = DAC_TOP_BAL;  break;
        case DSPMAX_DAC_TDA1540:         cfg->target_dac_id = DAC_TARGET_TDA1540;  cfg->target_bus_fmt = DAC_BUS_TDA_SIM;  cfg->target_topology = DAC_TOP_SIM;  break;
        case DSPMAX_DAC_TDA1541_STAG:    cfg->target_dac_id = DAC_TARGET_TDA1541A; cfg->target_bus_fmt = DAC_BUS_TDA_STAG; cfg->target_topology = DAC_TOP_STAG; break;
        default:                         cfg->target_dac_id = DAC_TARGET_PCM1704;  cfg->target_bus_fmt = DAC_BUS_BB_RJ;    cfg->target_topology = DAC_TOP_SE;   break;
    }
    (void)dac_enforce_spec(cfg);
}

#endif /* DFMAX_DAC_TARGETS_H */
