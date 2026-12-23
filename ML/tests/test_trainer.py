"""Rehearsal of a whole training run in miniature: start, steps, long scenes at the end, checks, saving, going on after an interruption. The
learning rate is zero and the folder is removed afterwards: nothing is trained. A last run is given one minute and has to end after one minute, all
included. Needs about 1.3 GB on the card and three minutes.

    python ML/tests/test_trainer.py"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import train as T  # noqa: E402

name = "rehearsal-of-the-test"
folder = T.RUNS / name


def run(steps, minutes=0.0):
    torch.cuda.set_per_process_memory_fraction(0.21)
    a = argparse.Namespace(minutes=minutes, steps=steps, name=name, channels=32, blocks=2, studio=1, late=1, no_volume=False, no_near=False, no_early=False, no_muon=False, batch=4, seconds=1.0, rate=0.0, turn=0.0,
                           every=0.1 if minutes else 99.0, share=1.0, seed=1, fresh=False, stubborn=True, term=[], small=True, lean=2)
    t = T.Trainer(a)
    t.kinds = t.kinds[:4] + t.kinds[-4:]
    make, calls = t.scenes.make, []

    def crowded(*x):                                   # the seventh step finds the card full: it is left out and the run goes on
        calls.append(1)
        if len(calls) == 7:
            raise torch.cuda.OutOfMemoryError("as if")
        return make(*x)
    t.scenes.make = crowded
    t.run()


if len(sys.argv) > 1:
    run(int(sys.argv[1]), float(sys.argv[2]) if len(sys.argv) > 2 else 0.0)
    sys.exit(0)
shutil.rmtree(folder, ignore_errors=True)
try:
    states = []
    for steps in (25, 50):                             # the second program goes on where the first one ended
        subprocess.run([sys.executable, "-u", "-B", "-W", "ignore", __file__, str(steps)], check=True)
        states.append(torch.load(folder / "last.pt", map_location="cpu", weights_only=True))
    a, b = states
    good = (a["step"], b["step"]) == (25, 50) and b["spent"] > a["spent"] and (folder / "best.pt").exists() and json.loads((folder / "result.json").read_text(encoding="utf-8"))["crowded"] == 1 and all(torch.equal(a["net"][k], v) for k, v in b["net"].items())
    print(f"{'ok' if good else 'FAIL'}: {a['step']} steps, then on to {b['step']}, with a full card in between; the weights never moved")
    shutil.rmtree(folder, ignore_errors=True)
    begun = time.time()
    subprocess.run([sys.executable, "-u", "-B", "-W", "ignore", __file__, "0", "1.0"], check=True)
    took = time.time() - begun
    fine = abs(took - 60) < 7 and (folder / "result.json").exists()
    good &= fine
    print(f"{'ok' if fine else 'FAIL'}: a run of one minute took {took:.0f} s from its start to the finished network")
finally:
    shutil.rmtree(folder, ignore_errors=True)
sys.exit(0 if good else 1)
