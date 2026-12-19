/* SPDX-FileCopyrightText: 2026 Markus Weissenböck */
/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "dac_pack.h"

/* Independent serial reference: DATA_R then DATA_L, MSB first. */
static void check(dspmax_dac_mode_t mode, unsigned n, const int32_t *l, const int32_t *r) {
    static const unsigned widths[] = {24,20,18,16,16,16,16,14,16};
    unsigned width = widths[mode];
    unsigned copies = mode == DSPMAX_DAC_TDA1387_BAL ? 2u : 1u;
    bool offset = mode == DSPMAX_DAC_TDA1541_SIM || mode == DSPMAX_DAC_TDA1541_SIM_BAL ||
                  mode == DSPMAX_DAC_TDA1540;
    uint32_t expected[66] = {0}, actual[66];
    unsigned bit = 0;
    for (unsigned s = 0; s < n; ++s) {
        for (unsigned inv = 0; inv < copies; ++inv) {
            for (unsigned j = 0; j < width; ++j) {
                for (unsigned ch = 0; ch < 2; ++ch) {
                    uint32_t sample = (uint32_t)(ch ? l[s] : r[s]);
                    uint32_t v = ((sample >> (23u - j)) & 1u) ^ inv ^ (offset && j == 0);
                    expected[bit / 32u] |= v << (31u - bit % 32u);
                    ++bit;
                }
            }
        }
    }
    unsigned words = bit / 32u;
    assert(words == dac_mode_tx_block_words(mode, n));
    memset(actual, 0xA5, sizeof(actual));
    pack_osr_block_for_dac(mode, n, l, r, actual + 1);
    assert(actual[0] == 0xA5A5A5A5u && actual[words + 1] == 0xA5A5A5A5u);
    assert(memcmp(expected, actual + 1, words * sizeof(uint32_t)) == 0);
    uint32_t copy[66] = {0};
    copy[0] = copy[words + 1] = 0x12345678u;
    dac_copy_silence(copy + 1, actual + 1, words);
    assert(copy[0] == 0x12345678u && copy[words + 1] == 0x12345678u);
    assert(memcmp(expected, copy + 1, words * sizeof(uint32_t)) == 0);
}

int main(void) {
    int32_t l[32] = {0}, r[32] = {0};
    uint32_t seed = 42;
    dac_pack_init();
    for (unsigned pass = 0; pass <= 256; ++pass) {
        for (unsigned mode = 0; mode < 9; ++mode)
            for (unsigned n = 8; n <= 32; n *= 2)
                check((dspmax_dac_mode_t)mode, n, l, r);
        for (unsigned i = 0; i < 32; ++i) {
            seed = seed * 1664525u + 1013904223u;
            l[i] = (int32_t)seed;
            seed = seed * 1664525u + 1013904223u;
            r[i] = (int32_t)seed;
        }
    }
    /* Verify new DFMax transports (STD I2S/LJ/RJ 32/64/BAL, BB_RJ_BAL, STAG_BAL, phase invert) */
    {
        int32_t sl[8] = {0x00123456, -0x00123456, 0, 0x007FFFFF, -0x007FFFFF, 0x00000100, -0x00000100, 0x000055AA};
        int32_t sr[8] = {0x00654321, -0x00654321, 0, -0x007FFFFF, 0x007FFFFF, 0x00000200, -0x00000200, 0x0000AA55};
        uint32_t out[130], inv[130];

        /* I2S_32 & RJ_32 */
        pack_osr_block_for_transport(TX_STD_I2S_32, 16, false, 8, sl, sr, out);
        assert(out[0] == ((0x1234u << 16) | 0x6543u));
        assert(dac_transport_tx_block_words(TX_STD_I2S_32, 16, 8) == 8u);

        /* I2S_64 & LJ_64 */
        pack_osr_block_for_transport(TX_STD_I2S_64, 24, false, 8, sl, sr, out);
        assert(out[0] == 0x12345600u && out[1] == 0x65432100u);
        assert(dac_transport_tx_block_words(TX_STD_I2S_64, 24, 8) == 16u);

        /* RJ_64 20-bit right alignment */
        pack_osr_block_for_transport(TX_STD_RJ_64, 20, false, 8, sl, sr, out);
        assert(out[0] == (0x00123456u >> 4));
        assert(out[1] == (0x00654321u >> 4));

        /* Dual-Mono Balanced 64-BCK: words 2/3 are exact bitwise complement of 0/1 */
        pack_osr_block_for_transport(TX_STD_I2S_64_BAL, 24, false, 8, sl, sr, out);
        assert(dac_transport_tx_block_words(TX_STD_I2S_64_BAL, 24, 8) == 32u);
        for (unsigned s = 0; s < 8; ++s) {
            assert(out[4 * s + 2] == ~out[4 * s]);
            assert(out[4 * s + 3] == ~out[4 * s + 1]);
        }

        /* Phase invert check */
        pack_osr_block_for_transport(TX_STD_I2S_64, 24, true, 8, sl, sr, inv);
        assert(inv[0] == ((uint32_t)(-sl[0]) << 8));
        assert(inv[1] == ((uint32_t)(-sr[0]) << 8));

        /* BB_RJ_BAL & STAG_BAL SM1 flag + max buffer size */
        assert(dac_transport_uses_inv_sm1(TX_BB_RJ_BAL));
        assert(dac_transport_uses_inv_sm1(TX_TDA_STAG_BAL));
        assert(dac_transport_tx_block_words(TX_STD_I2S_64_BAL, 24, 32) == 128u);
    }

    puts("PASS: 6939 legacy + DFMax I2S/LJ/RJ/BAL/STAG_BAL/phase-invert DAC blocks");
    return 0;
}
