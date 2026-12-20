/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#include <assert.h>
#include <string.h>
#include "oled_saver.h"
#include "ssd1309.h"

static unsigned writes, column, page;
static uint8_t panel[1024];
static bool fail;

int i2c_write_timeout_us(i2c_inst_t *bus, uint8_t addr, const uint8_t *tx,
                         size_t n, bool nostop, unsigned timeout) {
    (void)bus;
    assert(addr == 0x3c && !nostop && timeout > 0);
    ++writes;
    if (fail) return -1;
    if (tx[0] == 0x40) {
        assert(column + n - 1 <= 128 && page < 8);
        memcpy(panel + page * 128 + column, tx + 1, n - 1);
    } else if (tx[1] == 0x81) {
        assert(n == 4 && tx[2] == 5 && tx[3] == 0x40);
    } else {
        assert(n == 4 && tx[0] == 0 && (tx[1] & 0xf0) == 0xb0);
        page = tx[1] & 15;
        column = tx[2] + 16 * (tx[3] & 15);
    }
    return (int)n;
}

int main(void) {
    oled_settings_t s = OLED_DEFAULTS;
    assert(oled_settings_valid(&s));
    for (unsigned i = 0; i < OLED_OPTIONS; ++i) {
        const unsigned start = s.choice[i];
        oled_step(&s, i, -1);
        assert(s.choice[i] != start);
        oled_step(&s, i, 1);
        assert(s.choice[i] == start);
        unsigned count = 0;
        do {
            char label[32];
            oled_label(&s, i, label, sizeof(label));
            assert(strlen(label) <= 21 && oled_settings_valid(&s));
            oled_cycle(&s, i);
            assert(++count <= 10);
        } while (s.choice[i] != start);
        s.choice[i] = 255;
        assert(!oled_settings_valid(&s));
        s.choice[i] = start;
    }
    assert(oled_frame(&s, 29999, true).contrast == 128);
    assert(oled_frame(&s, 30000, true).contrast == 51);
    assert(oled_frame(&s, 60000, true).start_line == 1);
    assert(oled_frame(&s, 60000, false).start_line == 0);
    assert(oled_frame(&s, 119999, false).mode == OLED_DIM);
    oled_frame_t f = oled_frame(&s, 120000, true);
    assert(f.mode == OLED_WAVE && f.contrast == 5 && f.start_line == 0);
    assert(f.head == 0 && oled_frame(&s, 120039, true).head == 0);
    assert(oled_frame(&s, 120040, true).head == 1);
    assert(oled_frame(&s, 124999, true).head == 127);
    assert(oled_frame(&s, 125000, true).head == 0);
    assert(oled_frame(&s, UINT64_C(1)<<35, true).mode == OLED_WAVE);
    ssd1309_t d = {.present = true, .addr = 0x3c};
    assert(ssd1309_view(&d, f.contrast, f.start_line));
    /* Retain exhaustive single-pixel driver coverage independently of the saver. */
    const uint16_t origin = 32*128 + 64;
    ssd1309_set_pixel(&d, 64, 32, true);
    assert(ssd1309_flush(&d));
    bool seen[8192] = {false};
    uint16_t pos = origin;
    for (unsigned i = 1; i <= 8192; ++i) {
        uint16_t next = ((i + i/128 + 32)%64)*128 + (i+64)%128;
        assert(next < 8192 && !seen[next]);
        seen[next] = true;
        writes = 0;
        assert(ssd1309_move_pixel(&d, pos, next) && writes == 4);
        uint8_t expected[1024] = {0};
        expected[(next/1024)*128 + next%128] = 1u << ((next/128)%8);
        assert(!memcmp(expected, panel, sizeof(panel)));
        assert(!memcmp(d.fb, panel, sizeof(panel)));
        pos = next;
    }
    assert(pos == origin);
    uint8_t frame[1024];
    unsigned offsets = 0;
    for (unsigned i = 0; i < 128*12; ++i) {
        oled_frame_t a = oled_frame(&s, 120000 + (i*5000+127)/128, true);
        assert(a.head == i%128 && a.phase == i%OLED_WAVE_LENGTH && a.offset <= 6);
        offsets |= 1u << a.offset;
        oled_draw_wave(&a, frame);
        unsigned lo = 64, hi = 0;
        for (unsigned x = 0; x < 128; ++x) {
            bool lit = false;
            for (unsigned y = 0; y < 64; ++y) {
                if (!(frame[(y/8)*128+x] & (1u << (y%8)))) continue;
                lit = true;
                if (y < lo) lo = y;
                if (y > hi) hi = y;
            }
            assert(lit == ((128u+a.head-x)%128 < OLED_WAVE_LENGTH));
        }
        assert(lo == a.offset && hi == lo + 57);
        writes = 0;
        assert(ssd1309_update_frame(&d, frame));
        assert(writes && (a.head == 0 || writes <= 16));
        assert(!memcmp(panel, frame, sizeof(panel)) && !memcmp(d.fb, frame, sizeof(panel)));
        writes = 0;
        assert(ssd1309_update_frame(&d, frame) && !writes);
    }
    assert(offsets == 127);
    fail = true;
    frame[0] ^= 1;
    assert(!ssd1309_update_frame(&d, frame));
    assert(!ssd1309_move_pixel(&d, pos, 0));
    s.choice[OLED_WAVE_TIME] = 0;
    assert(oled_frame(&s, 3600000, true).mode == OLED_DIM);
    s.choice[OLED_DIM_TIME] = 0;
    assert(oled_frame(&s, 3600000, true).mode == OLED_ACTIVE);
}
