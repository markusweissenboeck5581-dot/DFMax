# SPDX-FileCopyrightText: 2026 Markus Weissenböck
# SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial
"""Exercise production encoder dispatch and history with simulated menu actions."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
src = root / "src"
ui = (src / "ui_menu.c").read_text()


def section(start, end, source=ui):
    a = source.index(start)
    return source[a:source.index(end, a)]


code = """
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#define OLED_VISIBLE_ROWS 5u
"""
for header, name in [("ui_menu.h", "menu_state_t"), ("rotary_encoder.h", "rotary_event_t")]:
    code += section("typedef enum", "} " + name, (src / header).read_text()) + "} " + name + ";\n"
code += section("static menu_state_t      g_state", "static uint8_t           g_selected_vendor")
code += """
static bool g_oled_dirty, g_vol_dim_active;
typedef struct { bool muted; } audio_engine_status_t;
static void audio_engine_get_status(audio_engine_status_t *s) { s->muted = false; }
static void audio_engine_set_mute(bool mute) { (void)mute; }
static void audio_engine_adjust_volume(int dir) { (void)dir; }
static unsigned event_log_count(void) { return 12; }
static void event_log_clear_alert(void) {}
static void print_uart_menu(menu_state_t s) { (void)s; }
static uint8_t current_choice(menu_state_t s) { return s == MENU_STATE_SAMPLERATE; }
static unsigned menu_item_count(menu_state_t s) {
    switch (s) {
"""
code += section("        case MENU_STATE_MAIN:", "        case MENU_STATE_TARGET:",
                ui[ui.index("static uint8_t menu_item_count"):])
code += "default: return 0; }}\n"
code += section("static void menu_show(", "static uint16_t step_value")
code += section("static bool live_choice(", "static bool editable(")
code += """
static int value;
static void menu_activate_item(uint8_t idx, bool echo, int dir) {
    if (idx + 1u == menu_item_count(g_state)) menu_go_back(echo);
    else if (dir) value += dir;
    else g_editing = true;
}
"""
code += section("static void handle_encoder_event(", "static void handle_uart_cmd")
code += """
int main(void) {
    handle_encoder_event(ENC_EVENT_PRESS_SHORT);
    assert(g_state == MENU_STATE_MAIN);
    for (int path = 0; path < 2; ++path) {
        if (path) menu_transition(MENU_STATE_SOURCE, false);
        g_cursor = path ? 2 : 5;
        g_scroll = path ? 0 : 1;
        menu_transition(MENU_STATE_SIGGEN, false);
        g_cursor = 2;
        handle_encoder_event(ENC_EVENT_PRESS_SHORT);
        handle_encoder_event(ENC_EVENT_CW);
        assert(value == 1 && g_cursor == 2 && g_editing);
        handle_encoder_event(ENC_EVENT_CCW);
        handle_encoder_event(ENC_EVENT_PRESS_SHORT);
        assert(!value && !g_editing);
        g_cursor = 5;
        menu_transition(MENU_STATE_SAMPLERATE, false);
        handle_encoder_event(ENC_EVENT_CCW);
        assert(value == -1 && g_cursor == 0);
        handle_encoder_event(ENC_EVENT_CCW);
        assert(g_cursor == 6 && value == -1);
        handle_encoder_event(ENC_EVENT_PRESS_SHORT);
        assert(g_state == MENU_STATE_SIGGEN && g_cursor == 5);
        handle_encoder_event(ENC_EVENT_PRESS_LONG);
        assert(g_state == (path ? MENU_STATE_SOURCE : MENU_STATE_MAIN));
        assert(g_cursor == (path ? 2 : 5) && g_scroll == (path ? 0 : 1));
        if (path) handle_encoder_event(ENC_EVENT_PRESS_LONG);
        value = 0;
    }
    menu_state_t pages[] = {MENU_STATE_PINOUT, MENU_STATE_STATUS,
                            MENU_STATE_EVENTS, MENU_STATE_TARGET_PINOUT};
    for (unsigned i = 0; i < 4; ++i) {
        menu_transition(pages[i], false);
        handle_encoder_event(ENC_EVENT_CW);
        handle_encoder_event(ENC_EVENT_PRESS_SHORT);
        assert(g_state == MENU_STATE_MAIN && g_cursor == 5);
    }
    handle_encoder_event(ENC_EVENT_CW);
    handle_encoder_event(ENC_EVENT_PRESS_SHORT);
    assert(g_state == MENU_STATE_IDLE && !g_depth);
}
"""
exe = root / "build_host" / "menu_navigation"
exe.parent.mkdir(exist_ok=True)
subprocess.run(["gcc", "-std=c11", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
                "-fsanitize=undefined", "-fno-sanitize-recover=all",
                "-x", "c", "-", "-o", exe], input=code, text=True, check=True)
subprocess.run([exe], check=True)
