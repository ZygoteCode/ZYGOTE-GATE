"""The four sound generators of synth.py as plain loops, so that real scenes can be made and looked at on the processor. Slow, for tests only:

    import processor                (from ML/tests; replaces the CUDA kernels in zgml.synth)"""
from __future__ import annotations

import math
import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import synth  # noqa: E402


def resample(pool, start, rate, n, taps=8):
    flat = pool.reshape(-1)
    out = torch.empty(len(start), n)
    i = torch.arange(n, dtype=torch.float64)
    for r in range(len(start)):
        a = i * float(rate[r]); q = a.floor(); f = (a - q).float(); q = q.long() + int(start[r])
        if float(rate[r]) == 1.0:
            out[r] = flat[q].float() / 32768; continue
        y = torch.zeros(n)
        s = torch.sin(math.pi * f)
        for j in range(1 - taps, taps + 1):
            d = f - j
            w = torch.cos(0.5 * math.pi * d / taps)
            y += flat[q + j].float() * w * w * torch.where(d.abs() < 1e-5, torch.ones(()), (-s if j & 1 else s) / (math.pi * d))
        out[r] = y / 32768
    return out

def series(f, a, p, n, fs):
    t = torch.arange(n, dtype=torch.float64) / fs
    out = torch.zeros(len(f), n)
    for r in range(len(f)):
        c = float(f[r, 0]) * t + float(f[r, 1]) * torch.sin(2 * math.pi * float(f[r, 2]) * t)
        c = (c - c.floor())
        for h in range(a.shape[1]):
            if float(a[r, h]) != 0:
                out[r] += float(a[r, h]) * torch.sin(2 * math.pi * (h + 1) * c + float(p[r, h])).float()
    return out

def events(e, base, fs):
    _, rows, n = base.shape
    out = torch.zeros(rows, n)
    for r in range(rows):
        for q in e[r].tolist():
            a, b = max(0, int((q[0] - q[1]) * fs)), min(n, int((q[0] + 9 * q[2]) * fs) + 1)
            if b <= a: continue
            d = torch.arange(a, b, dtype=torch.float32) / fs - q[0]
            w = torch.where(d < 0, (1 + d / q[1]).clamp(min=0), torch.exp(-d.clamp(min=0) / q[2]))
            k = int(q[4])
            if k < 3: c = base[k, r, a:b]
            else:
                c = torch.sin(math.pi * (2 * torch.fmod(q[5] * d, 1.0) + q[6]))
                if k == 3: c = c + 0.4 * base[1, r, a:b]
            out[r, a:b] += c * w * q[3]
    return out

def music(v, notes, d, air, fs):
    rows, n = air.shape
    t = torch.arange(n, dtype=torch.float32) / fs
    out = torch.zeros(rows, n)
    for r in range(rows):
        for k in range(v.shape[1]):
            q = v[r, k].tolist()
            at = (t / q[0]).long(); l = t - at * q[0]
            f = notes[r][(at + 61 * k) & 255]
            w = torch.exp(-l / q[2]) * torch.clamp(l / q[1], max=1.0) * q[4]
            ph = torch.fmod(f * l, 1.0); z = torch.zeros(n)
            for h in range(1, 13):
                z += torch.sin(2 * math.pi * h * ph) * h ** -q[3] * (f * h < 14000)
            out[r] += w * z
        q = d[r].tolist()
        l, b, c = torch.fmod(t, q[0]), torch.fmod(t + 0.5 * q[0], q[0]), torch.fmod(t, 0.25 * q[0])
        out[r] += q[1] * torch.sin(math.pi * (2 * (55 * l + 3 * (1 - torch.exp(-30 * l))))) * torch.exp(-l / 0.09)
        out[r] += air[r] * (q[2] * torch.exp(-b / 0.07) + q[3] * torch.exp(-c / 0.025))
    return out


synth.resample, synth.series, synth.events, synth.music = resample, series, events, music
