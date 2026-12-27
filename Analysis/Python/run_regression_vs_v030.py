"""With the neural gate off, is the current DSP still v0.3.0?  (docs/MEASUREMENT_PROTOCOL.md section 4.15)

Renders every preset that does not turn the network on, and 16 latency settings, with the v0.3.0 renderer (built from the git tag) and the
current one, which has the network loaded and switched off, as in the plug-in. The outputs have to be equal, bit for bit.

usage: python run_regression_vs_v030.py --ref <v0.3.0 zygate_render.exe> [--rates 44100,48000,96000] [--jobs 2]
"""
from __future__ import annotations

import argparse
import json
import os
import sys
from itertools import product
from multiprocessing import Pool
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_regression_vs_v020 import programme, settings_for  # noqa: E402
from zg import render  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
MODEL = ROOT / "Models" / "gate.zgn"


def compare(job):
    name, st, fs, ref = job
    x = programme(fs)
    os.environ["ZYGATE_RENDER"] = ref
    a = render.render("zsca", x, fs, st, columns=["gate_gain"])
    os.environ.pop("ZYGATE_RENDER")
    b = render.render("zsca", x, fs, {**st, "neural.mode": "Off"}, columns=["gate_gain"], neural_model=MODEL)
    return name, fs, a.latency == b.latency and np.array_equal(a.output, b.output), a.latency, b.latency


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--ref", required=True)
    p.add_argument("--rates", default="44100,48000,96000")
    p.add_argument("--jobs", type=int, default=2)
    a = p.parse_args()
    jobs = []
    for fs in [float(r) for r in a.rates.split(",")]:
        for f in sorted((ROOT / "Presets" / "Factory").rglob("*.json")):
            q = json.loads(f.read_text(encoding="utf-8"))
            if "neuralMode" not in q["parameters"]:
                jobs.append((q["name"], settings_for(q), fs, a.ref))
        for lm, tp, fixed in product(("Standard", "Compact", "Compact TP", "Zero"), (0, 1), (0, 1)):
            jobs.append((f"[{lm}, TP {tp}, fixed {fixed}]", {"defaults": "Vocal Cleanup", "latencyMode": lm, "lim.truePeak": tp, "fixedLatency": fixed}, fs, a.ref))
    with Pool(a.jobs) as pool:
        rows = pool.map(compare, jobs, chunksize=4)
    for r in rows:
        if not r[2]:
            print("DIFFERENT:", r)
    print(f"{sum(r[2] for r in rows)} of {len(rows)} renders equal v0.3.0 bit for bit ({a.rates})")
    sys.exit(0 if all(r[2] for r in rows) else 1)


if __name__ == "__main__":
    main()
