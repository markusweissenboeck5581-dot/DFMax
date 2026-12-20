/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
// TEST_SOURCES: src/oled_saver.c
#include <assert.h>
#include "config_store.c"

_Alignas(config_blob_t) uint8_t test_flash[FLASH_SECTOR_SIZE];

void flash_range_erase(uint32_t offset, size_t count) {
    assert(offset == 0 && count == FLASH_SECTOR_SIZE);
    memset(test_flash, 0xff, count);
}

void flash_range_program(uint32_t offset, const uint8_t *data, size_t count) {
    assert(offset == 0 && count == FLASH_PAGE_SIZE);
    memcpy(test_flash, data, count);
}

int main(void) {
    dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
    assert(!cfg.vol_pot_enabled);
    cfg.vol_pot_enabled = true;
    volume_pot_cal_t cal = {.min_raw = 40, .max_raw = 4000, .gamma = 1};
    oled_settings_t defaults = OLED_DEFAULTS, custom = defaults;
    oled_cycle(&custom, OLED_WAVE_TIME);
    assert(!custom.choice[OLED_VISUALIZER]);
    char label[22];
    oled_label(&custom, OLED_VISUALIZER, label, sizeof(label));
    assert(strcmp(label, " Visualizer: Off") == 0);
    oled_cycle(&custom, OLED_VISUALIZER);
    assert(custom.choice[OLED_VISUALIZER] == 1);
    oled_label(&custom, OLED_VISUALIZER, label, sizeof(label));
    assert(strcmp(label, " Visualizer: FFT") == 0);
    cfg.sample_rate_hz = 96000;
    assert(config_store_save(&cfg, &cal, &custom));
    oled_settings_t read = config_store_display();
    assert(!memcmp(&read, &custom, sizeof(read)));
    oled_cycle(&read, OLED_VISUALIZER);
    assert(!read.choice[OLED_VISUALIZER]);

    test_flash[sizeof(config_blob_t)+1] ^= 1;
    read = config_store_display();
    assert(!memcmp(&read, &defaults, sizeof(read)));
    cfg.sample_rate_hz = 0;
    assert(config_store_load(&cfg, &cal) && cfg.sample_rate_hz == 96000);

    /* The original seven display choices and CRC survive migration. */
    uint8_t *legacy = test_flash + sizeof(config_blob_t);
    legacy[0] = 1;
    memcpy(legacy+1, custom.choice, 7);
    uint32_t crc = calc_crc32(legacy, 8);
    memcpy(legacy+8, &crc, sizeof(crc));
    read = config_store_display();
    assert(!memcmp(read.choice, custom.choice, 7) && !read.choice[OLED_VISUALIZER]);

    /* A v2 save without the display extension has erased trailing bytes. */
    memset(test_flash + sizeof(config_blob_t), 0xff, FLASH_PAGE_SIZE - sizeof(config_blob_t));
    read = config_store_display();
    assert(!memcmp(&read, &defaults, sizeof(read)));
    cfg.vol_pot_enabled = false;
    assert(config_store_load(&cfg, &cal) && cal.min_raw == 40 && cfg.vol_pot_enabled);
    assert(config_store_factory_reset());
    assert(!config_store_load(&cfg, &cal));
}
