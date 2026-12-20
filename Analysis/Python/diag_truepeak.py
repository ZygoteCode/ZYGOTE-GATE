"""Diagnostic: true-peak of the limiter output on the 15.5 kHz AM stress signal, measured with
three independent references (scipy polyphase 32x, FFT zero-padding 32x, long-sinc 64x)."""
import sys
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import render  # noqa: E402

fs = 48000.0
n = int(2 * fs)
t = np.arange(n) / fs
x = (0.9 * np.sin(2 * np.pi * 15500 * t) * np.sin(2 * np.pi * 3 * t))[None, :]
r = render.render("zsca", x, fs, {"defaults": "Vocal Cleanup", "gate.on": 0, "exp.on": 0, "lim.on": 1, "lookahead": 0,
                                  "lim.ceiling": -1, "lim.threshold": -1, "lim.truePeak": 1, "lim.input": 6})
y = r.output[0, int(0.05 * fs):int(1.95 * fs)]


def tp_scipy(v, f=32):
    return 20 * np.log10(np.max(np.abs(resample_poly(np.concatenate([np.zeros(64), v, np.zeros(64)]), f, 1, window=("kaiser", 12.0)))))


def tp_fft(v, f=32, chunk=8192):
    peak = 0.0
    for s in range(0, len(v) - chunk, chunk // 2):
        seg = v[s:s + chunk] * np.hanning(chunk) ** 0  # rectangular; keep the middle half only
        spec = np.fft.rfft(seg)
        up = np.fft.irfft(spec, chunk * f) * f
        mid = up[chunk * f // 4: 3 * chunk * f // 4]
        peak = max(peak, float(np.max(np.abs(mid))))
    return 20 * np.log10(peak)


def tp_sinc(v, f=64, half=256):
    # direct windowed-sinc interpolation around the largest samples
    idx = np.argsort(np.abs(v))[-400:]
    peak = 0.0
    k = np.arange(-half, half + 1)
    w = np.kaiser(2 * half + 1, 14.0)
    for i in idx:
        if i - half < 0 or i + half >= len(v):
            continue
        seg = v[i - half:i + half + 1]
        for frac in np.arange(-1.0, 1.0, 1.0 / f):
            peak = max(peak, abs(float(np.sum(seg * np.sinc(k - frac) * w))))
    return 20 * np.log10(peak)


print("sample peak", 20 * np.log10(np.max(np.abs(y))))
print("scipy 32x  ", tp_scipy(y))
print("fft 32x    ", tp_fft(y))
print("sinc 64x   ", tp_sinc(y))
print("input TP (scipy) after +6 dB drive:", tp_scipy(x[0] * 2.0))
