"""Measurement helpers (docs/MEASUREMENT_PROTOCOL.md, section 4)."""
from __future__ import annotations

import numpy as np
from scipy.signal import resample_poly


def db(x: float, floor: float = -150.0) -> float:
    return float(max(floor, 20.0 * np.log10(max(abs(x), 1e-30))))


def rms_db(x: np.ndarray) -> float:
    x = np.asarray(x, dtype=np.float64)
    return float(10.0 * np.log10(max(np.mean(x ** 2), 1e-30)))


def segment_rms_db(x: np.ndarray, start: int, end: int) -> float:
    return rms_db(x[..., start:end])


def sample_peak_db(x: np.ndarray) -> float:
    return db(float(np.max(np.abs(x))))


def true_peak_db(x: np.ndarray, factor: int = 32, chunk: int = 16384) -> float:
    """Reference true peak by band-limited (FFT zero-padding) interpolation, per channel.

    Overlapping chunks (50 %); only the middle half of each interpolated chunk is used, so every
    measured sample lies far from a chunk edge. The first and last quarter chunk of the signal are
    NOT measured: padding there would add an artificial discontinuity whose Gibbs overshoot is not
    part of the signal. Exact for band-limited content up to Nyquist (validated: <= 0.002 dB on
    faded sines up to 21 kHz). scipy's resample_poly with its default filter was found to read up to
    +0.33 dB high near the band edge (Analysis/Python/diag_truepeak.py)."""
    x = np.atleast_2d(np.asarray(x, dtype=np.float64))
    peak = 0.0
    for ch in x:
        if len(ch) < chunk:
            chunk = 1 << int(np.floor(np.log2(max(len(ch), 64))))
        for s in range(0, len(ch) - chunk + 1, chunk // 2):
            up = np.fft.irfft(np.fft.rfft(ch[s:s + chunk]), chunk * factor) * factor
            peak = max(peak, float(np.max(np.abs(up[chunk * factor // 4: 3 * chunk * factor // 4]))))
    return db(peak)


def thd_db(x: np.ndarray, fs: float, f0: float, harmonics: int = 10) -> float:
    """THD (harmonics 2..N re fundamental) from a Blackman-Harris windowed FFT of a steady tone."""
    x = np.asarray(x, dtype=np.float64)
    n = len(x)
    w = np.blackman(n)
    spec = np.abs(np.fft.rfft(x * w))
    freqs = np.fft.rfftfreq(n, 1.0 / fs)

    def band_power(f):
        idx = np.argmin(np.abs(freqs - f))
        lo, hi = max(0, idx - 4), min(len(spec), idx + 5)
        return float(np.sum(spec[lo:hi] ** 2))

    p1 = band_power(f0)
    ph = sum(band_power(k * f0) for k in range(2, harmonics + 1) if k * f0 < fs / 2 - 200)
    return float(10.0 * np.log10(max(ph, 1e-30) / max(p1, 1e-30)))


def envelope_db(x: np.ndarray, fs: float, tau_s: float = 0.005) -> np.ndarray:
    """One-pole mean-square envelope in dB (AES17 scale: a sine reads its peak level)."""
    a = np.exp(-1.0 / (tau_s * fs))
    p = 2.0 * np.asarray(x, dtype=np.float64) ** 2
    from scipy.signal import lfilter
    e = lfilter([1 - a], [1, -a], p)
    return 10.0 * np.log10(np.maximum(e, 1e-15))
