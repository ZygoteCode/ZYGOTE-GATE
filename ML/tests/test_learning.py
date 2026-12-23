"""Does the whole machinery learn? Loss, gradient and optimizer on one tiny made-up scene, on the processor, for a few steps; the weights are
thrown away. The start (a plain spectral gate) must get clearly better, and every step must be finite.

    python ML/tests/test_learning.py          under a minute"""
from __future__ import annotations

import sys
import time
from pathlib import Path

import numpy as np
import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import front as F, judge as J, model as M, optim as O, shape as S  # noqa: E402

torch.set_num_threads(4)
torch.manual_seed(1)
n = F.LONG + 100 * F.STEP                                                      # 0.55 s
t = torch.arange(n) / F.FS
voice = sum(torch.sin(2 * torch.pi * 160 * h * (t + 0.003 * torch.sin(2 * torch.pi * 4 * t))) / h for h in range(1, 20)) * 0.06
on = ((t > 0.12) & (t < 0.30)) | (t > 0.44)
s = torch.stack([voice * on, 0.5 * voice * ~on])
v = 0.004 * torch.randn(2, n)
for k in (0.06, 0.34, 0.39):                                                        # clicks in the pauses
    i = int(k * F.FS)
    v[:, i: i + 300] += 0.15 * torch.randn(2, 300) * torch.exp(-torch.arange(300) / 60.0)
net = M.Gate(channels=32, blocks=2, across=48, inner=64, studio=1)
judge, opt = J.Judge(F.Front("cpu"), S.Shape("cpu"), 1), O.Optimizer(net, rate=4e-3, turn=4e-2, scale=1.0)
first, losses, start = None, [], time.time()
for step in range(15):
    loss, parts = judge(net, s + v, s, torch.zeros_like(s), np.random.default_rng(step % 2))
    for p in net.parameters():
        p.grad = None
    (loss * opt.scale).backward()
    size = opt.step(min(1.0, (step + 1) / 5))
    losses.append(float(loss))
    first = parts if first is None else first
    if step % 7 == 0:
        print(f"step {step:2d} loss {float(loss):.4f}  gates {float(parts[0]):.4f} live {float(parts[1]):.4f} studio {float(parts[2]):.4f} lines {float(parts[3]):.4f} sound {float(parts[4]):.4f} "
              f"presence {float(parts[5]):.3f}  gradient {float(size):.2f}  {time.time() - start:.0f} s", flush=True)
begin, end = np.mean(losses[:2]), np.mean(losses[-2:])
good = np.isfinite(losses).all() and end < 0.75 * begin and int(opt.skipped) == 0
print(f"{'ok' if good else 'FAIL'}: loss {begin:.4f} -> {end:.4f} ({100 * (end / begin - 1):.0f} %), skipped steps {int(opt.skipped)}")
sys.exit(0 if good else 1)
