"""Deterministic test-signal generators (docs/MEASUREMENT_PROTOCOL.md, section 3).

All generators return float64 arrays shaped (channels, samples); the speech-like generator also
returns labelled segments (ground truth) so that metrics can be computed against known regions.
"""
from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np


@dataclass(frozen=True)
class Segment:
    label: str          # "word", "tail", "breath", "pause", "consonant"
    start: int
    end: int
    level_db: float = 0.0


def db_to_amp(db: float) -> float:
    return float(10.0 ** (db / 20.0))


def impulse(fs: float, seconds: float, at_s: float, amp: float = 0.5, channels: int = 1) -> np.ndarray:
    x = np.zeros((channels, int(round(seconds * fs))))
    x[:, int(round(at_s * fs))] = amp
    return x


def step(fs: float, seconds: float, at_s: float, low_db: float, high_db: float, freq: float = 1000.0,
         channels: int = 1) -> np.ndarray:
    n = int(round(seconds * fs))
    t = np.arange(n) / fs
    env = np.where(t < at_s, db_to_amp(low_db), db_to_amp(high_db))
    return np.tile(env * np.sin(2.0 * np.pi * freq * t), (channels, 1))


def stepped_sine(fs: float, levels_db, freq: float = 1000.0, step_s: float = 0.5, channels: int = 1):
    n_step = int(round(step_s * fs))
    t = np.arange(n_step * len(levels_db)) / fs
    env = np.repeat([db_to_amp(l) for l in levels_db], n_step)
    segs = [Segment("step", i * n_step, (i + 1) * n_step, float(l)) for i, l in enumerate(levels_db)]
    return np.tile(np.sin(2.0 * np.pi * freq * t) * env, (channels, 1)), segs


def log_sweep(fs: float, seconds: float, f0: float, f1: float, level_db: float, channels: int = 1) -> np.ndarray:
    t = np.arange(int(round(seconds * fs))) / fs
    k = np.log(f1 / f0)
    phase = 2.0 * np.pi * f0 * seconds / k * (np.exp(t / seconds * k) - 1.0)
    return np.tile(db_to_amp(level_db) * np.sin(phase), (channels, 1))


def multitone(fs: float, seconds: float, freqs, level_db: float, seed: int = 1, channels: int = 1) -> np.ndarray:
    rng = np.random.default_rng(seed)
    t = np.arange(int(round(seconds * fs))) / fs
    y = sum(np.sin(2.0 * np.pi * f * t + rng.uniform(0, 2 * np.pi)) for f in freqs)
    y = y / np.max(np.abs(y)) * db_to_amp(level_db)
    return np.tile(y, (channels, 1))


def white_noise(fs: float, seconds: float, rms_db: float, seed: int, channels: int = 1) -> np.ndarray:
    rng = np.random.default_rng(seed)
    return rng.normal(0.0, db_to_amp(rms_db), size=(channels, int(round(seconds * fs))))


def pink_noise(fs: float, seconds: float, rms_db: float, seed: int, channels: int = 1) -> np.ndarray:
    """1/sqrt(f) spectral shaping of white noise, normalised to the requested RMS."""
    rng = np.random.default_rng(seed)
    n = int(round(seconds * fs))
    out = np.empty((channels, n))
    f = np.fft.rfftfreq(n, 1.0 / fs)
    shaping = np.ones_like(f)
    shaping[1:] = 1.0 / np.sqrt(f[1:])
    shaping[0] = 0.0
    for c in range(channels):
        y = np.fft.irfft(np.fft.rfft(rng.normal(size=n)) * shaping, n)
        out[c] = y / np.sqrt(np.mean(y ** 2)) * db_to_amp(rms_db)
    return out


def fan_noise(fs: float, seconds: float, rms_db: float, seed: int, hum_hz: float = 120.0) -> np.ndarray:
    """Computer-fan-like noise: pink noise plus a blade-pass tone and slow amplitude wobble."""
    n = int(round(seconds * fs))
    t = np.arange(n) / fs
    y = pink_noise(fs, seconds, 0.0, seed)[0] + 0.3 * np.sin(2 * np.pi * hum_hz * t) * (1 + 0.1 * np.sin(2 * np.pi * 0.7 * t))
    return (y / np.sqrt(np.mean(y ** 2)) * db_to_amp(rms_db))[None, :]


def transient_bursts(fs: float, seconds: float, period_s: float, level_db: float, decay_s: float = 0.03,
                     freq: float = 180.0, channels: int = 1) -> np.ndarray:
    """Drum-like bursts: exponentially decaying low tone plus a short noise click."""
    rng = np.random.default_rng(3)
    n = int(round(seconds * fs))
    y = np.zeros(n)
    m = int(round(4 * decay_s * fs))
    tt = np.arange(m) / fs
    hit = np.exp(-tt / decay_s) * (np.sin(2 * np.pi * freq * tt) + 0.5 * rng.normal(size=m) * np.exp(-tt / 0.003))
    hit = hit / np.max(np.abs(hit)) * db_to_amp(level_db)
    for start in range(0, n - m, int(round(period_s * fs))):
        y[start:start + m] += hit
    return np.tile(y, (channels, 1))


def _vowel(fs: float, n: int, f0: float, rng) -> np.ndarray:
    t = np.arange(n) / fs
    vib = 1.0 + 0.004 * np.sin(2 * np.pi * 5.0 * t + rng.uniform(0, 6.28))
    phase = 2 * np.pi * np.cumsum(f0 * vib) / fs
    y = np.zeros(n)
    for k in range(1, int(4000 / f0)):
        # Simple formant weighting (F1 ~ 600 Hz, F2 ~ 1400 Hz) on a 1/k source.
        fk = k * f0
        w = 1.0 / k * (1.0 + 2.5 * np.exp(-((fk - 600) / 250) ** 2) + 1.5 * np.exp(-((fk - 1400) / 350) ** 2))
        y += w * np.sin(k * phase)
    return y / np.max(np.abs(y))


@dataclass
class Speech:
    x: np.ndarray                         # (1, samples)
    segments: list[Segment] = field(default_factory=list)


def speech_like(fs: float, seconds: float, word_db: float = -18.0, floor_db: float = -66.0, seed: int = 7,
                t60_s: float = 0.25, breath_db: tuple[float, float] = (-54.0, -44.0), f0: float = 140.0,
                noise: str = "pink", late_tail_threshold_db: float = -51.0) -> Speech:
    """Synthetic labelled speech: words of 2-4 syllables with natural offsets and a reverberant tail
    (exponential decay at 60 dB / t60), word-final fricatives, breaths before phrases (RMS level
    drawn from breath_db, i.e. 16-29 dB below the words as reported for real breaths) and pauses
    with stationary noise. Levels are peak dBFS for words, RMS dBFS for floor and breaths.

    Labels: word, tail (whole decay), late_tail (part of the decay whose peak level lies between
    late_tail_threshold_db and floor + 10 dB: what a classic gate cuts), consonant, breath and
    pause (noise only: after the tail has decayed, before the next breath)."""
    rng = np.random.default_rng(seed)
    n = int(round(seconds * fs))
    y = np.zeros(n)
    segs: list[Segment] = []
    pos = int(0.5 * fs)
    last_tail_end = pos
    while pos < n - int(1.5 * fs):
        # Breath before a phrase (200-450 ms, broadband noise shaped by a raised cosine).
        bl = int(rng.uniform(0.2, 0.45) * fs)
        b_db = float(rng.uniform(*breath_db))
        breath = rng.normal(size=bl) * np.sin(np.pi * np.arange(bl) / bl) ** 2
        breath = np.convolve(breath, np.ones(8) / 8, mode="same")
        breath *= db_to_amp(b_db) / np.sqrt(np.mean(breath ** 2) + 1e-20)
        y[pos:pos + bl] += breath
        segs.append(Segment("breath", pos, pos + bl, b_db))
        pos += bl + int(rng.uniform(0.05, 0.15) * fs)
        # Phrase: 3-6 words separated by short gaps.
        for _ in range(int(rng.integers(3, 7))):
            if pos > n - int(1.2 * fs):
                break
            wl = int(rng.uniform(0.25, 0.55) * fs)
            lvl = word_db + rng.uniform(-6.0, 0.0)
            v = _vowel(fs, wl, f0 * rng.uniform(0.9, 1.15), rng)
            env = np.ones(wl)
            a = int(0.015 * fs)
            env[:a] = np.linspace(0, 1, a)
            env *= 1.0 - 0.3 * np.sin(np.pi * np.arange(wl) / wl * rng.integers(2, 5)) ** 2  # syllables
            y[pos:pos + wl] += v * env * db_to_amp(lvl)
            segs.append(Segment("word", pos, pos + wl, lvl))
            end = pos + wl
            # Reverberant tail: decaying continuation (60 dB per t60).
            tl = int(min(1.5 * t60_s, 0.6) * fs)
            decay = 10.0 ** (-3.0 * np.arange(tl) / (t60_s * fs))
            tail = _vowel(fs, tl, f0, rng) * decay * db_to_amp(lvl - 6.0)
            y[end:end + tl] += tail[: max(0, min(tl, n - end))]
            segs.append(Segment("tail", end, min(n, end + tl), lvl - 6.0))
            rate = 60.0 / t60_s
            t_a = (lvl - 6.0 - late_tail_threshold_db) / rate
            t_b = (lvl - 6.0 - (floor_db + 10.0)) / rate
            if t_a > 0 and t_b - t_a > 0.02:
                a, b = end + int(t_a * fs), min(end + tl, end + int(t_b * fs))
                if b - a > int(0.02 * fs):
                    segs.append(Segment("late_tail", a, min(n, b), late_tail_threshold_db))
            last_tail_end = end + tl
            # Word-final fricative now and then (weak, high-frequency noise, 60-120 ms).
            if rng.uniform() < 0.4:
                fl = int(rng.uniform(0.06, 0.12) * fs)
                fr = np.diff(rng.normal(size=fl + 1))
                fr *= np.sin(np.pi * np.arange(fl) / fl) * db_to_amp(lvl - 24.0) / (np.std(fr) + 1e-12)
                y[end:end + fl] += fr[: max(0, min(fl, n - end))]
                segs.append(Segment("consonant", end, min(n, end + fl), lvl - 24.0))
            pos = end + int(rng.uniform(0.08, 0.25) * fs)
        gap = int(rng.uniform(0.9, 1.5) * fs)
        quiet_from = max(pos, last_tail_end) + int(0.1 * fs)
        quiet_to = pos + gap - int(0.02 * fs)
        if quiet_to - quiet_from > int(0.2 * fs):
            segs.append(Segment("pause", quiet_from, min(n, quiet_to), floor_db))
        pos += gap
    bg = pink_noise(fs, seconds, floor_db, seed + 100)[0] if noise == "pink" else white_noise(fs, seconds, floor_db, seed + 100)[0]
    return Speech(x=(y + bg)[None, :], segments=segs)


def asymmetric_stereo(fs: float, seconds: float, seed: int = 11) -> np.ndarray:
    """Left: speech-like phrases; right: the same 20 dB lower plus independent noise bursts."""
    s = speech_like(fs, seconds, seed=seed).x[0]
    r = 0.1 * s + white_noise(fs, seconds, -60.0, seed + 1)[0]
    burst = int(0.3 * fs)
    for k in range(int(seconds) - 1):
        r[int((k + 0.7) * fs):int((k + 0.7) * fs) + burst] += white_noise(fs, 0.3, -30.0, seed + 10 + k)[0]
    return np.vstack([s, r])
