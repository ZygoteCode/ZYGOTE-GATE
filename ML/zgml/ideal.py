"""How good could it get? The ideal gains, known from the clean voice, sent through the very filters of the plug-in; and the network as it is
before any training. What these cannot do, no training will do.      (run inside ML/; on the processor)

    python -m zgml.ideal live studio ...        writes ML/cache/exam/out/<name>.npy; names are listed in SYSTEMS"""
from __future__ import annotations

import math
import sys

import numpy as np
import torch

from . import front as F, model as M
from .exam import EXAM, LENGTH, QUICK, scenes
from .shape import DELAYS, OPTIONS, SIZE, Shape

FS, HOP, LONG = F.FS, F.HOP, F.LONG
torch.set_num_threads(2)


def gains_live(front, s, v, late=0, power=1.0):
    """share of the voice per hop and band, at the frame whose window is centred on the hop; late: so many hops too old."""
    pad = lambda a: torch.nn.functional.pad(a, (LONG - HOP, 8 * HOP))
    es, ev = (front.fast(front.spectra(pad(a)[None]))[0] for a in (s, v))
    centre = torch.tensor(F.centre())
    k = torch.arange(LENGTH // HOP)[:, None] + centre[None] - late
    b = torch.arange(F.BANDS)[None].expand(k.shape)
    es, ev = es[k.clamp(min=0), b], ev[k.clamp(min=0), b]
    return (es / (es + ev + 1e-20)) ** power


def live(x, G, shape, which=0, least=0.001):                                          # a closed gate: -60 dB, as in the plug-in
    """G: gains per hop and band; which: number of the delay (shape.DELAYS); the output is aligned with the input."""
    d = DELAYS[which]
    h = shape.impulse(torch.log(least + (1 - least) * G)[None], [which])
    p = torch.nn.functional.pad(x, (SIZE, d))
    return shape.apply(p[None, d:], torch.cat([h[:, :1], h], 1))[0]


def studio(x, G):
    """G: function of the frame spectra (frames x lines) -> output spectra. Overlap-add as in the plug-in."""
    W, H = M.FINE_WINDOW, M.FINE_HOP
    w = torch.sin(math.pi * (torch.arange(W) + 0.5) / W)
    pad = torch.nn.functional.pad(x, (W, 2 * W))
    X = torch.fft.rfft(pad.unfold(0, W, H) * w, M.FINE_SIZE)
    y = torch.fft.irfft(G(X), M.FINE_SIZE)[:, :W] * w / 1.5
    out = torch.zeros(len(pad))
    out.index_add_(0, (torch.arange(len(y))[:, None] * H + torch.arange(W)[None]).reshape(-1), y.reshape(-1))
    return out[W: W + LENGTH]


def fine_spectra(a):
    W, H = M.FINE_WINDOW, M.FINE_HOP
    w = torch.sin(math.pi * (torch.arange(W) + 0.5) / W)
    return torch.fft.rfft(torch.nn.functional.pad(a, (W, 2 * W)).unfold(0, W, H) * w, M.FINE_SIZE)


def ideal_studio(x, s, lines=M.FINE_LINES, deep=False):
    S, V = fine_spectra(s), fine_spectra(x - s)
    ps, pv = S.real ** 2 + S.imag ** 2, V.real ** 2 + V.imag ** 2
    m = F.shares(M.FINE_SIZE).float()
    g = ps / (ps + pv + 1e-20)
    band = ((ps @ m) / ((ps + pv) @ m + 1e-20)) @ m.T
    g = torch.cat([g[:, :lines], band[:, lines:]], 1)
    return studio(x, lambda X: X * g)


def run(name, make, batch=1, quick=False):
    x, s, info = scenes()
    folder = EXAM / "out"
    folder.mkdir(parents=True, exist_ok=True)
    out = np.lib.format.open_memmap(folder / f"{name}.npy", "w+", np.float32, x.shape)
    todo = QUICK if quick else list(range(len(x)))
    for k in range(0, len(todo), batch):
        i = todo[k: k + batch]
        a, b = (torch.from_numpy(np.stack([q[j] for j in i])) for q in (x, s))
        with torch.no_grad():
            out[i] = (make(a, b) if batch > 1 else make(a[0], b[0])[None]).numpy()
    print(name, "done", flush=True)


def network(net, option, batch=4):
    """The outputs of a network for whole scenes, computed as the trainer computes them. option: live0 .. live4 (shape.OPTIONS), studio0, studio1."""
    front, shape = F.Front("cpu"), Shape("cpu")

    def make(x, s):
        B, i = x.shape[0], int(option[-1])
        lead = LONG + 40 * M.STEP                                                       # the trackers settle on the first moments, repeated backwards
        p = torch.cat([x[:, :lead].flip(1), x, torch.zeros(B, 4096)], 1)
        T = (p.shape[1] - LONG) // M.STEP
        p = p[:, : LONG + T * M.STEP]
        heard = front.listen(p)
        y, z, refs = net.trunk(heard)
        if option.startswith("live"):
            d, a, b = OPTIONS[i]
            odds = net.live_odds(y, refs, heard["quick"])                                   # entry k: the hop that ends at LONG + (k + 2) HOP - d
            first = (lead - LONG) // HOP + 1 - 2 + (d + HOP - 1) // HOP                   # so that the first hop is that of the first sample
            o = 0.5 * (odds[first: first + LENGTH // HOP, ..., a] + odds[first: first + LENGTH // HOP, ..., b])
            g = torch.exp(torch.nn.functional.logsigmoid(o) * 0.5 * (net.exponent(a) + net.exponent(b))).transpose(0, 1)
            return torch.stack([live(x[j], g[j], shape, i) for j in range(B)])
        J, at = M.fine_plan(T, i)
        X = net.fine.transform(p[:, 128:])[:, : J + 2]
        t = z[at // 2]
        _, Y = net.fine(X, t[:, :, : F.BANDS], net.studio_odds(t, refs[at], X[:, 1:-1], i), net.exponent(-1))
        f = torch.fft.irfft(Y, M.FINE_SIZE)[..., : M.FINE_WINDOW] * net.fine.window / 1.5
        out = torch.zeros(B, p.shape[1] + 4096)
        at = 128 + 512 + torch.arange(J)[:, None] * M.FINE_HOP + torch.arange(M.FINE_WINDOW)[None]
        out.index_add_(1, at.reshape(-1), f.reshape(B, -1))
        return out[:, lead: lead + LENGTH]
    return make, batch


def start():
    torch.manual_seed(1)
    return M.Gate().eval()


FRONT, SHAPE = F.Front("cpu"), Shape("cpu")
SYSTEMS = {
    "ideal live 0": lambda: (lambda x, s: live(x, gains_live(FRONT, s, x - s), SHAPE), 1),
    "ideal live 1.3 ms": lambda: (lambda x, s: live(x, gains_live(FRONT, s, x - s), SHAPE, 1), 1),
    "ideal live 3 ms": lambda: (lambda x, s: live(x, gains_live(FRONT, s, x - s), SHAPE, 2), 1),
    "ideal live 3 ms, root": lambda: (lambda x, s: live(x, gains_live(FRONT, s, x - s, power=0.5), SHAPE, 2), 1),
    "ideal studio": lambda: (lambda x, s: ideal_studio(x, s), 1),
    "untrained live 0": lambda: network(start(), "live0"),
    "untrained live 3 ms": lambda: network(start(), "live2"),
    "untrained studio 0": lambda: network(start(), "studio0"),
}

if __name__ == "__main__":
    quick = "--quick" in sys.argv
    for name in [n for n in sys.argv[1:] if n != "--quick"] or SYSTEMS:
        make, batch = SYSTEMS[name]()
        run(name.replace(" ", "_").replace(",", ""), make, batch, quick)
