"""Factory presets on real recordings (docs/MEASUREMENT_PROTOCOL.md section 4.9).

Material (read from the local copies kept in ZYGOTE-TUNE; nothing is redistributed):
  * speech: PTDB-TUG microphone recordings (4 speakers, 4 sentences each, sentence peaks between
    -11 and -5 dBFS, 0.4-1.2 s gaps), with pink room noise at -70, -62 and -54 dBFS RMS;
  * singing: VocalSet (CC BY 4.0) sung excerpts of 4 singers with their own breaths and pauses,
    with pink noise at -70 and -60 dBFS RMS.
Shadow measurement: the gate/expander gain trajectory is rendered on the noisy mixture (limiter off,
so only the downward gains act) and applied separately to the clean voice and to the noise:
  speech change       over the voice-active parts (clean 20 ms level within 45 dB of its peak)
  soft-speech change  over the soft parts only (between 45 and 25 dB below the peak: word endings,
                      tails, weak consonants: what a gate cuts first)
  pause reduction     over the inserted gaps (150 ms after each utterance excluded)
  transitions/s       gate gain crossing -3 dB
Run: .venv/Scripts/python.exe Analysis/Python/run_real_recordings.py [--write] [--category NAME ...]"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter, resample_poly

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import render, signals  # noqa: E402

FS = 48000.0
ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT.parent / "ZYGOTE-TUNE" / "Research" / "Datasets"
PTDB = DATA / "PTDB-TUG" / "extracted" / "SPEECH DATA"
VOCALSET = DATA / "VocalSet" / "extracted" / "FULL"

KEYS = {  # plugin parameter id -> render tool key
    "mode": "mode", "inputGain": "inputGain", "outputGain": "outputGain", "stereoLink": "link", "scHpf": "hpf",
    "scLpf": "lpf", "lookahead": "lookahead", "coordination": "coordination", "floorMode": "floorMode",
    "floorValue": "floorValue", "scBellFreq": "bell.freq", "scBellGain": "bell.gain", "scBellQ": "bell.q",
    "stereoMode": "stereoMode", "outputSafe": "outputSafe",
    "gateOn": "gate.on", "gateThreshold": "gate.threshold", "gateRange": "gate.range", "gateAttack": "gate.attack",
    "gateHold": "gate.hold", "gateRelease": "gate.release", "gateHysteresis": "gate.hysteresis", "gateFloor": "gate.floor",
    "gateDetector": "gate.detector", "gatePreserve": "gate.preserve", "gateBreath": "gate.breath",
    "gateFunction": "gate.function", "gateThreshMode": "gate.thresholdMode", "gateOffset": "gate.offset",
    "gateVoice": "gate.voice",
    "expOn": "exp.on", "expThreshold": "exp.threshold", "expRatio": "exp.ratio", "expKnee": "exp.knee",
    "expAttack": "exp.attack", "expRelease": "exp.release", "expRange": "exp.range", "expDetector": "exp.detector",
    "expCharacter": "exp.character", "expFloorOffset": "exp.floorOffset", "expAdaptiveRelease": "exp.adaptiveRelease",
    "expMode": "exp.mode",
    "limOn": "lim.on", "limInput": "lim.input", "limThreshold": "lim.threshold", "limCeiling": "lim.ceiling",
    "limRelease": "lim.release", "limLookahead": "lim.lookahead", "limTruePeak": "lim.truePeak", "limOversampling": "lim.os",
    "limSoftClip": "lim.softClip", "limTransient": "lim.transient", "limLink": "lim.link", "limTpGuard": "lim.tpGuard",
    "limReleaseStyle": "lim.releaseStyle",
    "neuralRange": "neural.range", "neuralSens": "neural.sensitivity", "neuralUnder": "neural.underVoice", "neuralBreath": "neural.breath",
}
NEURAL = {  # the switch of the neural gate and its latency: the renderer takes numbers; without --neural-model it ignores them
    "neuralMode": lambda v: ("neural.mode", v),
    "neuralLook": lambda v: ("neural.lookahead", ["0 ms", "1.3 ms", "2.7 ms", "5.3 ms", "10.7 ms"].index(v)),
    "neuralQuality": lambda v: ("neural.quality", ["43 ms", "85 ms"].index(v)),
    "latencyMode": lambda v: ("latencyMode", v),
}


def settings_for (preset: dict) -> dict:
    s = {}
    for k, v in preset["parameters"].items():
        if k in KEYS:
            s[KEYS[k]] = (1 if v else 0) if isinstance(v, bool) else v
        elif k in NEURAL:
            key, value = NEURAL[k](v)
            s[key] = value
    s["lim.on"] = 0  # shadow measurement of the downward gains
    return s


def load(path: Path) -> np.ndarray:
    sr, x = wavfile.read(path)
    x = x.astype(np.float64)
    if np.max(np.abs(x)) > 2.0:
        x /= 32768.0
    if x.ndim > 1:
        x = x.mean(axis=1)
    if sr != int(FS):
        x = resample_poly(x, int(FS), sr)
    return x


def build_speech(seed: int = 4):
    rng = np.random.default_rng(seed)
    parts, utts, pos = [], [], int(0.5 * FS)
    parts.append(np.zeros(pos))
    for gender, ids in (("FEMALE", ("F02", "F06")), ("MALE", ("M02", "M06"))):
        for spk in ids:
            for f in sorted((PTDB / gender / "MIC" / spk).glob("*.wav"))[:4]:
                x = load(f)
                x = x / (np.max(np.abs(x)) + 1e-12) * 10 ** (rng.uniform(-11.0, -5.0) / 20)
                gap = np.zeros(int(rng.uniform(0.4, 1.2) * FS))
                parts += [x, gap]
                utts.append((pos, pos + len(x)))
                pos += len(x) + len(gap)
    return np.concatenate(parts), utts


def build_singing(seed: int = 5):
    rng = np.random.default_rng(seed)
    parts, utts, pos = [np.zeros(int(0.5 * FS))], [], int(0.5 * FS)
    for singer in ("female2", "female4", "male2", "male4"):
        for style in ("straight", "vibrato"):
            for f in sorted((VOCALSET / singer / "excerpts" / style).glob("*.wav"))[:2]:
                x = load(f)
                x = x / (np.max(np.abs(x)) + 1e-12) * 10 ** (rng.uniform(-9.0, -4.0) / 20)
                gap = np.zeros(int(rng.uniform(0.5, 1.0) * FS))
                parts += [x, gap]
                utts.append((pos, pos + len(x)))
                pos += len(x) + len(gap)
    return np.concatenate(parts), utts


def env_db(x, tau=0.02):
    a = np.exp(-1.0 / (tau * FS))
    return 10 * np.log10(np.maximum(lfilter([1 - a], [1, -a], 2.0 * x * x), 1e-15))


def evaluate(preset: dict, clean: np.ndarray, utts, noise: np.ndarray) -> dict:
    st = settings_for(preset)
    r = render.render("zsca", (clean + noise)[None, :], FS, st, columns=["downward_gain", "gate_gain"])
    la = int(round(float(preset["parameters"].get("lookahead", 1.5)) * 1e-3 * FS))
    gdb = r.column("downward_gain")
    g = 10 ** (np.concatenate([gdb[la:], np.full(la, gdb[-1])]) / 20)
    e = env_db(clean)
    peak = np.max(e)
    active = e > peak - 45.0
    soft = active & (e < peak - 25.0)
    pauses = np.zeros(len(clean), bool)
    for i, (a, b) in enumerate(utts):
        nxt = utts[i + 1][0] if i + 1 < len(utts) else len(clean)
        pauses[b + int(0.15 * FS): nxt] = True

    def change(x, mask):
        return float(10 * np.log10(max(np.sum((x[mask] * g[mask]) ** 2), 1e-30) / max(np.sum(x[mask] ** 2), 1e-30)))

    gate = r.column("gate_gain")
    closed = gate < -3.0
    return {"speech_db": change(clean, active), "soft_speech_db": change(clean, soft), "pause_db": change(noise, pauses),
            "transitions_per_s": float(np.sum(np.abs(np.diff(closed.astype(int)))) / (len(clean) / FS))}


SPEECH_CATEGORIES = ("Vocal Cleanup", "Podcast", "Voice-Over", "Streaming and Live", "Combined Processing", "Gate", "Expansion")
SINGING_CATEGORIES = ("Singing",)

SPEECH_NOISE_DB = (-70.0, -62.0, -54.0)
SINGING_NOISE_DB = (-70.0, -60.0)
_MATERIAL: dict = {}


def _material():
    if not _MATERIAL:
        speech, s_utts = build_speech()
        sing, g_utts = build_singing()
        _MATERIAL["speech"] = (speech, s_utts, signals.pink_noise(FS, len(speech) / FS, 0.0, 91)[0][: len(speech)])
        _MATERIAL["singing"] = (sing, g_utts, signals.pink_noise(FS, len(sing) / FS, 0.0, 92)[0][: len(sing)])
    return _MATERIAL


def _job(args):
    preset, material, level = args
    clean, utts, noise = _material()[material]
    m = evaluate(preset, clean, utts, noise * 10 ** (level / 20))
    return {"category": preset["category"], "name": preset["name"], "material": material, "noise_dbfs": level, **m}


if __name__ == "__main__":
    from multiprocessing import Pool
    only = [a for a in sys.argv[1:] if not a.startswith("--")]
    presets = [json.loads(f.read_text(encoding="utf-8")) for f in sorted((ROOT / "Presets" / "Factory").rglob("*.json"))]
    jobs = []
    for p in presets:
        cat = p["category"]
        if only and cat not in only:
            continue
        if cat in SPEECH_CATEGORIES:
            jobs += [(p, "speech", lvl) for lvl in SPEECH_NOISE_DB]
        elif cat in SINGING_CATEGORIES:
            jobs += [(p, "singing", lvl) for lvl in SINGING_NOISE_DB]
    with Pool(4) as pool:
        rows = []
        for row in pool.imap(_job, jobs):
            rows.append(row)
            print(f"{row['category']:20s} {row['name']:34s} {row['material']:8s} noise {row['noise_dbfs']:6.1f}  speech {row['speech_db']:+6.2f}  "
                  f"soft {row['soft_speech_db']:+6.2f}  pause {row['pause_db']:+7.2f}  trans/s {row['transitions_per_s']:.2f}", flush=True)
    if "--write" in sys.argv:
        out = ROOT / "Analysis" / "Reports" / ("real_recordings_results.json" if "--after" not in sys.argv else "real_recordings_results_after.json")
        out.write_text(json.dumps(rows, indent=2))
