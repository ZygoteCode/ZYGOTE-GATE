"""The present gate, without a network, on the exam of the neural gate (ML/zgml/exam.py): how much does a network have to add?

Every preset for noisy voices is rendered over the 108 scenes with the limiter off; the threshold is what the preset does by itself (relative to the
noise floor it finds). Outputs go to ML/cache/exam/out, scores with `python -m zgml.exam score`.

usage: python run_neural_exam.py [preset file name part ...]"""
from __future__ import annotations

import json
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_real_recordings import settings_for  # noqa: E402
from zg import render  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
EXAM, FS = ROOT / "ML" / "cache" / "exam", 48000
DEFAULT = ("background-noise-control", "laptop-microphone-rescue", "voice-focus-podcast")


def main():
    x = np.load(EXAM / "mix.npy", mmap_mode="r")
    files = sorted((ROOT / "Presets").rglob("*.json"))
    for part in sys.argv[1:] or DEFAULT:
        f = next(p for p in files if part in p.stem)
        s = settings_for(json.loads(f.read_text(encoding="utf-8")))
        out = np.lib.format.open_memmap(EXAM / "out" / f"dsp_{part}.npy", "w+", np.float32, x.shape)

        def one(i):
            out[i] = render.render("zsca", np.array(x[i])[None], FS, s, columns=["gate_gain"]).output[0][: x.shape[1]]
        with ThreadPoolExecutor(2) as pool:
            list(pool.map(one, range(len(x))))
        print(f.stem, "done", flush=True)


if __name__ == "__main__":
    main()
