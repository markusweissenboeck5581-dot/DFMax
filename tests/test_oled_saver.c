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
    assert(f.mode == OLED_PIXEL && f.contrast == 5 && f.start_line == 0);
    assert(oled_frame(&s, 120249, true).pixel == f.pixel);
    assert(oled_frame(&s, UINT64_C(1)<<35, true).mode == OLED_PIXEL);
    ssd1309_t d = {.present = true, .addr = 0x3c};
    assert(ssd1309_view(&d, f.contrast, f.start_line));
    ssd1309_set_pixel(&d, f.pixel % 128, f.pixel / 128, true);
    assert(ssd1309_flush(&d));
    bool seen[8192] = {false};
    uint16_t pos = f.pixel;
    for (unsigned i = 1; i <= 8192; ++i) {
        uint16_t next = oled_frame(&s, 120000 + i*250, true).pixel;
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
    assert(pos == f.pixel);
    fail = true;
    assert(!ssd1309_move_pixel(&d, pos, 0));
    s.choice[OLED_PIXEL_TIME] = 0;
    assert(oled_frame(&s, 3600000, true).mode == OLED_DIM);
    s.choice[OLED_DIM_TIME] = 0;
    assert(oled_frame(&s, 3600000, true).mode == OLED_ACTIVE);
}
