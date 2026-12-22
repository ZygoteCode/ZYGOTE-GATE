"""Regression check of the current DSP against v0.2.0 (docs/MEASUREMENT_PROTOCOL.md section 4.11).

Renders every factory preset (limiter on) and the latency modes on the same test programme with the
v0.2.0 renderer (built from the git tag) and the current one, aligns both by their reported latency
and compares them sample by sample: bit-identical, or the depth of the difference (null depth, dB
below the reference) and the change of the output's sample peak and true peak (32x reference).

usage: python run_regression_vs_v020.py --ref <v0.2.0 zygate_render.exe> [--rates 44100,48000,96000]
                                        [--jobs 4] [--write]
"""
from __future__ import annotations

import argparse
import json
import os
import sys
from multiprocessing import Pool
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import metrics, render, signals  # noqa: E402
from run_real_recordings import KEYS  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
REF_EXE = None


def programme(fs: float) -> np.ndarray:
    """6 s stereo: speech-like words over room noise, a loud pink-noise passage (limiting), drum-like
    bursts and a hot sine sweep up to 20 kHz (inter-sample peaks)."""
    sp = signals.speech_like(fs, 2.5, word_db=-14.0, floor_db=-58.0, seed=3).x
    sp = np.vstack([sp[0], sp[0] * 0.8])
    pk = signals.pink_noise(fs, 1.5, -8.0, 5, channels=2)
    tb = signals.transient_bursts(fs, 1.0, 0.25, -2.0, decay_s=0.04)
    tb = np.vstack([tb[0], tb[0]])
    n = int(1.0 * fs)
    t = np.arange(n) / fs
    sw = 0.9 * np.sin(2 * np.pi * (40.0 * t + (20000.0 - 40.0) * t * t / 2.0))
    sw = np.vstack([sw, -sw])
    return np.concatenate([sp, pk, tb, sw], axis=1)


def settings_for(preset: dict) -> dict:
    s = {}
    for k, v in preset["parameters"].items():
        if k in KEYS:
            s[KEYS[k]] = (1 if v else 0) if isinstance(v, bool) else v
    return s


def _render(exe: str | None, x, fs, st):
    if exe:
        os.environ["ZYGATE_RENDER"] = exe
    else:
        os.environ.pop("ZYGATE_RENDER", None)
    return render.render("zsca", x, fs, st, columns=["gate_gain"])


V030_ONLY = {"gate.voice"}  # parameters v0.2.0 does not have (presets that use them are new in v0.3)


def compare(job):
    name, st, fs = job
    x = programme(fs)
    a = _render(REF_EXE, x, fs, {k: v for k, v in st.items() if k not in V030_ONLY})
    b = _render(None, x, fs, st)
    ya, yb = a.output, b.output
    n = min(ya.shape[1], yb.shape[1]) - max(a.latency, b.latency)
    ya, yb = ya[:, :n], yb[:, :n]
    d = yb - ya
    identical = bool(np.array_equal(ya, yb))
    ref_rms = np.sqrt(np.mean(ya ** 2)) + 1e-30
    null_db = 20 * np.log10(np.sqrt(np.mean(d ** 2)) / ref_rms + 1e-30)
    return {
        "name": name, "fs": fs, "identical": identical, "null_db": float(null_db),
        "max_abs_diff": float(np.max(np.abs(d))),
        "latency_ref": a.latency, "latency_new": b.latency,
        "peak_ref": metrics.sample_peak_db(ya), "peak_new": metrics.sample_peak_db(yb),
        "tp_ref": max(metrics.true_peak_db(ya[0]), metrics.true_peak_db(ya[1])),
        "tp_new": max(metrics.true_peak_db(yb[0]), metrics.true_peak_db(yb[1])),
    }


def init(ref):
    global REF_EXE
    REF_EXE = ref


def main():
    global REF_EXE
    ap = argparse.ArgumentParser()
    ap.add_argument("--ref", required=True)
    ap.add_argument("--rates", default="44100,48000,96000")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--filter", default="")
    args = ap.parse_args()
    REF_EXE = args.ref
    presets = [json.loads(f.read_text(encoding="utf-8")) for f in sorted((ROOT / "Presets" / "Factory").rglob("*.json"))]
    jobs = []
    for fs in [float(r) for r in args.rates.split(",")]:
        for p in presets:
            if args.filter and args.filter.lower() not in p["name"].lower():
                continue
            if float(p["parameters"].get("gateVoice", 0.0)) > 0.0:
                continue  # new in v0.3: nothing to compare with
            jobs.append((p["name"], settings_for(p), fs))
        for lm in ("Standard", "Compact", "Zero"):
            for tp in (0, 1):
                jobs.append((f"[defaults Vocal Cleanup, {lm}, TP {tp}]", {"defaults": "Vocal Cleanup", "latencyMode": lm, "lim.truePeak": tp}, fs))
    with Pool(args.jobs, initializer=init, initargs=(args.ref,)) as pool:
        rows = pool.map(compare, jobs)
    by_rate = {}
    for r in rows:
        by_rate.setdefault(r["fs"], []).append(r)
    for fs, rs in by_rate.items():
        ident = sum(r["identical"] for r in rs)
        worst = max(rs, key=lambda r: r["null_db"])
        print(f"{fs:.0f} Hz: {ident}/{len(rs)} bit-identical; worst null {worst['null_db']:.1f} dB ({worst['name']}); "
              f"max TP new {max(r['tp_new'] for r in rs):.3f} vs ref {max(r['tp_ref'] for r in rs):.3f} dBTP")
        for r in sorted(rs, key=lambda r: -r["null_db"])[:8]:
            if not r["identical"]:
                print(f"   {r['name'][:46]:46s} null {r['null_db']:7.1f} dB  lat {r['latency_ref']}->{r['latency_new']}  "
                      f"TP {r['tp_ref']:.3f}->{r['tp_new']:.3f}  peak {r['peak_ref']:.3f}->{r['peak_new']:.3f}")
    if args.write:
        out = ROOT / "Analysis" / "Reports" / "regression_vs_v020.json"
        out.write_text(json.dumps(rows, indent=1), encoding="utf-8")
        print("written", out)


if __name__ == "__main__":
    main()
