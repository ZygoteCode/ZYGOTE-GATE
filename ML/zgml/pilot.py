"""Short trial runs that decide the settings of the long one.      (run inside ML/)

    python -m zgml.pilot --wait 600 speed learn rates parts        one after the other, as soon as nobody else computes on the card
    python -m zgml.pilot size                                      after CHOSEN holds what the first series have decided
    python -m zgml.pilot --show                    the tables again
    python -m zgml.pilot --exam "pilot 64 channels long" ...       how much does a network help? These, in the engine of the plug-in, on a third of
                                                   the exam, beside our gate without a network and the best that perfect gains could do

Rules (docs/research/neural2_training_in_an_hour.md): the schedule follows the steps, never the clock, so that every run finishes its decay; every
run is judged once, at its end, on averaged weights and on the same 76 scenes of the mock exam; the networks of the trials are thrown away.

  speed    the time of a step for three widths (speed.py)
  learn    can the network learn four scenes by heart? If not, something is wrong that no training will mend
  rates    how fast to learn: Muon's turn rate at 1000 steps (AdamW's stays a tenth of it), and AdamW alone
  parts    is a new part worth its place? Half of all combinations of five switches, 8 runs: every effect is the mean of four runs against four
  size     widths at equal TIME, short and three times as long: a small network always wins a short run, so what counts is how the distance
           changes with the length. The networks of the long runs are kept for the exam

Manners: the card belongs to all projects on this computer. A run begins only when nobody else has computed on it for a while, gives way within
seconds when somebody comes, and goes on later from the same step.

A rate that wins 1000 steps is too high for 20000: it is divided by the square root of the ratio of the lengths."""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time

import numpy as np
import torch

from . import train as T
from .speed import known

BASE = dict(minutes=0.0, steps=1000, channels=64, blocks=3, studio=2, batch=8, seconds=8.0, rate=4.5e-3, turn=4.5e-2, late=0, no_volume=False, no_near=False, no_early=False, no_muon=False, term=[],
            every=1e9, share=1.0, seed=1, fresh=True, stubborn=True, small=False, quick=True, polite=True)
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
    "speed": {},
    "learn": {"four scenes": {}},
    "rates": {**{f"turn {t:g}": dict(turn=t, rate=t / 10) for t in (0.02, 0.045, 0.09)}, "AdamW alone, 0.004": dict(no_muon=True, rate=4e-3), "AdamW alone, 0.012": dict(no_muon=True, rate=1.2e-2)},
    "parts": {(" + ".join(on) or "none"): switched(on) for on in halves()},
    "size": {f"{c} channels, {n}": dict(channels=c, minutes_like=m, keep=n == "long") for n, m in (("short", 3.0), ("long", 9.0)) for c in (64, 96, 128)},
}
CHOSEN = {}                                                                                      # what rates and parts have decided, for the series after them
RESULTS = T.RUNS / "pilots.json"


def results():
    return json.loads(RESULTS.read_text(encoding="utf-8")) if RESULTS.exists() else {}


def show():
    every = results()
    head = f"{'':34s}{'check':>8s}{'gates':>7s}{'lines':>7s}{'steps':>7s}{'min':>6s}{'weights':>9s} | LIVE 2.7 ms: pause under cut begin | STUDIO: pause under cut begin"
    for name, runs in SERIES.items():
        if name in ("speed", "learn"):
            continue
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


def learn(channels=64, steps=400):
    """The same four scenes at every step."""
    t = T.Trainer(argparse.Namespace(**{**BASE, "channels": channels, "steps": steps, "batch": 4, "name": "pilot"}))
    x = t.scenes.make(4, t.length(8.0), 1)
    company, first = T.Company(), None
    while True:
        if t.step % 80 == 0:
            with torch.no_grad():
                loss, p, least, _ = t.judge(t.net, *x, np.random.default_rng(1), True)
            p, least = p.tolist(), least.tolist()
            first = first or p
            way = {n: 100 * (first[i] - p[i]) / (first[i] - least[i]) for i, n in enumerate(T.PARTS) if least[i] > 0}
            print(f"step {t.step:4d}  loss {float(loss):.4f}  " + " ".join(f"{n} {v:.4f}" for n, v in zip(T.PARTS, p)) + "  way to the best odds: " + ", ".join(f"{n} {v:.0f} %" for n, v in way.items())
                  + f"  (skipped {int(t.opt.skipped)}+{int(t.opt.crooked)})", flush=True)
        if t.step == steps:
            break
        if company.came:
            raise SystemExit(T.GAVE_WAY)
        loss, _ = t.judge(t.net, *x, t.rng)
        t.net.zero_grad(set_to_none=True)
        (loss * t.opt.scale).backward()
        t.opt.step(t.rate())
        t.step += 1
    print("learnt by heart" if way["gates"] > 60 else "TOO LITTLE: look for a fault before anything else")
    return {"way": way, "loss": float(loss), "steps": steps}


def one(key, resume=False):
    name, k = key.split("/", 1)
    torch.cuda.set_per_process_memory_fraction(0.8)
    if name == "learn":
        every = {**results(), key: learn()}
        RESULTS.write_text(json.dumps(every, indent=1), encoding="utf-8")
        return
    change = {**(CHOSEN if name == "size" else {}), **SERIES[name][k]}
    like, keep = change.pop("minutes_like", 0), change.pop("keep", False)
    if like:                                                                                     # so many steps as fit into this time on a free card
        a = {**BASE, **change}
        t = known()[f"{a['channels']} x {a['blocks']}+{a['studio']}, {a['batch']} x 8 s"]
        change["steps"] = 20 * round(like * 60 / t / 20)
        change["turn"] = a["turn"] * min(1.0, (1000 / change["steps"]) ** 0.5)
        change["rate"] = a["rate"] * min(1.0, (1000 / change["steps"]) ** 0.5)
    t = T.Trainer(argparse.Namespace(**{**BASE, **change, "fresh": not resume, "name": "pilot" + (" " + k.replace(",", "") if keep else "")}))
    (t.dir / "result.json").unlink(missing_ok=True)
    t.run()
    r = json.loads((t.dir / "result.json").read_text(encoding="utf-8"))
    every = results()
    every[key] = {**r, "arguments": change}
    RESULTS.write_text(json.dumps(every, indent=1), encoding="utf-8")


def exam(names):
    from . import exam as E, export as X
    rows, root = [], X.ROOT
    for name in names:
        subprocess.run([sys.executable, "-B", "-m", "zgml.export", name], check=True)
        subprocess.run([str(root / ".venv" / "Scripts" / "python.exe"), "-B", str(root / "Analysis" / "Python" / "run_neural_exam.py"), "--model", str(root / "ML" / "exports" / f"{name}.zgn"), "--every", "3", "--only", "live1", "studio0"], check=True)
        rows += [f"net_{name}_live1", f"net_{name}_studio0"]
    E.score(rows, every=3)
    known = [n for n in ("input", "dsp_background-noise-control", *rows, "ideal_live_3_ms", "ideal_studio") if (E.EXAM / "scores" / f"{n}.json").exists()]
    some = lambda more: lambda i: i["n"] % 3 == 0 and more(i)
    E.table(known, pick=some(lambda i: i["ratio"] is not None), label="36 scenes with noise")
    E.table(known, pick=some(lambda i: i["ratio"] is not None and i["voice"] in E.KINDS["singing"]), label="singing")
    E.table(known, pick=some(lambda i: i["ratio"] is None), label="no noise at all")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("series", nargs="*", default=[])
    p.add_argument("--wait", type=float, default=0.0, help="minutes to wait for the card before every run")
    p.add_argument("--show", action="store_true")
    p.add_argument("--again", action="store_true", help="also runs that are done")
    p.add_argument("--exam", nargs="+", help="names of runs")
    p.add_argument("--one", help="internal: a single run")
    p.add_argument("--resume", action="store_true", help="internal: go on with it")
    a = p.parse_args()
    if a.show:
        return show()
    if a.exam:
        return exam(a.exam)
    if a.one:
        return one(a.one, a.resume)
    calm = 40

    def until_done(*command, again=()):
        """Runs a program until it has not given way; returns its exit code."""
        nonlocal calm
        more = ()
        while True:
            T.wait_for_card(a.wait, calm)                                                  # this program itself never touches the card
            print(f"\n===== {' '.join(command[2:] or command)}{' (goes on)' if more else ''}  {time.strftime('%H:%M')}", flush=True)
            code = subprocess.run([sys.executable, "-u", "-B", "-W", "ignore", "-m", *command, *more]).returncode
            calm = 3 if code == 0 else 40
            if code != T.GAVE_WAY:
                return code
            more = again

    for name in a.series or SERIES:
        if name == "speed":
            until_done("zgml.speed", "64", "96", "128", "--missing")
            continue
        for k in SERIES[name]:
            key = f"{name}/{k}"
            if key in results() and not a.again:
                continue
            if (T.RUNS / "stop").exists():
                print("stopped by ML/runs/stop")
                return show()
            code = until_done("zgml.pilot", "--one", key, again=() if name == "learn" else ("--resume",))
            if code:
                print(f"{key} failed ({code}); going on with the next one", flush=True)
    show()


if __name__ == "__main__":
    main()
