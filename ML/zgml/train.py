"""Trains the network of ZYGOTE GATE within a fixed time, or for a fixed number of steps.      (run inside ML/)

    python -m zgml.train --minutes 60                 one network, all latencies; 60 minutes from the start of the program to the finished network:
                                                      loading, checks and the final choice are part of them
    python -m zgml.train --steps 1000 --name try-a ... a short comparison: the schedule follows the steps, so the result does not depend on
                                                      who else uses the card
    an empty file ML/runs/stop                        ends the run within seconds, everything saved; the same command goes on later

Warm-up, plateau and decay follow the share of the time (or steps) that is used up. The last sixth
uses scenes four times as long (32 s): a network that only knows short clips gets worse on long recordings.

The averages of the weights are chosen after the run (optim.Averages): two of them are kept with snapshots, and at the end the length that does
best on half of the check scenes is used. The checks are a mock exam (exam.rehearse): 76 scenes of 17 s of people, noises and rooms that
training never hears, reported by kind of voice.

Rules of the house: the card is shared with the desktop and with other projects. The run refuses to start while another program computes on
it (unless told to share), never takes more than four fifths of its memory (more would push the desktop into main memory), and stops by
itself when it does not learn or when a number breaks. Nothing here starts a training without being called; the owner is asked first."""
from __future__ import annotations

import argparse
import json
import math
import os
import subprocess
import threading
import time
from pathlib import Path

import numpy as np
import torch

from . import blocks
from .exam import MOCK
from .front import FS, LONG, STEP, Front
from .judge import MEASURES, TERMS, Judge, measures
from .model import LIVE, Gate, count
from .optim import Averages, Optimizer, gamma_of
from .scenes import Scenes
from .shape import Shape

RUNS = Path(__file__).resolve().parents[1] / "runs"
MEMORY = 0.8                                                                                    # part of the card's memory that any of our programs may take: 4.8 GB
SMALL = 1000                                                                                    # MB: a program of somebody else that takes less may stay while we train
GAVE_WAY = 75                                                                                   # exit code of a trial run that left the card to somebody else
PARTS = tuple(TERMS)
FAIR = {n: w for n, w in TERMS.items() if n != "early"}                                         # a check weighs the same parts in the same way for every network
LEARNT = 42                                                                                    # percent of the way that the gates must have gone after a quarter of the run;
                                                                                               # constant thresholds and slopes per band, without a network, reach 38
ROWS = [f"live {1000 * d * 128 / FS:.1f} ms" for d in LIVE] + ["studio"]


BORN = time.time() - 4.0                                                                        # when the program began, about: Python and PyTorch need four seconds to load
HIDDEN = getattr(subprocess, "CREATE_NO_WINDOW", 0)
_commands = {}


def command(pid):
    """The command line of a program, asked once."""
    if pid not in _commands:
        ask = f"(Get-CimInstance Win32_Process -Filter 'ProcessId={pid}').CommandLine"
        try:
            _commands[pid] = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", ask], capture_output=True, text=True, timeout=60, creationflags=HIDDEN).stdout.strip()
        except Exception:
            return ""
    return _commands[pid]


def others_on_card():
    """Other Python programs that compute on the card. Every Python on this computer that opens it is a training of ours or of another project; those
    that train on the processor open it too, without using it, and say so in their command line."""
    try:
        ids = subprocess.run(["nvidia-smi", "--query-compute-apps=pid,process_name", "--format=csv,noheader"], capture_output=True, text=True, timeout=20, creationflags=HIDDEN).stdout
    except Exception:
        return []
    pids = {int(line.split(",")[0]) for line in ids.splitlines() if "python" in line.lower()} - {os.getpid()}
    for p in set(_commands) - pids:                                                             # numbers are used again
        del _commands[p]
    return [f"{p} {command(p)[-150:]}" for p in sorted(pids) if command(p) and "--device cpu" not in command(p)]    # (no command line: it has just ended)


def card_memory():
    """(used, free) MB of the card, everybody together."""
    try:
        u, f = subprocess.run(["nvidia-smi", "--query-gpu=memory.used,memory.free", "--format=csv,noheader,nounits"], capture_output=True, text=True, timeout=20, creationflags=HIDDEN).stdout.split(",")
        return int(u), int(f)
    except Exception:
        return 0, 0


def wait_for_card(minutes, calm=40, need=0):
    """Returns when no other program has computed on the card for so many seconds; gives up after so many minutes, or when ML/runs/stop appears.
    need: with so many MB free a small program of somebody else does not matter: both go on, slower."""
    end, since, said = time.time() + 60 * minutes, None, ()
    while True:
        if (RUNS / "stop").exists():
            raise SystemExit("stopped by ML/runs/stop")
        busy, now = others_on_card(), time.time()
        if busy and need and card_memory()[1] >= need:
            busy = []
        if busy and now > end:
            raise SystemExit("another program computes on the card, nothing started:\n  " + "\n  ".join(busy))
        if busy and tuple(busy) != said:
            print(time.strftime("%H:%M"), "waiting for", "; ".join(busy), flush=True)
            said = tuple(busy)
        since = None if busy else since or now
        if since and now - since >= calm:
            return
        time.sleep(min(10.0, max(1.0, calm / 6)))


class Company:
    """Looks every few seconds whether another program has begun to compute on the card. grown: only programs count that have taken more than so many
    MB since we began: two trainings do not fit the memory, and then both would crawl; small ones may stay."""

    def __init__(self, seconds=4.0, grown=0):
        self.came, self.grown = [], grown
        self.theirs = card_memory()[0] - self.ours()
        threading.Thread(target=self.look, args=(seconds,), daemon=True).start()

    @staticmethod
    def ours():
        return torch.cuda.memory_reserved() / 2 ** 20

    def look(self, seconds):
        while not self.came:
            who = others_on_card()
            if who and self.grown:
                before = self.ours()
                used = card_memory()[0]
                if used - max(before, self.ours()) < self.theirs + self.grown:
                    who = []
            self.came = who
            time.sleep(seconds)


def temperature():
    try:
        return int(float(subprocess.run(["nvidia-smi", "--query-gpu=temperature.gpu", "--format=csv,noheader"], capture_output=True, text=True, timeout=20, creationflags=HIDDEN).stdout.split()[0]))                      # (some drivers say 57, some 57.00)
    except Exception:
        return 0


class Trainer:
    def __init__(self, a):
        self.a = a
        torch.backends.cudnn.benchmark = False
        torch.set_num_threads(2)
        torch.manual_seed(a.seed)
        blocks.LEAN = a.lean
        self.dir = RUNS / a.name
        self.dir.mkdir(parents=True, exist_ok=True)
        config = dict(channels=a.channels, blocks=a.blocks, studio=a.studio, volume=not a.no_volume, near=not a.no_near, late=a.late, early=not a.no_early)
        self.net, self.shown = Gate(**config).cuda(), Gate(**config).cuda()
        self.weights = list(self.net.parameters())
        self.opt = Optimizer(self.net, a.rate, a.turn, matrices=not a.no_muon)
        self.mean = Averages(self.weights)
        self.judge = Judge(Front("cuda"), Shape("cuda"), max(1, a.batch // 2))
        for t in a.term:                                                                        # --term gates=0.5
            k, v = t.split("=")
            assert k in TERMS, f"{k}: not one of {PARTS}"
            self.judge.terms[k] = float(v)
        self.step, self.spent, self.best, self.start, self.breaks = 0, 0.0, 1e9, None, 0
        self.takes, self.before, self.crowded = 0.0, 0.0, 0                                       # seconds of a check; seconds before the first step; steps lost to a full card
        last = self.dir / "last.pt"
        if a.fresh:                                                                             # nothing of an earlier run in this folder may be taken for this one
            for n in ("last.pt", "best.pt", "result.json"):
                (self.dir / n).unlink(missing_ok=True)
        if last.exists() and not a.fresh:
            s = torch.load(last, map_location="cpu", weights_only=True)                           # (a hundred snapshots of the averages belong into main memory)
            self.net.load_state_dict(s["net"]), self.mean.load_state_dict(s["mean"]), self.opt.load_state_dict(s["opt"])
            self.step, self.spent, self.best, self.start, self.breaks = s["step"], s["spent"], s["best"], s["start"], s.get("breaks", 0) + 1
            print(f"going on at step {self.step}, {self.spent / 60:.1f} min used", flush=True)
        self.rng = np.random.default_rng(a.seed + self.step)
        self.mock = [np.load(MOCK / f"{k}.npy", mmap_mode="r") for k in ("mix", "voice")]
        self.kinds = [r["voice"] for r in json.loads((MOCK / "scenes.json").read_text(encoding="utf-8"))]
        torch.cuda.empty_cache()
        self.scenes = Scenes("train", "cuda", a.seed + self.step, small=a.small)
        (self.dir / "config.json").write_text(json.dumps({"net": self.net.config, "weights": count(self.net), "terms": self.judge.terms, "arguments": vars(a), "data": self.scenes.info(), "torch": torch.__version__}, indent=1))

    @staticmethod
    def length(seconds):
        return LONG + int(seconds * FS / STEP) * STEP

    def portion(self, long):
        """Scenes per step and their length; the long ones hold as much sound as the short ones, so that the memory is known from the first step."""
        a, few = self.a, max(2, self.a.batch // 4)
        return (few, a.batch * a.seconds / few) if long else (a.batch, a.seconds)

    def progress(self):
        if self.a.steps:
            return self.step / self.a.steps
        # finish() makes seven comparisons of a whole check, one more for the figures, and puts six averages together
        return self.spent / max(1.0, 60 * self.a.minutes - self.before - 8.5 * self.takes - 4 - 1.5e-6 * count(self.net))

    def rate(self):
        x = self.progress()
        up, down = 0.06, 0.35
        return x / up * 0.95 + 0.05 if x < up else 1.0 if x < down else 0.03 + 0.97 * 0.5 * (1 + math.cos(math.pi * min(1.0, (x - down) / (1 - down))))

    def show(self, weights):
        """Puts these averages into the network that is checked and saved."""
        with torch.no_grad():
            for p, w in zip(self.shown.parameters(), weights):
                p.copy_(w)
        return self.shown

    @torch.no_grad()
    def check(self, net, rows=None, wide=4):
        """(loss, parts, smallest possible parts, outputs x scenes x MEASURES) on the scenes of the mock exam. The loss of a check is the sum of the
        parts in FAIR with their standard weights: comparable between networks, whatever they were trained with."""
        begun = first = time.time()
        rng, self.judge.through = np.random.default_rng(5), 2                              # always the same choices
        rows = range(len(self.kinds)) if rows is None else rows
        out, m = [], []
        for i in range(0, len(rows) - wide + 1, wide):
            x, s = (torch.from_numpy(np.stack([a[j] for j in rows[i: i + wide]])).cuda() for a in self.mock)
            n = self.length(x.shape[1] / FS - 0.05)
            x, s = x[:, :n], s[:, :n]
            _, p, least, _ = self.judge(net, x, s, torch.zeros_like(s), rng, True)
            out.append((sum(FAIR[n] * v for n, v in zip(PARTS, p) if n in FAIR), p, least))
            m.append(measures(self.judge.front, net, x, s))
            if i == 0:
                torch.cuda.synchronize()
                first = time.time()
        self.judge.through = max(1, self.a.batch // 2)
        t, p, least = (torch.stack(v).mean(0) for v in zip(*out))
        r = float(t), p.tolist(), least.tolist(), torch.cat(m, 1).cpu()
        end, n = time.time(), len(out)                                                            # the first batch does not count: it compiles kernels and finds its memory
        self.takes = ((end - first) / (n - 1) if n > 1 else end - begun) * len(self.kinds) / wide
        return r

    def save(self, name, net=None):
        t = self.dir / (name + ".tmp")
        shown = (net or self.show(self.mean.sums[0])).state_dict()
        torch.save({"net": self.net.state_dict(), "shown": shown, "mean": self.mean.state_dict(), "opt": self.opt.state_dict(), "config": self.net.config, "step": self.step, "spent": self.spent, "best": self.best, "start": self.start, "breaks": self.breaks}, t)
        t.replace(self.dir / name)

    def report(self, log, text):
        print(text, flush=True)
        log.write(text + "\n")
        log.flush()

    def table(self, log, m, full=False):
        """m: outputs x scenes x MEASURES."""
        self.report(log, f"      {'':14s}" + "".join(f"{k:>9s}" for k in MEASURES))
        groups = [("all", range(len(self.kinds)))] + ([(k, [i for i, v in enumerate(self.kinds) if v == k]) for k in dict.fromkeys(self.kinds)] if full else [])
        for label, i in groups:
            i = [j for j in i if j < m.shape[1]]
            for n, r in enumerate(ROWS):
                if label != "all" and n not in (1, len(ROWS) - 1):
                    continue
                v = m[n, i]
                ok = v.isfinite()
                mean = torch.where(ok, v, 0.0).sum(0) / ok.sum(0)
                self.report(log, f"      {r + ('' if label == 'all' else ', ' + label):28s}"[:34].ljust(34) + "".join(f"{float(x):9.2f}" for x in mean))

    def way(self, parts, least):
        """How far from the plain gate of the start to the best possible odds, for the parts that judge odds, in percent."""
        s = self.start
        return {n: 100 * (s["parts"][i] - parts[i]) / max(1e-9, s["parts"][i] - least[i]) for i, n in enumerate(PARTS) if least[i] > 0}

    def run(self):
        a, log = self.a, open(self.dir / "log.txt", "a", encoding="utf-8")
        if self.start is None:
            t, p, least, m = self.check(self.show(self.weights))
            self.start = {"loss": t, "parts": p, "least": least}
            self.report(log, f"{count(self.net)} weights; before training (a plain spectral gate): {t:.4f}  " + " ".join(f"{n} {v:.4f}" for n, v in zip(PARTS, p)))
            self.report(log, "      the best odds would give " + " ".join(f"{n} {v:.4f}" for n, v in zip(PARTS, least) if v > 0))
            self.table(log, m)
        torch.cuda.synchronize()
        tick = checked = saved = time.time()
        self.before = tick - BORN
        sums, n, audio, shot, broken = torch.zeros((), device="cuda"), 0, 0.0, self.progress(), False
        company, long = Company(grown=SMALL) if getattr(a, "polite", False) else None, False
        while self.progress() < 1:
            if company and company.came:                                                        # goes on from here when the card is free again
                torch.cuda.synchronize()
                self.spent += time.time() - tick
                self.save("last.pt")
                self.report(log, f"step {self.step}: gave way to " + "; ".join(company.came))
                raise SystemExit(GAVE_WAY)
            if not long and self.progress() > 1 - 1 / 6:                                        # other shapes from here on: the old pieces of memory do not fit them
                long = True
                torch.cuda.empty_cache()
            batch, seconds = self.portion(long)
            self.judge.through = max(1, batch // 2)
            self.scenes.refresh()
            loss, full = None, False
            try:
                loss, _ = self.judge(self.net, *self.scenes.make(batch, self.length(seconds), 1), self.rng)
                for p in self.weights:
                    p.grad = None
                (loss * self.opt.scale).backward()
            except torch.cuda.OutOfMemoryError:                                                  # somebody else has taken the rest of the card: one step less, not the end of the run
                full = True
            if full:                                                                             # (only here has the error let go of its numbers)
                loss, self.crowded = None, self.crowded + 1
                if self.crowded > 30:
                    raise SystemExit("the memory of the card does not suffice: go on later with the same command, or with --lean 2")
                for p in self.weights:
                    p.grad = None
                torch.cuda.empty_cache()
                continue
            self.opt.step(self.rate())
            self.step += 1
            self.mean.step()
            if self.progress() - shot > 0.01:
                self.mean.shoot()
                shot = self.progress()
            sums += torch.nan_to_num(loss.detach(), nan=1e3, posinf=1e3)
            n, audio = n + 1, audio + batch * seconds
            if self.step % 10 and self.progress() < 1:                                          # (with --minutes the progress moves only here)
                continue
            torch.cuda.synchronize()
            now = time.time()
            self.spent += now - tick
            if a.share < 1:
                time.sleep((now - tick) * (1 / a.share - 1))
            tick = time.time()
            stop = (RUNS / "stop").exists()
            broken = float(sums) / n > 100 or int(self.opt.skipped) > 20 + 0.02 * self.step or int(self.opt.crooked) > 20 + 0.02 * self.step
            if (tick - checked < 60 * a.every or self.progress() >= 1) and not stop and not broken:          # (at the end finish() makes the checks)
                continue
            t, p, least, m = self.check(self.show(self.mean.sums[0]))
            star = t < self.best
            if star:
                self.best = t
                self.save("best.pt", self.shown)
            self.report(log, f"{self.spent / 60:5.1f} min step {self.step} ({100 * self.progress():.0f} %) train {float(sums) / n:.4f} check {t:.4f}{' *' if star else ''}  " + " ".join(f"{k} {v:.4f}" for k, v in zip(PARTS, p))
                        + f"  ({audio / max(1e-9, now - checked):.0f} x real time, skipped {int(self.opt.skipped)}+{int(self.opt.crooked)}, {temperature()} C, {torch.cuda.max_memory_reserved() / 2 ** 30:.1f} GB)")
            self.report(log, "      way to the best odds: " + ", ".join(f"{k} {v:.0f} %" for k, v in self.way(p, least).items()))
            self.table(log, m)
            if stop:
                self.report(log, "stopped by ML/runs/stop")
                break
            if broken or not math.isfinite(t):
                self.report(log, "numbers break: stopped")
                break
            if self.progress() > 0.25 and self.way(p, least)["gates"] < LEARNT and not a.stubborn:
                self.report(log, "it does not learn: stopped")
                break
            if time.time() - saved > 150:
                self.save("last.pt")
                saved = time.time()
            sums.zero_()
            n, audio = 0, 0.0
            torch.cuda.synchronize()
            checked = time.time()
            if a.steps:                                                                          # (with --minutes the checks are part of the time)
                tick = checked
        self.mean.shoot()
        self.save("last.pt")
        if self.progress() >= 1:
            self.finish(log)

    @torch.no_grad()
    def finish(self, log):
        """The length of the average is chosen on every other scene of the mock exam and judged on the rest."""
        times, flats = [t for t, _ in self.mean.shots], [v for _, v in self.mean.shots]
        half = [list(range(k, len(self.kinds), 2)) for k in (0, 1)]
        best = None
        for reach in ((0.05, 0.10) if getattr(self.a, "quick", False) else (0.0, 0.02, 0.035, 0.05, 0.075, 0.10, 0.14)):
            if reach == 0.0:
                w = [p.detach() for p in self.weights]
            else:
                c = Averages.blend(times, gamma_of(reach))
                flat = sum(float(c[i, j]) * flats[i][j].cpu().double() for i in range(len(times)) for j in range(2) if abs(float(c[i, j])) > 1e-6).float().cuda()
                w, at = [], 0
                for p in self.weights:
                    w.append(flat[at: at + p.numel()].view_as(p))
                    at += p.numel()
            a = self.check(self.show(w), half[0])[0]
            b = self.check(self.shown, half[1])[0]
            self.report(log, f"      average over the last {100 * reach:4.1f} % of the run: {a:.4f} (other scenes {b:.4f})")
            if best is None or not a >= best[0]:                                                # (also when the first one is not a number)
                best = (a, reach, [x.clone() for x in w])
        t, p, least, m = self.check(self.show(best[2]))
        if t < self.best or not (self.dir / "best.pt").exists():
            self.best = t
            self.save("best.pt", self.shown)
        else:                                                                                    # an earlier check was better than anything at the end: that network stays
            self.report(log, f"      {t:.4f} is worse than the best check of the run ({self.best:.4f}): best.pt stays what it was")
            self.shown.load_state_dict(torch.load(self.dir / "best.pt", map_location="cpu", weights_only=True)["shown"])
            t, p, least, m = self.check(self.shown)
        self.report(log, f"{(time.time() - BORN) / 60:.1f} minutes since the program began; a check takes {self.takes:.1f} s")
        self.report(log, f"finished: {self.step} steps, {self.spent / 60:.1f} min, check {t:.4f} (before training {self.start['loss']:.4f}), average over {100 * best[1]:.1f} %")
        self.report(log, "      " + " ".join(f"{k} {v:.4f}" for k, v in zip(PARTS, p)) + "; way to the best odds: " + ", ".join(f"{k} {v:.0f} %" for k, v in self.way(p, least).items()))
        self.table(log, m, True)
        (self.dir / "result.json").write_text(json.dumps({"check": t, "parts": dict(zip(PARTS, p)), "way": self.way(p, least), "steps": self.step, "minutes": self.spent / 60, "breaks": self.breaks, "crowded": self.crowded, "reach": best[1], "weights": count(self.net), "measures": {r: dict(zip(MEASURES, m[n].nanmean(0).tolist())) for n, r in enumerate(ROWS)}}, indent=1))


def main():
    global BORN
    p = argparse.ArgumentParser()
    p.add_argument("--minutes", type=float, default=0.0)
    p.add_argument("--steps", type=int, default=0, help="a fixed number of steps instead of minutes")
    p.add_argument("--name", default="gate")
    p.add_argument("--channels", type=int, default=64)
    p.add_argument("--blocks", type=int, default=3)
    p.add_argument("--batch", type=int, default=8)
    p.add_argument("--seconds", type=float, default=8.0)
    p.add_argument("--rate", type=float, default=5.3e-4, help="AdamW: everything but the matrices of the blocks (these defaults are for an hour; pilot --long knows those of other lengths)")
    p.add_argument("--turn", type=float, default=5.3e-3, help="Muon: the matrices of the blocks")
    p.add_argument("--lean", type=int, default=blocks.LEAN, help="0, 1, 2: how much is computed twice instead of kept in memory (blocks.py)")
    p.add_argument("--studio", type=int, default=2, help="blocks for STUDIO alone")
    p.add_argument("--late", type=int, default=0, help="steps between the last sound the thresholds of LIVE know and their use")
    for n in ("volume", "near", "early", "muon"):
        p.add_argument(f"--no-{n}", action="store_true")
    p.add_argument("--term", action="append", default=[], help="weight of a part of the loss, e.g. gates=0.5")
    p.add_argument("--small", action="store_true", help="little memory for recordings on the card (tests)")
    p.add_argument("--every", type=float, default=4.0, help="minutes between checks")
    p.add_argument("--share", type=float, default=1.0, help="part of the time the card may be busy")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--fresh", action="store_true")
    p.add_argument("--stubborn", action="store_true", help="go on even if it does not learn")
    p.add_argument("--wait", type=float, default=0.0, help="wait up to so many minutes until the card is free")
    p.add_argument("--memory", type=float, default=MEMORY, help="part of the card's memory the run may take")
    p.add_argument("--beside", action="store_true", help="run although another program computes on the card")
    a = p.parse_args()
    assert (a.minutes > 0) != (a.steps > 0), "either --minutes or --steps"
    if not a.beside:
        since = time.time()
        wait_for_card(a.wait)
        BORN += time.time() - since                                                              # waiting for the card is no part of the time that was asked for
    torch.cuda.set_per_process_memory_fraction(a.memory)
    Trainer(a).run()


if __name__ == "__main__":
    main()
