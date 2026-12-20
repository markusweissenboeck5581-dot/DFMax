<!-- SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial -->
# Multibit validation

## Output configuration

The quantizer controls effective precision. Fixed-width targets keep their native
register width when precision is reduced. Generic R-2R follows the selected width
with a minimum of 16 bits on the Burr-Brown bus. For example, a 14-bit setting
on PCM56 now supplies 16 clocked bits including two low zeros.

Only single-ended I2S and RJ targets advertising the option can select B32.
When the rate cannot fit even at 1x, firmware tries a supported 32-clock
frame for single-ended data of at most 16 bits. If that fails, DAC TX stays
disabled and the relay stays off. Check UART status and reduce the input rate
or select a compatible interface. A stale B32 flag cannot halve the calculated
clock for a balanced 64-clock transport.

| Target | Profile decision and evidence |
|---|---|
| [TDA1543](https://www.dddac.com/datasheets/tda1543.pdf#page=7) | Limit BCK to 9.2 MHz and WS to 192 kHz. At 48 kHz, single-ended 32-clock mode allows 4x and balanced 64-clock mode allows 2x. |
| [TDA1541A](https://tech.juaneda.com/download/TDA1541a.pdf#page=5) | Use 6.4 MHz in normal mode. Explicit OC8X remains outside guaranteed operation. |
| [TDA1549](https://vasiltech.narod.ru/files/TDA1549T.pdf) | 18-bit Japanese format, 24-bit slots, 48 BCK per stereo frame. Nominal maxima are 192 kHz WS and 9.216 MHz BCK. Old I2S settings normalize to RJ. |
| [uPD6376](https://www.renesas.com/ja/document/dst/upd6376-data-sheet#page=11) | Limit clock to 10 MHz. |

Limits are nominal. Divider rounding, source tolerance and FIFO tracking can
move a clock above a nominal boundary. Verify actual timing before using a
boundary setting. The other catalog entries are not certified by these tests.
Review the exact board and suffix, especially TDA1543A, NPC parts, D20400A and
LC78815. The generic profile needs limits from the attached hardware.

## DSP controls

Select Auto from the shaper menu or send `shaper auto` over UART. Manual orders
0, 1 and 2 remain available. Target selection reapplies target defaults.
Second order always uses TPDF, even if the stored preference is off.

| Bits | 1x | 2x | 4x | 8x |
|---|---|---|---|---|
| 14, 16 | 0 | 1 | 2 | 2 |
| 18 | 0 | 1 | 1 | 2 |
| 20 | 0 | 0 | 1 | 1 |
| 24 | 0 | 0 | 0 | 0 |

The CMake cache setting `DFMAX_HEADROOM_DB` accepts -24 to 0 dB. The default
remains -4 dB when oversampling with a FIR profile. Inspect the channel fields
`g_ch_left.peak_abs_q29` and `g_ch_right.peak_abs_q29` after a run. They retain
the largest post-gain magnitude since initialization. 536870912 is full scale.

## Host results

| Stage | Passed | Failed | UBSan | Host exit | Pico 2 Release exit |
|---|---:|---:|---|---:|---:|
| Baseline | 12 | 0 | clean | 0 | 0 |
| Clock guard and DSP controls | 15 | 0 | clean | 0 | 0 |
| Native wire widths and optional benchmark | 15 | 0 | clean | 0 | 0 |
| Extended tone and PIO checks | 16 | 0 | clean | 0 | 0 |
| Final 48-clock transport | 16 | 0 | clean | 0 | 0 |

WSL Ubuntu GCC ran 11 final C suites and 5 Python checks through
`tests/run_all_tests.sh`. The final DAC matrix covered 40,704 configurations,
including 192 blocked cases. The matrix tests configuration and packing in
software. It cannot observe the relay or the actual pins.

The 16-bit production quantizer at 4x with TPDF and a coherent -60 dBFS
996.094 Hz input yielded integrated 23 Hz to 20 kHz residuals of -100.28,
-108.65 and -116.47 dBFS for orders 0, 1 and 2. A separate 24-bit 997 Hz
test projected levels from -1 to -120 dBFS. These are digital results.
The nominal 381 MHz divider model gave 189.01 ppm worst absolute error.
It excludes dynamic corrections and electrical jitter.

## CMSIS-DAP results

OpenOCD used CMSIS-DAP at 5000 kHz and the RP2350 target. Programming,
verification and reset returned 0 for each image. The benchmark build and
return to normal Release each built with exit 0. Both M33s ran freely without
breakpoints or continuous SWD access during the timing interval.

The temporary `DFMAX_MUTED_BENCH=ON` image used PCM1704, Sharp FIR, 48 kHz,
8x, 24 bits, second-order shaping and an internal 997 Hz sine. Gain was zero
and the relay remained off. The UI and supervisor were bypassed. The counters
precede the final TDA1549-only transport addition. Read addresses from the
matching ELF each time because the benchmark and normal layouts differ.

| Metric | Observed |
|---|---:|
| Four-frame blocks | 249,532 |
| Budget | 31,750 cycles |
| Peak IRQ | 12,843 cycles (40.45%) |
| Peak Core 0 / Core 1 DSP | 10,694 / 10,697 cycles |
| Peak Core 1 wait / DAC packing | 21 / 967 cycles |
| Deadline warnings, misses, Core 1 timeouts | 0 |
| DMA conflicts, PIO stalls, FIFO errors | 0 |

The generator bypasses external I2S reception. This workload does not establish
worst-case utilization for every transport. The final normal image was programmed
and verified with `DFMAX_MUTED_BENCH=OFF`, SHA-256
`4DEC64AE42906C2001308AE3A42388431703EF58D156D2473C5178A3F8F492B2`.
The final idle snapshot showed 78,737 blocks at nominal 44.1 kHz and 8x
without an input lock. PLL and QMI settings corresponded to 381 MHz and a
flash divider of 5. Both CFSR/HFSR pairs and the watchdog reason were zero.
The IRQ, fill callback, quantizer and FIR entry points were in SRAM.

## Remaining hardware work

Measure BCK, WS, data setup/hold, latch pulse width, balanced skew, and mute
transitions at the DAC pins. Check external I2S lock and drift, TCXO operation,
stack high-water marks, and long-duration playback across profiles. Capture
analog linearity, THD+N, ultrasonic noise and jitter with suitable instruments.
No change to the FIR arithmetic, GPIO drive, clock correction loop or SRAM
placement was justified by this single workload.
