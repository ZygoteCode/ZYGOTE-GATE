"""Muon for the matrices inside the blocks, AdamW for everything else, in one step without a single question to the card.

Muon (Keller Jordan 2024) turns the averaged gradient of a matrix into the nearest orthogonal one: all directions learn equally fast. The
version in PyTorch computes in bf16, which this generation of cards only emulates, and one matrix after the other; here equal shapes go
through the iteration together, in 32 bit. A step whose gradients are not finite is skipped and halves the scale of the loss; the decision is
taken on the card."""
from __future__ import annotations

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
    def __init__(self, net, rate=2e-3, turn=2e-2, decay=0.01, betas=(0.9, 0.98), momentum=0.95, scale=2.0 ** 12, clip=1.0):
        named = list(net.named_parameters())
        inner = [(n, p) for n, p in named if n.startswith("blocks.") and p.dim() == 2]
        shapes: dict = {}
        for n, p in inner:
            shapes.setdefault((min(p.shape), max(p.shape)), []).append(p)
        self.groups = list(shapes.values())
        self.momenta = [torch.zeros(len(g), *k, device=g[0].device) for k, g in shapes.items()]
        chosen = {id(p) for _, p in inner}
        self.rest = [p for _, p in named if id(p) not in chosen]
        slow = lambda n, p: p.dim() < 2 or n.split(".")[-1] in ("g", "kappa", "fall", "place", "live0", "studio0") or n.startswith(("sg.", "sk."))
        self.decays = [0.0 if slow(n, p) else decay for n, p in named if id(p) not in chosen]
        self.m, self.v = [torch.zeros_like(p) for p in self.rest], [torch.zeros_like(p) for p in self.rest]
        d = named[0][1].device
        self.scale, self.count, self.calm = torch.tensor(scale, device=d), torch.zeros((), device=d), torch.zeros((), device=d)
        self.skipped = torch.zeros((), device=d)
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
        factor = torch.where(good, torch.clamp(self.clip / (size + 1e-12), max=1.0), torch.zeros_like(size))
        torch._foreach_mul_(grads, factor)
        if True:  # infinite times zero is not a number
            for g in grads:
                torch.nan_to_num_(g, nan=0.0, posinf=0.0, neginf=0.0)
        g = {id(p): q for p, q in zip(self.all, grads)}
        # matrices
        for group, buffer in zip(self.groups, self.momenta):
            G = torch.stack([g[id(p)] if p.shape[0] <= p.shape[1] else g[id(p)].T for p in group])
            buffer.lerp_(G, (1 - self.momentum) * ok)
            U = orthogonal(torch.lerp(G, buffer, self.momentum)) * (ok * self.turn * share)
            for p, u in zip(group, U.unbind()):
                p.mul_(1 - self.turn * share * self.decay * 1.0).sub_(u if p.shape[0] <= p.shape[1] else u.T)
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

    def state_dict(self):
        return {"momenta": self.momenta, "m": self.m, "v": self.v, "scale": self.scale, "count": self.count, "calm": self.calm, "skipped": self.skipped}

    def load_state_dict(self, s):
        for a, b in ((self.momenta, s["momenta"]), (self.m, s["m"]), (self.v, s["v"])):
            for p, q in zip(a, b):
                p.copy_(q)
        for k in ("scale", "count", "calm", "skipped"):
            setattr(self, k, s[k].to(getattr(self, k).device))
