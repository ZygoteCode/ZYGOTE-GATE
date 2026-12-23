"""The optimizer and the averages of the weights on made-up problems, on the processor.        python ML/tests/test_optim.py"""
from __future__ import annotations

import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml.optim import Averages, Optimizer, gamma_of, orthogonal  # noqa: E402

torch.set_num_threads(1)
torch.manual_seed(1)
good = True


def check(name, value):
    global good
    good &= bool(value)
    print(f"{'ok  ' if value else 'FAIL'} {name}")


class Net(torch.nn.Module):
    def __init__(self):
        super().__init__()
        self.blocks = torch.nn.ModuleList([torch.nn.Linear(16, 32), torch.nn.Linear(32, 16)])
        self.out = torch.nn.Linear(16, 4)

    def forward(self, x):
        return self.out(torch.relu(self.blocks[1](torch.relu(self.blocks[0](x)))))


s = torch.linalg.svdvals(orthogonal(torch.randn(5, 12, 40)))
check(f"orthogonal: singular values {float(s.min()):.2f} to {float(s.max()):.2f}", s.min() > 0.6 and s.max() < 1.3)
x, truth = torch.randn(512, 16), Net()
for matrices in (True, False):
    torch.manual_seed(2)
    net = Net()
    o = Optimizer(net, 3e-3, 2e-2, matrices=matrices)
    loss = lambda: (net(x) - truth(x).detach()).pow(2).mean()
    first = float(loss().detach())
    for i in range(300):
        net.zero_grad()
        (loss() * o.scale).backward()
        o.step(1 - i / 300)
    check(f"{'Muon and AdamW' if matrices else 'AdamW alone'}: loss {first:.3f} -> {float(loss().detach()):.4f}, nothing skipped", float(loss().detach()) < 0.05 * first and int(o.skipped) == 0 and int(o.crooked) == 0)
before = [p.clone() for p in net.parameters()]
scale = float(o.scale)
net.zero_grad()
(loss() * float("nan")).backward()
o.step(1.0)
check("a gradient that is no number: weights keep to within the decay, the scale halves, one step skipped", all(torch.allclose(a, b, rtol=1e-3) for a, b in zip(before, net.parameters())) and float(o.scale) == scale / 2 and int(o.skipped) == 1)
o = Optimizer(net, 0.0, 1e-2, decay=0.0)
before = [p.clone() for p in net.parameters()]
o.momenta[0][0, 0, 0] = float("inf")
net.zero_grad()
(loss() * o.scale).backward()
o.step(1.0)
n = int(o.crooked)
o.step(1.0)
check(f"a broken matrix waits for one step ({n} counted), the weights stay finite", n >= 1 and int(o.crooked) == n and all(p.isfinite().all() for p in net.parameters()))

# averages: the profile that was asked for comes out of the snapshots
n, w = 3000, [torch.zeros(1)]
path = torch.cumsum(torch.randn(n), 0) / 30
a = Averages(w)
for i in range(n):
    w[0].fill_(float(path[i]))
    a.step()
    if (i + 1) % 50 == 0:
        a.shoot()
t = torch.arange(1, n + 1, dtype=torch.float64)
for reach in (0.03, 0.06, 0.15):
    g = gamma_of(reach)
    p = t ** g
    want = float((p * path).sum() / p.sum())
    c = Averages.blend([s[0] for s in a.shots], g)
    got = float(sum(c[i, j] * v[j].double()[0] for i, (_, v) in enumerate(a.shots) for j in range(2)))
    check(f"average that reaches back {100 * reach:.0f} %: {got:.4f}, directly {want:.4f}", abs(got - want) < 0.02 * float(path.std()) + 2e-3)
few = [float((Averages.blend(times, gamma_of(r)).sum() - 1).abs()) for times in ([25, 25], [10, 20], [600]) for r in (0.02, 0.05, 0.14)]
check(f"weights that never moved stay what they are, however few the snapshots (largest error {max(few):.0e})", max(few) < 1e-9)
print("the optimizer is sound" if good else "THE OPTIMIZER IS WRONG")
sys.exit(0 if good else 1)
