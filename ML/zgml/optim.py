"""Muon for the matrices inside the blocks, AdamW for everything else, in one step without a single question to the card; and averages of the
weights whose length is chosen after the run.

Muon (Keller Jordan 2024) turns the averaged gradient of a matrix into the nearest orthogonal one: all directions learn equally fast. The
version in PyTorch computes in bf16, which this generation of cards only emulates, and one matrix after the other; here equal shapes go
through the iteration together, in 32 bit. A step of a matrix that leads from a to b values is scaled by sqrt(b / a).

What could ruin an hour is caught on the card, step by step: gradients that are not finite (the step is skipped, the scale of the loss
halved), an orthogonalised matrix that is not finite or not orthogonal (that matrix waits for the next step), and gradients larger than most
of the recent ones (scaled down to their tenth percentile: Seetharaman et al. 2020, speech separation, 8.3 to 10.4 dB)."""
from __future__ import annotations

import math

import torch


def orthogonal(G, steps=5):
    """Newton-Schulz iteration towards the orthogonal factor; G: matrices x rows x columns, rows <= columns."""
    X = G / G.flatten(1).norm(dim=1)[:, None, None].clamp(min=1e-20)
    for _ in range(steps):
        A = torch.bmm(X, X.transpose(1, 2))
        B = torch.baddbmm(A, A, A, beta=-4.7750, alpha=2.0315)
        X = torch.baddbmm(X, B, X, beta=3.4445)
    return X


class Optimizer:
    MEMORY = 500                                                    # so many past sizes of the gradient decide what is large

    def __init__(self, net, rate=2e-3, turn=2e-2, decay=0.01, betas=(0.9, 0.99), momentum=0.95, scale=2.0 ** 12, clip=0.1, matrices=True):
        """clip: the percentile (0.1: the tenth) of the recent sizes that a gradient may reach; 0: no limit. matrices=False: AdamW for all."""
        named = list(net.named_parameters())
        inner = [(n, p) for n, p in named if n.startswith("blocks.") and p.dim() == 2] if matrices else []
        shapes: dict = {}
        for n, p in inner:
            shapes.setdefault((min(p.shape), max(p.shape)), []).append(p)
        self.groups = list(shapes.values())
        self.momenta = [torch.zeros(len(g), *k, device=g[0].device) for k, g in shapes.items()]
        chosen = {id(p) for _, p in inner}
        self.rest = [p for _, p in named if id(p) not in chosen]
        slow = lambda n, p: p.dim() < 2 or n.split(".")[-1] in ("g", "kappa", "fall", "place", "live0", "studio0", "power") or n.startswith(("sg.", "sk.", "scale."))
        self.decays = [0.0 if slow(n, p) else decay for n, p in named if id(p) not in chosen]
        self.m, self.v = [torch.zeros_like(p) for p in self.rest], [torch.zeros_like(p) for p in self.rest]
        d = named[0][1].device
        self.scale, self.count, self.calm = torch.tensor(scale, device=d), torch.zeros((), device=d), torch.zeros((), device=d)
        self.skipped, self.crooked = torch.zeros((), device=d), torch.zeros((), device=d)                                # steps; matrices
        self.sizes, self.steps = torch.full((self.MEMORY,), float("nan"), device=d), 0
        self.rate, self.turn, self.decay, self.betas, self.momentum, self.clip = rate, turn, decay, betas, momentum, clip
        self.all = [p for _, p in named]

    @torch.no_grad()
    def step(self, share):
        """share: the present part of the full learning rates. The gradients are those of the loss times self.scale."""
        grads = [p.grad if p.grad is not None else torch.zeros_like(p) for p in self.all]
        torch._foreach_div_(grads, self.scale)
        size = torch.stack(torch._foreach_norm(grads)).norm()
        good = torch.isfinite(size)
        ok = good.float()
        self.sizes[self.steps % self.MEMORY] = torch.where(good, size, torch.full_like(size, float("nan")))
        self.steps += 1
        limit = torch.nanquantile(self.sizes, self.clip) if self.clip else size
        factor = torch.where(good, torch.clamp(limit / (size + 1e-12), max=1.0), torch.zeros_like(size))
        flat = torch.nan_to_num_(torch.cat([g.reshape(-1) for g in grads]) * factor, nan=0.0, posinf=0.0, neginf=0.0)      # (infinite times zero is not a number)
        g = {id(p): q.view_as(p) for p, q in zip(self.all, flat.split([p.numel() for p in self.all]))}
        # matrices
        for group, buffer in zip(self.groups, self.momenta):
            G = torch.stack([g[id(p)] if p.shape[0] <= p.shape[1] else g[id(p)].T for p in group])
            buffer.lerp_(G, (1 - self.momentum) * ok)
            U = orthogonal(torch.lerp(G, buffer, self.momentum))
            straight = (U.abs().amax((1, 2)) < 1.5).float()          # (false for anything that is not a number)
            self.crooked += (1 - straight).sum()
            buffer.copy_(torch.nan_to_num(buffer, nan=0.0, posinf=0.0, neginf=0.0))      # so that it learns on from the next step
            U = torch.nan_to_num(U, nan=0.0, posinf=0.0, neginf=0.0) * (straight * ok * self.turn * share)[:, None, None]
            for p, u in zip(group, U.unbind()):
                p.mul_(1 - self.turn * share * self.decay).sub_(u if p.shape[0] <= p.shape[1] else u.T, alpha=math.sqrt(p.shape[1] / p.shape[0]))
        # the rest
        self.count += ok
        b1, b2 = self.betas
        r = [g[id(p)] for p in self.rest]
        w1, w2 = (1 - b1) * ok, (1 - b2) * ok
        torch._foreach_add_(self.m, torch._foreach_mul(torch._foreach_sub(r, self.m), w1))
        torch._foreach_add_(self.v, torch._foreach_mul(torch._foreach_sub(torch._foreach_mul(r, r), self.v), w2))
        c = self.count.clamp(min=1)
        root = torch._foreach_sqrt(torch._foreach_div(self.v, 1 - b2 ** c))
        torch._foreach_add_(root, 1e-8)
        up = torch._foreach_div(torch._foreach_div(self.m, 1 - b1 ** c), root)
        torch._foreach_mul_(up, ok * self.rate * share)
        torch._foreach_mul_(self.rest, [1 - self.rate * share * d for d in self.decays])
        torch._foreach_sub_(self.rest, up)
        # scale of the loss
        self.calm = torch.where(good, self.calm + 1, torch.zeros_like(self.calm))
        more = self.calm >= 1000
        self.scale = torch.where(good, torch.where(more, self.scale * 2, self.scale), self.scale * 0.5).clamp(1.0, 2.0 ** 20)
        self.calm = torch.where(more, torch.zeros_like(self.calm), self.calm)
        self.skipped += 1 - ok
        return size

    KEEP = ("scale", "count", "calm", "skipped", "crooked", "sizes")

    def state_dict(self):
        return {"momenta": self.momenta, "m": self.m, "v": self.v, "steps": self.steps, **{k: getattr(self, k) for k in self.KEEP}}

    def load_state_dict(self, s):
        for a, b in ((self.momenta, s["momenta"]), (self.m, s["m"]), (self.v, s["v"])):
            for p, q in zip(a, b):
                p.copy_(q)
        self.steps = s["steps"]
        for k in self.KEEP:
            setattr(self, k, s[k].to(getattr(self, k).device))


class Averages:
    """Two averages of the weights whose memory grows with the run (Karras et al. 2024, power functions): the weight of step t in the average
    at step T goes with (t / T)^gamma. From snapshots of both, any other length can be put together after the run, without training again."""
    GAMMAS = (16.97, 6.94)                                            # the averages reach back 5 % and 10 % of the run

    def __init__(self, weights):
        self.weights = weights
        self.sums = [[w.detach().clone() for w in weights] for _ in self.GAMMAS]
        self.at, self.shots = 0, []

    @torch.no_grad()
    def step(self):
        self.at += 1
        for g, s in zip(self.GAMMAS, self.sums):
            torch._foreach_lerp_(s, self.weights, 1 - (1 - 1 / self.at) ** (g + 1))

    def shoot(self):
        """Keeps the present averages in main memory."""
        flat = lambda s: torch.cat([w.reshape(-1) for w in s]).half().cpu()
        self.shots.append((self.at, [flat(s) for s in self.sums]))

    @staticmethod
    def _dot(ta, ga, tb, gb):
        """Inner product of two power-function profiles (their appendix C), numerically safe for large times."""
        r = ta / tb
        t = torch.where(ta < tb, r ** gb, r ** -ga)
        return (ga + 1) * (gb + 1) * t / ((ga + gb + 1) * torch.maximum(ta, tb))

    @classmethod
    def blend(cls, times, gamma, at=None):
        """Coefficients (snapshots x averages) that come closest to an average with this gamma that ends at step `at`. They add up to one, however
        few the snapshots are: weights that never moved come out unchanged."""
        end = float(at or times[-1])
        t = torch.tensor([float(x) / end for x in times for _ in cls.GAMMAS], dtype=torch.float64)
        g = torch.tensor([y for _ in times for y in cls.GAMMAS], dtype=torch.float64)
        n, one, want = len(t), torch.ones((), dtype=torch.float64), torch.tensor(float(gamma), dtype=torch.float64)
        K, r = torch.zeros(n + 1, n + 1, dtype=torch.float64), torch.ones(n + 1, 1, dtype=torch.float64)
        K[:n, :n], K[:n, n], K[n, :n], r[:n, 0] = cls._dot(t[:, None], g[:, None], t[None], g[None]), 1.0, 1.0, cls._dot(t, g, one, want)
        return torch.linalg.lstsq(K, r, driver="gelsd").solution[:n, 0].reshape(len(times), len(cls.GAMMAS))

    def state_dict(self):
        return {"sums": self.sums, "at": self.at, "shots": self.shots}

    def load_state_dict(self, s):
        for a, b in zip(self.sums, s["sums"]):
            for p, q in zip(a, b):
                p.copy_(q)
        self.at, self.shots = s["at"], s["shots"]


def gamma_of(reach):
    """gamma of an average that reaches back this share of the run (the relative standard deviation of its profile)."""
    lo, hi = 0.0, 1e4
    for _ in range(80):
        g = 0.5 * (lo + hi)
        lo, hi = (g, hi) if math.sqrt((g + 1) / ((g + 2) ** 2 * (g + 3))) > reach else (lo, g)
    return 0.5 * (lo + hi)
