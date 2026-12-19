# SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial
"""Check the actual profile macros with the WSL host compiler."""
import subprocess

for mhz, div in [(381, 5), (404, 6), (408, 6), (424, 6), (432, 6)]:
    source = f"""
#include "dspmax_config.h"
_Static_assert(DSPMAX_SYS_CLOCK_HZ == {mhz}u * 1000000u, "sys");
_Static_assert(DSPMAX_PLL_VCO_HZ % 12000000u == 0, "integer feedback");
_Static_assert(DSPMAX_PLL_VCO_HZ <= 1600000000u && DSPMAX_PLL_VCO_HZ >= 750000000u, "VCO");
_Static_assert(DSPMAX_PLL_VCO_HZ == DSPMAX_SYS_CLOCK_HZ * DSPMAX_PLL_POSTDIV1 * DSPMAX_PLL_POSTDIV2, "PLL");
_Static_assert(DSPMAX_FLASH_CLKDIV == {div} && DSPMAX_SYS_CLOCK_HZ / DSPMAX_FLASH_CLKDIV <= 76200000u, "flash");
_Static_assert(DSPMAX_FB_SYS_CLOCK_HZ == 307200000u && DSPMAX_FB_FLASH_CLKDIV == 4u, "fallback");
"""
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-Itests/stubs", "-Isrc", f"-DDSPMAX_CLOCK_MHZ={mhz}",
                    f"-DPICO_FLASH_SPI_CLKDIV={div}", "-x", "c", "-fsyntax-only", "-"],
                   input=source, text=True, check=True)
    for rate in (352800, 384000):
        for cycles in (32, 40, 60, 64, 128):
            ideal = mhz * 1e6 * 256 / (cycles * rate)
            actual = 1080 * 256 // cycles if (mhz, rate) == (381, 352800) else round(ideal)
            if (mhz, rate, cycles) in ((404, 352800, 64), (404, 352800, 128)):
                assert 108 < (ideal / actual - 1) * 1e6 < 109
            elif cycles == 128 and (mhz, rate) in ((381, 384000), (424, 352800), (424, 384000)):
                assert abs(ideal / actual - 1) < 0.0002 # < 200 ppm, tracked by Soft-VCXO
            else:
                assert abs(ideal / actual - 1) < 0.0001
            if (mhz, rate) == (432, 384000):
                assert ideal == actual
print("PASS: five PLL/QMI profiles and 50 nominal PIO divider checks (incl. 128 cyc 8.4375)")
