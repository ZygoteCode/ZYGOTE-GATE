"""Short trial runs that decide the settings of the long one.      (run inside ML/)

    python -m zgml.pilot --wait 600                all series, one after the other, as soon as nobody else computes on the card
    python -m zgml.pilot rates parts size          only these
    python -m zgml.pilot --show                    the tables again

Rules (docs/research/neural2_training_in_an_hour.md): the schedule follows the steps, never the clock, so that every run finishes its decay; every
run is judged once, at its end, on averaged weights and on the same 76 scenes of the mock exam; the networks of the trials are thrown away.

  rates    how fast to learn: Muon's turn rate at 1000 steps (AdamW's stays a tenth of it), and AdamW alone
  parts    is a new part worth its place? Half of all combinations of five switches, 8 runs: every effect is the mean of four runs against four
  size     width and depth at equal TIME: larger networks get fewer steps

A rate that wins 1000 steps is too high for 20000: it is divided by the square root of the ratio of the lengths."""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time

import torch

from . import train as T

BASE = dict(minutes=0.0, steps=1000, channels=64, blocks=3, studio=2, batch=8, seconds=8.0, rate=4.5e-3, turn=4.5e-2, late=0, no_volume=False, no_near=False, no_early=False, no_muon=False, term=[],
            every=1e9, share=1.0, seed=1, fresh=True, stubborn=True, small=False, quick=True)
SWITCHES = ("volume", "near", "early", "late", "loud")                                           # loud: the sound terms count three times


def switched(on, steps=600, turn=0.06):
    v = {k: k in on for k in SWITCHES}
    return dict(steps=steps, turn=turn, rate=turn / 10, no_volume=not v["volume"], no_near=not v["near"], no_early=not v["early"], late=int(v["late"]), term=["live=6", "sound=9"] if v["loud"] else [])


def halves():
    """16 of the 32 combinations would separate all pairs; 8 separate the single effects (a 2^(5-2) plan)."""
    rows = []
    for i in range(8):
        a, b, c = i & 1, i >> 1 & 1, i >> 2 & 1
        rows.append([a, b, c, a ^ b, a ^ c])
    return [[k for k, x in zip(SWITCHES, r) if x] for r in rows]


SERIES = {
    "rates": {**{f"turn {t:g}": dict(turn=t, rate=t / 10) for t in (0.02, 0.045, 0.09)}, "AdamW alone, 0.004": dict(no_muon=True, rate=4e-3), "AdamW alone, 0.012": dict(no_muon=True, rate=1.2e-2)},
    "parts": {(" + ".join(on) or "none"): switched(on) for on in halves()},
    # equal time by estimate (the minutes are printed); wide networks need the memory of fewer scenes per step
    "size": {"64 x 3+2": dict(), "96 x 3+2": dict(channels=96, batch=6, steps=910), "128 x 3+2": dict(channels=128, batch=4, steps=960), "128 x 2+1": dict(channels=128, blocks=2, studio=1, batch=4, steps=1260),
             "64 x 4+3": dict(blocks=4, studio=3, batch=7, steps=960)},
}
RESULTS = T.RUNS / "pilots.json"


def results():
    return json.loads(RESULTS.read_text(encoding="utf-8")) if RESULTS.exists() else {}


def show():
    every = results()
    head = f"{'':34s}{'check':>8s}{'gates':>7s}{'lines':>7s}{'steps':>7s}{'min':>6s}{'weights':>9s} | LIVE 2.7 ms: pause under cut begin | STUDIO: pause under cut begin"
    for name, runs in SERIES.items():
        done = {k: every[f"{name}/{k}"] for k in runs if f"{name}/{k}" in every}
        if not done:
            continue
        print(f"\n{name}\n{head}")
        for k, r in sorted(done.items(), key=lambda t: t[1]["check"]):
            m = lambda row: " ".join(f"{r['measures'][row][c]:6.1f}" for c in ("pause", "under", "cut", "begin"))
            print(f"{k[:33]:34s}{r['check']:8.4f}{r['way']['gates']:6.0f}%{r['way']['lines']:6.0f}%{r['steps']:7d}{r['minutes']:6.1f}{r['weights']:9d} | {m('live 2.7 ms')} | {m('studio')}")
        if name == "parts" and len(done) == len(runs):
            print("effect of every part (with it, against without it; four runs each):")
            for s in SWITCHES:
                a = [r for k, r in done.items() if s in k.split(" + ")]
                b = [r for k, r in done.items() if s not in k.split(" + ")]
                d = lambda f: sum(map(f, a)) / len(a) - sum(map(f, b)) / len(b)
                print(f"  {s:8s} check {d(lambda r: r['check']):+.4f}; way to the best odds: gates {d(lambda r: r['way']['gates']):+.1f}, lines {d(lambda r: r['way']['lines']):+.1f} points; "
                      f"LIVE pause {d(lambda r: r['measures']['live 2.7 ms']['pause']):+.2f} dB, cut {d(lambda r: r['measures']['live 2.7 ms']['cut']):+.2f}, begin {d(lambda r: r['measures']['live 2.7 ms']['begin']):+.2f} dB")
            print("  (the checks of runs with and without `loud` weigh the terms differently: for that switch look at the measures)")


def one(key):
    name, k = key.split("/", 1)
    torch.cuda.set_per_process_memory_fraction(0.8)
    t = T.Trainer(argparse.Namespace(**{**BASE, **SERIES[name][k], "name": "pilot"}))
    (t.dir / "result.json").unlink(missing_ok=True)
    t.run()
    r = json.loads((t.dir / "result.json").read_text(encoding="utf-8"))
    every = results()
    every[key] = {**r, "arguments": SERIES[name][k]}
    RESULTS.write_text(json.dumps(every, indent=1), encoding="utf-8")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("series", nargs="*", default=[])
    p.add_argument("--wait", type=float, default=0.0, help="minutes to wait for the card before every run")
    p.add_argument("--show", action="store_true")
    p.add_argument("--again", action="store_true", help="also runs that are done")
    p.add_argument("--one", help="internal: a single run")
    a = p.parse_args()
    if a.show:
        return show()
    if a.one:
        return one(a.one)
    for name in a.series or SERIES:
        for k in SERIES[name]:
            key = f"{name}/{k}"
            if key in results() and not a.again:
                continue
            if (T.RUNS / "stop").exists():
                print("stopped by ML/runs/stop")
                return show()
            T.wait_for_card(a.wait)                                                       # this program itself never touches the card while it waits
            print(f"\n===== {key}  {time.strftime('%H:%M')}", flush=True)
            r = subprocess.run([sys.executable, "-u", "-B", "-W", "ignore", "-m", "zgml.pilot", "--one", key])
            if r.returncode:
                print(f"{key} failed ({r.returncode}); going on with the next one", flush=True)
    show()


if __name__ == "__main__":
    main()
