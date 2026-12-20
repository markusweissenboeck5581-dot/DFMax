/* SPDX-FileCopyrightText: 2026 Markus Weissenböck */
/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */

#ifndef DSPMAX_DAC_PACK_H
#define DSPMAX_DAC_PACK_H

#include "pico.h"
#include "dspmax_config.h"

/* Physical PIO1 TX transports shared across all Multibit / R-2R & PCM targets */
typedef enum {
    TX_BB_RJ = 0,       /* Simultaneous 2-wire Burr-Brown / AD RJ (GP6 DL, GP7 DR) */
    TX_BB_RJ_BAL,       /* 4-wire Dual-Mono Balanced BB/AD RJ (+GP26 !DL, GP27 !DR) */
    TX_TDA_SIM,         /* Simultaneous 2-wire Philips Offset Binary (TDA1540/1541/A) */
    TX_TDA_SIM_BAL,     /* 4-wire Dual-Mono Balanced Philips OB (+GP26 !DL, GP27 !DR) */
    TX_TDA_STAG,        /* 2-wire Sony CXD1244S Staggered 8Fs (TDA1541/A) */
    TX_TDA_STAG_BAL,    /* 4-wire Staggered Balanced 8Fs (+GP26 !DL, GP27 !DR) */
    TX_TDA1387_BAL,     /* 2-wire Dual-Mono Balanced I2S (+L/!L GP6, +R/!R GP7, 32-BCK) */
    TX_STD_I2S_32,      /* 1-wire Philips I2S 32-BCK (16-bit slots, GP6) */
    TX_STD_I2S_64,      /* 1-wire Philips I2S 64-BCK (32-bit slots, GP6) */
    TX_STD_I2S_64_BAL,  /* 2-wire Dual-Mono Balanced I2S 64-BCK (+L/!L GP6, +R/!R GP7) */
    TX_STD_LJ_64,       /* 1-wire Left-Justified 64-BCK (GP6) */
    TX_STD_LJ_64_BAL,   /* 2-wire Dual-Mono Balanced LJ 64-BCK */
    TX_STD_RJ_32,       /* 1-wire Right-Justified 32-BCK (16-bit slots, GP6) */
    TX_STD_RJ_64,       /* 1-wire Right-Justified 64-BCK (16..24-bit right-aligned, GP6) */
    TX_STD_RJ_48,       /* TDA1549, two 24-bit slots */
    TX_STD_RJ_64_BAL    /* 2-wire Dual-Mono Balanced RJ 64-BCK */
} dac_tx_transport_t;

static inline bool dac_transport_uses_inv_sm1(dac_tx_transport_t t) {
    return (t == TX_BB_RJ_BAL || t == TX_TDA_SIM_BAL || t == TX_TDA_STAG_BAL);
}

static inline uint32_t dac_transport_cycles_per_sample(dac_tx_transport_t t, uint8_t bits) {
    switch (t) {
        case TX_BB_RJ:
        case TX_BB_RJ_BAL:      return (bits >= 20u) ? 60u : 40u;
        case TX_TDA_SIM:
        case TX_TDA_SIM_BAL:    return (bits >= 16u) ? 40u : 32u;
        case TX_TDA_STAG:
        case TX_TDA_STAG_BAL:   return 32u;
        case TX_TDA1387_BAL:
        case TX_STD_I2S_32:
        case TX_STD_RJ_32:      return 64u;
        case TX_STD_RJ_48:      return 96u;
        case TX_STD_I2S_64:
        case TX_STD_I2S_64_BAL:
        case TX_STD_LJ_64:
        case TX_STD_LJ_64_BAL:
        case TX_STD_RJ_64:
        case TX_STD_RJ_64_BAL:  return 128u;
        default:                return 60u;
    }
}

static inline uint32_t dac_transport_bits_per_sample(dac_tx_transport_t t, uint8_t bits) {
    switch (t) {
        case TX_BB_RJ:
        case TX_BB_RJ_BAL:      return (bits >= 20u) ? ((bits >= 24u) ? 48u : 40u)
                                                     : ((bits >= 18u) ? 36u : 32u);
        case TX_TDA_SIM:
        case TX_TDA_SIM_BAL:    return (bits >= 16u) ? 32u : 28u;
        case TX_TDA_STAG:
        case TX_TDA_STAG_BAL:
        case TX_STD_I2S_32:
        case TX_STD_RJ_32:      return 32u;
        case TX_STD_RJ_48:      return 48u;
        case TX_TDA1387_BAL:
        case TX_STD_I2S_64:
        case TX_STD_LJ_64:
        case TX_STD_RJ_64:      return 64u;
        case TX_STD_I2S_64_BAL:
        case TX_STD_LJ_64_BAL:
        case TX_STD_RJ_64_BAL:  return 128u;
        default:                return 48u;
    }
}

static inline uint32_t dac_transport_tx_block_words(dac_tx_transport_t t, uint8_t bits, uint32_t osr_samples) {
    return (osr_samples * dac_transport_bits_per_sample(t, bits)) / 32u;
}

static inline uint32_t dac_mode_tx_block_words(dspmax_dac_mode_t mode, uint32_t osr_samples) {
    uint32_t bits_per_sample;
    switch (mode) {
        case DSPMAX_DAC_BURRBROWN_24:    bits_per_sample = 48u; break;
        case DSPMAX_DAC_BURRBROWN_20:    bits_per_sample = 40u; break;
        case DSPMAX_DAC_BURRBROWN_18:    bits_per_sample = 36u; break;
        case DSPMAX_DAC_TDA1387_BAL:     bits_per_sample = 64u; break;
        case DSPMAX_DAC_TDA1540:         bits_per_sample = 28u; break;
        default:                         bits_per_sample = 32u; break;
    }
    return (osr_samples * bits_per_sample) / 32u;
}

/* ============================================================================
 * Fast Morton bit-interleaving & MSB-first bitstream packer (RAM-resident)
 * ============================================================================ */
static uint16_t g_spread8[256];

static inline void dac_pack_init(void) {
    for (uint32_t i = 0; i < 256u; ++i) {
        uint32_t x = i;
        x = (x | (x << 4)) & 0x0F0Fu;
        x = (x | (x << 2)) & 0x3333u;
        g_spread8[i] = (uint16_t)((x | (x << 1)) & 0x5555u);
    }
}

static inline uint32_t __not_in_flash_func(spread16)(uint32_t x) {
    return g_spread8[x & 255u] | ((uint32_t)g_spread8[(x >> 8) & 255u] << 16);
}

static inline int32_t __not_in_flash_func(apply_phase)(int32_t s, bool invert) {
    if (!invert) return s;
    /* Safe negation for 24-bit signed audio (avoids INT32_MIN overflow) */
    if (s == (-2147483647 - 1)) return 2147483647;
    return -s;
}

typedef struct {
    uint32_t *out;
    uint32_t  idx;
    uint64_t  acc;
    uint32_t  bits;
} bitwriter_t;

static inline void __not_in_flash_func(bw_push)(bitwriter_t *bw, uint32_t val, uint32_t nbits) {
    bw->acc   = (bw->acc << nbits) | ((uint64_t)val & ((1ULL << nbits) - 1ULL));
    bw->bits += nbits;
    if (bw->bits >= 32u) {
        bw->bits -= 32u;
        bw->out[bw->idx++] = (uint32_t)(bw->acc >> bw->bits);
    }
}

static inline uint32_t __not_in_flash_func(slot_word_rj)(int32_t s24, uint8_t bits) {
    if (bits < 14u) bits = 14u;
    if (bits > 24u) bits = 24u;
    const uint32_t mask = (1u << bits) - 1u;
    return ((uint32_t)s24 >> (24u - bits)) & mask;
}

static inline void __not_in_flash_func(pack_osr_block_for_transport)(
    dac_tx_transport_t transport,
    uint8_t native_bits,
    bool phase_invert,
    uint32_t osr_samples,
    const int32_t *l_samples,
    const int32_t *r_samples,
    uint32_t *block)
{
    switch (transport) {
        case TX_BB_RJ:
        case TX_BB_RJ_BAL: {
            if (native_bits >= 24u) {
                uint32_t w = 0u;
                for (uint32_t s = 0; s < osr_samples; s += 2u) {
                    const uint32_t ul0 = (uint32_t)apply_phase(l_samples[s], phase_invert) & 0x00FFFFFFu;
                    const uint32_t ur0 = (uint32_t)apply_phase(r_samples[s], phase_invert) & 0x00FFFFFFu;
                    const uint32_t ul1 = (uint32_t)apply_phase(l_samples[s + 1u], phase_invert) & 0x00FFFFFFu;
                    const uint32_t ur1 = (uint32_t)apply_phase(r_samples[s + 1u], phase_invert) & 0x00FFFFFFu;

                    const uint32_t s0_hi = spread16(ul0 >> 8) | (spread16(ur0 >> 8) << 1);
                    const uint32_t s0_lo = (uint32_t)g_spread8[ul0 & 0xFFu] | ((uint32_t)g_spread8[ur0 & 0xFFu] << 1);
                    const uint32_t s1_hi = spread16(ul1 >> 8) | (spread16(ur1 >> 8) << 1);
                    const uint32_t s1_lo = (uint32_t)g_spread8[ul1 & 0xFFu] | ((uint32_t)g_spread8[ur1 & 0xFFu] << 1);

                    block[w++] = s0_hi;
                    block[w++] = (s0_lo << 16) | (s1_hi >> 16);
                    block[w++] = (s1_hi << 16) | s1_lo;
                }
            } else if (native_bits >= 20u) {
                bitwriter_t bw = { .out = block, .idx = 0u, .acc = 0ULL, .bits = 0u };
                for (uint32_t s = 0; s < osr_samples; ++s) {
                    const uint32_t ul  = (uint32_t)apply_phase(l_samples[s], phase_invert) & 0x00FFFFFFu;
                    const uint32_t ur  = (uint32_t)apply_phase(r_samples[s], phase_invert) & 0x00FFFFFFu;
                    const uint32_t hi  = spread16(ul >> 8) | (spread16(ur >> 8) << 1);
                    const uint32_t lo8 = (uint32_t)g_spread8[(ul >> 4) & 0xFu] | ((uint32_t)g_spread8[(ur >> 4) & 0xFu] << 1);
                    bw_push(&bw, hi,  32u);
                    bw_push(&bw, lo8, 8u);
                }
            } else if (native_bits >= 18u) {
                bitwriter_t bw = { .out = block, .idx = 0u, .acc = 0ULL, .bits = 0u };
                for (uint32_t s = 0; s < osr_samples; ++s) {
                    const uint32_t ul  = (uint32_t)apply_phase(l_samples[s], phase_invert) & 0x00FFFFFFu;
                    const uint32_t ur  = (uint32_t)apply_phase(r_samples[s], phase_invert) & 0x00FFFFFFu;
                    const uint32_t hi  = spread16(ul >> 8) | (spread16(ur >> 8) << 1);
                    const uint32_t lo4 = (uint32_t)g_spread8[(ul >> 6) & 0x3u] | ((uint32_t)g_spread8[(ur >> 6) & 0x3u] << 1);
                    bw_push(&bw, hi,  32u);
                    bw_push(&bw, lo4, 4u);
                }
            } else {
                for (uint32_t s = 0; s < osr_samples; ++s) {
                    const uint32_t ul = ((uint32_t)apply_phase(l_samples[s], phase_invert) >> 8) & 0xFFFFu;
                    const uint32_t ur = ((uint32_t)apply_phase(r_samples[s], phase_invert) >> 8) & 0xFFFFu;
                    block[s] = spread16(ul) | (spread16(ur) << 1);
                }
            }
            break;
        }

        case TX_TDA_STAG:
        case TX_TDA_STAG_BAL: {
            for (uint32_t s = 0; s < osr_samples; ++s) {
                const uint32_t ul = ((uint32_t)apply_phase(l_samples[s], phase_invert) >> 8) & 0xFFFFu;
                const uint32_t ur = ((uint32_t)apply_phase(r_samples[s], phase_invert) >> 8) & 0xFFFFu;
                block[s] = spread16(ul) | (spread16(ur) << 1);
            }
            break;
        }

        case TX_TDA1387_BAL: {
            for (uint32_t s = 0; s < osr_samples; ++s) {
                const uint32_t ul = ((uint32_t)apply_phase(l_samples[s], phase_invert) >> 8) & 0xFFFFu;
                const uint32_t ur = ((uint32_t)apply_phase(r_samples[s], phase_invert) >> 8) & 0xFFFFu;
                const uint32_t w0 = spread16(ul) | (spread16(ur) << 1);
                block[2u * s]      = w0;
                block[2u * s + 1u] = ~w0;
            }
            break;
        }

        case TX_TDA_SIM:
        case TX_TDA_SIM_BAL: {
            if (native_bits >= 16u) {
                for (uint32_t s = 0; s < osr_samples; ++s) {
                    const uint32_t ul = (((uint32_t)apply_phase(l_samples[s], phase_invert) >> 8) & 0xFFFFu) ^ 0x8000u;
                    const uint32_t ur = (((uint32_t)apply_phase(r_samples[s], phase_invert) >> 8) & 0xFFFFu) ^ 0x8000u;
                    block[s] = spread16(ul) | (spread16(ur) << 1);
                }
            } else {
                bitwriter_t bw = { .out = block, .idx = 0u, .acc = 0ULL, .bits = 0u };
                for (uint32_t s = 0; s < osr_samples; ++s) {
                    const uint32_t ul = (((uint32_t)apply_phase(l_samples[s], phase_invert) >> 10) & 0x3FFFu) ^ 0x2000u;
                    const uint32_t ur = (((uint32_t)apply_phase(r_samples[s], phase_invert) >> 10) & 0x3FFFu) ^ 0x2000u;
                    const uint32_t w28 = spread16(ul) | (spread16(ur) << 1);
                    bw_push(&bw, w28, 28u);
                }
            }
            break;
        }

        case TX_STD_I2S_32:
        case TX_STD_RJ_32: {
            for (uint32_t s = 0; s < osr_samples; ++s) {
                const uint32_t ul = ((uint32_t)apply_phase(l_samples[s], phase_invert) >> 8) & 0xFFFFu;
                const uint32_t ur = ((uint32_t)apply_phase(r_samples[s], phase_invert) >> 8) & 0xFFFFu;
                block[s] = (ul << 16) | ur;
            }
            break;
        }

        case TX_STD_I2S_64:
        case TX_STD_LJ_64: {
            for (uint32_t s = 0; s < osr_samples; ++s) {
                const uint32_t ul = (uint32_t)apply_phase(l_samples[s], phase_invert) & 0x00FFFFFFu;
                const uint32_t ur = (uint32_t)apply_phase(r_samples[s], phase_invert) & 0x00FFFFFFu;
                block[2u * s]      = ul << 8;
                block[2u * s + 1u] = ur << 8;
            }
            break;
        }

        case TX_STD_RJ_48: {
            /* Two stereo frames fill three DMA words. */
            bitwriter_t bw = { .out = block };
            for (uint32_t s = 0; s < osr_samples; ++s) {
                bw_push(&bw, slot_word_rj(apply_phase(l_samples[s], phase_invert), native_bits), 24u);
                bw_push(&bw, slot_word_rj(apply_phase(r_samples[s], phase_invert), native_bits), 24u);
            }
            break;
        }
        case TX_STD_RJ_64: {
            for (uint32_t s = 0; s < osr_samples; ++s) {
                block[2u * s]      = slot_word_rj(apply_phase(l_samples[s], phase_invert), native_bits);
                block[2u * s + 1u] = slot_word_rj(apply_phase(r_samples[s], phase_invert), native_bits);
            }
            break;
        }

        case TX_STD_I2S_64_BAL:
        case TX_STD_LJ_64_BAL: {
            for (uint32_t s = 0; s < osr_samples; ++s) {
                const uint32_t ul = ((uint32_t)apply_phase(l_samples[s], phase_invert) & 0x00FFFFFFu) << 8;
                const uint32_t ur = ((uint32_t)apply_phase(r_samples[s], phase_invert) & 0x00FFFFFFu) << 8;
                const uint32_t hi = spread16(ul >> 16) | (spread16(ur >> 16) << 1);
                const uint32_t lo = spread16(ul & 0xFFFFu) | (spread16(ur & 0xFFFFu) << 1);
                block[4u * s]      = hi;
                block[4u * s + 1u] = lo;
                block[4u * s + 2u] = ~hi;
                block[4u * s + 3u] = ~lo;
            }
            break;
        }

        case TX_STD_RJ_64_BAL: {
            for (uint32_t s = 0; s < osr_samples; ++s) {
                const uint32_t ul = slot_word_rj(apply_phase(l_samples[s], phase_invert), native_bits);
                const uint32_t ur = slot_word_rj(apply_phase(r_samples[s], phase_invert), native_bits);
                const uint32_t hi = spread16(ul >> 16) | (spread16(ur >> 16) << 1);
                const uint32_t lo = spread16(ul & 0xFFFFu) | (spread16(ur & 0xFFFFu) << 1);
                block[4u * s]      = hi;
                block[4u * s + 1u] = lo;
                block[4u * s + 2u] = ~hi;
                block[4u * s + 3u] = ~lo;
            }
            break;
        }
    }
}

/* Legacy wrapper preserving exact compatibility with existing host tests */
static inline void __not_in_flash_func(pack_osr_block_for_dac)(
    dspmax_dac_mode_t mode,
    uint32_t osr_samples,
    const int32_t *l_samples,
    const int32_t *r_samples,
    uint32_t *block)
{
    dac_tx_transport_t t = TX_BB_RJ;
    uint8_t bits = 24u;
    switch (mode) {
        case DSPMAX_DAC_BURRBROWN_24:    t = TX_BB_RJ;       bits = 24u; break;
        case DSPMAX_DAC_BURRBROWN_20:    t = TX_BB_RJ;       bits = 20u; break;
        case DSPMAX_DAC_BURRBROWN_18:    t = TX_BB_RJ;       bits = 18u; break;
        case DSPMAX_DAC_BURRBROWN_16:    t = TX_BB_RJ;       bits = 16u; break;
        case DSPMAX_DAC_TDA1387_BAL:     t = TX_TDA1387_BAL; bits = 16u; break;
        case DSPMAX_DAC_TDA1541_SIM:     t = TX_TDA_SIM;     bits = 16u; break;
        case DSPMAX_DAC_TDA1541_SIM_BAL: t = TX_TDA_SIM_BAL; bits = 16u; break;
        case DSPMAX_DAC_TDA1540:         t = TX_TDA_SIM;     bits = 14u; break;
        case DSPMAX_DAC_TDA1541_STAG:    t = TX_TDA_STAG;    bits = 16u; break;
    }
    pack_osr_block_for_transport(t, bits, false, osr_samples, l_samples, r_samples, block);
}

/* Volatile destination prevents GCC from calling flash-resident memcpy in DMA_IRQ_0 */
static inline void __not_in_flash_func(dac_copy_silence)(
    volatile uint32_t *dst, const uint32_t *silence, uint32_t words) {
    for (uint32_t i = 0; i < words; ++i) {
        dst[i] = silence[i];
    }
}

#endif
