"""One round of short trial runs that decides the settings of the long one.      (run inside ML/)

    python -m zgml.pilot --wait 900 speed parts    one after the other, as soon as nobody else computes on the card
    python -m zgml.pilot --wait 900 rate           after CHOSEN holds what `parts` has decided
    python -m zgml.pilot --wait 900 size           after CHOSEN holds the best rate, too
    python -m zgml.pilot --show                    the tables again
    python -m zgml.pilot --long 90                 prints the command of the real training for so many minutes, with the rates that belong to it; starts nothing
    python -m zgml.pilot --exam "pilot 64" ...     how much does a network help? These, in the engine of the plug-in, on a third of the exam,
                                                   beside our gate without a network and the best that perfect gains could do

Rules (docs/research/neural2_training_in_an_hour.md): the schedule follows the steps, never the clock, so that every run finishes its decay; every
run is judged once, at its end, on averaged weights and on the same 76 scenes of the mock exam, with the same weights for the same parts; the
networks of the trials are thrown away.

  speed    the time and the memory of a step (speed.py); the other series use the fastest setting that fits
  parts    8 runs answer six questions at once: is each of five new parts worth its place, and does it learn better at a high or at a low rate?
           (a 2^(6-3) plan: every answer is the mean of four runs against the other four). The seventh column of the plan belongs to no question:
           its "effect" is nothing but chance and pairs of switches, and shows how much to believe
  rate     the recipe that has won, with the lower rate of `parts` and with half of it: the lower one had won by far, and a best value at the edge of
           what was tried is no answer
  size     64 and 128 channels at equal TIME. A small network has the advantage in a short run: a tie speaks for the large one. Both are kept
           for the exam
  scenes   the chosen recipe again after a change of the training scenes: does it cure what the exam of the first ones has shown?

Manners: the card belongs to all projects on this computer. A run begins only when nobody else trains on it, gives way within seconds when somebody
comes who needs much memory, and goes on later from the same step. Small programs of others may stay: the schedule follows the steps, so a slower
run gives the same result.

A rate that wins a short run is too high for a long one: it is divided by the square root of the ratio of their steps."""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time

import torch

from . import train as T
from .speed import CONTEXT, known

BASE = dict(minutes=0.0, steps=1000, channels=64, blocks=3, studio=2, batch=8, seconds=8.0, rate=4.5e-3, turn=4.5e-2, late=0, no_volume=False, no_near=False, no_early=False, no_muon=False, term=[],
            every=1e9, share=1.0, seed=1, fresh=True, stubborn=True, small=False, quick=True, polite=True, lean=2)
SWITCHES = ("volume", "near", "early", "late", "loud", "fast")                                   # loud: the sound terms count six times; fast: 0.08 instead of 0.035


def switched(on):
    v = {k: k in on for k in SWITCHES}
    loud = [f"{n}={6 * T.TERMS[n]:g}" for n in ("live", "sound")] if v["loud"] else []
    turn = 0.08 if v["fast"] else 0.035
    return dict(turn=turn, rate=turn / 10, no_volume=not v["volume"], no_near=not v["near"], no_early=not v["early"], late=int(v["late"]), term=loud)


def plan():
    """8 of the 64 combinations: three switches in all combinations, each of the others follows a pair of them. The product of all three is free."""
    rows = []
    for i in range(8):
        a, b, c = i & 1, i >> 1 & 1, i >> 2 & 1
        rows.append([a, b, c, a ^ b ^ 1, a ^ c ^ 1, b ^ c ^ 1])
    return [[k for k, x in zip(SWITCHES, r) if x] for r in rows]


SERIES = {
    "speed": {},
    "parts": {(" + ".join(on) or "none"): dict(switched(on), minutes_like=3.5) for on in plan()},
    "rate": {f"{t:g}": dict(turn=t, rate=t / 10, minutes_like=3.5) for t in (0.035, 0.0175)},
    "size": {f"{c}": dict(channels=c, batch=b, minutes_like=8.0, keep=True) for c, b in ((64, 8), (128, 6))},
    "scenes": {k: dict(minutes_like=8.0, keep=True) for k in ("scenes2", "scenes3")},                  # whispers, beeps, hummed voices; then more shouts and laughter, too
}
SPEEDS = ("64,3,2,8,1", "64,3,2,8,2", "128,3,2,6,2")                                             # channels, blocks, blocks of STUDIO, scenes per step, lean
CHOSEN = dict(steps=600, turn=0.022, rate=0.0022, no_volume=True, no_early=True)                 # what the trials have decided (docs/DEVELOPMENT_LOG.md), for the later ones and for the long run
RESULTS = T.RUNS / "pilots.json"


def setting(channels, blocks, studio, batch, room=99.0):
    """(lean, seconds of a step, GB) of the fastest measured way to train this network that needs no more than so many GB; none if there is none.
    The way changes nothing but time and memory."""
    of = []
    for key, (t, gb, _) in known().items():
        net, scenes, lean = key.split(", ")
        if net == f"{channels} x {blocks}+{studio}" and scenes == f"{batch} x {BASE['seconds']:g} s" and gb + CONTEXT <= room:
            of.append((int(lean.split()[1]), t, gb))
    return min(of, key=lambda o: o[1]) if of else None


def need(change):
    """MB that must be free for this run if somebody else is on the card."""
    a = {**BASE, **change}
    of = [gb for key, (_, gb, _) in known().items() if key.startswith(f"{a['channels']} x {a['blocks']}+{a['studio']}, {a['batch']} x ")]
    return round(1024 * (min(of) + CONTEXT)) if of else 0


def results():
    return json.loads(RESULTS.read_text(encoding="utf-8")) if RESULTS.exists() else {}


def keep(key, value):
    RESULTS.write_text(json.dumps({**results(), key: value}, indent=1), encoding="utf-8")


def show():
    every = results()
    head = f"{'':44s}{'check':>8s}{'gates':>7s}{'studio':>7s}{'lines':>7s}{'steps':>7s}{'min':>6s}{'weights':>9s} | LIVE 2.7 ms: pause under cut begin | STUDIO: pause under cut begin"
    for name, runs in SERIES.items():
        done = {k: every[f"{name}/{k}"] for k in runs if f"{name}/{k}" in every}
        if not done:
            continue
        print(f"\n{name}\n{head}")
        for k, r in sorted(done.items(), key=lambda t: t[1]["check"]):
            m = lambda row: " ".join(f"{r['measures'][row][c]:6.1f}" for c in ("pause", "under", "cut", "begin"))
            print(f"{k[:43]:44s}{r['check']:8.4f}" + "".join(f"{r['way'][w]:6.0f}%" for w in ("gates", "studio", "lines")) + f"{r['steps']:7d}{r['minutes']:6.1f}{r['weights']:9d} | {m('live 2.7 ms')} | {m('studio')}"
                  + (f"  (interrupted {r['breaks']} x)" if r.get("breaks") else ""))
        if name == "parts" and len(done) == len(runs):
            has = lambda k, s: s in k.split(" + ")
            columns = {s: (lambda k, s=s: has(k, s)) for s in SWITCHES}
            columns["chance"] = lambda k: (has(k, "volume") != has(k, "near")) != has(k, "early")
            print("effect of every part (with it, against without it; four runs each):")
            for s, on in columns.items():
                a, b = ([r for k, r in done.items() if on(k) == v] for v in (True, False))
                d = lambda f: sum(map(f, a)) / len(a) - sum(map(f, b)) / len(b)
                live = lambda c: d(lambda r: r["measures"]["live 2.7 ms"][c])
                studio = lambda c: d(lambda r: r["measures"]["studio"][c])
                print(f"  {s:9s} check {d(lambda r: r['check']):+.4f}; way: gates {d(lambda r: r['way']['gates']):+.1f}, studio {d(lambda r: r['way']['studio']):+.1f}, lines {d(lambda r: r['way']['lines']):+.1f} points; "
                      f"LIVE pause {live('pause'):+.2f} dB, under {live('under'):+.2f}, cut {live('cut'):+.2f}, begin {live('begin'):+.2f}; STUDIO pause {studio('pause'):+.2f}, under {studio('under'):+.2f}, cut {studio('cut'):+.2f}")


def one(key, resume=False):
    name, k = key.split("/", 1)
    torch.cuda.set_per_process_memory_fraction(T.MEMORY)
    change = {**(CHOSEN if name in ("rate", "size", "scenes") else {}), **SERIES[name][k]}
    like, kept = change.pop("minutes_like"), change.pop("keep", False)
    a = {**BASE, **change}
    of = a["channels"], a["blocks"], a["studio"], a["batch"]
    free = setting(*of)
    if free is None:
        raise SystemExit("no way to train this size fits the card, or its speed has not been measured")
    change["lean"], t = (setting(*of, T.card_memory()[1] / 1024) or free)[0], free[1]
    change["steps"] = 20 * round(max(400, like * 60 / t) / 20)                                   # so many steps as fit into this time on a free card
    if name in ("size", "scenes"):
        f = min(1.0, (a["steps"] / change["steps"]) ** 0.5)                                      # the rates in CHOSEN are those of a run of so many steps
        change["turn"], change["rate"] = a["turn"] * f, a["rate"] * f
    t = T.Trainer(argparse.Namespace(**{**BASE, **change, "fresh": not resume, "name": "pilot" + (" " + k.replace(",", "") if kept else "")}))
    (t.dir / "result.json").unlink(missing_ok=True)
    t.run()
    if not (t.dir / "result.json").exists():
        raise SystemExit("stopped before its end: no result")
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


def long(minutes, network="size/64"):
    """The recipe for a run of so many minutes. The time of a step is that of the trials, checks and the final choice are taken off."""
    r = results()[network]
    t, check = 60 * r["minutes"] / r["steps"], 5.5
    steps = (60 * minutes - 12 - 8.5 * check - 4 - minutes / 4 * check) / t
    f = min(1.0, (CHOSEN["steps"] / steps) ** 0.5)
    parts = "".join(f" --{k.replace('_', '-')}" for k in ("no_volume", "no_near", "no_early") if CHOSEN.get(k)) + (f" --late {CHOSEN['late']}" if CHOSEN.get("late") else "")
    print(f"{minutes:g} minutes: about {steps:.0f} steps of {1000 * t:.0f} ms, {steps * BASE['batch'] * BASE['seconds'] / 3600:.0f} hours of new scenes")
    print(f"python -u -B -W ignore -m zgml.train --name gate --minutes {minutes:g}{parts} --turn {CHOSEN['turn'] * f:.4f} --rate {CHOSEN['rate'] * f:.5f} --lean 2")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("series", nargs="*", default=[])
    p.add_argument("--wait", type=float, default=0.0, help="minutes to wait for the card before every run")
    p.add_argument("--show", action="store_true")
    p.add_argument("--again", action="store_true", help="also runs that are done")
    p.add_argument("--exam", nargs="+", help="names of runs")
    p.add_argument("--long", type=float, help="minutes")
    p.add_argument("--one", help="internal: a single run")
    p.add_argument("--resume", action="store_true", help="internal: go on with it")
    a = p.parse_args()
    if a.show:
        return show()
    if a.long:
        return long(a.long)
    if a.exam:
        return exam(a.exam)
    if a.one:
        return one(a.one, a.resume)
    calm = 40

    def until_done(*command, again=(), need=0):
        """Runs a program until it has not given way; returns its exit code."""
        nonlocal calm
        more = ()
        while True:
            T.wait_for_card(a.wait, calm, need)                                            # ends the queue if ML/runs/stop is there; never touches the card itself
            print(f"\n===== {' '.join(command[2:] or command)}{' (goes on)' if more else ''}  {time.strftime('%H:%M')}", flush=True)
            code = subprocess.run([sys.executable, "-u", "-B", "-W", "ignore", "-m", *command, *more]).returncode
            calm = 3 if code == 0 else 40
            if code != T.GAVE_WAY:
                return code
            more = again

    for name in a.series or SERIES:
        if name == "speed":
            if until_done("zgml.speed", *SPEEDS, "--missing", "--wait", str(a.wait), "--need", "4200", need=4200):                        # (what the smallest setting takes)
                raise SystemExit("the measurement failed: the queue ends here")
            continue
        for k in SERIES[name]:
            key = f"{name}/{k}"
            if key in results() and not a.again:
                continue
            code = until_done("zgml.pilot", "--one", key, again=("--resume",), need=need(SERIES[name][k]))
            if code:
                raise SystemExit(f"{key} failed ({code}): the queue ends here")
    show()


if __name__ == "__main__":
    main()
