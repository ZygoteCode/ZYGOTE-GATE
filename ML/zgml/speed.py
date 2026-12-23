"""How long one step of the training takes on this card, and where the time goes. Nothing is learnt: the learning rate is zero and the weights
are thrown away.      (run inside ML/)

    python -m zgml.speed 64,3,2,8,2 ...         channels, blocks, blocks of STUDIO, scenes per step, lean -> ML/runs/speed.json; about 15 s each;
                                                --wait MINUTES first waits until no other program computes on the card, or, with --need MB, until
                                                so much memory is free: a small program of somebody else may stay, and the time is marked as not alone"""
from __future__ import annotations

import argparse
import json
import time

import numpy as np
import torch

from . import blocks as blocks_
from .front import FS, LONG, STEP, Front
from .judge import Judge
from .model import Gate, count
from .optim import Optimizer
from .scenes import Scenes
from .shape import Shape
from .train import GAVE_WAY, MEMORY, RUNS, SMALL, Company, card_memory, others_on_card, temperature, wait_for_card


def measure(scenes, batch, seconds, channels=128, blocks=3, studio=2, steps=12, warm=4, lean=2):
    blocks_.LEAN = lean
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
    whole = []
    for _ in range(3 if steps > 4 else 1):                   # as in training, without pauses; another program can only make a block slower: the fastest one counts
        a = clock()
        for i in range(max(3, steps // 2)):
            scenes.refresh()
            loss, _ = judge(net, *scenes.make(batch, n, 1), rng)
            net.zero_grad(set_to_none=True)
            (loss * opt.scale).backward()
            opt.step(0.0)
        whole.append((clock() - a) / max(3, steps // 2))
    slowest, whole = max(whole), min(whole)
    p = 1000 * np.median(np.array(parts[warm:]), axis=0)
    print(f"{batch} x {seconds:g} s, {channels} channels, {blocks}+{studio} blocks, {count(net)} weights, lean {lean}: scenes {p[0]:.0f} + forward and loss {p[1]:.0f} + backward {p[2]:.0f} + optimizer {p[3]:.0f} ms; "
          f"without pauses {1000 * whole:.0f} (to {1000 * slowest:.0f}) ms a step = {batch * seconds / whole:.0f} x real time; {torch.cuda.max_memory_allocated() / 2 ** 30:.2f} GB used, {torch.cuda.max_memory_reserved() / 2 ** 30:.2f} taken; loss {float(loss):.3f}, gradient {float(size):.2f}, "
          f"skipped {int(opt.skipped)}, {temperature()} C", flush=True)
    return whole, torch.cuda.max_memory_reserved() / 2 ** 30


FILE = RUNS / "speed.json"
CONTEXT = 0.25                                                                                   # GB that a program takes on the card besides its numbers (measured: 0.14)


def known():
    """{"128 x 3+2, 8 x 8 s, lean 2": [seconds per step, GB, whether the card was ours alone]}"""
    return json.loads(FILE.read_text(encoding="utf-8")) if FILE.exists() else {}


def name(channels, blocks, studio, batch, seconds, lean):
    return f"{channels} x {blocks}+{studio}, {batch} x {seconds:g} s, lean {lean}"


def main():
    p = argparse.ArgumentParser()
    p.add_argument("settings", nargs="*", default=["64,3,2,8,2"], help="channels,blocks,studio blocks,scenes,lean (blocks.py: 2 needs the least memory)")
    p.add_argument("--wait", type=float, default=0.0)
    p.add_argument("--need", type=int, default=0)
    p.add_argument("--seconds", type=float, default=8.0)
    p.add_argument("--missing", action="store_true", help="only what has not been measured yet")
    a = p.parse_args()
    todo = [tuple(int(v) for v in s.split(",")) for s in a.settings]
    if a.missing:
        todo = [t for t in todo if name(*t[:4], a.seconds, t[4]) not in known()]
    if not todo:
        return
    wait_for_card(a.wait, need=a.need)
    torch.cuda.set_per_process_memory_fraction(MEMORY)
    scenes, company = Scenes("train", "cuda", 3), Company(grown=SMALL if a.need else 0)
    print(f"the recordings on the card take {torch.cuda.memory_allocated() / 2 ** 30:.2f} GB", flush=True)
    for channels, blocks, studio, batch, lean in todo:
        key = name(channels, blocks, studio, batch, a.seconds, lean)
        alone = not others_on_card()
        torch.cuda.empty_cache()
        room = (card_memory()[1] + torch.cuda.memory_reserved() / 2 ** 20) / 1024                 # GB we could have
        try:
            t, gb = measure(scenes, batch, a.seconds, channels, blocks, studio, lean=lean)
            few = max(2, batch // 4)
            gb = max(gb, measure(scenes, few, batch * a.seconds / few, channels, blocks, studio, lean=lean, steps=3, warm=0)[1])      # the long scenes of the end: do they fit?
        except torch.cuda.OutOfMemoryError:
            print(f"{key}: NOT ENOUGH MEMORY on the card", flush=True)
            continue
        if gb + 0.1 > room and not alone:                                                       # Windows moved memory to and fro: such a time says nothing
            print(f"   {key}: does not fit beside the other program ({gb:.2f} GB, there were {room:.2f}), not counted", flush=True)
            continue
        alone = alone and not others_on_card()
        if company.came or not (alone or a.need):                                                                   # this time is worth nothing
            print("gave way to", "; ".join(company.came or others_on_card()), flush=True)
            raise SystemExit(GAVE_WAY)
        FILE.write_text(json.dumps({**known(), key: [t, gb, alone]}, indent=1), encoding="utf-8")
        print(f"   {key}: in 60 minutes about {3600 / t:.0f} steps, {batch * a.seconds / t:.0f} hours of new scenes{'' if alone else ' (not alone on the card: a lower bound)'}", flush=True)


if __name__ == "__main__":
    main()
