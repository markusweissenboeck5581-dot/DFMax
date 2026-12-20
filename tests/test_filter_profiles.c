/* SPDX-FileCopyrightText: 2026 Markus Weissenböck */
/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */

#include <assert.h>
#include "uart_parser.c"

int main(void) {
    const unsigned ids[] = {0, 1, 2, 3, 4, 5, 6};
    const char *commands[] = {
        "filter sharp", "filter slow", "filter apodizing",
        "filter min_sharp", "filter min_slow", "filter low_disp", "filter super_slow"
    };
    assert(FILTER_PROFILE_COUNT == 7);
    uart_cmd_t cmd;
    for (unsigned i = 0; i < FILTER_PROFILE_COUNT; ++i) {
        parse_line(commands[i], &cmd);
        assert(cmd.id == UART_CMD_SET_FILTER && cmd.arg.filter_mode == ids[i]);
        assert(filter_profiles[i].id == ids[i]);
    }
    /* Aliases */
    parse_line("filter apod", &cmd);
    assert(cmd.id == UART_CMD_SET_FILTER && cmd.arg.filter_mode == DSPMAX_FILTER_APODIZING);
    parse_line("filter sd_sharp", &cmd);
    assert(cmd.id == UART_CMD_SET_FILTER && cmd.arg.filter_mode == DSPMAX_FILTER_MIN_SHARP);
    parse_line("filter ld", &cmd);
    assert(cmd.id == UART_CMD_SET_FILTER && cmd.arg.filter_mode == DSPMAX_FILTER_LOW_DISP);
    parse_line("filter sslow", &cmd);
    assert(cmd.id == UART_CMD_SET_FILTER && cmd.arg.filter_mode == DSPMAX_FILTER_SUPER_SLOW);
    parse_line("filter nos", &cmd);
    assert(cmd.id == UART_CMD_UNKNOWN);
    parse_line("osr nos", &cmd);
    assert(cmd.id == UART_CMD_SET_OSR && cmd.arg.osr == 1);

    /* New Source / Target CLI grammar */
    parse_line("13", &cmd);
    assert(cmd.id == UART_CMD_MENU_DIGIT && cmd.arg.digit == 13);
    parse_line("0", &cmd);
    assert(cmd.id == UART_CMD_MENU_DIGIT && cmd.arg.digit == 0);
    parse_line("12x", &cmd);
    assert(cmd.id == UART_CMD_UNKNOWN);
    parse_line("shaper auto", &cmd);
    assert(cmd.id == UART_CMD_SET_SHAPER && cmd.arg.shaper == DSPMAX_SHAPER_AUTO);
    parse_line("source siggen", &cmd);
    assert(cmd.id == UART_CMD_SET_INPUT && cmd.arg.input_src == DSPMAX_INPUT_SIGGEN);
    parse_line("target tda1541a", &cmd);
    assert(cmd.id == UART_CMD_TARGET_SET_CHIP && cmd.arg.target_id == DAC_TARGET_TDA1541A);
    parse_line("target opt stag_bal", &cmd);
    assert(cmd.id == UART_CMD_TARGET_SET_TOP && cmd.arg.target_val == DAC_TOP_STAG_BAL);
    parse_line("target if i2s", &cmd);
    assert(cmd.id == UART_CMD_TARGET_SET_IF && cmd.arg.target_val == DAC_BUS_I2S);
    parse_line("target phase inv", &cmd);
    assert(cmd.id == UART_CMD_TARGET_SET_PHASE && cmd.arg.flag == true);

    /* Restore / migrate legacy NOS (id=7) -> osr=1, sharp */
    for (unsigned id = 0; id <= 8; ++id) {
        dspmax_runtime_config_t cfg = DSPMAX_RUNTIME_CONFIG_DEFAULT;
        cfg.filter_mode = (dspmax_filter_mode_t)id;
        cfg.osr_factor = 4;
        cfg.sample_rate_hz = 96000;
        filter_restore(&cfg);
        assert(cfg.filter_mode == (id <= 6 ? id : 0));
        assert(cfg.osr_factor == (id == 7 ? 1 : 4));
        assert(cfg.sample_rate_hz == 96000);
    }
    puts("PASS: 7 FIR profiles, source/target UART CLI and legacy settings migration");
    return 0;
}
