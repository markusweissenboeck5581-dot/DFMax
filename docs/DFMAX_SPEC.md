# DFMax — Heritage Multibit & R-2R Digital Filter Specification

**Platform:** Raspberry Pi Pico 2 (RP2350, `381 MHz` @ `1.25 V`, Flash `÷5 = 76.2 MHz`, `307.2 MHz @ 1.20 V` fallback).  
**Lineage:** Branched from `DSPMax` commit `9aae9dc` (`DSPMax` remains completely untouched).  
**Purpose:** Dedicated, zero-compromise digital oversampling filter & deterministic PIO output engine for **heritage Multibit, R-2R, and hardware-strapped PCM DACs** — no SPI/I²C DAC control bloat. (Modern Delta-Sigma DACs with SPI/I²C register maps live in sibling project **`DFUni`**.)

## Core Architecture
- **Source → Target (DAC) → DSP & Audio → System** UI structure on 128×64 SSD1309 OLED + rotary encoder + USART CLI.
- **Sources:** `I2S Slave`, `S/PDIF` (GPIO 5 reserved), `Signal Generator` (64-bit internal).
- **30 Multibit Targets across 5 Vendor Groups** (`src/dac_targets.h`):
  - **Philips (8):** `TDA1540`, `TDA1541`, `TDA1541A`, `TDA1387`, `TDA1543`, `TDA1543A`, `TDA1545A`, `TDA1549`
  - **Burr-Brown (8):** `PCM56P`, `PCM58P`, `PCM61P`, `PCM63P`, `PCM1700`, `PCM1701`, `PCM1702`, `PCM1704`
  - **Analog Devices (7):** `AD1851`, `AD1856`, `AD1860`, `AD1861`, `AD1862`, `AD1864`, `AD1865`
  - **NPC (3):** `SM5861AP`, `SM5864AP`, `SM5865CM`
  - **Other / R-2R (4):** `D20400A`, `LC78815`, `uPD6376`, `Generic R-2R`
- **4 Output Topologies (all fitting existing RP2350 GPIO):**
  1. **Normal / Standard (`SE` / `SIM`):** `BB-RJ`, `TDA SIM`, `STD I2S`, `STD LJ`, `STD RJ`
  2. **Balanced (`BAL`):** 4-wire `±L/±R` via `PIO1 SM0+SM1` (`TDA1540/1541/A`, `Burr-Brown`, `Analog Devices`, `D20400A`) and 2-wire Dual-Mono (`+L/!L`, `+R/!R`) for `TDA1387` / `I2S` / `LJ` / `RJ`
  3. **Staggered (`STAG`):** 2-wire Sony CXD1244S 8Fs (`TDA1541/A`, `TDA1387`)
  4. **Staggered Balanced (`STAG BAL`):** 4-wire lock-step Sony CXD1244S 8Fs `±L/±R` (`PIO1 SM0+SM1`)
- **All 7 Audiophile FIR Profiles Active:** `Lin Sharp 255T`, `Lin Slow 63T`, `Apodizing 127T`, `MinPh Sharp 96T`, `MinPh Slow 48T`, `Low Disp 64T`, `Super Slow 8T`.
- **Strict Spec Enforcement (`dac_enforce_spec()`):** Locks interfaces, topologies, word widths, OSR (max `Fs_out`, max `BCK`, min `MCLK` ratio), `MCLK` requirement, and `DEM` availability strictly to the selected chip.
- **Exact 44.1 kHz Coherence (`381 MHz` / `1080 clk_sys` per sample):** `18` (`60 cyc`), `27` (`40 cyc`), `33.75` (`32 cyc`), `16.875` (`64 cyc`), `8.4375` (`128 cyc`).
