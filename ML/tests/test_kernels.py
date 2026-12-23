"""Every CUDA kernel against its plain PyTorch counterpart: values and gradients (32 bit), and the 16-bit versions against 32 bit.

    python ML/tests/test_kernels.py          a few seconds on the graphics card; random numbers, no data, no training"""
from __future__ import annotations

import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import kernels as K  # noqa: E402

DEV = "cuda"
worst: dict = {}


def close(name, a, b, limit):
    a, b = a.detach().double(), b.detach().double()
    e = float((a - b).norm() / b.norm().clamp(min=1e-12))
    worst[name] = e
    print(f"{'ok  ' if e < limit else 'FAIL'} {name:58s} {e:.1e} (limit {limit:.0e})")
    return e < limit


def cells(dtype, limit):
    torch.manual_seed(3)
    T, N, C = 160, 6, 32
    gv = torch.randn(T, N, 2 * C, device=DEV) * 1.5
    g0, kappa = torch.randn(C, device=DEV) - 2, torch.randn(C, device=DEV) * 1.5
    w = torch.randn(T, N, C, device=DEV)
    gv, w = gv.to(dtype).float(), w.to(dtype).float()  # both sides start from the same, rounded numbers
    a = [p.double().requires_grad_() for p in (gv, g0, kappa)]
    y = K.cells_plain(*a)
    ref = torch.autograd.grad((y * w).sum(), a)
    yk = K.cells_forward(gv.to(dtype), g0, kappa)
    dgv, dg0, dk = K.cells_backward(gv.to(dtype), g0, kappa, yk, w.to(dtype))
    s = str(dtype)[6:]
    return all([close(f"cells, {s}: output", yk, y, limit), close(f"cells, {s}: gradient of gates and values", dgv, ref[0], limit),
                close(f"cells, {s}: gradient of the bias", dg0, ref[1], limit), close(f"cells, {s}: gradient of kappa", dk, ref[2], limit)])


def trackers(fixed, reach=K.REACH, young=0):
    torch.manual_seed(4)
    T, B, F, k = 200, 3, 5, 4
    v = (torch.randn(T, B, F, device=DEV) * 8 - 50)
    g = torch.randn(F, k, device=DEV) - 2 if fixed else torch.randn(T, B, F, k, device=DEV) - 2
    kappa = torch.randn(F, k, device=DEV) * 0.4
    w = torch.randn(T, B, F, k, device=DEV)
    a = [p.double().requires_grad_() for p in (g, v, kappa)]
    h = K.tracks_plain(*a, reach, young)
    ref = torch.autograd.grad((h * w).sum(), a)
    b = [p.clone().requires_grad_() for p in (g, v, kappa)]
    hk = K.tracks(*b, reach, young)
    own = torch.autograd.grad((hk * w).sum(), b)
    s = ("fixed" if fixed else "steered") + ("" if reach == K.REACH else ", limits of the gates") + (", young" if young else "")
    ok = [close(f"trackers, {s}: output", hk, h, 1e-6)] + [close(f"trackers, {s}: gradient of {n}", x, y, 2e-4) for n, x, y in zip(("gate", "level", "kappa"), own, ref)]
    # adding a constant to the level moves the state by the same constant: the network cannot see the gain of the recording
    ok.append(close(f"trackers, {s}: shifted by a level change", K.tracks(g, v + 17.0, kappa, reach, young) - 17.0, hk, 1e-5))
    return all(ok)


def units(dtype, limit, C, turn):
    torch.manual_seed(5)
    A, F = 300, 36
    x, w = torch.randn(A, F, C, device=DEV) * 2, torch.randn(A, F, C, device=DEV)
    a = x.double().requires_grad_()
    y = K.unit_plain(a)
    ref = torch.autograd.grad((y * w).sum(), a)[0]
    yk, r = K.unit_forward(x.to(dtype), turn)
    out = yk.transpose(1, 2) if turn else yk
    base = torch.randn(A, F, C, device=DEV)
    dy = (w.transpose(1, 2) if turn else w).contiguous().to(dtype)
    dx = K.unit_backward(base.to(dtype), dy, yk, r, turn)
    s = f"unit power, {C} channels, {str(dtype)[6:]}{', turned' if turn else ''}"
    return all([close(s + ": output", out, y, limit), close(s + ": gradient", dx.double() - base.to(dtype).double(), ref, 3 * limit)])


def rest(dtype, limit):
    torch.manual_seed(6)
    x, o = torch.randn(500, 36, 64, device=DEV).to(dtype), torch.randn(500, 64, 36, device=DEV).to(dtype)
    want = x + o.transpose(1, 2)
    y = x.clone()
    K.add_turned_(y, o)
    s = str(dtype)[6:]
    ok = [close(f"add turned, {s}", y, want, limit), close(f"turned copy, {s}", K.turned(x), x.transpose(1, 2), 1e-12)]
    h, b, w = torch.randn(7001, 128, device=DEV), torch.randn(128, device=DEV) * 0.3, torch.randn(7001, 128, device=DEV)
    a = [h.to(dtype).double().requires_grad_(), b.double().requires_grad_()]
    y = torch.relu(a[0] + a[1])
    ref = torch.autograd.grad((y * w).sum(), a)
    hk = K.relu_forward_(h.to(dtype).clone(), b)
    d = w.to(dtype).clone()
    db = K.relu_backward_(d, hk)
    return all(ok + [close(f"relu with bias, {s}: output", hk, y, limit), close(f"relu with bias, {s}: gradient", d, ref[0], limit), close(f"relu with bias, {s}: gradient of the bias", db, ref[1], 10 * limit)])


def main():
    torch.cuda.set_per_process_memory_fraction(0.5)
    f32, f16 = torch.float32, torch.float16
    ok = [cells(f32, 1e-5), cells(f16, 3e-3), trackers(True), trackers(False), trackers(True, K.FALL), trackers(False, K.FALL), trackers(True, young=24), trackers(False, young=24), units(f32, 1e-6, 64, False), units(f32, 1e-6, 64, True), units(f32, 1e-6, 32, True),
          units(f16, 1e-3, 64, False), units(f16, 1e-3, 64, True), units(f16, 1e-3, 128, True), units(f16, 1e-3, 32, True), units(f16, 1e-3, 32, False), rest(f32, 1e-6), rest(f16, 1e-3)]
    print("all kernels agree" if all(ok) else "SOME KERNELS DISAGREE")
    sys.exit(0 if all(ok) else 1)


if __name__ == "__main__":
    main()
