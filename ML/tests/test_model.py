"""Properties the network must have whatever its weights are (random ones here), and agreement of the fast path with the plain one.

  level      a recording 30 dB louder gives the same answers
  causality  a sound changed after sample n changes no answer that is given before n
  agreement  graphics card, 16/32 bit, against 64 bit on the processor
  gradients  every weight gets one

    python ML/tests/test_model.py          about half a minute; random numbers, no data, no training"""
from __future__ import annotations

import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import front as F, model as M  # noqa: E402

torch.set_num_threads(4)
STEPS = 60
good = True


def check(name, value, limit):
    global good
    ok = value < limit
    good &= ok
    print(f"{'ok  ' if ok else 'FAIL'} {name:66s} {value:.1e} (limit {limit:.0e})", flush=True)


def shaken(dtype):
    """A network with random weights everywhere, also where training begins at zero."""
    torch.manual_seed(1)
    net = M.Gate(channels=32, blocks=2, studio=1, late=1)
    with torch.no_grad():
        for n, p in net.named_parameters():
            if p.dim() > 1 and float(p.abs().max()) == 0:
                p.normal_(0, 0.05)
            elif "g" != n[-1]:
                p.add_(0.02 * torch.randn_like(p))
    return net.to(dtype)


def answers(net, front, x, option=0):
    heard = front.listen(x)
    early = []
    y, z, refs = net.trunk(heard, early)
    live = net.live_odds(y, refs, heard["quick"])
    J, at = M.fine_plan(y.shape[0], option)
    X = net.fine.transform(x[:, 128:])[:, : J + 2]
    at = at.to(x.device)
    t = z[at // 2]
    band = net.studio_odds(t, refs[at], X[:, 1:-1], option)
    odds, out = net.fine(X, t[:, :, : F.BANDS], band, net.exponent(-1))
    return {"live": live, "studio bands": band, "studio lines": odds, "voice": net.voice(y), "sound": out, "early": torch.stack(early)}


def sound(batch=2, seed=5):
    """Noise with a slow envelope and a few tones: enough to move every part."""
    torch.manual_seed(seed)
    n = F.LONG + STEPS * F.STEP
    t = torch.arange(n, dtype=torch.float64) / F.FS
    e = 10 ** ((torch.nn.functional.interpolate(torch.randn(batch, 1, 14, dtype=torch.float64), n, mode="linear")[:, 0] * 12 - 40) / 20)
    tones = sum(torch.sin(2 * torch.pi * 170 * h * t) / h for h in range(1, 12))
    return e * (torch.randn(batch, n, dtype=torch.float64) + 2 * tones)


def main():
    x = sound()
    net, front = shaken(torch.float64), F.Front("cpu", torch.float64)
    with torch.no_grad():
        a = answers(net, front, x)
        b = answers(net, front, x * 10 ** (30 / 20))
        for k in a:
            q = b[k] * (10 ** (-30 / 20) if k == "sound" else 1)
            check(f"level: {k}, 30 dB louder", float((a[k] - q).abs().max() / a[k].abs().max()), 1e-4)
        # causality: everything after sample `cut` replaced
        cut = F.LONG + 30 * F.STEP
        z = x.clone()
        z[:, cut:] = sound(seed=9)[:, cut:]
        for option in (0, 1):
            c, d = answers(net, front, x, option), answers(net, front, z, option)
            if option == 0:
                hops = (cut - F.LONG) // F.HOP                                          # hop m ends at 1024 + 128 m; entry i belongs to hop i + 1
                check("causality: live gates before the change", float((c["live"][:hops] - d["live"][:hops]).abs().max()), 1e-9)
                check("  and the change is heard at once (1 = nothing changed)", 1.0 - float((c["live"][hops + 1] - d["live"][hops + 1]).abs().max() > 1e-6), 0.5)
                s = (cut - F.LONG - F.HOP) // F.STEP
                check("causality: presence", float((c["voice"][: s + 1] - d["voice"][: s + 1]).abs().max()), 1e-9)
            j = [i for i in range(c["sound"].shape[1]) if 128 + 512 * (i + 1) + 1536 + M.AHEAD[option] <= cut]
            check(f"causality: studio frames answered before the change ({M.AHEAD[option]} ahead)", float((c["sound"][:, j] - d["sound"][:, j]).abs().max()), 1e-9)
    # gradients, on the processor in 64 bit, and the same on the card
    def grads(n, f, x):
        o = answers(n, f, x)
        n.zero_grad()
        w = sum((v.abs() if v.is_complex() else torch.sigmoid(v)).to(torch.float64 if not x.is_cuda else torch.float32).mean() for v in o.values())
        (w * (1.0 if not x.is_cuda else 4096.0)).backward()
        return o, {k: p.grad.detach().double().cpu() / (1.0 if not x.is_cuda else 4096.0) for k, p in n.named_parameters() if p.grad is not None}
    o, g = grads(net, front, x)
    names = [k for k, _ in net.named_parameters()]
    check("gradients: weights without one", float(sum(k not in g or float(g[k].abs().max()) == 0 for k in names)), 0.5)
    print("     " + ", ".join(k for k in names if k not in g or float(g[k].abs().max()) == 0))
    if torch.cuda.is_available():
        torch.cuda.set_per_process_memory_fraction(0.5)
        for half, limits in ((False, (1e-3, 2e-2, 1e-3)), (True, (3e-2, 0.2, 4e-2))):
            M.HALF = half
            bits = "16" if half else "32"
            o2, g2 = grads(shaken(torch.float32).cuda(), F.Front("cuda"), x.float().cuda())
            for k in o:
                check(f"agreement, {bits} bit: {k}", float((o[k] - o2[k].to(o[k].dtype).cpu()).abs().pow(2).mean().sqrt() / o[k].abs().pow(2).mean().sqrt()), limits[0])
            e = {k: float((g[k] - g2[k]).norm() / g[k].norm().clamp(min=1e-12)) for k in g}
            for k in sorted(e, key=e.get)[-3:]:
                check(f"agreement, {bits} bit: gradient of {k} (size {float(g[k].norm()):.0e})", e[k], limits[1])
            check(f"agreement, {bits} bit: gradients, median", sorted(e.values())[len(e) // 2], limits[2])
    print("the network has the properties" if good else "SOMETHING IS WRONG")
    sys.exit(0 if good else 1)


if __name__ == "__main__":
    main()
