"""Does the whole machinery learn? The real judge, optimizer and schedule on the same few short scenes at every step, on the processor; the weights
are thrown away. A network that cannot learn a handful of scenes by heart has a fault that no training will mend. How far constants alone would
come (one threshold and one slope per band, no network) is computed beside it: the network has to go well beyond.

    python ML/tests/test_learning.py [steps] [channels]          three to five minutes; no graphics card"""
from __future__ import annotations

import math
import sys
import time
from pathlib import Path

import numpy as np
import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import front as F, judge as J, model as M, optim as O, shape as S  # noqa: E402
from zgml.exam import MOCK  # noqa: E402

torch.set_num_threads(2)
torch.manual_seed(1)
steps, channels = (int(v) for v in (sys.argv[1:] + ["110", "32"][len(sys.argv) - 1:]))
n = F.LONG + 260 * F.STEP                                                       # 1.4 s
mix, voice = (np.load(MOCK / f"{k}.npy", mmap_mode="r") for k in ("mix", "voice"))
cuts = []                                                                       # from the mock exam: pieces where a phrase begins or ends in a clear noise
for i in range(len(mix)):
    s, v = np.array(voice[i]), np.array(mix[i]) - np.array(voice[i])
    e = (s[: len(s) // 960 * 960].reshape(-1, 960) ** 2).mean(1) > 1e-7
    for a in range(5 * F.FS, len(s) - n, n // 2):
        q, share = e[a // 960: (a + n) // 960], float((v[a: a + n] ** 2).mean() / ((s[a: a + n] ** 2).mean() + 1e-9))
        if 0.35 < q.mean() < 0.75 and 1e-3 < share < 0.1:
            cuts.append((i, a))
            break
cuts = [cuts[k] for k in np.linspace(0, len(cuts) - 1, 4).astype(int)]
x, s = (torch.from_numpy(np.stack([np.array(d[i, a: a + n]) for i, a in cuts])) for d in (mix, voice))
net = M.Gate(channels=channels, blocks=2, across=48, inner=2 * channels, studio=1)
judge, opt, rng = J.Judge(F.Front("cpu"), S.Shape("cpu"), 2), O.Optimizer(net, rate=6e-3, turn=6e-2, scale=1.0), np.random.default_rng(1)
names = list(J.TERMS)


def look():
    with torch.no_grad():
        parts = [judge(net, x, s, torch.zeros_like(s), np.random.default_rng(k), True)[1:3] for k in range(3)]
    return [torch.stack(v).mean(0).tolist() for v in zip(*parts)]


def constants():
    """The way that the best shift and slope per band would go, found by trying them."""
    with torch.no_grad():
        kept, best = [p.clone() for p in (net.live0, net.studio0)], look()[0]
        r, m = net.references, len(M.LIVE)
        for shift in (-16, -12, -8, -4, 0):
            for slope in (-1.0, -0.5, 0.0, 0.5):
                net.live0[:, r: r + m], net.live0[:, r + m: r + 2 * m] = shift * M.NEPER, slope
                net.studio0[:, r: r + 2], net.studio0[:, r + 2: r + 4] = shift * M.NEPER, slope
                best = [min(a, b) for a, b in zip(best, look()[0])]
        for p, q in zip((net.live0, net.studio0), kept):
            p.copy_(q)
    return best


start, least = look()
fixed, t0 = constants(), time.time()
way = lambda p: {k: 100 * (start[i] - p[i]) / (start[i] - least[i]) for i, k in enumerate(names) if least[i] > 0}
print(f"scenes {cuts}; the best constants go " + ", ".join(f"{k} {v:.0f} %" for k, v in way(fixed).items()), flush=True)
for step in range(steps):
    loss, _ = judge(net, x, s, torch.zeros_like(s), rng)
    net.zero_grad(set_to_none=True)
    (loss * opt.scale).backward()
    u = step / steps
    opt.step(min(1.0, (step + 1) / 16) * (1.0 if u < 0.35 else 0.03 + 0.97 * 0.5 * (1 + math.cos(math.pi * (u - 0.35) / 0.65))))
    if step % 40 == 39 or step == steps - 1:
        p = look()[0]
        print(f"step {step + 1:4d}  " + " ".join(f"{k} {v:.4f}" for k, v in zip(names, p)) + "   way: " + ", ".join(f"{k} {v:.0f} %" for k, v in way(p).items()) + f"   ({time.time() - t0:.0f} s)", flush=True)
end, base = way(p), way(fixed)
good = end["gates"] > max(60, base["gates"] + 15) and end["studio"] > max(60, base["studio"] + 15) and p[1] < start[1] and int(opt.skipped) == 0 and int(opt.crooked) == 0
print(f"{'ok' if good else 'FAIL'}: gates {end['gates']:.0f} % of the way (constants {base['gates']:.0f} %), STUDIO {end['studio']:.0f} % ({base['studio']:.0f} %), lines {end['lines']:.0f} %, sound of LIVE {start[1]:.4f} -> {p[1]:.4f}, "
      f"of STUDIO {start[4]:.4f} -> {p[4]:.4f}; exponents {float(net.exponent(0).min()):.2f} to {float(net.exponent(0).max()):.2f}")
sys.exit(0 if good else 1)
