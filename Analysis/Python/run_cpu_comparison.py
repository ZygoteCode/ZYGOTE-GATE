"""CPU of v0.3 against v0.2.0 (docs/MEASUREMENT_PROTOCOL.md section 4.14).

The machine running the measurements is shared (other processes load it), so single runs are noisy.
The v0.2.0 perf tool (built from the git tag) and the current one are run ALTERNATELY, several
rounds, and the minimum of every configuration over all rounds is kept for each version (the run
least disturbed by the background load). v0.3 is also run with the SSE2 kernels only
(ZYGOTE_NO_AVX=1). Writes Analysis/Reports/cpu_v030.json.

usage: python run_cpu_comparison.py --ref <v0.2.0 zygate_perf.exe> [--rounds 4]
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NEW = ROOT / "build" / "release" / "Tools" / "zygate_perf.exe"


def run(exe: Path, env_extra: dict | None = None) -> dict:
    env = dict(os.environ)
    env.update(env_extra or {})
    done = subprocess.run([str(exe), "--rates", "48k", "--repeats", "5", "--seconds", "3"], capture_output=True, text=True, env=env, timeout=1800)
    out = {}
    for line in done.stdout.splitlines():
        m = re.match(r"^(.*?)\s+([0-9.]+)%\s*$", line)
        if m and not line.startswith("zygate_perf"):
            out[m.group(1).strip()] = float(m.group(2))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ref", required=True)
    ap.add_argument("--rounds", type=int, default=4)
    args = ap.parse_args()
    best = {"v0.2.0": {}, "v0.3 (AVX)": {}, "v0.3 (SSE2 only)": {}}
    for r in range(args.rounds):
        for label, exe, env in (("v0.2.0", Path(args.ref), None), ("v0.3 (AVX)", NEW, None), ("v0.3 (SSE2 only)", NEW, {"ZYGOTE_NO_AVX": "1"})):
            res = run(exe, env)
            for k, v in res.items():
                best[label][k] = min(best[label].get(k, 1e9), v)
            print(f"round {r + 1} {label}: " + ", ".join(f"{k} {v:.2f}" for k, v in res.items()), flush=True)
    out = ROOT / "Analysis" / "Reports" / "cpu_v030.json"
    out.write_text(json.dumps(best, indent=1), encoding="utf-8")
    print("written", out)
    for k in best["v0.2.0"]:
        a, b, c = best["v0.2.0"][k], best["v0.3 (AVX)"].get(k), best["v0.3 (SSE2 only)"].get(k)
        print(f"{k:34s} v0.2 {a:6.2f}%  v0.3 {b:6.2f}% ({100 * (b / a - 1):+5.1f} %)  SSE2 {c:6.2f}%")


if __name__ == "__main__":
    main()
