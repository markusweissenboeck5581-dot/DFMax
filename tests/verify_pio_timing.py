# SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial
"""Check simultaneous data edges and the nominal Soft-VCXO divider model."""
from pathlib import Path


def program(name):
    src = Path(f"pio/dac_out_{name}.pio").read_text()
    body = src.split(".wrap_target")[1].split(".wrap")[0]
    instructions, side = [], []
    for line in body.splitlines():
        code = line.split(";")[0].strip()
        if not code or code.endswith(":"):
            continue
        op, _, pins = code.partition("side")
        instructions.append(" ".join(op.split()))
        if pins:
            side.append(int(pins.strip(), 2))
    return instructions, side


inverse, _ = program("tda_sim_bal_n")
assert inverse == ["jmp x-- latch_loop", "mov x, isr", "out pins, 2",
                   "jmp x-- bitloop", "out pins, 2", "mov x, y"]
for name, latch in (("burrbrown", 0), ("tda_sim", 2)):
    ops, sides = program(name)
    assert ops == inverse
    assert sides == [latch, latch, latch ^ 2, latch ^ 3, latch ^ 2, latch ^ 3]

worst = 0
for fs in (44100, 48000, 88200, 96000, 176400, 192000):
    for osr in (1, 2, 4, 8):
        rate = fs * osr
        if rate > 384000:
            continue
        for cycles in (32, 40, 60, 64, 96, 128):
            base = 1080*352800 if fs % 44100 == 0 else 381000000
            fixed = int(base*256/(rate*cycles)+0.5)
            actual = 381000000*256/(fixed*cycles)
            worst = max(worst, abs(actual/rate - 1)*1e6)
            # Fractional clock steps occupy adjacent system-clock periods.
            periods = {((k+1)*fixed)//256 - (k*fixed)//256 for k in range(256)}
            assert max(periods)-min(periods) <= 1
assert worst < 200
print(f"Balanced PIO sequence and nominal divider model: worst {worst:.2f} ppm")
