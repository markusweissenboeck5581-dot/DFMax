/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
// TEST_SOURCES: src/spectrum.c src/spectrum_view.c src/ssd1309.c src/fir_filter.c
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "spectrum_view.h"
#include "fir_filter.h"

static unsigned writes;
static uint8_t panel[1024];

int i2c_write_timeout_us(i2c_inst_t *bus, uint8_t addr, const uint8_t *tx,
                         size_t n, bool nostop, unsigned timeout) {
    (void)bus;
    assert(addr == 0x3c && timeout && !nostop);
    unsigned page = writes/2;
    if (writes++ % 2 == 0) {
        assert(n == 4 && tx[0] == 0 && tx[1] == (0xb0 | page) && tx[2] == 0 && tx[3] == 16);
    } else {
        assert(n == 129 && tx[0] == 0x40 && page < 8);
        memcpy(panel + page*128, tx+1, 128);
    }
    return (int)n;
}

static void tone(unsigned fs, double hz, double left, double right) {
    int32_t l[32], r[32];
    for (unsigned i = 0; i < (SPECTRUM_N+64)*8; i += 32) {
        for (unsigned j = 0; j < 32; ++j) {
            double sample = 8388608.0*sin(6.283185307179586*hz*(i+j)/fs);
            l[j] = lround(sample*left);
            r[j] = lround(sample*right);
        }
        spectrum_capture(l,r,32);
    }
}

static unsigned maximum(const float *db) {
    unsigned b = 0;
    for (unsigned i = 1; i < SPECTRUM_BANDS; ++i)
        if (db[i] > db[b]) b = i;
    return b;
}

static float processed_level(int32_t gain) {
    dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
    cfg.sample_rate_hz = 48000;
    cfg.osr_factor = 8;
    cfg.output_bits = 16;
    cfg.dither_enabled = true;
    cfg.shaper_order = DSPMAX_SHAPER_2ND;
    dspmax_channel_state_t a, b;
    dspmax_channel_init(&a, 42);
    dspmax_channel_init(&b, 137);
    a.vol_gain_q31 = b.vol_gain_q31 = gain;
    spectrum_configure(cfg.sample_rate_hz, cfg.osr_factor);
    for (unsigned i = 0; i < SPECTRUM_N + 64 + 256; i += 4) {
        int32_t l[32], r[32], copy[32];
        for (unsigned j = 0; j < 4; ++j) {
            int32_t x = lround(1073741824.0*sin(6.283185307179586*44*(i+j)/SPECTRUM_N));
            dspmax_process_sample(&a, x, &cfg, gain, 0, l + 8*j);
            dspmax_process_sample(&b, -x, &cfg, gain, 0, r + 8*j);
        }
        if (i < 256) continue; /* Let the actual FIR settle. */
        memcpy(copy, l, sizeof(copy));
        spectrum_capture(l,r,32);
        assert(!memcmp(copy,l,sizeof(copy)));
    }
    assert(spectrum_poll(100000));
    const float *db = spectrum_levels()->db;
    return db[maximum(db)];
}

int main(void) {
    const spectrum_levels_t *s = spectrum_levels();
    spectrum_configure(48000,1);
    tone(48000, 1000, 0.5, 0.5);
    assert(!spectrum_poll(1));
    spectrum_enable(true);
    assert(!spectrum_poll(2));
    dspmax_filter_design_init();
    float full = processed_level(INT32_MAX);
    assert(fabsf(full + 6.0206f) < 0.1f);
    assert(fabsf(full - processed_level(1<<30) - 6.0206f) < 0.05f);
    assert(processed_level(0) == SPECTRUM_FLOOR_DB);
    const unsigned rates[] = {44100,48000,88200,96000,176400,192000,352800,384000};
    for (unsigned i = 0; i < 8; ++i) {
        unsigned fs = rates[i];
        double base = i%2 ? 48000 : 44100;
        double hz = 44*base/SPECTRUM_N;
        spectrum_configure((unsigned)base,fs/(unsigned)base);
        tone(fs,hz,0.5,-0.5);
        /* A full snapshot must survive a delayed foreground reader. */
        tone(fs,5000,0.25,0);
        assert(spectrum_poll(100000));
        unsigned band = maximum(s->db);
        assert(band == 17 || band == 18);
        assert(fabsf(s->db[band]+6.0206f) < 0.04f);
        assert(fabsf(s->rms[0]+9.0309f) < 0.04f && fabsf(s->rms[1]-s->rms[0]) < 0.01f);
        float peak = s->peak[band];
        spectrum_capture(NULL,NULL,20000);
        assert(!spectrum_poll(166666));
        assert(spectrum_poll(200000));
        assert(fabsf(s->db[band] - (peak-2)) < 0.001f);
        assert(s->peak[band] == peak);
        spectrum_capture(NULL,NULL,20000);
        assert(spectrum_poll(700000) && s->peak[band] < peak);
        spectrum_capture(NULL,NULL,20000);
        assert(spectrum_poll(6000000));
        assert(s->peak[band] == SPECTRUM_FLOOR_DB);
        if (fs > 48000) {
            /* Unfiltered decimation would fold this tone into the 1 kHz band. */
            spectrum_configure((unsigned)base,fs/(unsigned)base);
            tone(fs,base-hz,0.9,0.9);
            assert(spectrum_poll(1));
            assert(s->db[maximum(s->db)] < -65);
        }
    }

    /* The same 192 kHz DAC rate can represent 48x4, 96x2 or 192x1. */
    for (unsigned i = 0; i < 6; ++i) {
        unsigned fs = rates[i];
        for (unsigned osr = 1; fs*osr <= 384000; osr *= 2) {
            spectrum_configure(fs, osr);
            assert(s->nyquist_hz == fs/2);
            tone(fs*osr, (SPECTRUM_N/2-2)*(double)fs/SPECTRUM_N, 0.5, 0.5);
            assert(spectrum_poll(1));
            assert(maximum(s->db) == SPECTRUM_BANDS-1);
            assert(fabsf(s->db[SPECTRUM_BANDS-1]+6.0206f) < 0.05f);
            assert(s->tick_band[0] < s->tick_band[1] && s->tick_band[1] < s->tick_band[2]);
            if (osr > 1) {
                spectrum_configure(fs, osr);
                tone(fs*osr, 0.625*fs, 0.7, 0.7);
                assert(spectrum_poll(1));
                assert(s->db[maximum(s->db)] < -65);
            }
        }
        int32_t nyquist[32];
        for (unsigned j=0; j<32; ++j) nyquist[j] = j%2 ? -4194304 : 4194304;
        spectrum_configure(fs, 1);
        for (unsigned n=0; n<SPECTRUM_N+64; n+=32) spectrum_capture(nyquist,nyquist,32);
        assert(spectrum_poll(1));
        assert(fabsf(s->db[SPECTRUM_BANDS-1]+6.0206f) < 0.05f);
    }

    spectrum_configure(48000,1);
    tone(48000,3750,0,0.25);
    assert(spectrum_poll(1));
    assert(s->rms[0] == -80 && fabsf(s->rms[1]+15.0515f) < 0.01f);
    assert(fabsf(s->db[maximum(s->db)]+15.0515f) < 0.01f);
    ssd1309_t d = {.present = true, .addr = 0x3c};
    spectrum_draw(&d,s,"-12dB");
    for (unsigned p=0; p<8; ++p) assert(ssd1309_flush_page(&d,p));
    assert(writes == 16 && !memcmp(d.fb,panel,sizeof(panel)));
    assert(!ssd1309_flush_page(&d,8));
    unsigned x = 4*maximum(s->db);
    assert(d.fb[6*128+x] && !d.fb[6*128+x+3]);
    spectrum_enable(false);
    assert(s->db[maximum(s->db)] == -80);
    spectrum_enable(true);
    tone(48000,1000,0.9,0.9);
    spectrum_configure(48000,8);
    assert(!spectrum_poll(9999999));
    spectrum_configure(0,1);
    spectrum_capture(NULL,NULL,20000);
    assert(!spectrum_poll(9999999));
    puts("PASS: output FFT, stereo power, anti-alias, ballistics and OLED pages");
}
