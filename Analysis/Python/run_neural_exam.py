"""Our own engine on the exam of the neural gate (ML/zgml/exam.py).

    python run_neural_exam.py [preset file name part ...]            the gate without a network: how much does a network have to add?
    python run_neural_exam.py --model ML/exports/gate.zgn            a network in the engine of the plug-in, LIVE without delay and with 2.7 ms, and STUDIO

Every preset for noisy voices is rendered with the limiter off; the threshold is what the preset does by itself (relative to the noise floor it finds).
Outputs go to ML/cache/exam/out, scores with `python -m zgml.exam score`. --quick: only the scenes of exam.QUICK (score with --quick).
Three questions that scenes of 17 s at one level do not answer; the name of the output ends with the answer's condition:
--rate 44100    the same scenes in a session of 44.1 kHz (converted to it, and the result back)
--gain -30      the same scenes so many dB louder or softer (undone in the output)
--joined        all scenes one after the other in a single recording: does a long session wear the network out?
--sens -6       a stricter (or milder) network: systems can only be compared fairly where they cut the same amount of voice
--gate voice-focus-podcast   the network, and behind it the gate and expander of that preset
--range 18      the attenuation of a closed gate (the exam measures how much a system can do: 60)
--as-is neural- the presets with this in their file names, as they are (limiter off), on 18 scenes of all kinds: do they do what their texts say?"""
from __future__ import annotations

import argparse
import json
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_real_recordings import settings_for  # noqa: E402
from zg import render  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
EXAM, FS = ROOT / "ML" / "cache" / "exam", 48000
FEW = [0, 9, 17, 22, 26, 40, 45, 49, 54, 58, 63, 72, 81, 90, 108, 112, 115, 119]                       # speech, books, soft, very loud, singing, shouts, whispers, soft after loud
QUICK = [i for i in range(108) if i % 9 in (0, 4, 8)] + [108, 111, 112, 115, 116, 119, 120, 123]          # as in ML/zgml/exam.py
DEFAULT = ("background-noise-control", "laptop-microphone-rescue", "voice-focus-podcast")
ALONE = {"gate.on": 0, "exp.on": 0, "lim.on": 0, "outputSafe": 0, "neural.range": 60}
NEURAL = {"live0": {"neural.mode": "Live", "neural.lookahead": 0}, "live2": {"neural.mode": "Live", "neural.lookahead": 2}, "studio0": {"neural.mode": "Studio", "neural.quality": 0}}


def main():
    p = argparse.ArgumentParser()
    p.add_argument("presets", nargs="*", default=DEFAULT)
    p.add_argument("--model", type=Path)
    p.add_argument("--quick", action="store_true")
    p.add_argument("--only", nargs="*", default=list(NEURAL), help="modes of the network: " + ", ".join(NEURAL))
    p.add_argument("--rate", type=int, default=FS, help="sample rate of the session")
    p.add_argument("--gain", type=float, default=0.0, help="dB")
    p.add_argument("--joined", action="store_true")
    p.add_argument("--sens", type=float, default=0.0, help="dB, the control Sensitivity")
    p.add_argument("--gate", default="", help="part of the file name of a preset")
    p.add_argument("--range", type=float, default=60.0, help="dB, the control Range")
    p.add_argument("--as-is", default="", help="part of the file names of presets")
    a = p.parse_args()
    files = sorted((ROOT / "Presets").rglob("*.json"))
    preset = lambda part: settings_for(json.loads(next(f for f in files if part in f.stem).read_text(encoding="utf-8")))
    if a.as_is:
        jobs = {f"preset_{f.stem.split('--')[-1]}": settings_for(json.loads(f.read_text(encoding="utf-8"))) for f in files if a.as_is in f.stem and "Factory" in f.parts}
    elif a.model:
        rest = {**(preset(a.gate) if a.gate else ALONE), "outputSafe": 0, "neural.range": a.range}
        jobs = {f"net_{a.model.stem}_{k}": {**rest, **s, "neural.sensitivity": a.sens} for k, s in NEURAL.items() if k in a.only}
    else:
        jobs = {f"dsp_{part}": preset(part) for part in a.presets}
    x = np.load(EXAM / "mix.npy", mmap_mode="r")
    g = np.gcd(a.rate, FS)
    converted = lambda v, up, down: resample_poly(v, up, down).astype(np.float32) if up != down else v
    ending = (f"_{a.rate}" if a.rate != FS else "") + (f"_{a.gain:+g}dB" if a.gain else "") + ("_joined" if a.joined else "") + (f"_sens{a.sens:+g}" if a.sens else "") + (f"_gate-{a.gate}" if a.gate else "") + (f"_range{a.range:g}" if a.range != 60 else "")
    scenes, louder = FEW if a.as_is else QUICK if a.quick else list(range(len(x))), 10 ** (a.gain / 20)
    for name, settings in jobs.items():
        out = np.lib.format.open_memmap(EXAM / "out" / f"{name + ending}.npy", "w+", np.float32, x.shape)

        def heard(v):
            """What the plug-in makes of the sound v (48 kHz) in such a session."""
            y = render.render("zsca", converted(v * np.float32(louder), a.rate // g, FS // g)[None], a.rate, settings, columns=["gate_gain"], neural_model=a.model).output[0]
            return converted(y, FS // g, a.rate // g)[: len(v)] / np.float32(louder)

        def one(i):
            out[i] = heard(np.array(x[i]))
        if a.joined:
            out[scenes] = heard(np.concatenate([x[i] for i in scenes])).reshape(len(scenes), -1)
        else:
            with ThreadPoolExecutor(3) as pool:
                list(pool.map(one, scenes))
        print(name + ending, "done", flush=True)


if __name__ == "__main__":
    main()
