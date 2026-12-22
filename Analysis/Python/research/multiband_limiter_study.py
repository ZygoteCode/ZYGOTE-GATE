"""Study: does a two-band ("low band first") limiter beat the wideband one? (item 9 of v0.3)

The question a multiband limiter answers: when the overs come from the low band (plosive pops,
proximity-effect bumps, a kick or bass under a vocal), a wideband limiter ducks the whole signal,
the voice included. A low band that is reduced first leaves the voice alone.

Prototype (offline, Python): subtractive split low = LR4 low-pass fc, high = x - low (the bands sum
to the input exactly, so with no reduction the path is transparent). Per sample, the largest low-band
gain that keeps |g low + high| at or below the ceiling is computed (g in [g_min, 1]; where the high
band alone is over, g = g_min and the rest is left to the wideband stage); its reduction in dB is
shaped like the plugin's attack (running maximum + moving average over the lookahead W) and released
in 80 ms. The result y1 = g low + high then goes through the plugin's own wideband true-peak limiter
(zygate_render, same settings as the wideband case). Both outputs are aligned to the input.

Measured, wideband vs two-band, at the same ceiling (-1 dBTP) and drive:
  mid-band change during low-band events   band-passed 250 Hz - 4 kHz, output re input (dB), the voice
  mid-band change elsewhere
  low-band change during events             the cost: how much the low band is reduced
  integrated loudness (BS.1770, the plugin meter), worst true peak (32x reference)
  IMD: 60 Hz + 1 kHz two-tone (4:1), 1 kHz sidebands at +-60/120 Hz re the 1 kHz tone, 6 dB over

Material: PTDB-TUG speech with plosive-like low-frequency pops (40-120 Hz bursts, 40 ms), VocalSet
singing over a synthetic kick (55 Hz, 150 ms decay, 120 BPM), and the two-tone signal.
Run: .venv/Scripts/python.exe Analysis/Python/research/multiband_limiter_study.py [--write]
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from scipy.ndimage import maximum_filter1d, uniform_filter1d
from scipy.signal import butter, lfilter, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zg import metrics, render  # noqa: E402
from run_real_recordings import FS, PTDB, VOCALSET, load  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]


def lr4_lp(x, fc):
    sos = butter(2, fc, "low", fs=FS, output="sos")
    return sosfilt(sos, sosfilt(sos, x))


def band(x, lo, hi):
    return lr4_lp(x, hi) - lr4_lp(lr4_lp(x, hi), lo)


def env_db(x, tau=0.010):
    a = np.exp(-1.0 / (tau * FS))
    return 10 * np.log10(np.maximum(lfilter([1 - a], [1, -a], 2.0 * x * x), 1e-15))


def low_first(x, ceiling_db, drive_db, fc=150.0, w_ms=1.5, rel_ms=80.0, gmin_db=-18.0, hold_ms=0.0):
    """Two-band pre-stage. Returns (y1, low-band gain dB trajectory)."""
    c = 10 ** (ceiling_db / 20) * 10 ** (-drive_db / 20)  # the ceiling at the input scale
    low = lr4_lp(x, fc)
    high = x - low
    gmin = 10 ** (gmin_db / 20)
    # largest g with |g low + high| <= c (per sample)
    g = np.ones_like(x)
    over = np.abs(x) > c
    lo, hi = low[over], high[over]
    with np.errstate(divide="ignore", invalid="ignore"):
        # g low + high = +-c  ->  g = (s c - high) / low, s = sign(low): the value of g in [0, 1] closest to 1
        cand = (np.sign(lo) * c - hi) / lo
    cand = np.where(np.abs(hi) > c, 1.0, cand)  # the high band alone is over: the wideband stage's job
    g[over] = np.clip(np.nan_to_num(cand, nan=gmin), gmin, 1.0)
    red = -20 * np.log10(g)                      # reduction, dB >= 0
    w = max(1, int(round(w_ms * 1e-3 * FS)))
    shaped = uniform_filter1d(maximum_filter1d(red, size=w + 1), size=w + 1)
    if hold_ms > 0.0:  # release hold (as the wideband limiter): steady over low-frequency cycles
        h = max(1, int(round(hold_ms * 1e-3 * FS)))
        shaped = maximum_filter1d(shaped, size=h, origin=-(h // 2))
    # ^ centred so that the shaped reduction covers each sample's own demand (offline: no latency)
    a = np.exp(-1.0 / (rel_ms * 1e-3 * FS))
    out = np.empty_like(shaped)
    prev = 0.0
    for i, v in enumerate(shaped):          # release: max(attack path, a * previous)
        prev = v if v > a * prev else a * prev
        out[i] = prev
    gl = 10 ** (-out / 20)
    return gl * low + high, -out


def wideband(x, drive_db, ceiling_db=-1.0):
    st = {"gate.on": 0, "exp.on": 0, "lim.on": 1, "lim.input": drive_db, "lim.threshold": ceiling_db, "lim.ceiling": ceiling_db,
          "lim.truePeak": 1, "lim.os": "4x", "lim.lookahead": 1.5, "lim.release": 80, "lim.transient": 0.5, "lookahead": 0}
    r = render.render("zsca", np.vstack([x, x]), FS, st, columns=["limiter_gr"])
    return r.output[0][: len(x)], r.meta.get("lufs_integrated")


VARIANT = {}


def compare(name, x, events, drive_db, ceiling_db=-1.0):
    y_wb, lufs_wb = wideband(x, drive_db, ceiling_db)
    y1, gl = low_first(x, ceiling_db, drive_db, **VARIANT)
    y_mb, lufs_mb = wideband(y1, drive_db, ceiling_db)
    g = 10 ** (drive_db / 20)
    mid_in = env_db(band(x * g, 250.0, 4000.0))
    low_in = env_db(lr4_lp(x * g, 150.0))
    act = mid_in > np.max(mid_in) - 40.0
    res = {}
    for label, y in (("wideband", y_wb), ("two-band", y_mb)):
        d_mid = env_db(band(y, 250.0, 4000.0)) - mid_in
        d_low = env_db(lr4_lp(y, 150.0)) - low_in
        lact = low_in > np.max(low_in) - 30.0
        res[label] = {
            "mid change during events dB": float(np.mean(d_mid[events & act])),
            "mid change elsewhere dB": float(np.mean(d_mid[(~events) & act])),
            "low change during events dB": float(np.mean(d_low[events & lact])) if np.any(events & lact) else 0.0,
            "integrated LUFS": (lufs_wb if label == "wideband" else lufs_mb),
            "true peak dBTP": float(metrics.true_peak_db(y)),
        }
    res["low-band gain min dB"] = float(np.min(gl))
    print(f"\n{name}  (drive {drive_db} dB)")
    for k in res["wideband"]:
        a, b = res["wideband"][k], res["two-band"][k]
        print(f"  {k:32s} wideband {a:8.2f}   two-band {b:8.2f}")
    return res


def speech_with_pops(seed=3):
    rng = np.random.default_rng(seed)
    parts = []
    for spk, gender in (("F03", "FEMALE"), ("M03", "MALE"), ("F08", "FEMALE"), ("M08", "MALE")):
        for f in sorted((PTDB / gender / "MIC" / spk).glob("*.wav"))[:3]:
            v = load(f)
            v = v / (np.max(np.abs(v)) + 1e-12) * 10 ** (-6.0 / 20)
            parts += [v, np.zeros(int(0.4 * FS))]
    x = np.concatenate(parts)
    events = np.zeros(len(x), bool)
    pop = np.zeros(len(x))
    env = env_db(x, 0.02)
    onsets = np.flatnonzero((env[1:] > np.max(env) - 25) & (env[:-1] <= np.max(env) - 25))
    for o in onsets[::2]:  # a pop at every other word onset (p, b): 40-120 Hz, 40 ms, peak about the speech peak
        n = int(0.06 * FS)
        t = np.arange(n) / FS
        b = np.sin(2 * np.pi * rng.uniform(40.0, 120.0) * t) * np.exp(-t / 0.02) * 10 ** (rng.uniform(-6.0, 0.0) / 20)
        e = min(len(x), o + n)
        pop[o:e] += b[: e - o]
        events[o:e] = True
    return x + pop, events


def singing_with_kick():
    parts = []
    for singer in ("female3", "male3"):
        for f in sorted((VOCALSET / singer / "excerpts" / "straight").glob("*.wav"))[:2]:
            v = load(f)
            parts.append(v / (np.max(np.abs(v)) + 1e-12) * 10 ** (-6.0 / 20))
    x = np.concatenate(parts)
    kick = np.zeros(len(x))
    events = np.zeros(len(x), bool)
    period = int(0.5 * FS)
    n = int(0.25 * FS)
    t = np.arange(n) / FS
    k = np.sin(2 * np.pi * 55.0 * t * (1.0 + 0.8 * np.exp(-t / 0.01))) * np.exp(-t / 0.15) * 10 ** (-4.0 / 20)
    for o in range(0, len(x) - n, period):
        kick[o:o + n] += k
        events[o:o + int(0.15 * FS)] = True
    return x + kick, events


def two_tone():
    t = np.arange(int(4 * FS)) / FS
    x = 0.8 * np.sin(2 * np.pi * 60.0 * t) + 0.2 * np.sin(2 * np.pi * 1000.0 * t)
    return x / np.max(np.abs(x)) * 10 ** (-6.0 / 20), np.ones(len(t), bool)


def imd_db(y):
    seg = y[int(0.5 * FS):]
    win = np.hanning(len(seg))
    sp = np.abs(np.fft.rfft(seg * win))
    f = np.fft.rfftfreq(len(seg), 1 / FS)
    def amp(fr):
        i = int(round(fr * len(seg) / FS))
        return np.max(sp[i - 2:i + 3])
    carrier = amp(1000.0)
    side = np.sqrt(sum(amp(1000.0 + s) ** 2 for s in (-120.0, -60.0, 60.0, 120.0)))
    return 20 * np.log10(side / carrier)


def main():
    if "--variant" in sys.argv:
        VARIANT.update(json.loads(sys.argv[sys.argv.index("--variant") + 1]))
        print("variant", VARIANT)
    out = {}
    x, ev = speech_with_pops()
    out["speech with plosive pops"] = compare("speech with plosive pops", x, ev, drive_db=6.0)
    x, ev = singing_with_kick()
    out["singing over a kick"] = compare("singing over a kick", x, ev, drive_db=6.0)
    x, ev = two_tone()
    y_wb, _ = wideband(x, 6.0)
    y1, _ = low_first(x, -1.0, 6.0, **VARIANT)
    y_mb, _ = wideband(y1, 6.0)
    out["two-tone IMD"] = {"wideband dB": float(imd_db(y_wb)), "two-band dB": float(imd_db(y_mb))}
    print(f"\ntwo-tone 60 Hz + 1 kHz, 6 dB over: IMD sidebands re 1 kHz  wideband {out['two-tone IMD']['wideband dB']:.1f} dB   two-band {out['two-tone IMD']['two-band dB']:.1f} dB")
    if "--write" in sys.argv:
        p = ROOT / "Analysis" / "Reports" / "multiband_limiter_study.json"
        p.write_text(json.dumps(out, indent=1), encoding="utf-8")
        print("written", p)


if __name__ == "__main__":
    main()
