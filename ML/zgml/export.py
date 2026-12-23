"""Packs a network for the plug-in, and writes the sounds and answers that its C++ engine is tested with.      (run inside ML/)

    python -m zgml.export gate                 ML/runs/gate/best.pt -> ML/exports/gate.zgn
    python -m zgml.export --test               Tests/Data/neural_test.zgn and .zgt: small networks with random weights; the first has every part,
                                               `neural_plain` none of the optional ones and thresholds that come one step late

.zgn: "ZGN2", a JSON header (length, text), then every tensor as 32-bit floats in the order of the header, then the FNV-1a hash of it all.
.zgt: "ZGT1", the same layout, for a test sound and what the network and its filters make of it (computed here in 64 bit)."""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

import numpy as np
import torch

from . import front as F, model as M
from .shape import SIZE, Shape

ROOT = Path(__file__).resolve().parents[2]
OPTIONS = ((0, 0, 0), (64, 0, 1), (128, 1, 1), (256, 2, 2), (512, 3, 3))           # LIVE in the plug-in: delay in samples, and the two heads whose mean it uses


def fnv(data: bytes) -> int:
    h = 14695981039346656037
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def write(path, magic, about, tensors):
    head = json.dumps({**about, "tensors": [{"name": n, "shape": list(t.shape)} for n, t in tensors]}, separators=(",", ":")).encode()
    out = bytearray(magic + struct.pack("<i", len(head)) + head)
    for _, t in tensors:
        out += t.detach().cpu().contiguous().numpy().astype("<f4").tobytes()
    out += struct.pack("<Q", fnv(bytes(out)))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(out)
    print(f"{path.relative_to(ROOT)}: {len(tensors)} tensors, {len(out) / 1024:.0f} KB")


def pack(net, path, about):
    """The heads that only training needs stay out."""
    config = {k: int(v) for k, v in net.config.items() if k != "early"}
    write(path, b"ZGN2", {**about, **config, "tracks": net.TRACKS, "steered": net.STEERED, "bands": F.BANDS}, [(n, p) for n, p in net.named_parameters() if not n.startswith("early.")])


@torch.no_grad()
def answers(net, x):
    """What the plug-in must reproduce for the sound x (samples, 64 bit): odds of the live gates, presence, the sound of LIVE for every
    look-ahead, and of STUDIO for both."""
    front, shape = F.Front("cpu", torch.float64), Shape("cpu", torch.float64, [d for d, _, _ in OPTIONS])
    x = x[None]
    heard = front.listen(x)
    y, z, refs = net.trunk(heard)
    odds = net.live_odds(y, refs, heard["quick"])
    T, out = y.shape[0], {"level": heard["level"][:, 0], "side": heard["side"][:, 0], "tokens": y[-1:, 0], "deep": z[-1:, 0], "odds": odds[:, 0], "voice": net.voice(y)[:, 0]}
    hop = F.HOP
    for i, (d, early, late) in enumerate(OPTIONS):
        a = (6 + -(-d // hop)) * hop                        # the plug-in changes its filters at multiples of a hop: the output begins at LONG + a
        k = a // hop - 2                                    # the entry of the odds that has heard the sound up to one hop before that
        l, p = (0.5 * (v[0] + v[1]) for v in ((odds[k: 2 * T - 1, 0, :, early], odds[k: 2 * T - 1, 0, :, late]), (net.exponent(early), net.exponent(late))))
        h = shape.impulse((torch.nn.functional.logsigmoid(l) * p)[None], [i])
        n = min(h.shape[1], (x.shape[1] - a - SIZE + hop) // hop)
        out[f"live{i}"] = shape.apply(x[:, a: a + SIZE - hop + n * hop], h[:, :n])[0]
    for o in range(len(M.AHEAD)):
        J, at = M.fine_plan(T, o)
        X = net.fine.transform(x[:, 128:])[:, : J + 2]
        t = z[at // 2]
        bands = net.studio_odds(t, refs[at], X[:, 1:-1], o)
        lines, Y = net.fine(X, t[:, :, : F.BANDS], bands, net.exponent(-1))
        w = net.fine.window
        frames = torch.fft.irfft(Y[0], M.FINE_SIZE)[:, : M.FINE_WINDOW] * w / 1.5
        s = torch.zeros(M.FINE_HOP * (J - 1) + M.FINE_WINDOW, dtype=torch.float64)
        for j in range(J):
            s[j * M.FINE_HOP: j * M.FINE_HOP + M.FINE_WINDOW] += frames[j]
        out[f"studio{o}"] = s                               # begins at sample 128 + 512 of the input; complete from 1024 samples later on
        out[f"lines{o}"] = lines[:, 0, : M.FINE_LINES]
    return out


def random_network(channels=32, blocks=2, seed=7, studio=1, **more):
    torch.manual_seed(seed)
    net = M.Gate(channels=channels, blocks=blocks, across=48, inner=64, studio=studio, **more)
    with torch.no_grad():
        for n, p in net.named_parameters():
            if p.dim() > 1 and float(p.abs().max()) == 0:
                p.normal_(0, 0.05)
            elif n.split(".")[-1] not in ("g", "g0"):
                p.add_(0.02 * torch.randn_like(p))
    return net


def test_sound(seconds=0.75, seed=3):
    """Tones with a pitch, noise bursts, a click, a quiet stretch."""
    g = torch.Generator().manual_seed(seed)
    n = F.LONG + int(seconds * F.FS / F.STEP) * F.STEP
    t = torch.arange(n, dtype=torch.float64) / F.FS
    x = 0.003 * torch.randn(n, generator=g, dtype=torch.float64)
    voice = sum(torch.sin(2 * np.pi * 140 * h * (t + 0.004 * torch.sin(2 * np.pi * 3 * t))) / h for h in range(1, 25))
    x += 0.08 * voice * (torch.sin(2 * np.pi * 1.7 * t) > -0.2) * (t > 0.12)
    x += 0.05 * torch.randn(n, generator=g, dtype=torch.float64) * ((t > 0.6) & (t < 0.66))
    x[int(0.09 * F.FS)] += 0.7
    return (x * 32767).round() / 32768


def main():
    p = argparse.ArgumentParser()
    p.add_argument("name", nargs="?")
    p.add_argument("--test", action="store_true")
    a = p.parse_args()
    if a.test:
        folder = ROOT / "Tests" / "Data"
        for name, net, seconds in (("test", random_network(blocks=3, studio=2), 0.75), ("plain", random_network(seed=8, studio=0, volume=False, near=False, late=1), 0.45)):
            pack(net, folder / f"neural_{name}.zgn", {"id": "random weights, for tests only"})
            x = test_sound(seconds)
            write(folder / f"neural_{name}.zgt", b"ZGT1", {"sampleRate": F.FS}, [("sound", x), *answers(net.double(), x).items()])
        return
    s = torch.load(ROOT / "ML" / "runs" / a.name / "best.pt", map_location="cpu", weights_only=True)
    net = M.Gate(**s["config"])
    net.load_state_dict(s["shown"])
    run = json.loads((ROOT / "ML" / "runs" / a.name / "config.json").read_text())
    pack(net, ROOT / "ML" / "exports" / f"{a.name}.zgn", {"id": a.name, "version": 1, "minutes": round(s["spent"] / 60, 1), "steps": s["step"], "check": round(s["best"], 5), "data": run["data"], "licence": "AGPL-3.0-only"})


if __name__ == "__main__":
    main()
