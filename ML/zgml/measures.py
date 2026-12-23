"""How good is what a gate or a denoiser made of a recording? Works on any product: it needs only the clean voice, the mixture and the output.

Everything is computed on 1024-sample frames, one every 256 samples, in the 32 bands of the network or in single lines. No predictor of
listeners' votes decides here: the best of them misjudge a quarter of the pairs (docs/research/neural2_evaluation.md).

  what stays of the noise, against the input, dB; input and output pass a low cut at 100 Hz first (a low cut alone should not count as noise
  reduction); what lies 60 dB below the noise of the input counts as that: nobody hears the difference between -60 and -80 dB
    pause     where nobody speaks
    under     while somebody speaks, in bands where it is 10 dB above the voice
    wobble    how much the level of the remaining noise moves in the pauses, against how much it moved in the input
    music     log of the ratio of the kurtosis of the lines, output over input, in the pauses: chirps and gurgling (0.45 is one step of five)
    open      share of the pauses in which less than 10 dB is taken away, %
  what happens to the voice
    cut       share of it (weighted by loudness, bands where it is 10 dB above the noise) that comes out 3 dB or more too low, %
    cut8k     the same above 8 kHz
    gone      share of the phrases that come out 10 dB or more too low, %: soft words after loud ones
    begin     level of the first 40 ms of every phrase after a pause, against the clean voice, dB
    late      milliseconds from the start of a phrase until it stays within 3 dB of the clean voice (5 ms steps, 200 at most)
    end       level of the last part of every phrase, 15 to 45 dB below its loudest moment, against the clean voice, dB
  both
    lost      what is missing in the compressed spectrum (power 0.3)
    extra     what is too much in it
    sisdr, estoi     for comparison with the literature; estoi is deaf in the pauses and above 4 kHz
    pesq             only inside this laboratory, never to choose anything

Products differ in level: the output is first scaled so that the median band with a clear voice keeps its level (`gain`, dB). A product has one
such gain, not one per scene: a gate that stays shut on most of a voice would otherwise be turned up again and look perfect. exam.score takes
the median of its gains and lets a scene differ from it by 6 dB at most."""
from __future__ import annotations

import numpy as np

from .front import centres, shares

FS, N, HOP = 48000, 1024, 256
NAMES = ("pause", "under", "wobble", "music", "open", "cut", "cut8k", "gone", "begin", "late", "end", "lost", "extra", "sisdr", "pesq", "estoi", "gain")
_bank = shares(N).numpy().astype(np.float32)
_bank[0] = 0
_win = np.hanning(N + 1)[:-1].astype(np.float32)
_centre = np.array(centres())
FLOOR = -60.0


def db(p):
    return 10 * np.log10(np.maximum(p, 1e-14))


def lines(x):
    """frames x 513, power."""
    from scipy.fft import rfft
    X = rfft(np.lib.stride_tricks.sliding_window_view(np.asarray(x, np.float32), N)[::HOP] * _win, axis=1)
    return X.real ** 2 + X.imag ** 2


def low_cut(x, corner=100.0):
    """Nothing below 50 Hz, all from 150 Hz on. A gentle slope, so that phrases do not ring into the pauses."""
    from scipy.fft import irfft, next_fast_len, rfft
    n = next_fast_len(len(x) + 4096, real=True)
    f = np.linspace(0, FS / 2, n // 2 + 1, dtype=np.float32)
    return irfft(rfft(np.asarray(x, np.float32), n) * (0.5 - 0.5 * np.cos(np.pi * np.clip(f / corner - 0.5, 0, 1))), n)[: len(x)].astype(np.float32)


def runs(m):
    """(first, behind the last) of every stretch of True."""
    d = np.diff(np.r_[0, m.astype(int), 0])
    return list(zip(np.flatnonzero(d == 1), np.flatnonzero(d == -1)))


def track(x, step=240):
    """Level of 5 ms windows every 2.5 ms, dB."""
    c = np.cumsum(np.r_[0.0, x.astype(np.float64) ** 2])
    i = np.arange(0, len(x) - step, step // 2)
    return db((c[i + step] - c[i]) / step)


def regions(S, skip=0.0):
    """Frames with a voice, frames of pauses, and the levels they were found with."""
    e = db(S[:, 2:].sum(1))
    top = np.percentile(e, 97)
    start = np.arange(len(e)) * HOP / FS >= skip
    active = e > top - 35
    silent = e < top - 50
    pause = np.zeros_like(silent)
    for a, b in runs(silent):                                      # 100 ms after a phrase still belong to its end, 25 ms before the next one to its beginning
        a, b = (a + 19 if a else a), (b - 5 if b < len(e) else b)
        pause[max(a, 0): max(b, 0)] = True
    return e, top, active & start, pause & start


def measure(x, s, y, skip=0.0, slow=True, gain=None):
    """x: mixture, s: clean voice in it, y: output, all aligned, 48 kHz; gain: that of the product, dB (none: that of this scene). Returns a dictionary; a
    measure that the scene cannot answer is nan."""
    n = min(len(x), len(s), len(y))
    x, s, y = (np.asarray(a[:n], np.float32) for a in (x, s, y))
    r = dict.fromkeys(NAMES, float("nan"))
    X, S, Y, V = (lines(a) for a in (x, s, y, x - s))
    bx, bs, by, bv = (a @ _bank for a in (X, S, Y, V))
    voiced = bool(s.any())
    if voiced:
        e, top, active, pause = regions(S, skip)
        loud = bs.sum(1, keepdims=True)
        clear = (bs > 10 * bv) & (bs > 1e-3 * loud) & (bs > 1e-3 * np.percentile(bs, 97, axis=0)) & active[:, None]
        if clear.sum() > 50:
            r["gain"] = float(np.median(db(by[clear]) - db(bs[clear]))) if gain is None else float(gain)
            k = 10 ** (-r["gain"] / 10)
            Y, by, y = Y * k, by * k, y * np.float32(k ** 0.5)
            d, w = db(by[clear]) - db(bs[clear]), bs[clear] ** 0.3
            r["cut"] = float(100 * (w * (d < -3)).sum() / w.sum())
            high = np.broadcast_to(_centre > 8000, clear.shape)[clear]
            if high.sum() > 50:
                r["cut8k"] = float(100 * (w * (d < -3))[high].sum() / w[high].sum())
    else:
        pause = np.arange(len(X)) * HOP / FS >= skip
    if pause.sum() > 20 and bx[pause].sum() > 1e-9 * bx.sum():
        XH, YH = lines(low_cut(x)), lines(low_cut(y))
        hy, hx = YH @ _bank, XH @ _bank
        r["pause"] = max(FLOOR, float(db(hy[pause].sum()) - db(hx[pause].sum())))
        level = np.convolve(hy.sum(1), np.ones(4) / 4, "same")[pause]
        before = np.convolve(hx.sum(1), np.ones(4) / 4, "same")[pause]
        least = db(before.mean()) - 60
        r["wobble"] = float(np.std(np.maximum(db(level), least)) - np.std(np.maximum(db(before), least)))
        r["open"] = float(100 * np.mean((level > 0.1 * before) & (before > 1e-3 * before.mean())))
        k = lambda p: float(np.mean(p ** 2) / (np.mean(p) ** 2 + 1e-30))
        under = 10 ** (FLOOR / 10) * XH[pause][:, 4:171].astype(np.float64).mean(0) + 1e-20
        q = lambda P: (lambda p: p / (np.convolve(p.mean(1), np.ones(24) / 24, "same")[:, None] * p.mean(0, keepdims=True) / p.mean() + 1e-20))(P[pause][:, 4:171].astype(np.float64) + under)
        r["music"] = float(np.log(k(q(YH)) / k(q(XH))))                                 # after taking out slow changes and the spectrum: only the grain counts
    if not voiced:
        return r
    noisy = (bv > 10 * bs) & (bv > 1e-4 * loud) & active[:, None] & (_centre > 150)[None]                    # (a rumble reaches the bands next to it)
    if noisy.sum() > 50:
        r["under"] = max(FLOOR, float(db(by[noisy].sum()) - db(bx[noisy].sum())))
    phrases, spoken = [], e > top - 45                                             # breaks of less than 100 ms belong to the phrase
    for a, b in runs(spoken):
        if phrases and a - phrases[-1][1] < 19:
            phrases[-1][1] = b
        else:
            phrases.append([a, b])
    missed = []
    for a, b in phrases:
        if b - a >= 19 and a * HOP / FS >= skip:
            m = bs[a:b] > 4 * bv[a:b]
            if (bs[a:b] * m).sum() > 0.2 * bs[a:b].sum():
                missed.append(db((by[a:b] * m).sum()) < db((bs[a:b] * m).sum()) - 10)
    if missed:
        r["gone"] = float(100 * np.mean(missed))
    audible = bs > 2 * bv                                                          # beginnings and ends count where the noise does not hide them
    first, last = [], []
    for a, b in runs(e > top - 35):
        if a >= 19 and (e[a - 19: a] < top - 35).all() and a * HOP / FS > skip:
            f = slice(a, min(b, a + 8))
            m = audible[f]
            if (bs[f] * m).sum() > 0.1 * bs[f].sum():
                first.append(np.clip(db((by[f] * m).sum()) - db((bs[f] * m).sum()), -30, 6))
        if b + 28 < len(e) and (e[b: b + 19] < top - 35).all() and a * HOP / FS > skip:
            i = np.arange(max(a, b - 60), min(len(e), b + 60))
            i = i[(e[i] < top - 15) & (e[i] > top - 45) & (i > a + np.argmax(e[a:b]))]
            m = audible[i]
            if len(i) > 4 and (bs[i] * m).sum() > 0.1 * bs[i].sum():
                last.append(np.clip(db((by[i] * m).sum()) - db((bs[i] * m).sum()), -30, 6))
    r["begin"], r["end"] = (float(np.mean(v)) if v else float("nan") for v in (first, last))
    es, ev, ey, slow_ones = track(s), track(x - s), track(y), []
    peak = np.percentile(es, 97)
    for a, b in runs(es > peak - 30):                                               # phrases after 100 ms of silence, louder than the noise when they begin
        if a >= 40 and (es[a - 40: a] < peak - 30).all() and b - a >= 12 and a * 120 / FS > skip and (es[a: a + 12] > ev[a: a + 12] + 6).mean() > 0.7:
            low = ey[a: a + 92] < es[a: a + 92] - 3
            good = [i for i in range(80) if not low[i: i + 8].any()]
            slow_ones.append(2.5 * good[0] if good else 200.0)
    r["late"] = float(np.mean(slow_ones)) if slow_ones else float("nan")
    t = np.arange(len(S)) * HOP / FS >= skip
    unit = S[active].sum(1).mean() / 60                                             # a line of a voice with 60 strong lines
    a, b = ((np.maximum(P[t], 0) / unit) ** 0.15 for P in (S, Y))
    r["lost"], r["extra"] = float(100 * np.mean(np.maximum(a - b, 0) ** 2)), float(100 * np.mean(np.maximum(b - a, 0) ** 2))
    i = int(skip * FS)
    p, q = s[i:] - s[i:].mean(), y[i:] - y[i:].mean()
    k = float(p @ q) / (float(p @ p) + 1e-12)
    r["sisdr"] = float(db(k * k * float(p @ p)) - db(float(((q - k * p) ** 2).sum())))
    if slow:
        from pesq import NoUtterancesError, pesq
        from pystoi import stoi
        from scipy.signal import resample_poly
        c, d = (resample_poly(a[i:], 1, 3).astype(np.float32) for a in (s, y))
        try:
            r["pesq"] = float(pesq(16000, c, d, "wb"))
        except NoUtterancesError:
            pass
        r["estoi"] = float(100 * stoi(c, d, 16000, extended=True))
    return r
