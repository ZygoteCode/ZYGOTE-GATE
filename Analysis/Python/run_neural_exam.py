"""Our own engine on the exam of the neural gate (ML/zgml/exam.py).

    python run_neural_exam.py [preset file name part ...]            the gate without a network: how much does a network have to add?
    python run_neural_exam.py --model ML/exports/gate.zgn            a network in the engine of the plug-in, LIVE without delay and with 2.7 ms, and STUDIO

Every preset for noisy voices is rendered with the limiter off; the threshold is what the preset does by itself (relative to the noise floor it finds).
Outputs go to ML/cache/exam/out, scores with `python -m zgml.exam score`. --quick: only the scenes of exam.QUICK (score with --quick).
--rate 44100: the same scenes in a session of 44.1 kHz (converted to it, and the result back); the name of the output ends with the rate."""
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
    a = p.parse_args()
    if a.model:
        jobs = {f"net_{a.model.stem}_{k}": {**ALONE, **s} for k, s in NEURAL.items() if k in a.only}
    else:
        files = sorted((ROOT / "Presets").rglob("*.json"))
        jobs = {f"dsp_{part}": settings_for(json.loads(next(f for f in files if part in f.stem).read_text(encoding="utf-8"))) for part in a.presets}
    x = np.load(EXAM / "mix.npy", mmap_mode="r")
    g = np.gcd(a.rate, FS)
    converted = lambda v, up, down: resample_poly(v, up, down).astype(np.float32) if up != down else v
    if a.rate != FS:
        jobs = {f"{name}_{a.rate}": s for name, s in jobs.items()}
    for name, settings in jobs.items():
        out = np.lib.format.open_memmap(EXAM / "out" / f"{name}.npy", "w+", np.float32, x.shape)

        def one(i):
            y = render.render("zsca", converted(np.array(x[i]), a.rate // g, FS // g)[None], a.rate, settings, columns=["gate_gain"], neural_model=a.model).output[0]
            out[i] = converted(y, FS // g, a.rate // g)[: x.shape[1]]
        with ThreadPoolExecutor(3) as pool:
            list(pool.map(one, QUICK if a.quick else range(len(x))))
        print(name, "done", flush=True)


if __name__ == "__main__":
    main()
