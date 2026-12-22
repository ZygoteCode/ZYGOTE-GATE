"""Voice-aware gate on real speech (docs/MEASUREMENT_PROTOCOL.md section 4.12).

Material: PTDB-TUG speech (48 kHz microphone channel) with its laryngograph-based pitch reference
(10 ms frames, f0 = 0 where unvoiced), so every speech frame is labelled voiced or unvoiced.
Utterances are levelled to a common active level, separated by 0.6-1.4 s pauses, over stationary
pink room noise, plus an event track of non-voice noises that are louder than the soft syllables:
keyboard-like click groups, desk thumps and clothing rustle (synthetic, deterministic seeds), mostly
in the pauses.

Shadow measurement: the downward gain the plugin computes on the mixture (limiter off) is applied
separately to every component. Speakers are split: the first five of each gender tune, the other
five evaluate (the numbers in the report come from the evaluation half).

Metrics (dB change of the component's energy, 0 = untouched):
  voiced         voiced speech frames
  soft voiced    voiced frames >= 15 dB below the utterance's 90th-percentile voiced level
  unvoiced       unvoiced speech frames (consonants) above the utterance's level - 40 dB
  onset unvoiced unvoiced frames in the 250 ms before an utterance's first voiced frame
  events         the event track
  pauses         stationary noise in the pauses (150 ms after an utterance to the next)
  transitions/s  gate state changes

usage: python run_voice_gate.py [--half tune|eval] [--write] [--jobs 4]
"""
from __future__ import annotations

import argparse
import json
import sys
from multiprocessing import Pool
from pathlib import Path

import numpy as np
from scipy.signal import butter, lfilter, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import render, signals  # noqa: E402
from run_real_recordings import FS, PTDB, load, settings_for  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SPEAKERS = {"tune": (("FEMALE", ("F01", "F02", "F03", "F04", "F05")), ("MALE", ("M01", "M02", "M03", "M04", "M05"))),
            "eval": (("FEMALE", ("F06", "F07", "F08", "F09", "F10")), ("MALE", ("M06", "M07", "M08", "M09", "M10")))}


def reference_voicing(gender: str, spk: str, wav: Path, n: int) -> np.ndarray:
    """Per-sample voicing (bool) from the PTDB-TUG REF file (10 ms hop, first frame at 0)."""
    ref = PTDB / gender / "REF" / spk / wav.name.replace("mic_", "ref_").replace(".wav", ".f0")
    f0 = np.loadtxt(ref)[:, 0]
    hop = int(0.010 * FS)
    v = np.repeat(f0 > 0, hop)[:n]
    return np.pad(v, (0, max(0, n - len(v))))


def build(half: str, seed: int = 11, per_speaker: int = 3):
    rng = np.random.default_rng(seed)
    parts, voiced, utts, pos = [np.zeros(int(0.8 * FS))], [np.zeros(int(0.8 * FS), bool)], [], int(0.8 * FS)
    for gender, ids in SPEAKERS[half]:
        for spk in ids:
            for f in sorted((PTDB / gender / "MIC" / spk).glob("*.wav"))[:per_speaker]:
                x = load(f)
                v = reference_voicing(gender, spk, f, len(x))
                # active level: RMS of the voiced frames at -22 dBFS +- 3 dB (speaker variation)
                lv = np.sqrt(np.mean(x[v] ** 2)) if np.any(v) else np.sqrt(np.mean(x ** 2))
                x = x / (lv + 1e-12) * 10 ** ((-22.0 + rng.uniform(-3.0, 3.0)) / 20)
                gap = int(rng.uniform(0.6, 1.4) * FS)
                parts += [x, np.zeros(gap)]
                voiced += [v, np.zeros(gap, bool)]
                utts.append((pos, pos + len(x)))
                pos += len(x) + gap
    return np.concatenate(parts), np.concatenate(voiced), utts


def event_track(n: int, utts, seed: int = 21) -> np.ndarray:
    """Clicks (typing), thumps and rustle, mostly in the pauses, louder than the soft syllables."""
    rng = np.random.default_rng(seed)
    y = np.zeros(n)
    hp = butter(2, 1500.0, "highpass", fs=FS, output="sos")
    bp = butter(2, [1500.0, 8000.0], "bandpass", fs=FS, output="sos")
    gaps = [(utts[i][1] + int(0.2 * FS), utts[i + 1][0] - int(0.1 * FS)) for i in range(len(utts) - 1)]
    for k, (a, b) in enumerate(gaps):
        if b - a < int(0.4 * FS):
            continue
        kind = k % 3
        t0 = int(rng.uniform(a, b - int(0.3 * FS)))
        if kind == 0:  # a group of 3-6 key clicks, 90-160 ms apart, peak -32..-26 dBFS
            t = t0
            for _ in range(int(rng.integers(3, 7))):
                m = int(0.004 * FS)
                c = rng.standard_normal(m) * np.exp(-np.arange(m) / (0.0012 * FS))
                c = sosfilt(hp, c)
                c *= 10 ** (rng.uniform(-32.0, -26.0) / 20) / (np.max(np.abs(c)) + 1e-12)
                if t + m < b:
                    y[t:t + m] += c
                t += int(rng.uniform(0.09, 0.16) * FS)
        elif kind == 1:  # desk thump: 45-80 Hz, 120 ms decay, peak -30..-24 dBFS
            m = int(0.25 * FS)
            tt = np.arange(m) / FS
            c = np.sin(2 * np.pi * rng.uniform(45.0, 80.0) * tt) * np.exp(-tt / 0.06)
            y[t0:t0 + m] += c * 10 ** (rng.uniform(-30.0, -24.0) / 20)
        else:  # rustle: 1.5-8 kHz noise, 200-400 ms, RMS -44..-38 dBFS
            m = int(rng.uniform(0.2, 0.4) * FS)
            c = sosfilt(bp, rng.standard_normal(m)) * np.hanning(m)
            c *= 10 ** (rng.uniform(-44.0, -38.0) / 20) / (np.sqrt(np.mean(c ** 2)) + 1e-12)
            y[t0:t0 + m] += c
    return y


def env_db(x, tau=0.02):
    a = np.exp(-1.0 / (tau * FS))
    return 10 * np.log10(np.maximum(lfilter([1 - a], [1, -a], 2.0 * x * x), 1e-15))


def masks(clean, voiced, utts):
    e = env_db(clean)
    soft = np.zeros(len(clean), bool)
    unv = np.zeros(len(clean), bool)
    onset = np.zeros(len(clean), bool)
    pauses = np.zeros(len(clean), bool)
    for i, (a, b) in enumerate(utts):
        seg_v = voiced[a:b]
        ev = e[a:b]
        if np.any(seg_v):
            p90 = np.percentile(ev[seg_v], 90)
            soft[a:b] = seg_v & (ev < p90 - 15.0)
            unv[a:b] = (~seg_v) & (ev > p90 - 40.0)
            first = a + int(np.argmax(seg_v))
            onset[max(a, first - int(0.25 * FS)):first] = unv[max(a, first - int(0.25 * FS)):first]
        nxt = utts[i + 1][0] if i + 1 < len(utts) else len(clean)
        pauses[b + int(0.15 * FS): nxt] = True
    return {"voiced": voiced, "soft voiced": soft, "unvoiced": unv, "onset unvoiced": onset, "pauses": pauses}


def shadow(st: dict, clean, noise, events, m, la: int) -> dict:
    mix = clean + noise + events
    r = render.render("zsca", mix[None, :], FS, {**st, "lim.on": 0}, columns=["downward_gain", "gate_gain"])
    gdb = r.column("downward_gain")
    g = 10 ** (np.concatenate([gdb[la:], np.full(la, gdb[-1])]) / 20)

    def change(x, mask):
        return float(10 * np.log10(max(np.sum((x[mask] * g[mask]) ** 2), 1e-30) / max(np.sum(x[mask] ** 2), 1e-30)))

    out = {k: change(clean, v) for k, v in m.items() if k != "pauses"}
    out["events"] = change(events, events != 0.0)
    out["pauses"] = change(noise, m["pauses"])
    closed = r.column("gate_gain") < -3.0
    out["transitions/s"] = float(np.sum(np.abs(np.diff(closed.astype(int)))) / (len(clean) / FS))
    return out


_DATA: dict = {}


def data(half):
    if half not in _DATA:
        clean, voiced, utts = build(half)
        noise = signals.pink_noise(FS, len(clean) / FS, -60.0, 93)[0][: len(clean)]
        events = event_track(len(clean), utts)
        _DATA[half] = (clean, noise, events, masks(clean, voiced, utts))
    return _DATA[half]


def job(args):
    half, label, st, la = args
    clean, noise, events, m = data(half)
    out = shadow(st, clean, noise, events, m, la)
    out.update({f"synthetic {k}": v for k, v in tails(st, la).items()})
    return label, out


def tails(st: dict, la: int) -> dict:
    """Synthetic labelled speech with reverberant tails (t60 0.4 s) and word-final fricatives over
    -60 dBFS noise: mean gate gain (dB) over the tails, the late tails and the fricatives."""
    sp = signals.speech_like(FS, 30.0, word_db=-16.0, floor_db=-60.0, seed=5, t60_s=0.4)
    r = render.render("zsca", sp.x, FS, {**st, "lim.on": 0}, columns=["downward_gain"])
    gdb = r.column("downward_gain")
    g = np.concatenate([gdb[la:], np.full(la, gdb[-1])])
    out = {}
    for kind in ("tail", "late_tail", "consonant"):
        segs = [s for s in sp.segments if s.label == kind]
        if segs:
            out[kind] = float(np.mean(np.concatenate([g[s.start:s.end] for s in segs])))
    return out


def configurations():
    """Factory presets that gate speech, each at Voice Focus 0 (v0.2 behaviour), 50 and 100 %."""
    presets = {json.loads(f.read_text(encoding="utf-8"))["name"]: json.loads(f.read_text(encoding="utf-8"))
               for f in (ROOT / "Presets" / "Factory").rglob("*.json")}
    out = []
    for name in ("Adaptive Threshold Gate", "Podcast Complete", "Voice Focus Podcast", "Keyboard and Click Rejection"):
        p = presets.get(name)
        if p is None:
            continue
        st = settings_for(p)
        st.pop("lim.on", None)
        la = int(round(float(p["parameters"].get("lookahead", 1.5)) * 1e-3 * FS))
        if name.startswith(("Voice Focus", "Keyboard")):
            # the preset as stored, and the same preset at 0 % (the level-only reference)
            out.append((f"{name} | voice 0 %", {**st, "gate.voice": 0.0}, la))
            out.append((f"{name} | as stored", st, la))
            continue
        for focus in (0, 50, 100):
            out.append((f"{name} | voice {focus} %", {**st, "gate.voice": focus / 100.0}, la))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--half", default="eval", choices=("tune", "eval"))
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--extra", default="", help="JSON dict of extra render settings for every configuration")
    args = ap.parse_args()
    extra = json.loads(args.extra) if args.extra else {}
    cfgs = configurations()
    jobs = [(args.half, label, {**st, **extra}, la) for label, st, la in cfgs]
    with Pool(args.jobs) as pool:
        rows = pool.map(job, jobs)
    keys = ["voiced", "soft voiced", "unvoiced", "onset unvoiced", "events", "pauses", "transitions/s",
            "synthetic tail", "synthetic late_tail", "synthetic consonant"]
    print(f"{'configuration':40s} " + " ".join(f"{k[:9]:>9s}" for k in keys))
    for label, m in rows:
        print(f"{label[:40]:40s} " + " ".join(f"{m.get(k, float('nan')):9.2f}" for k in keys))
    if args.write:
        out = ROOT / "Analysis" / "Reports" / f"voice_gate_{args.half}.json"
        out.write_text(json.dumps([{"configuration": l, **m} for l, m in rows], indent=1), encoding="utf-8")
        print("written", out)


if __name__ == "__main__":
    main()
