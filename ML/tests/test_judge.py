"""The judge on made-up scenes, on the processor: is the right moment of the voice compared with every answer, and is the best possible answer
the one that costs least? The network is replaced by one that knows the truth.

    python ML/tests/test_judge.py          about half a minute"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import front as F, judge as J, model as M, shape as S  # noqa: E402

torch.set_num_threads(2)
torch.manual_seed(1)
good = True


def check(name, value):
    global good
    good &= bool(value)
    print(f"{'ok  ' if value else 'FAIL'} {name}")


n = F.LONG + 170 * F.STEP
t = torch.arange(n) / F.FS
voice = sum(torch.sin(2 * torch.pi * 170 * h * (t + 0.002 * torch.sin(2 * torch.pi * 5 * t))) / h for h in range(1, 40)) * 0.05
on = (((t > 0.15) & (t < 0.4)) | ((t > 0.55) & (t < 0.75)) | (t > 0.83)).float()
on = torch.nn.functional.avg_pool1d(on[None, None], 241, 1, 120)[0, 0]
s = torch.stack([voice * on, voice * on.roll(9000)])
v = 0.01 * torch.randn(2, n)
x, none = s + v, torch.zeros_like(s)
front, shape = F.Front("cpu"), S.Shape("cpu")


class Knows(M.Gate):
    """Answers with the true odds, shifted by so many hops (or frames)."""

    def __init__(self, hops=0, frames=0, power=1.0):
        super().__init__(channels=32, blocks=1, across=48, early=False)
        self.hops, self.frames, self.p = hops, frames, power

    def exponents(self):
        return torch.full((F.BANDS, len(M.LIVE) + 1), self.p)

    def live_odds(self, y, refs, fast):
        E = [front.fast(front.spectra(a)).transpose(0, 1) for a in (s, v)]
        m = fast.shape[0] - 1
        c = torch.tensor(F.centre())
        at = (torch.arange(m)[:, None, None] + 2 - torch.tensor(M.LIVE)[None, None] + c[None, :, None] + self.hops).clamp(0, m)
        b = torch.arange(F.BANDS)[None, :, None].expand_as(at)
        es, ev = (e.permute(0, 2, 1)[at, b].permute(0, 3, 1, 2) for e in E)
        return torch.log(es + 1e-12) - torch.log(ev + 1e-12)

    def studio_odds(self, y, refs, X, option):
        self.option = option
        P = [self.fine.transform(a[self.rows, 128:]) for a in (s, v)]
        k = (torch.arange(1, X.shape[1] + 1) + self.frames).clamp(0, P[0].shape[1] - 1)
        es, ev = (((p.real ** 2 + p.imag ** 2) @ self.fine.gather)[:, k].transpose(0, 1) for p in P)
        return torch.log(es + 1e-12) - torch.log(ev + 1e-12)


def run(net, seed=3):
    net.rows = slice(1, 2)
    judge = J.Judge(front, shape, 1)
    with torch.no_grad():
        return [judge(net, x, s, none, np.random.default_rng(seed + i), True) for i in range(2)]


mean = lambda r, k: float(torch.stack([a[1][k] for a in r]).mean())
right = run(Knows())
least = float(torch.stack([a[2][0] for a in right]).mean())
check(f"true odds cost the least possible: {mean(right, 0):.4f} against {least:.4f}", mean(right, 0) < 1.03 * least + 1e-3)
for h in (-3, -1, 1, 3):
    r = run(Knows(h))
    check(f"odds {h:+d} hops off cost more: gates {mean(r, 0):.4f}, sound of LIVE {mean(r, 1):.5f} (right: {mean(right, 1):.5f})", mean(r, 0) > 1.005 * mean(right, 0) and (abs(h) < 3 or mean(r, 1) > mean(right, 1)))
for f in (-1, 1):
    r = run(Knows(0, f))
    check(f"STUDIO bands {f:+d} frame off cost more: {mean(r, 2):.4f} against {mean(right, 2):.4f}", mean(r, 2) > 1.02 * mean(right, 2))
half = run(Knows(power=0.5))
check(f"the sound of LIVE prefers the square root of the share: {mean(half, 1):.5f} against {mean(right, 1):.5f}", mean(half, 1) < mean(right, 1))
quiet = torch.zeros_like(x)
judge = J.Judge(front, shape, 1)
net = M.Gate(channels=32, blocks=2, across=48, studio=1)
for name, a, b in (("silence", quiet, quiet), ("a voice without noise", s, s), ("noise without a voice", v, quiet)):
    for p in net.parameters():
        p.grad = None
    loss, _ = judge(net, a, b, quiet, np.random.default_rng(1))
    loss.backward()
    check(f"{name}: loss {float(loss.detach()):.3f} and all gradients are numbers", torch.isfinite(loss) and all(p.grad is None or p.grad.isfinite().all() for p in net.parameters()))
missing = [n for n, p in net.named_parameters() if p.grad is None]
check(f"every weight takes part (without a gradient: {missing})", not missing)
print("the judge is just" if good else "THE JUDGE IS WRONG")
sys.exit(0 if good else 1)
