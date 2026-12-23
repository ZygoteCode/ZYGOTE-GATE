"""The filter of the live gates: exact magnitude, exact impulse, delay, and what its phase does to a voice.        python ML/tests/test_shape.py"""
from __future__ import annotations

import math
import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import shape as S  # noqa: E402
from zgml.front import BANDS, FS, HOP, centres  # noqa: E402

torch.set_num_threads(2)
torch.manual_seed(1)
good, D = True, torch.float64
f = S.Shape("cpu", D)
ALL = list(range(len(S.DELAYS)))


def check(name, value, limit, unit="", below=True):
    global good
    fine = value < limit if below else value > limit
    good &= fine
    print(f"{'ok  ' if fine else 'FAIL'} {name:78s} {value:9.3g}{unit} (limit {limit:g})")


one = f.impulse(torch.zeros(len(ALL), 1, BANDS, dtype=D), ALL)[:, 0]
want = torch.zeros_like(one)
for i, d in enumerate(S.DELAYS):
    want[i, d] = 1
check("open gates: distance from an impulse after the delay", float((one - want * f.fade[torch.arange(len(ALL)), torch.tensor(S.DELAYS)][:, None]).abs().max()), 1e-12)
check("the fade leaves the centre of the filter alone", float((f.fade[torch.arange(len(ALL)), torch.tensor(S.DELAYS)] - 1).abs().max()), 1e-12)
g = torch.nn.functional.interpolate(torch.randn(1, 1, 9, dtype=D) * 1.2, BANDS, mode="linear", align_corners=True)[0]          # smooth gains, +-10 dB
h = f.impulse(g.expand(len(ALL), 1, -1), ALL)[:, 0]
a = 20 * torch.log10(torch.fft.rfft(h, 4096).abs())
b = 20 / math.log(10) * torch.nn.functional.interpolate((g @ f.spread)[None], 2049, mode="linear", align_corners=True)[0, 0]
for i, d in enumerate(S.DELAYS):
    check(f"smooth gains, delay {d}: magnitude against the wanted one, rms above 200 Hz", float((a[i, 18:] - b[18:]).pow(2).mean().sqrt()), 1.0, " dB")
# a singer's harmonics while the gates between them move
n = FS
t = torch.arange(n, dtype=D) / FS
x = sum(torch.sin(2 * math.pi * 440 * k * t + k) / k for k in range(1, 30)) * 0.1
c = torch.tensor(centres(), dtype=D)
edge = torch.cat([c[:1] * 0, c, c[-1:] * 2])
near = ((440 * torch.arange(1, 30)[None] >= edge[:-2, None]) & (440 * torch.arange(1, 30)[None] <= edge[2:, None])).any(1)               # bands that share a line with a harmonic
hops = n // HOP
move = 0.5 - 0.5 * torch.cos(2 * math.pi * 9 * torch.arange(hops, dtype=D) * HOP / FS)                                          # nine times a second
gain = torch.where(near[None], 0.0, S.LEAST * move[:, None])
print(f"     {int(near.sum())} of {BANDS} bands stay open, the others open and close nine times a second")
errors = []
for i, d in enumerate(S.DELAYS):
    h = f.impulse(gain[None], [i])
    y = f.apply(torch.nn.functional.pad(x, (S.SIZE - HOP, d))[None][:, d:], h)[0]                                              # the sound that the filter centres on
    r = x[HOP: HOP + len(y)]
    k = slice(4000, len(y) - 4000)
    errors.append(10 * math.log10(float((y[k] - r[k]).pow(2).mean() / r[k].pow(2).mean())))
print("     error of the harmonics that should pass untouched, dB:", ", ".join(f"{d}: {e:.1f}" for d, e in zip(S.DELAYS, errors)))
check("128 samples of delay take at least 5 dB of that error away", errors[S.DELAYS.index(128)], errors[0] - 5, " dB")
check("256 samples at least 10 dB", errors[S.DELAYS.index(256)], errors[0] - 10, " dB")
print("the filters are right" if good else "A FILTER IS WRONG")
sys.exit(0 if good else 1)
