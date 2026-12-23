"""Trains the network of ZYGOTE GATE within a fixed time.      (run inside ML/)

    python -m zgml.train --minutes 60                 one network, all latencies
    python -m zgml.train --minutes 2 --name try-a ... a short comparison of settings
    an empty file ML/runs/stop                        ends the run within seconds, everything saved; the same command goes on later

The clock decides, not a number of steps: warm-up, plateau and decay follow the share of the time that is used up; pauses, checks and the
start do not count. The last sixth uses scenes four times as long (32 s): a network that only knows short clips gets worse on long
recordings (Schroeter et al. 2025 gained 3 dB by that alone).

Rules of the house: the card is shared with the desktop and with other projects. The run refuses to start while another program computes on
it, never takes more than three quarters of its memory (more would push the desktop into main memory), and stops by itself when it does not
learn. Nothing here starts a training without being called; the owner is asked first, every time."""
from __future__ import annotations

import argparse
import json
import math
import subprocess
import time
from pathlib import Path

import numpy as np
import torch

from .front import FS, LONG, STEP, Front
from .judge import Judge
from .model import AHEAD, LIVE, Gate, count
from .optim import Optimizer
from .scenes import Scenes
from .shape import Shape

RUNS = Path(__file__).resolve().parents[1] / "runs"
PARTS = ("gates", "live", "studio", "lines", "sound", "presence")
ROWS = [f"live {1000 * d * 128 / FS:.1f} ms" for d in LIVE] + ["studio"]


def others_on_card():
    """Command lines of other Python programs that compute on the card."""
    try:
        ids = subprocess.run(["nvidia-smi", "--query-compute-apps=pid,process_name", "--format=csv,noheader"], capture_output=True, text=True, timeout=20).stdout
    except Exception:
        return []
    return [line.strip() for line in ids.splitlines() if "python" in line.lower()]


def wait_for_card(minutes):
    """Returns when no other program has computed on the card for half a minute; gives up after so many minutes."""
    end, calm = time.time() + 60 * minutes, 0
    while calm < 3:
        busy = others_on_card()
        calm = 0 if busy else calm + 1
        if busy and time.time() > end:
            raise SystemExit("another program computes on the card, nothing started:\n  " + "\n  ".join(busy))
        if calm < 3:
            time.sleep(12)


def temperature():
    try:
        return int(subprocess.run(["nvidia-smi", "--query-gpu=temperature.gpu", "--format=csv,noheader"], capture_output=True, text=True, timeout=20).stdout.split()[0])
    except Exception:
        return 0


class Trainer:
    def __init__(self, a):
        self.a = a
        torch.backends.cudnn.benchmark = False
        torch.set_num_threads(2)
        torch.manual_seed(a.seed)
        self.dir = RUNS / a.name
        self.dir.mkdir(parents=True, exist_ok=True)
        config = dict(channels=a.channels, blocks=a.blocks)
        self.net, self.mean = Gate(**config).cuda(), Gate(**config).cuda()
        self.mean.load_state_dict(self.net.state_dict())
        self.opt = Optimizer(self.net, a.rate, a.turn)
        self.judge = Judge(Front("cuda"), Shape("cuda"), max(1, a.batch // 2))
        self.step, self.spent, self.best, self.start = 0, 0.0, 1e9, None
        last = self.dir / "last.pt"
        if last.exists() and not a.fresh:
            s = torch.load(last, map_location="cuda", weights_only=True)
            self.net.load_state_dict(s["net"]), self.mean.load_state_dict(s["mean"]), self.opt.load_state_dict(s["opt"])
            self.step, self.spent, self.best, self.start = s["step"], s["spent"], s["best"], s["start"]
            print(f"going on at step {self.step}, {self.spent / 60:.1f} min used", flush=True)
        self.rng = np.random.default_rng(a.seed + self.step)
        # the same scenes at every check: voices, singers, noises and rooms that training never hears
        v = Scenes("valid", "cuda", 99)
        self.valid = [tuple(t.cpu() for t in v.make(4, self.length(10.0))) for _ in range(6)]
        del v
        torch.cuda.empty_cache()
        self.scenes = Scenes("train", "cuda", a.seed + self.step)
        (self.dir / "config.json").write_text(json.dumps({"net": self.net.config, "weights": count(self.net), "arguments": vars(a), "data": self.scenes.info(), "torch": torch.__version__}, indent=1))

    @staticmethod
    def length(seconds):
        return LONG + int(seconds * FS / STEP) * STEP

    def rate(self):
        x = self.spent / (60 * self.a.minutes)
        up, down = 0.06, 0.35
        return x / up * 0.95 + 0.05 if x < up else 1.0 if x < down else 0.03 + 0.97 * 0.5 * (1 + math.cos(math.pi * min(1.0, (x - down) / (1 - down))))

    @torch.no_grad()
    def check(self):
        rng, self.judge.through = np.random.default_rng(5), 2                              # always the same scenes, divided in the same way
        t, p, r = zip(*(self.judge(self.mean, *(v.cuda() for v in scene), rng, True) for scene in self.valid))
        return float(torch.stack(t).mean()), torch.stack(p).mean(0).tolist(), torch.stack(r).nanmean(0).tolist()

    def save(self, name):
        t = self.dir / (name + ".tmp")
        torch.save({"net": self.net.state_dict(), "mean": self.mean.state_dict(), "opt": self.opt.state_dict(), "config": self.net.config, "step": self.step, "spent": self.spent, "best": self.best, "start": self.start}, t)
        t.replace(self.dir / name)

    def report(self, log, text):
        print(text, flush=True)
        log.write(text + "\n")
        log.flush()

    def table(self, log, rows):
        for n, (after, before, lost, pause) in zip(ROWS, rows):
            self.report(log, f"      {n:13s} error of the voice {before:6.1f} -> {after:6.1f} dB, voice lost {lost:6.1f} dB, noise left in pauses {pause:6.1f} dB")

    def run(self):
        a, log = self.a, open(self.dir / "log.txt", "a", encoding="utf-8")
        weights, averages = list(self.net.parameters()), list(self.mean.parameters())
        budget, v = 60 * a.minutes, self.check()
        if self.start is None:
            self.start = v[0]
        self.report(log, f"{count(self.net)} weights, {a.minutes:g} min; before training (a plain spectral gate): {v[0]:.4f}  " + " ".join(f"{n} {p:.4f}" for n, p in zip(PARTS, v[1])))
        self.table(log, v[2])
        torch.cuda.synchronize()
        tick = checked = saved = time.time()
        sums, n, audio = torch.zeros((), device="cuda"), 0, 0.0
        while self.spent < budget:
            long = self.spent > budget * (1 - 1 / 6)
            batch, seconds = (max(1, a.batch // 4), 4 * a.seconds) if long else (a.batch, a.seconds)
            self.judge.through = max(1, batch // 2)
            self.scenes.refresh()
            loss, _ = self.judge(self.net, *self.scenes.make(batch, self.length(seconds), 2), self.rng)
            for p in weights:
                p.grad = None
            (loss * self.opt.scale).backward()
            self.opt.step(self.rate())
            self.step += 1
            with torch.no_grad():
                torch._foreach_lerp_(averages, weights, 1 - min(a.average, self.step / (self.step + 9)))
            sums += loss.detach()
            n, audio = n + 1, audio + batch * seconds
            if self.step % 25:
                continue
            torch.cuda.synchronize()
            now = time.time()
            self.spent += now - tick
            if a.share < 1:
                time.sleep((now - tick) * (1 / a.share - 1))
            tick = time.time()
            stop = (RUNS / "stop").exists()
            if tick - checked < 60 * a.every and self.spent < budget and not stop:
                continue
            v = self.check()
            star = v[0] < self.best
            if star:
                self.best = v[0]
                self.save("best.pt")
            self.report(log, f"{self.spent / 60:5.1f} min step {self.step} train {float(sums) / n:.4f} check {v[0]:.4f}{' *' if star else ''}  " + " ".join(f"{k} {p:.4f}" for k, p in zip(PARTS, v[1]))
                        + f"  ({audio / max(1e-9, now - checked):.0f} x real time, skipped {int(self.opt.skipped)}, {temperature()} C, {torch.cuda.max_memory_allocated() / 2 ** 30:.1f} GB)")
            self.table(log, v[2])
            if stop:
                self.report(log, "stopped by ML/runs/stop")
                break
            if self.spent > 0.2 * budget and v[0] > 0.97 * self.start and not a.stubborn:
                self.report(log, "it does not learn: stopped")
                break
            if time.time() - saved > 150:
                self.save("last.pt")
                saved = time.time()
            sums.zero_()
            n, audio = 0, 0.0
            torch.cuda.synchronize()
            tick = checked = time.time()
        self.save("last.pt")
        self.report(log, f"finished: {self.step} steps, {self.spent / 60:.1f} min, best {self.best:.4f} (before training {self.start:.4f})")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--minutes", type=float, required=True)
    p.add_argument("--name", default="gate")
    p.add_argument("--channels", type=int, default=64)
    p.add_argument("--blocks", type=int, default=3)
    p.add_argument("--batch", type=int, default=8)
    p.add_argument("--seconds", type=float, default=8.0)
    p.add_argument("--rate", type=float, default=2e-3, help="AdamW: everything but the matrices of the blocks")
    p.add_argument("--turn", type=float, default=2e-2, help="Muon: the matrices of the blocks")
    p.add_argument("--average", type=float, default=0.999)
    p.add_argument("--every", type=float, default=4.0, help="minutes between checks")
    p.add_argument("--share", type=float, default=1.0, help="part of the time the card may be busy")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--fresh", action="store_true")
    p.add_argument("--stubborn", action="store_true", help="go on even if it does not learn")
    p.add_argument("--wait", type=float, default=0.0, help="wait up to so many minutes until the card is free")
    a = p.parse_args()
    wait_for_card(a.wait)
    torch.cuda.set_per_process_memory_fraction(0.75)
    Trainer(a).run()


if __name__ == "__main__":
    main()
