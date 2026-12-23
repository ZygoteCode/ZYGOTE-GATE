"""From gains per band to sound, without delay: a minimum-phase filter for every hop, faded from one to the next.

Among all causal filters with a given magnitude response the minimum-phase one releases its energy first (Oppenheim and Schafer), so the
voice is not delayed; and with all gains at one the logarithm is zero, the cepstrum is zero, and the filter is exactly a unit impulse.
The plug-in does the same in Source/DSP/Neural/ShapeFilter.h. Training runs through this very filter (Zheng et al. 2022 measured 0.27 to
0.30 PESQ between a filter shortened after training and one that was trained short)."""
from __future__ import annotations

import math

import torch

from .front import BANDS, HOP, shares

SIZE, TAPS = 1024, 512
LEAST = math.log(10 ** (-60 / 20))  # the deepest gain a filter is asked for


class Shape:
    def __init__(self, device, dtype=torch.float32):
        self.spread = shares(SIZE).T.to(device=device, dtype=dtype)          # bands x lines, columns sum to one
        n = torch.arange(TAPS, dtype=torch.float64)
        fade = torch.where(n < TAPS // 2, torch.ones_like(n), torch.cos(0.5 * math.pi * (n - TAPS // 2 + 0.5) / (TAPS // 2)) ** 2)
        self.fade = fade.to(device=device, dtype=dtype)
        self.ramp = ((torch.arange(HOP, dtype=torch.float64) + 0.5) / HOP).to(device=device, dtype=dtype)
        fold = torch.zeros(SIZE, dtype=torch.float64)
        fold[0] = fold[SIZE // 2] = 1
        fold[1: SIZE // 2] = 2
        self.fold = fold.to(device=device, dtype=dtype)

    def impulse(self, log_gain):
        """... x bands natural logarithms of the gains -> ... x TAPS filter coefficients."""
        a = log_gain.clamp(min=LEAST) @ self.spread
        cepstrum = torch.fft.irfft(a, SIZE) * self.fold
        return torch.fft.irfft(torch.exp(torch.fft.rfft(cepstrum)), SIZE)[..., :TAPS] * self.fade

    def apply(self, x, h):
        """x: batch x (SIZE - HOP + hops HOP) samples, h: batch x hops x TAPS -> batch x (hops - 1) HOP samples. The result belongs to the
        second hop onwards: hop k fades from filter k - 1 to filter k."""
        H = torch.fft.rfft(h, SIZE)
        X = torch.fft.rfft(x.unfold(-1, SIZE, HOP)[:, 1:])
        old = torch.fft.irfft(X * H[:, :-1], SIZE)[..., -HOP:]
        new = torch.fft.irfft(X * H[:, 1:], SIZE)[..., -HOP:]
        return (old + self.ramp * (new - old)).reshape(x.shape[0], -1)
