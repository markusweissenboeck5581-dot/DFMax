# SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial
"""Coherent 996.094 Hz tone at 192 kHz, -60 dBFS. No third-party packages."""
from cmath import exp
from math import log10, pi
from pathlib import Path
from struct import unpack


def fft(x):
    n = len(x)
    if n == 1:
        return x
    a, b = fft(x[::2]), fft(x[1::2])
    z = [v * exp(-2j*pi*i/n) for i, v in enumerate(b)]
    return [u+v for u, v in zip(a, z)] + [u-v for u, v in zip(a, z)]


n = 16384
data = unpack(f"<{3*n}i", Path("build_host/test_audio_quality/tones.bin").read_bytes())
noise = []
for order in range(3):
    bins = fft(data[order*n:(order+1)*n])
    power = [(2*abs(x)/(n*2**23))**2 for x in bins[:n//2]]
    tone = 10*log10(power[85])
    assert abs(tone+60) < 0.1
    power[85] = 0
    noise.append(10*log10(sum(power[2:1707])))
    print(f"Order {order}: {tone:.3f} dBFS, 23 Hz-20 kHz residual {noise[-1]:.2f} dBFS")
assert noise[0] < -98 and noise[1] < noise[0] and noise[2] < noise[1]
