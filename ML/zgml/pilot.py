"""Short trial runs that decide the settings of the long one.      (run inside ML/)

    python -m zgml.pilot --wait 900 rehearse speed learn rates parts        one after the other, as soon as nobody else computes on the card
    python -m zgml.pilot size                                      after CHOSEN holds what the first series have decided
    python -m zgml.pilot --show                    the tables again
    python -m zgml.pilot --exam "pilot 64 long" ...                how much does a network help? These, in the engine of the plug-in, on a third of
                                                   the exam, beside our gate without a network and the best that perfect gains could do

Rules (docs/research/neural2_training_in_an_hour.md): the schedule follows the steps, never the clock, so that every run finishes its decay; every
run is judged once, at its end, on averaged weights and on the same 76 scenes of the mock exam, with the same weights for the same parts; the
networks of the trials are thrown away.

  rehearse the whole trainer with frozen weights, an interruption included (tests/test_trainer.py)
  speed    the time and the memory of a step (speed.py); the other series use the fastest setting that fits
  learn    can the network learn four scenes by heart? If not, something is wrong that no training will mend, and the queue ends here
  rates    how fast to learn: Muon's turn rate at 1000 steps (AdamW's stays a tenth of it), and AdamW alone
  parts    is a new part worth its place? Half of all combinations of five switches, 8 runs: every effect is the mean of four runs against four.
           Two columns of this plan belong to no switch: their "effects" are nothing but chance and pairs of switches, and show how much to believe
  size     widths and depths at equal TIME, short and three times as long: a small network always wins a short run, so what counts is how the
           distance changes with the length. The networks of the long runs are kept for the exam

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
            every=1e9, share=1.0, seed=1, fresh=True, stubborn=True, small=False, quick=True, polite=True, lean=2)
SWITCHES = ("volume", "near", "early", "late", "loud")                                           # loud: the sound terms count six times


def switched(on, steps=600, turn=0.06):
    v = {k: k in on for k in SWITCHES}
    loud = [f"{n}={6 * T.TERMS[n]:g}" for n in ("live", "sound")] if v["loud"] else []
    return dict(steps=steps, turn=turn, rate=turn / 10, no_volume=not v["volume"], no_near=not v["near"], no_early=not v["early"], late=int(v["late"]), term=loud)


def halves():
    """16 of the 32 combinations would separate all pairs; 8 separate the single effects (a 2^(5-2) plan)."""
    rows = []
    for i in range(8):
        a, b, c = i & 1, i >> 1 & 1, i >> 2 & 1
        rows.append([a, b, c, a ^ b, a ^ c])
    return [[k for k, x in zip(SWITCHES, r) if x] for r in rows]


SIZES = {"64": dict(), "128": dict(channels=128), "128, 2+1 blocks": dict(channels=128, blocks=2, studio=1)}
SERIES = {
    "rehearse": {},
    "speed": {},
    "learn": {"four scenes": {}},
    "rates": {**{f"turn {t:g}": dict(turn=t, rate=t / 10) for t in (0.02, 0.045, 0.09)}, "AdamW alone, 0.004": dict(no_muon=True, rate=4e-3), "AdamW alone, 0.012": dict(no_muon=True, rate=1.2e-2)},
    "parts": {(" + ".join(on) or "none"): switched(on) for on in halves()},
    "size": {f"{s}, {n}": dict(**v, minutes_like=m, keep=n == "long") for n, m in (("short", 3.0), ("long", 9.0)) for s, v in SIZES.items()},
}
# channels, blocks, blocks of STUDIO, scenes per step, lean. What fits 4.8 GB, from 52 MB per second of sound (64 channels, lean 2) to 86 (128)
SPEEDS = ("64,3,2,8,1", "64,3,2,8,2", "64,3,2,6,0", "128,3,2,6,2", "128,3,2,4,1", "128,2,1,6,1", "128,2,1,6,2")
CHOSEN = {}                                                                                      # what rates and parts have decided, for the series after them
RESULTS = T.RUNS / "pilots.json"


def fastest(channels, blocks, studio):
    """(batch, lean, seconds of a step) of the measured setting that gets through most sound; none if nothing has been measured."""
    best = None
    for key, t in known().items():
        net, scenes, lean = key.split(", ")
        n, s = scenes.removesuffix(" s").split(" x ")
        if net == f"{channels} x {blocks}+{studio}" and float(s) == BASE["seconds"] and (best is None or int(n) / t > best[0] / best[2]):
            best = int(n), int(lean.split()[1]), t
    return best


def results():
    return json.loads(RESULTS.read_text(encoding="utf-8")) if RESULTS.exists() else {}


def keep(key, value):
    RESULTS.write_text(json.dumps({**results(), key: value}, indent=1), encoding="utf-8")


def show():
    every = results()
    head = f"{'':34s}{'check':>8s}{'gates':>7s}{'lines':>7s}{'steps':>7s}{'min':>6s}{'weights':>9s} | LIVE 2.7 ms: pause under cut begin | STUDIO: pause under cut begin"
    for name, runs in SERIES.items():
        done = {k: every[f"{name}/{k}"] for k in runs if f"{name}/{k}" in every}
        if not done or name == "learn":
            continue
        print(f"\n{name}\n{head}")
        for k, r in sorted(done.items(), key=lambda t: t[1]["check"]):
            m = lambda row: " ".join(f"{r['measures'][row][c]:6.1f}" for c in ("pause", "under", "cut", "begin"))
            print(f"{k[:33]:34s}{r['check']:8.4f}{r['way']['gates']:6.0f}%{r['way']['lines']:6.0f}%{r['steps']:7d}{r['minutes']:6.1f}{r['weights']:9d} | {m('live 2.7 ms')} | {m('studio')}"
                  + (f"  (interrupted {r['breaks']} x)" if r.get("breaks") else ""))
        if name == "parts" and len(done) == len(runs):
            has = lambda k, s: s in k.split(" + ")
            columns = {s: (lambda k, s=s: has(k, s)) for s in SWITCHES}
            columns["chance 1"] = lambda k: has(k, "near") != has(k, "early")
            columns["chance 2"] = lambda k: (has(k, "volume") != has(k, "near")) != has(k, "early")
            print("effect of every part (with it, against without it; four runs each):")
            for s, on in columns.items():
                a, b = ([r for k, r in done.items() if on(k) == v] for v in (True, False))
                d = lambda f: sum(map(f, a)) / len(a) - sum(map(f, b)) / len(b)
                live = lambda c: d(lambda r: r["measures"]["live 2.7 ms"][c])
                studio = lambda c: d(lambda r: r["measures"]["studio"][c])
                print(f"  {s:9s} check {d(lambda r: r['check']):+.4f}; way: gates {d(lambda r: r['way']['gates']):+.1f}, lines {d(lambda r: r['way']['lines']):+.1f} points; "
                      f"LIVE pause {live('pause'):+.2f} dB, under {live('under'):+.2f}, cut {live('cut'):+.2f}, begin {live('begin'):+.2f}; STUDIO pause {studio('pause'):+.2f}, under {studio('under'):+.2f}, cut {studio('cut'):+.2f}")
    if any(k.startswith("rates/") for k in every):
        k, r = min(((k, r) for k, r in every.items() if k.startswith("rates/")), key=lambda t: t[1]["check"])
        best = {**BASE, **r["arguments"]}
        for steps in (10000, 20000):
            f = min(1.0, (best["steps"] / steps) ** 0.5)
            print(f"\n{steps} steps with the winner of the rates ({k[6:]}): --rate {best['rate'] * f:.2g} --turn {best['turn'] * f:.2g}{' --no-muon' if best['no_muon'] else ''}", end="")
        print()


def learn(steps=400):
    """The same four scenes at every step."""
    t = T.Trainer(argparse.Namespace(**{**BASE, "steps": steps, "batch": 4, "name": "pilot"}))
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
                  + f"  (skipped {int(t.opt.skipped)}+{int(t.opt.crooked)}, {torch.cuda.max_memory_allocated() / 2 ** 30:.2f} GB)", flush=True)
        if t.step == steps:
            break
        if company.came:
            raise SystemExit(T.GAVE_WAY)
        loss, _ = t.judge(t.net, *x, t.rng)
        t.net.zero_grad(set_to_none=True)
        (loss * t.opt.scale).backward()
        t.opt.step(t.rate())
        t.step += 1
    if way["gates"] < 75:                                                                        # (constants alone: 38)
        raise SystemExit("TOO LITTLE for four scenes by heart: look for a fault before anything else")
    print("learnt by heart")
    return {"way": way, "loss": float(loss), "steps": steps}


def one(key, resume=False):
    name, k = key.split("/", 1)
    torch.cuda.set_per_process_memory_fraction(0.8)
    if name == "learn":
        return keep(key, learn())
    change = {**(CHOSEN if name == "size" else {}), **SERIES[name][k]}
    like, kept = change.pop("minutes_like", 0), change.pop("keep", False)
    a = {**BASE, **change}
    best = fastest(a["channels"], a["blocks"], a["studio"])
    if best is None:
        raise SystemExit("no setting of this size fits the card, or its speed has not been measured")
    change["batch"], change["lean"], t = best
    if like:                                                                                     # so many steps as fit into this time on a free card
        change["steps"] = 20 * round(like * 60 / t / 20)
        f = min(1.0, (BASE["steps"] / change["steps"]) ** 0.5)
        change["turn"], change["rate"] = a["turn"] * f, a["rate"] * f
    t = T.Trainer(argparse.Namespace(**{**BASE, **change, "fresh": not resume, "name": "pilot" + (" " + k.replace(",", "") if kept else "")}))
    (t.dir / "result.json").unlink(missing_ok=True)
    t.run()
    keep(key, {**json.loads((t.dir / "result.json").read_text(encoding="utf-8")), "arguments": change})


def exam(names):
    from . import exam as E, export as X
    rows, root = [], X.ROOT
    for name in names:
        subprocess.run([sys.executable, "-B", "-m", "zgml.export", name], check=True)
        subprocess.run([str(root / ".venv" / "Scripts" / "python.exe"), "-B", str(root / "Analysis" / "Python" / "run_neural_exam.py"), "--model", str(root / "ML" / "exports" / f"{name}.zgn"), "--quick", "--only", "live2", "studio0"], check=True)
        rows += [f"net_{name}_live2", f"net_{name}_studio0"]
    E.score(rows, quick=True)
    known_ = [n for n in ("input", "dsp_background-noise-control", *rows, "ideal_live_3_ms", "ideal_studio") if (E.EXAM / "scores" / f"{n}.json").exists()]
    some = lambda more: lambda i: i["n"] in E.QUICK and more(i)
    E.table(known_, pick=some(lambda i: i["ratio"] is not None), label="40 scenes with noise")
    E.table(known_, pick=some(lambda i: i["ratio"] is not None and i["voice"] in E.KINDS["singing"]), label="singing")
    E.table(known_, pick=some(lambda i: i["ratio"] is None), label="no noise at all")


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
        if name == "rehearse":
            T.wait_for_card(a.wait, calm)
            print(f"\n===== the trainer with frozen weights  {time.strftime('%H:%M')}", flush=True)
            if subprocess.run([sys.executable, "-u", "-B", "-W", "ignore", str(T.RUNS.parent / "tests" / "test_trainer.py")]).returncode:
                raise SystemExit("the rehearsal failed: the queue ends here")
            calm = 3
            continue
        if name == "speed":
            if until_done("zgml.speed", *SPEEDS, "--missing"):
                raise SystemExit("the measurement failed: the queue ends here")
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
                print(f"{key} failed ({code})", flush=True)
                if name == "learn":
                    raise SystemExit("the queue ends here")
    show()


if __name__ == "__main__":
    main()
