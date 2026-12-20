# DFMax — Heritage Multibit & R-2R Digital Filter (RP2350 / Pico 2)

Dedicated standalone fixed-point oversampling filter and deterministic PIO output engine for **heritage Multibit, R-2R, and hardware-strapped PCM DACs**. Branched cleanly from `DSPMax` (`9aae9dc`); modern Delta-Sigma DACs with SPI/I²C register control live in sibling project **`DFUni`**.

See [`docs/DFMAX_SPEC.md`](docs/DFMAX_SPEC.md) for the full architecture specification and [`GPIO_PINOUT.md`](GPIO_PINOUT.md) for the RP2350 Pico 2 pinout.

## Project Family

| Repository | Scope |
|---|---|
| [DSP_max](https://github.com/markusweissenboeck5581-dot/DSP_max) | Original baseline (kept intact) |
| **[DFMax](https://github.com/markusweissenboeck5581-dot/DFMax)** | Heritage Multibit & R-2R Digital Filter *(this repository)* |
| [DFUni](https://github.com/markusweissenboeck5581-dot/DFUni) | Modern Delta-Sigma DAC Controller (`|THD+N| >= 100 dB`, `I2C1`/`SPI1`) |

## Highlights
- **Source → Target (DAC) → DSP & Audio → System** UI structure (`128×64` SSD1309 OLED + rotary encoder + USART CLI).
- **30 Multibit Targets (5 vendors):** Philips (`TDA1540/1541/1541A/1387/1543/1543A/1545A/1549`), Burr-Brown (`PCM56P/58P/61P/63P/1700/1701/1702/1704`), Analog Devices (`AD1851/1856/1860/1861/1862/1864/1865`), NPC (`SM5861AP/5864AP/5865CM`), and Other/R-2R (`D20400A/LC78815/uPD6376/Generic R-2R`).
- **4 Output Topologies:** `Normal / SE / SIM`, `Balanced` (4-wire `±L/±R` or 2-wire Dual-Mono), `Staggered` (Sony CXD1244S 8Fs), and `Staggered Balanced` (4-wire lock-step 8Fs).
- **Selectable Interfaces:** `BB-RJ`, `SIM OB`, `STAG`, `STD I2S`, `STD LJ`, `STD RJ` — all maintaining exact `1080 clk_sys/sample` 44.1 kHz coherence at `381 MHz`.
- **All 7 Audiophile FIR Filters Active:** `Lin Sharp 255T`, `Lin Slow 63T`, `Apodizing 127T`, `MinPh Sharp 96T`, `MinPh Slow 48T`, `Low Disp 64T`, `Super Slow 8T`.
- **Strict Spec Enforcement (`dac_enforce_spec()`):** Only datasheet-valid interfaces, topologies, word widths, OSRs, MCLK locks, and DEM options can be selected.

## Output spectrum

Select **System → Display → Visualizer → FFT** and return to the home screen.
The first home page shows the spectrum, stereo RMS meters and volume. The
other two pages remain available through **Next home page**. Choose **Off**
to restore the original first page. **System → Save Config** saves the choice.
Existing display settings migrate with the visualizer off.

The analyzer copies both signed 24-bit PCM channels just before DAC packing,
after interpolation, gain, dither and noise shaping. It measures the digital
signal destined for the DAC. The display is independent of wire encoding,
phase inversion, balanced outputs and the analog output stage.

The foreground filters and downsamples the copy to 44.1 or 48 kHz, then
uses a 2048-point Hann-windowed FFT. The 32 bars show peak-bin levels
from −80 to 0 dBFS, combining stereo power so opposite phases remain visible.
Bands follow a logarithmic scale with a one-bin minimum at low frequencies.
Peak markers hold for 500 ms and levels fall at 20 dB/s. The display targets
15 frames/s, sending one OLED page per foreground pass. The audio interrupt
skips capture while a snapshot is owned by the analyzer.

Opening a menu, changing pages or entering the sine-wave saver suspends
capture and FFT processing. Playing audio does not reset the saver timer.

## OLED saver

Open **System → Display** using the encoder or the UART menu. Press to cycle
each value. Use **System → Save Config** to retain changes across restarts.
Existing saves keep their audio settings and start with the display defaults.

The display starts at 50% contrast, dims to 20% after 30 seconds, then shows
a sine trace at 2% after 120 seconds. Its head crosses the screen left to
right every five seconds by default, with an 80-column trail wrapping at the
edges. The trace spans 58 of 64 rows. It moves vertically by one row per pass
and reverses at the top and bottom. Sweep options are 3, 5, 8 and 10 seconds.

Both timers count from the last interaction. Set either timer to Off to skip
that stage. Wave mode takes priority. The two lower contrast levels are capped
at the preceding brightness. Home shift moves the home screen vertically by
one row each minute. Menu pages stay fixed.

Turn the encoder on the home screen to wake and adjust volume immediately.
Press to open the menu or hold to toggle mute. During the saver, the first
press only wakes the screen. In a menu the first turn also only wakes it.
Use **Next home page** in the main menu to cycle status pages. Audio playback
and UART status polling leave the saver running.

Encoder-only is the factory default. Select **DSP & Audio ? Volume ? Src**
or send `vol pot on` to enable the analog pot alongside the encoder.
Existing saved pot selections are retained. Send `vol pot off` and use
**System ? Save Config** to persist encoder-only operation.

## Validation
- Host UBSan tests: `wsl.exe -d Ubuntu -- bash tests/run_all_tests.sh` (**19 / 19 PASS**, UBSan clean).
- RP2350 Release build: `cmake --build build --config Release` (`381 MHz`, `1.25 V`, Flash `÷5`, `pico2`).
