/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#include <assert.h>
#include <stdio.h>
#include "dac_targets.h"

static void check_silence(dac_tx_transport_t t, unsigned bits, bool phase) {
    const int32_t zero[8] = {0};
    uint32_t buf[33] = {0}, copy[32];
    unsigned words = dac_transport_tx_block_words(t, bits, 8);
    assert(words && words <= 32);
    buf[words] = 12345;
    pack_osr_block_for_transport(t, bits, phase, 8, zero, zero, buf);
    assert(buf[words] == 12345);
    dac_copy_silence(copy, buf, words);
    for (unsigned i = 0; i < words * 32; ++i) {
        bool high = false;
        if (t == TX_TDA_SIM || t == TX_TDA_SIM_BAL) high = i % (2 * bits) < 2;
        if (t == TX_TDA1387_BAL) high = i % 64 >= 32;
        if (t == TX_STD_I2S_64_BAL || t == TX_STD_LJ_64_BAL || t == TX_STD_RJ_64_BAL)
            high = i % 128 >= 64;
        assert(((copy[i/32] >> (31-i%32)) & 1u) == high);
    }
}

int main(void) {
    const unsigned rates[] = {44100,48000,88200,96000,176400,192000};
    unsigned cases = 0, blocked = 0;
    dac_pack_init();
    const int32_t left[2] = {0x123440, -8388608}, right[2] = {-64, 64};
    uint32_t packed[3];
    pack_osr_block_for_transport(TX_STD_RJ_48,18,false,2,left,right,packed);
    assert(dac_transport_tx_block_words(TX_STD_RJ_48,18,2) == 3);
    assert(packed[0] == 0x0048d103 && packed[1] == 0xffff0200 && packed[2] == 1);
    for (unsigned id = 0; id < DAC_TARGET_COUNT; ++id) {
        const dac_target_desc_t *d = dac_target_find(id);
        for (unsigned b = 0; b <= DAC_BUS_RJ; ++b)
        for (unsigned t = 0; t <= DAC_TOP_STAG_BAL; ++t)
        for (unsigned bits = 14; bits <= 24; bits += 2) {
            if (!dac_is_interface_allowed(d,b) || !dac_is_topology_allowed(d,b,t) ||
                !dac_is_bits_allowed(d,bits)) continue;
            for (unsigned f = 0; f < 8; ++f)
            for (unsigned r = 0; r < 6; ++r)
            for (unsigned osr = 1; osr <= 8; osr *= 2) {
                dspmax_runtime_config_t c = DSPMAX_RUNTIME_CONFIG_DEFAULT;
                c.target_dac_id = id;
                c.target_bus_fmt = b;
                c.target_topology = t;
                c.target_flags = f;
                c.output_bits = bits;
                c.sample_rate_hz = rates[r];
                c.osr_factor = osr;
                unsigned adj = dac_enforce_spec(&c);
                dac_tx_transport_t tr = dac_resolve_transport(&c);
                if (c.target_flags & TARGET_FLAG_B32)
                    assert(tr == TX_STD_I2S_32 || tr == TX_STD_RJ_32);
                unsigned clocks = dac_effective_bck_per_sample(d,b,t,c.target_flags,c.output_bits);
                unsigned wire = dac_wire_bits(d,b,c.output_bits);
                if (id != DAC_TARGET_GENERIC) assert(wire == d->native_bits);
                if (id == DAC_TARGET_TDA1549)
                    assert(tr == TX_STD_RJ_48 && clocks == 48 && wire == 18);
                if (b == DAC_BUS_BB_RJ) {
                    assert(wire >= 16);
                    assert(dac_transport_bits_per_sample(tr,wire) == 2*wire);
                }
                assert(2*clocks == dac_transport_cycles_per_sample(tr,wire));
                bool valid = dac_is_osr_allowed(d,b,t,c.target_flags,c.output_bits,rates[r],c.osr_factor);
                assert(valid == !(adj & DAC_ADJ_RATE_OVER));
                if (!valid) {
                    assert(c.osr_factor == 1);
                    ++blocked;
                } else {
                    unsigned hz = rates[r]*c.osr_factor;
                    assert(hz*clocks <= d->max_bck_hz);
                    if (id == DAC_TARGET_TDA1543) assert(hz <= 192000 && hz*clocks <= 9200000);
                    if (id == DAC_TARGET_TDA1541A && !(f & TARGET_FLAG_OC8X))
                        assert(hz*clocks <= 6400000);
                    assert(dac_enforce_spec(&c) == 0);
                }
                check_silence(tr,wire,(f & TARGET_FLAG_PHASE_INV) != 0);
                ++cases;
            }
        }
    }
    assert(blocked > 0);
    printf("DAC matrix: %u configurations, %u blocked\n", cases, blocked);
}
