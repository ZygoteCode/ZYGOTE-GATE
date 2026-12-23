"""The sound generators against their formulas in 64 bit.        python ML/tests/test_synth.py        a few seconds"""
from __future__ import annotations

import math
import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import synth  # noqa: E402

FS, n, good = 48000, 60000, True


def check(name, value, limit):
    global good
    good &= value < limit
    print(f"{'ok  ' if value < limit else 'FAIL'} {name:60s} {value:7.1f} dB (limit {limit})")


def error(a, b):
    return float(20 * torch.log10((a.double() - b).pow(2).mean().sqrt() / b.pow(2).mean().sqrt()))


torch.cuda.set_per_process_memory_fraction(0.3)
d = dict(device="cuda", dtype=torch.float64)
t = torch.arange(n, **d)
for hz, rate in ((1000.0, 1.13), (9000.0, 0.87), (15000.0, 1.0), (15000.0, 1.0731)):
    k = torch.arange(200000, **d)
    pool = torch.round(20000 * torch.sin(2 * math.pi * hz * k / FS)).to(torch.int16)
    r = float(torch.tensor(rate))
    y = synth.resample(pool, torch.tensor([1000, 5000], device="cuda"), torch.tensor([rate, rate], device="cuda"), n)
    want = []
    for s in (1000, 5000):                                      # the windowed sinc in 64 bit
        q = (t * r).floor()
        f = t * r - q
        want.append(sum(pool[(s + q + j).long()].double() * torch.sinc(f - j) * torch.cos(0.5 * math.pi * (f - j) / 8) ** 2 for j in range(-7, 9)) / 32768)
    check(f"recording at speed {rate}, tone of {hz:.0f} Hz", error(y, torch.stack(want)), -90)
    print(f"     (distance from the ideal tone, a property of the 16 neighbours used: {error(y[0], 20000 / 32768 * torch.sin(2 * math.pi * hz * (1000 + t * r) / FS)):.0f} dB)")
torch.manual_seed(1)
f = torch.tensor([[50.0, 0.1, 0.7], [1230.0, 0.02, 2.0]], device="cuda")
a, p = torch.rand(2, 24, device="cuda"), torch.rand(2, 24, device="cuda") * 6
c = f[:, :1].double() * t / FS + f[:, 1:2].double() * torch.sin(2 * math.pi * f[:, 2:].double() * t / FS)
want = sum(a[:, h: h + 1].double() * torch.sin(2 * math.pi * (h + 1) * c + p[:, h: h + 1].double()) for h in range(24))
check("harmonic series with a swaying pitch", error(synth.series(f, a, p, n, FS), want), -60)
e = torch.tensor([[[0.2, 0.004, 0.05, 1.0, 4, 440.0, 0.3], [0.5, 0.001, 0.02, 0.5, 1, 0, 0]]], device="cuda")
base = torch.randn(3, 1, n, device="cuda")
s = t / FS
w = lambda at, up, down: torch.where(s < at, torch.clamp(1 + (s - at) / up, min=0), torch.exp(-(s - at).clamp(min=0) / down))
want = w(0.2, 0.004, 0.05) * torch.sin(math.pi * (2 * 440 * (s - 0.2) + 0.3)) + 0.5 * w(0.5, 0.001, 0.02) * base[1, 0].double()
check("events: a tone and a rustle", error(synth.events(e, base, FS)[0], want), -60)
print("the generators agree" if good else "A GENERATOR IS WRONG")
sys.exit(0 if good else 1)
