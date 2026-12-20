# SPDX-FileCopyrightText: 2026 Markus Weissenböck
# SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico2 CACHE STRING "Board type")

set(DFMAX_HEADROOM_DB "-4" CACHE STRING "Oversampling headroom in dB (-24 to 0)")
if(NOT DFMAX_HEADROOM_DB MATCHES "^-?[0-9]+([.][0-9]+)?$" OR
   DFMAX_HEADROOM_DB LESS -24 OR DFMAX_HEADROOM_DB GREATER 0)
    message(FATAL_ERROR "DFMAX_HEADROOM_DB must be between -24 and 0")
endif()
option(DFMAX_MUTED_BENCH "Internal DSP workload with relay held off, no UI" OFF)
option(DSPMAX_ENABLE_PERF_DIAG "Enable detailed RT-01 real-time cycle profiling" ON)

include(pico_sdk_import.cmake)

project(DFMax C CXX ASM)

pico_sdk_init()

add_executable(DFMax
        DFMax.c
        src/audio_dma.c
        src/audio_engine.c
        src/tcxo_ctrl.c
        src/soft_vcxo.c
        src/fir_filter.c
        src/siggen.c
        src/ssd1309.c
        src/oled_saver.c
        src/spectrum.c
        src/spectrum_view.c
        src/rotary_encoder.c
        src/volume_pot.c
        src/uart_parser.c
        src/ui_menu.c
        src/event_log.c
        src/config_store.c
        src/perf_diag.c
)

pico_set_program_name(DFMax "DFMax")
pico_set_program_version(DFMax "1.0")

# Generate PIO headers (including new Staggered Balanced, STD I2S, STD LJ/RJ)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/i2s_slave_in.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/mclk_out.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_burrbrown.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_tda1387_bal.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_tda_sim.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_tda_sim_bal_n.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_tda1541_staggered.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_tda1541_staggered_bal_n.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_std_i2s.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dac_out_std_lj.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/dem_clk_out.pio)
pico_generate_pio_header(DFMax ${CMAKE_CURRENT_LIST_DIR}/pio/lrclk_measure.pio)

pico_enable_stdio_uart(DFMax 1)
pico_enable_stdio_usb(DFMax 0)

set(DSPMAX_CLOCK_MHZ "381" CACHE STRING "System clock profile in MHz")
set_property(CACHE DSPMAX_CLOCK_MHZ PROPERTY STRINGS 381 404 408 424 432)
if(DSPMAX_CLOCK_MHZ STREQUAL "381")
    set(DSPMAX_QMI_DIV 5)
elseif(DSPMAX_CLOCK_MHZ MATCHES "^(404|408|424|432)$")
    set(DSPMAX_QMI_DIV 6)
else()
    message(FATAL_ERROR "Unsupported DFMax clock profile")
endif()
target_compile_definitions(DFMax PRIVATE
        DSPMAX_CLOCK_MHZ=${DSPMAX_CLOCK_MHZ}
        PICO_FLASH_SPI_CLKDIV=${DSPMAX_QMI_DIV}
        PICO_DOUBLE_IN_RAM=1
        PICO_FLOAT_IN_RAM=1
        DSPMAX_ISO_HEADROOM_DB=${DFMAX_HEADROOM_DB}
        DFMAX_MUTED_BENCH=$<BOOL:${DFMAX_MUTED_BENCH}>
        DSPMAX_ENABLE_PERF_DIAG=$<BOOL:${DSPMAX_ENABLE_PERF_DIAG}>
        PICO_DEFAULT_UART_TX_PIN=16
        PICO_DEFAULT_UART_RX_PIN=17
)

target_compile_options(DFMax PRIVATE
        -Wall
        -Wextra
)

target_link_libraries(DFMax
        pico_stdlib
        pico_multicore
        hardware_adc
        hardware_i2c
        hardware_dma
        hardware_pio
        hardware_clocks
        hardware_flash
        hardware_watchdog
)

target_include_directories(DFMax PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}
        ${CMAKE_CURRENT_LIST_DIR}/src
)

pico_add_extra_outputs(DFMax)
