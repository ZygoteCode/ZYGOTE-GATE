"""Rehearsal of a whole training run in miniature: start, steps, long scenes at the end, checks, saving, going on after an interruption. The
learning rate is zero and the folder is removed afterwards: nothing is trained. Needs about 1 GB on the card and half a minute.

    python ML/tests/test_trainer.py"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import train as T  # noqa: E402

name = "rehearsal-of-the-test"
folder = T.RUNS / name


def run(minutes):
    torch.cuda.set_per_process_memory_fraction(0.16)
    a = argparse.Namespace(minutes=minutes, name=name, channels=64, blocks=3, batch=1, seconds=2.0, rate=0.0, turn=0.0, average=0.999, every=0.04, share=1.0, seed=1, fresh=False, stubborn=True)
    t = T.Trainer(a)
    t.valid = [tuple(v[:1, : t.length(4.0)] for v in scene) for scene in t.valid[:2]]
    t.run()


if len(sys.argv) > 1:
    run(float(sys.argv[1]))
    sys.exit(0)
shutil.rmtree(folder, ignore_errors=True)
try:
    states = []
    for minutes in (0.10, 0.16):                       # the second program goes on where the first one ended
        subprocess.run([sys.executable, "-u", "-W", "ignore", __file__, str(minutes)], check=True)
        states.append(torch.load(folder / "last.pt", map_location="cpu", weights_only=True))
    a, b = states
    good = b["step"] > a["step"] and b["spent"] > a["spent"] and (folder / "best.pt").exists() and all(torch.equal(a["net"][k], v) for k, v in b["net"].items())
    print(f"{'ok' if good else 'FAIL'}: {a['step']} steps, then on to {b['step']}; the weights never moved")
finally:
    shutil.rmtree(folder, ignore_errors=True)
sys.exit(0 if good else 1)
