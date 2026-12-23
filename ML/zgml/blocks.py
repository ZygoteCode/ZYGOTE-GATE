"""One block of the trunk: memory along time, exchange across the bands, a small network per token. All three work on the residual
stream x (steps x batch x tokens x channels):

    x += cells(unit(x) Wi) Wo            time   (ballistic cells, kernels.py)
    x += turn(relu(turn(unit(x)) A1 + a) A2)    bands  (the same matrices for every channel)
    x += relu(unit(x) M1 + m) M2         tokens (the same matrices for every band)

`Fused` is the same function with its gradient written by hand: the residual stream is updated in place, nothing is stored twice, and
every pass over memory does as much as it can. ML/tests/test_block.py compares it with the plain version.

Memory: of the ten equal parts that a backward pass needs, six are products of the other four. LEAN says how many of the three products are
made again instead of kept: 0 none, 1 those of bands and tokens, 2 all. On a card of 6 GB a batch of 8 x 8 s needs this."""
from __future__ import annotations

import math

import torch
import torch.nn as nn

from . import kernels as K


LEAN = 2


def plain(x, Wi, g0, kappa, Wo, A1, a, A2, M1, m, M2):
    T, B, F, C = x.shape
    h = K.cells_plain((K.unit_plain(x) @ Wi).reshape(T, B * F, -1), g0, kappa)
    x = x + h.reshape(T, B, F, -1) @ Wo
    x = x + (torch.relu(K.unit_plain(x).transpose(2, 3) @ A1 + a) @ A2).transpose(2, 3)
    return x + torch.relu(K.unit_plain(x) @ M1 + m) @ M2


class Fused(torch.autograd.Function):
    @staticmethod
    def forward(ctx, x, Wi, g0, kappa, Wo, A1, a, A2, M1, m, M2):
        """x is changed in place: whoever still needs it passes a copy."""
        T, B, F, C = x.shape
        t = x.dtype
        ctx.weights = [w.to(t) for w in (Wi, Wo, A1, A2, M1, M2)]
        wi, wo, a1, a2, m1, m2 = ctx.weights
        ctx.mark_dirty(x)
        f, s = x.view(T * B, F, C), x.view(-1, C)
        y1, r1 = K.unit_forward(f)
        gv = (y1.view(-1, C) @ wi).view(T, B * F, -1)
        h = K.cells_forward(gv, g0, kappa)
        s.addmm_(h.view(s.shape[0], -1), wo)
        y2, r2 = K.unit_forward(f, True)
        u = K.relu_forward_(y2.view(-1, F) @ a1, a)
        K.add_turned_(f, (u @ a2).view(T * B, C, F))
        y3, r3 = K.unit_forward(f)
        q = K.relu_forward_(y3.view(-1, C) @ m1, m)
        s.addmm_(q, m2)
        ctx.save_for_backward(y1, r1, gv if LEAN < 2 else None, h, y2, r2, None if LEAN else u, y3, r3, None if LEAN else q, g0, kappa, a, m)
        return x

    @staticmethod
    def backward(ctx, dx):
        y1, r1, gv, h, y2, r2, u, y3, r3, q, g0, kappa, a, m = ctx.saved_tensors
        wi, wo, a1, a2, m1, m2 = ctx.weights
        T, B, F, C = dx.shape
        dx = dx.contiguous()
        f, s = dx.view(T * B, F, C), dx.view(-1, C)
        # tokens
        if q is None:
            q = K.relu_forward_(y3.view(-1, C) @ m1, m)
        gM2 = q.t() @ s
        d = s @ m2.t()
        gm = K.relu_backward_(d, q)
        del q
        gM1 = y3.view(-1, C).t() @ d
        f = K.unit_backward(f, (d @ m1.t()).view_as(f), y3, r3)  # a new stream: the one that came in belongs to autograd
        s = f.view(-1, C)
        # bands
        if u is None:
            u = K.relu_forward_(y2.view(-1, F) @ a1, a)
        o = K.turned(f).view(-1, F)
        gA2 = u.t() @ o
        d = o @ a2.t()
        ga = K.relu_backward_(d, u)
        del u
        gA1 = y2.view(-1, F).t() @ d
        K.unit_backward(f, (d @ a1.t()).view(T * B, C, F), y2, r2, True, out=f)
        # time
        if gv is None:
            gv = (y1.view(-1, C) @ wi).view(T, B * F, -1)
        gWo = h.view(s.shape[0], -1).t() @ s
        d = (s @ wo.t()).view_as(h)
        dgv, dg, dk = K.cells_backward(gv, g0, kappa, h, d)
        dgv = dgv.view(s.shape[0], -1)
        gWi = y1.view(-1, C).t() @ dgv
        K.unit_backward(f, (dgv @ wi.t()).view_as(f), y1, r1, out=f)
        return (f.view(T, B, F, C), gWi.float(), dg, dk, gWo.float(), gA1.float(), ga, gA2.float(), gM1.float(), gm, gM2.float())


def spread_rates(cells, step, slowest=4.0):
    """Biases that give the cells time constants from two steps to `slowest` seconds, evenly spaced in the logarithm."""
    tau = torch.exp(torch.linspace(math.log(2 * step), math.log(slowest), cells))
    share = 1 - torch.exp(-step / tau)
    return torch.log(share / (1 - share))


class Block(nn.Module):
    """channels: a power of two (32, 64, 128); across and inner: multiples of 8."""

    def __init__(self, channels, tokens, across, inner, step):
        super().__init__()
        C = channels
        assert C in (32, 64, 128), "the kernels on the graphics card add the lanes of a token in pairs: the number of channels must be a power of two"
        self.Wi = nn.Parameter(torch.empty(C, 2 * C))
        nn.init.orthogonal_(self.Wi[:, C:])
        with torch.no_grad():
            self.Wi[:, :C] = torch.randn(C, C) * 0.3 / math.sqrt(C)  # the gates begin near the time constants below
        order = torch.randperm(C)
        self.g0 = nn.Parameter(spread_rates(C, step)[order])
        self.kappa = nn.Parameter(torch.tensor([0.0, 1.5, -1.5]).repeat(C // 3 + 1)[:C][torch.randperm(C)])
        self.Wo = nn.Parameter(torch.zeros(C, C))
        self.A1 = nn.Parameter(torch.empty(tokens, across))
        self.a = nn.Parameter(torch.zeros(across))
        self.A2 = nn.Parameter(torch.zeros(across, tokens))
        self.M1 = nn.Parameter(torch.empty(C, inner))
        self.m = nn.Parameter(torch.zeros(inner))
        self.M2 = nn.Parameter(torch.zeros(inner, C))
        for w in (self.A1, self.M1):
            nn.init.orthogonal_(w, math.sqrt(2.0))

    def parts(self):
        return self.Wi, self.g0, self.kappa, self.Wo, self.A1, self.a, self.A2, self.M1, self.m, self.M2

    def forward(self, x):
        return (Fused.apply if x.is_cuda and x.dtype != torch.float64 else plain)(x, *self.parts())
