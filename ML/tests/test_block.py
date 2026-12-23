"""The fused block against the plain one: output and every gradient (32 and 16 bit). With --speed instead the time of a training-sized pass.

    python ML/tests/test_block.py [--speed]          a few seconds on the graphics card; random numbers, no data, no training"""
from __future__ import annotations

import sys
import time
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import blocks, kernels as K  # noqa: E402

NAMES = "x Wi g0 kappa Wo A1 a A2 M1 m M2".split()


def compare(dtype, limit, C):
    torch.manual_seed(2)
    b = blocks.Block(C, 36, 72, 2 * C, 256 / 48000).cuda()
    with torch.no_grad():  # the output matrices start at zero: give them values, or half of the gradients would be zero
        for w in (b.Wo, b.A2, b.M2):
            w.normal_(0, 0.1)
        b.a.normal_(0, 0.2), b.m.normal_(0, 0.2)
    x, w = torch.randn(90, 3, 36, C, device="cuda").to(dtype).float(), torch.randn(90, 3, 36, C, device="cuda").to(dtype).float()
    a = [p.detach().double().requires_grad_() for p in (x, *b.parts())]
    y = blocks.plain(*a)
    ref = torch.autograd.grad((y * w).sum(), a)
    c = [x.to(dtype).requires_grad_()] + [p.detach().clone().requires_grad_() for p in b.parts()]
    z = blocks.Fused.apply(c[0].clone(), *c[1:])
    own = torch.autograd.grad(z, c, w.to(dtype))
    # In 16 bit a few values next to zero fall on the other side of a relu than in 64 bit. Such a flip replaces a gradient by zero (or
    # the reverse): with a share p of flips the gradients must differ by about sqrt(p), however exact the arithmetic is.
    if dtype == torch.float16:
        q = K.unit_plain(a[0]) @ a[1]
        h = K.cells_plain(q.reshape(90, 108, -1), a[2], a[3]).reshape(90, 3, 36, -1)
        e = K.unit_plain(a[0] + h @ a[4]).transpose(2, 3) @ a[5] + a[6]
        near = float((e.abs() < 1e-3 * e.abs().mean()).double().mean())
        print(f"     share of values within 0.1 % of a kink: {near:.1e}, expected difference up to about {2 * (2 * near) ** 0.5:.1e}")
        limit = max(limit, 2 * (2 * near) ** 0.5)
    ok = True
    for n, p, q in [("output", z, y)] + list(zip(NAMES, own, ref)):
        e = float((p.detach().double() - q.detach()).norm() / q.detach().norm())
        ok &= e < limit
        print(f"{'ok  ' if e < limit else 'FAIL'} block, {C} channels, {str(dtype)[6:]}: {n:7s} {e:.1e} (limit {limit:.0e})")
    return ok


def speed(C, blocks_, batch, seconds, tokens=36, across=72):
    torch.cuda.empty_cache()
    torch.cuda.reset_peak_memory_stats()
    T = int(seconds * 187.5)
    net = torch.nn.Sequential(*[blocks.Block(C, tokens, across, 2 * C, 256 / 48000) for _ in range(blocks_)]).cuda()
    x = torch.randn(T, batch, tokens, C, device="cuda", dtype=torch.float16)
    macs = blocks_ * (tokens * 3 * C * C + C * 2 * tokens * across + tokens * 4 * C * C)
    best = [1e9, 1e9]
    for _ in range(5):
        torch.cuda.synchronize()
        t0 = time.perf_counter()
        y = net(x.clone())
        torch.cuda.synchronize()
        t1 = time.perf_counter()
        y.backward(x)
        net.zero_grad(set_to_none=True)
        torch.cuda.synchronize()
        best = [min(best[0], t1 - t0), min(best[1], time.perf_counter() - t1)]
    s = sum(best)
    print(f"{C} channels, {blocks_} blocks, {batch} x {seconds} s: {sum(p.numel() for p in net.parameters()) / 1e3:.0f} k weights, {macs * 187.5 / 1e6:.0f} MMAC/s; "
          f"forward {1e3 * best[0]:.0f} + backward {1e3 * best[1]:.0f} ms = {batch * seconds / s:.0f} x real time, {6 * macs * T * batch / s / 1e12:.1f} TFLOP/s, "
          f"{torch.cuda.max_memory_allocated() / 2 ** 30:.2f} GB", flush=True)


if __name__ == "__main__":
    torch.cuda.set_per_process_memory_fraction(0.72)
    if "--speed" in sys.argv:  # alone: the time of a training-sized pass
        speed(64, 3, 8, 8)
        speed(64, 4, 8, 8)
        speed(32, 4, 8, 8)
        sys.exit(0)
    good = [compare(torch.float32, 2e-5, 32), compare(torch.float32, 2e-5, 64), compare(torch.float16, 6e-3, 64), compare(torch.float16, 6e-3, 128)]
    print("the fused block agrees" if all(good) else "THE FUSED BLOCK DISAGREES")
    sys.exit(0 if all(good) else 1)
