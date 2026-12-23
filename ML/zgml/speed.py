"""How long one step of the training takes on this card, and where the time goes. Nothing is learnt: the learning rate is zero and the weights
are thrown away.      (run inside ML/)

    python -m zgml.speed [--wait MINUTES]       about half a minute; with --wait it first waits until no other program computes on the card"""
from __future__ import annotations

import argparse
import time

import numpy as np
import torch

from .front import FS, LONG, STEP, Front
from .judge import Judge
from .model import Gate, count
from .optim import Optimizer
from .scenes import Scenes
from .shape import Shape
from .train import temperature, wait_for_card


def measure(scenes, batch, seconds, channels=128, blocks=3, studio=2, steps=14, warm=5):
    torch.cuda.empty_cache()
    torch.cuda.reset_peak_memory_stats()
    torch.manual_seed(1)
    net = Gate(channels=channels, blocks=blocks, studio=studio).cuda()
    judge, opt, rng = Judge(Front("cuda"), Shape("cuda"), max(1, batch // 2)), Optimizer(net), np.random.default_rng(1)
    n = LONG + int(seconds * FS / STEP) * STEP

    def clock():
        torch.cuda.synchronize()
        return time.perf_counter()

    parts, whole = [], []
    for i in range(steps):                                   # with a pause after every part: where the time goes
        a = clock()
        scenes.refresh()
        x, s, b = scenes.make(batch, n, 1)
        c = clock()
        loss, _ = judge(net, x, s, b, rng)
        d = clock()
        net.zero_grad(set_to_none=True)
        (loss * opt.scale).backward()
        e = clock()
        size = opt.step(0.0)
        parts.append((c - a, d - c, e - d, clock() - e))
    a = clock()
    for i in range(steps):                                   # as in training, without pauses
        scenes.refresh()
        loss, _ = judge(net, *scenes.make(batch, n, 1), rng)
        net.zero_grad(set_to_none=True)
        (loss * opt.scale).backward()
        opt.step(0.0)
    whole = (clock() - a) / steps
    p = 1000 * np.median(np.array(parts[warm:]), axis=0)
    print(f"{batch} x {seconds:g} s, {channels} channels, {blocks}+{studio} blocks, {count(net)} weights: scenes {p[0]:.0f} + forward and loss {p[1]:.0f} + backward {p[2]:.0f} + optimizer {p[3]:.0f} ms; "
          f"without pauses {1000 * whole:.0f} ms a step = {batch * seconds / whole:.0f} x real time; {torch.cuda.max_memory_allocated() / 2 ** 30:.2f} GB; loss {float(loss):.3f}, gradient {float(size):.2f}, "
          f"skipped {int(opt.skipped)}, {temperature()} C", flush=True)
    return whole


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--wait", type=float, default=0.0)
    p.add_argument("--channels", type=int, default=128)
    p.add_argument("--studio", type=int, default=2)
    a = p.parse_args()
    wait_for_card(a.wait)
    torch.cuda.set_per_process_memory_fraction(0.75)
    scenes = Scenes("train", "cuda", 3)
    s = measure(scenes, 8, 8, a.channels, 3, a.studio)
    measure(scenes, 2, 32, a.channels, 3, a.studio)
    print(f"60 minutes: about {3600 / s:.0f} steps, {8 * 8 * 3600 / s / 3600:.0f} hours of new scenes")


if __name__ == "__main__":
    main()
