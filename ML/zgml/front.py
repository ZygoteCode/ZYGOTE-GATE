"""What the network hears. Every line has its counterpart in Source/DSP/Neural/NeuralFront.h; the parity test compares the two on the
same audio, so change both or none.

48 kHz. Every HOP = 128 samples (2.67 ms) two power spectra of the newest samples: 1024 samples (47 Hz per line, for the low bands and the
pitch) and 256 samples (for the high bands, where the ear and the consonants are fast). Both windows rise slowly and fall within 64
samples: the newest sound counts almost at once. 32 bands, 1.35 ERB apart. The trunk runs on every second frame.

All levels are decibels of the power in the band (a full-scale sine: -3 dB). They reach the network only as differences to levels of the
same band or of the same frame (model.py): the network cannot know how loud a recording is, by construction."""
from __future__ import annotations

import math

import torch

FS, HOP, STEP = 48000, 128, 256
LONG, SHORT, FALL = 1024, 256, 64
BANDS, FLOOR = 32, 1e-15
LINES, SMOOTH = 128, 8       # lines of the long spectrum shown to the network as detail (47 Hz to 6 kHz), and the half width of their mean
LAGS, LAG_LOW, LAG_HIGH = 48, 60, 640  # correlation at the periods of 800 to 75 Hz


def centres():
    def build(q):
        v = [50.0]
        for _ in range(BANDS - 1):
            v.append(v[-1] + max(58.6, q * 24.7 * (1 + 0.00437 * v[-1])))
        return v
    lo, hi = 0.2, 4.0
    for _ in range(60):
        q = 0.5 * (lo + hi)
        lo, hi = (q, hi) if build(q)[-1] < 20000.0 else (lo, q)
    return build(0.5 * (lo + hi))


def window(length, fall=FALL):
    rise = length - fall
    n = torch.arange(length, dtype=torch.float64)
    up = torch.sin(0.5 * math.pi * (n + 0.5) / rise) ** 2
    down = torch.cos(0.5 * math.pi * (n - rise + 0.5) / fall) ** 2
    return torch.where(n < rise, up, down)


def shares(size, fs=FS):
    """bins x bands: how a line is divided between its two nearest bands (rows sum to one)."""
    c = torch.tensor(centres(), dtype=torch.float64)
    f = torch.arange(size // 2 + 1, dtype=torch.float64) * fs / size
    b = torch.clamp(torch.searchsorted(c, f, right=True) - 1, 0, BANDS - 2)
    t = torch.clamp((f - c[b]) / (c[b + 1] - c[b]), 0, 1)
    m = torch.zeros(len(f), BANDS, dtype=torch.float64)
    m[torch.arange(len(f)), b] = 1 - t
    m[torch.arange(len(f)), b + 1] += t
    return m


def quick():
    """Per band: how much of its level comes from the short window (0 below 0.9 kHz, 1 above 2 kHz)."""
    c = centres()
    w = [c[1] - c[0]] + [0.5 * (c[i + 1] - c[i - 1]) for i in range(1, BANDS - 1)] + [c[-1] - c[-2]]
    return torch.tensor([min(1.0, max(0.0, (v - 160.0) / 150.0)) for v in w], dtype=torch.float64)


def centre():
    """Per band: how many hops after the end of a hop the frame ends that tells its gain. The filter of a hop is fully reached at the end of the
    hop, so the power window of the frame has to be centred there: 270 samples (2.1 hops) before the end of the long window, 93 (0.7) before
    that of the short one. (Taking the middle of the hop instead made every gate above 2 kHz open 2.7 ms late.)"""
    middle = lambda w: float(len(w) - ((w ** 2 * (torch.arange(len(w), dtype=torch.float64) + 0.5)).sum() / (w ** 2).sum())) / HOP
    a, b = middle(window(LONG)), middle(window(SHORT))
    return [round(a * (1 - float(q)) + b * float(q)) for q in quick()]


def lag_groups():
    """Edges of LAGS groups of neighbouring lags, spaced evenly in pitch."""
    e = [LAG_LOW * (LAG_HIGH / LAG_LOW) ** (i / LAGS) for i in range(LAGS + 1)]
    e = [round(v) for v in e]
    for i in range(1, LAGS + 1):
        e[i] = max(e[i], e[i - 1] + 1)
    return e


def send(x, device):
    """A small array of the processor to the card. An ordinary copy waits until the card has done everything that was asked of it before, and thirty
    of them in a step kept the card idle half of the time; this one does not wait."""
    x = torch.as_tensor(x)
    return x.pin_memory().to(device, non_blocking=True) if torch.device(device).type == "cuda" else x.to(device)


def db(power):
    return 10.0 * torch.log10(power + FLOOR)


def soft(d):
    """Level difference in decibels -> input of the network: 0.1 per dB near zero, never beyond 3."""
    return d / (10.0 + d.abs() / 3.0)


class Front:
    def __init__(self, device, dtype=torch.float32):
        to = dict(device=device, dtype=dtype)
        self.long, self.short = window(LONG).to(**to), window(SHORT).to(**to)
        gl, gs = shares(LONG), shares(SHORT)
        gl[0] = 0  # no level from the mean value
        gs[0] = 0
        q = quick()
        # band power = 2 / (N sum w^2) x sum |X|^2: the variance of the sound in the band, for tones and for noise
        self.power_long = 2.0 / (LONG * float((window(LONG) ** 2).sum()))
        self.gl = (gl * self.power_long * (1 - q)).to(**to)
        self.gs = (gs * 2.0 / (SHORT * float((window(SHORT) ** 2).sum())) * q).to(**to)
        self.gall = (gl * self.power_long).to(**to)
        e = lag_groups()
        self.lag_index = torch.tensor([[min(e[i] + j, e[i + 1] - 1) for j in range(max(b - a for a, b in zip(e, e[1:])))] for i in range(LAGS)], device=device)

    # ---- spectra of complete windows only: x has LONG + (frames - 1) HOP samples
    def spectra(self, x):
        a = torch.fft.rfft(x.unfold(-1, LONG, HOP) * self.long)
        b = torch.fft.rfft(x[..., LONG - SHORT:].unfold(-1, SHORT, HOP) * self.short)
        return a, b

    def fast(self, spectra):
        """Power of the bands at every hop: batch x frames x bands."""
        a, b = spectra
        return (a.real ** 2 + a.imag ** 2) @ self.gl + (b.real ** 2 + b.imag ** 2) @ self.gs

    def listen(self, x):
        """Everything the network gets, time first. x: batch x (LONG + 2 T HOP) samples -> 2 T + 1 hops, T steps.
        quick: hops x batch x bands (dB); level: steps x batch x bands (dB, long window); total: steps x batch; side: steps x batch x (LINES + LAGS)."""
        s = self.spectra(x)
        fast = db(self.fast(s)).transpose(0, 1)
        a = s[0][:, 1::2]                                # the newest frame of every step
        p = a.real ** 2 + a.imag ** 2
        bands = p @ self.gall
        level, total = db(bands).transpose(0, 1), db(bands.sum(-1)).transpose(0, 1)
        d = db(p[..., 1: LINES + SMOOTH + 1] * self.power_long)
        d = torch.cat([d[..., :1].expand(*d.shape[:-1], SMOOTH), d], -1)   # lines below the first count as the first
        c = torch.nn.functional.pad(d.cumsum(-1), (1, 0))
        width = 2 * SMOOTH + 1
        mean = (c[..., width:] - c[..., :-width]) / width
        detail = soft(d[..., SMOOTH: SMOOTH + LINES] - mean)
        # twice the length: the correlation of a frame with itself must not fold back at lags beyond half of it (voices below 94 Hz)
        q = torch.fft.rfft(x.unfold(-1, LONG, HOP)[:, 1::2] * self.long, 2 * LONG)
        r = torch.fft.irfft((q.real ** 2 + q.imag ** 2 + FLOOR / self.power_long).pow(1.0 / 3.0), 2 * LONG)
        r = r[..., self.lag_index].amax(-1) / r[..., :1]
        return {"quick": fast, "level": level, "total": total, "side": torch.cat([detail, r], -1).transpose(0, 1)}
