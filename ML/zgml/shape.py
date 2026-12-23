"""From gains per band to sound: a filter for every hop, faded from one to the next. How much delay it may use decides about its phase.

A filter that answers at once and has the gains G as its magnitude must be the minimum-phase one (Oppenheim and Schafer), and that has a price:
its phase follows the logarithm of the gains, so when gates between the harmonics of a singer open and close, the harmonics that pass are
shaken. With perfect gains the voice came out with an error 8 dB below it, worse than the noise that was taken away; no training can mend that.

A few samples of delay buy the phase back. With c_n the cepstrum of ln G and a delay of d samples

    ln H = c_0 + sum_(n >= 1) c_n ((1 + b_n) z^-n + (1 - b_n) z^n),     b_n = min(1, (n / d)^2)

has exactly the magnitude G for every b. Ripples of the response that need less than d samples get zero phase, longer ones minimum phase. With
d = 0 it is the minimum-phase filter, with a long delay the filter without any phase shift. At 2.7 ms the error falls to 21 dB below the
voice, as good as at 10.7 ms. With all gains at one ln G is zero and the filter is exactly an impulse after d samples.

The plug-in does the same in Source/DSP/Neural/ShapeFilter.h. Training runs through this very filter (Zheng et al. 2022 measured 0.27 to
0.30 PESQ between a filter shortened after training and one that was trained short)."""
from __future__ import annotations

import math

import torch

from .front import BANDS, HOP, shares

SIZE, TAPS, LONGEST = 1024, 512, 896     # transform; taps behind the centre; taps of the longest filter (what one transform can convolve)
LEAST = math.log(10 ** (-60 / 20))       # the deepest gain a filter is asked for
# What the user can choose in LIVE: the delay in samples, and the two gates of the network (model.LIVE) whose mean sets the filter. Half a hop has
# no gates of its own: it lies between those of none and one, and its 1.3 ms let the filter keep most of the phase.
OPTIONS = ((0, 0, 0), (64, 0, 1), (128, 1, 1), (256, 2, 2), (512, 3, 3))
DELAYS = tuple(o[0] for o in OPTIONS)


class Shape:
    def __init__(self, device, dtype=torch.float32, delays=DELAYS):
        to = dict(device=device, dtype=dtype)
        self.spread = shares(SIZE).T.to(**to)                                     # bands x lines, columns sum to one
        self.ramp = ((torch.arange(HOP, dtype=torch.float64) + 0.5) / HOP).to(**to)
        folds, turns, fades = [], [], []
        n = torch.arange(SIZE // 2 + 1, dtype=torch.float64)
        for d in delays:
            b = torch.clamp(n / d, max=1.0) ** 2 if d else torch.ones_like(n)
            w = torch.ones(SIZE, dtype=torch.float64)
            w[1: SIZE // 2] = 1 + b[1: SIZE // 2]
            w[SIZE // 2 + 1:] = (1 - b[1: SIZE // 2]).flip(0)
            folds.append(w)
            turns.append(torch.polar(torch.ones_like(n), -2 * math.pi * n * d / SIZE))
            t = torch.arange(LONGEST, dtype=torch.float64)
            end = min(d + TAPS, LONGEST)
            fall = min(TAPS // 2, end - d - 1)
            f = torch.where(t < end - fall, 1.0, torch.where(t < end, torch.cos(0.5 * math.pi * (t - (end - fall) + 0.5) / fall) ** 2, 0.0))
            rise = min(16, d)
            if rise:
                f[:rise] = torch.sin(0.5 * math.pi * (t[:rise] + 0.5) / rise) ** 2
            fades.append(f)
        self.fold = torch.stack(folds).to(**to)
        self.turn = torch.stack(turns).to(device=device, dtype=torch.complex64 if dtype == torch.float32 else torch.complex128)
        self.fade = torch.stack(fades).to(**to)

    def impulse(self, log_gain, which):
        """scenes x hops x bands: natural logarithms of the gains -> scenes x hops x LONGEST filter coefficients. which: per scene the number of
        its delay in DELAYS."""
        w = torch.as_tensor(which, device=self.fold.device)
        a = log_gain.clamp(min=LEAST) @ self.spread
        cepstrum = torch.fft.irfft(a, SIZE) * self.fold[w][:, None]
        return torch.fft.irfft(torch.exp(torch.fft.rfft(cepstrum)) * self.turn[w][:, None], SIZE)[..., :LONGEST] * self.fade[w][:, None]

    def apply(self, x, h):
        """x: batch x (SIZE - HOP + hops HOP) samples, h: batch x hops x taps -> batch x (hops - 1) HOP samples. The result belongs to the
        second hop onwards: hop k fades from filter k - 1 to filter k."""
        H = torch.fft.rfft(h, SIZE)
        X = torch.fft.rfft(x.unfold(-1, SIZE, HOP)[:, 1:])
        old = torch.fft.irfft(X * H[:, :-1], SIZE)[..., -HOP:]
        new = torch.fft.irfft(X * H[:, 1:], SIZE)[..., -HOP:]
        return (old + self.ramp * (new - old)).reshape(x.shape[0], -1)
