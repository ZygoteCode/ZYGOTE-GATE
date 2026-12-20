"""Floor-tracking stress test on continuous program without pauses (docs/MEASUREMENT_PROTOCOL.md 4.8).

Material (nothing is redistributed):
  * continuous singing: VocalSet (CC BY 4.0) scales, arpeggios and long tones of four singers, read
    from the local copy kept in ZYGOTE-TUNE, silence trimmed and joined with 20 ms crossfades;
  * continuous synthetic music: a harmonic chord with tremolo and slow crescendi, no pauses;
  * reference: synthetic speech with pauses.
Pink noise at -60 dBFS RMS is added to each (the true floor reads -57 dB on the AES17 scale).
The ZSCA renderer reports the floor estimate per sample (telemetry); with the gate and the
Adaptive expander on, the downward gain applied to the program shows the consequence of an
over-estimated floor.
Run: .venv/Scripts/python.exe Analysis/Python/run_floor_stress.py [--write]"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import render, signals  # noqa: E402

FS = 48000.0
ROOT = Path(__file__).resolve().parents[2]
VOCALSET = ROOT.parent / "ZYGOTE-TUNE" / "Research" / "Datasets" / "VocalSet" / "extracted" / "FULL"
TRUE_FLOOR_AES17 = -57.0


def load(path: Path) -> np.ndarray:
    sr, x = wavfile.read(path)
    x = x.astype(np.float64)
    if x.dtype.kind in "iu" or np.max(np.abs(x)) > 2.0:
        x /= 32768.0
    if x.ndim > 1:
        x = x.mean(axis=1)
    if sr != int(FS):
        x = resample_poly(x, int(FS), sr)
    return x


def trim(x: np.ndarray, rel_db: float = -40.0) -> np.ndarray:
    env = np.convolve(x * x, np.ones(480) / 480, mode="same")
    thr = np.max(env) * 10 ** (rel_db / 10)
    idx = np.where(env > thr)[0]
    return x[idx[0]: idx[-1]] if len(idx) else x


def continuous_singing(seconds: float = 60.0) -> np.ndarray:
    parts = []
    for singer in ("female1", "female3", "male1", "male3"):
        for sub in ("scales/slow_forte", "arpeggios/slow_piano", "long_tones/straight", "scales/vibrato"):
            files = sorted((VOCALSET / singer / sub).glob("*.wav"))[:2]
            for f in files:
                y = trim(load(f))
                parts.append(y / (np.max(np.abs(y)) + 1e-12) * 10 ** (-6 / 20))
    xf = int(0.02 * FS)
    out = parts[0]
    ramp = np.linspace(0.0, 1.0, xf)
    for p in parts[1:]:
        out = np.concatenate([out[:-xf], out[-xf:] * (1 - ramp) + p[:xf] * ramp, p[xf:]])
        if len(out) > seconds * FS:
            break
    return out[: int(seconds * FS)]


def continuous_music(seconds: float = 60.0, seed: int = 3) -> np.ndarray:
    n = int(seconds * FS)
    t = np.arange(n) / FS
    rng = np.random.default_rng(seed)
    y = np.zeros(n)
    for f0 in (196.0, 246.9, 293.7):
        for k in range(1, 9):
            y += np.sin(2 * np.pi * f0 * k * t + rng.uniform(0, 6.28)) / k
    trem = 1.0 + 0.3 * np.sin(2 * np.pi * 5.5 * t)
    swell = 10 ** ((-18.0 + 12.0 * np.sin(2 * np.pi * t / 17.0)) / 20)  # -30 .. -6 dBFS swells
    y = y / np.max(np.abs(y)) * trem * swell
    return y


def measure(name: str, program: np.ndarray, settings: dict) -> dict:
    noise = signals.pink_noise(FS, len(program) / FS, -60.0, 77)[0][: len(program)]
    x = (program + noise)[None, :]
    r = render.render("zsca", x, FS, settings)
    floor = r.column("floor")
    down = r.column("downward_gain")
    t0 = int(5 * FS)
    err = floor[t0:] - TRUE_FLOOR_AES17
    prog_env = np.convolve(program ** 2, np.ones(960) / 960, mode="same")
    active = prog_env[t0:] > 10 ** (-40 / 10)  # program clearly present
    return {
        "signal": name,
        "floor_error_mean_db": float(np.mean(err)),
        "floor_error_max_db": float(np.max(err)),
        "time_floor_over_6db_pct": float(100 * np.mean(err > 6.0)),
        "downward_gain_on_program_mean_db": float(np.mean(down[t0:][active])),
        "downward_gain_on_program_p5_db": float(np.percentile(down[t0:][active], 5)),
    }


def lead_in_then_singing() -> tuple[dict, None]:
    """3 s of noise only (the floor is acquired), then 57 s of continuous singing: the estimate
    must stay at the acquired floor."""
    prog = np.concatenate([np.zeros(int(3 * FS)), continuous_singing(57.0)])
    return measure("noise lead-in, then continuous singing", prog, BASE), None


def hum_appears() -> dict:
    """Pink noise at -60 dBFS; at 10 s a steady 100 Hz hum with harmonics (-45 dBFS RMS) starts
    and stays. A stationary tonal source must be acquired as the new floor within ~10 s."""
    n = int(40 * FS)
    t = np.arange(n) / FS
    hum = sum(np.sin(2 * np.pi * 100.0 * k * t) / k for k in range(1, 12))
    hum = hum / np.sqrt(np.mean(hum ** 2)) * 10 ** (-45 / 20) * (t >= 10.0)
    noise = signals.pink_noise(FS, n / FS, -60.0, 78)[0][:n]
    r = render.render("zsca", (hum + noise)[None, :], FS, BASE)
    floor = r.column("floor")
    target = -45.0 + 3.0  # AES17 scale of the hum (it dominates the noise)
    follow = next((i / FS - 10.0 for i in range(int(10 * FS), n, 480) if floor[i] > target - 3.0), None)
    return {"signal": "steady hum appears at 10 s", "time_to_acquire_hum_s": follow,
            "floor_at_35_40s_db": float(np.mean(floor[int(35 * FS):])), "hum_aes17_db": target}


BASE = {"defaults": "Singing", "gate.on": 1, "exp.on": 1, "exp.character": "Adaptive", "lim.on": 0, "floorMode": "Auto"}

if __name__ == "__main__":
    base = {"defaults": "Singing", "gate.on": 1, "exp.on": 1, "exp.character": "Adaptive", "lim.on": 0, "floorMode": "Auto"}
    rows = []
    if VOCALSET.exists():
        rows.append(measure("continuous singing (VocalSet)", continuous_singing(), base))
    rows.append(measure("continuous music (synthetic)", continuous_music(), base))
    sp = signals.speech_like(FS, 60.0, word_db=-12, floor_db=-150, seed=12).x[0]
    rows.append(measure("speech with pauses (reference)", sp, {**base, "defaults": "Podcast"}))
    if VOCALSET.exists():
        rows.append(lead_in_then_singing()[0])
    rows.append(hum_appears())
    for r in rows:
        print(json.dumps(r))
    if "--write" in sys.argv:
        (ROOT / "Analysis" / "Reports" / "floor_stress_results.json").write_text(json.dumps(rows, indent=2))
