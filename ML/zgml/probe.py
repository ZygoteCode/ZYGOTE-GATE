"""Holes in what a network knows. Averages over an exam hide them; these sounds ask one question each.      (run inside ML/, needs the card for seconds)

    python -m zgml.probe gate "pilot 64"        one column per network of ML/runs

  noises    computed sounds that nobody sings: beeps, a metronome, a telephone, sirens, motors that start. They have to go down
  voices    computed voices without a word: held notes, a soft 'oo', a closed mouth. A network without much training lets them all pass; a trained one may
            take them for machines, and it is right: no singer is that regular. Whether singers suffer is decided by the next part
  recorded  four singers of VocalSet that no training has heard: as they are, with the mouth closed to various degrees, far above the usual pitch. They
            have to stay. Without the rumble of the recordings, or its removal (which is welcome) counts as lost voice
  kinds     recorded speech, computed whispers, real whispers, real shouts and laughter with the same noises under them: how much clear voice is cut?
            If a real kind is cut far more than its computed likeness, the likeness is wrong, and more training makes it worse

The first networks of version 2 let every beep pass, took a hummed melody for a motor, and cut 22 % of real whispers but 6 % of computed ones
(docs/DEVELOPMENT_LOG.md, 24 December 2026). The first real training took the computed held notes for beeps and lost 0.01 dB of real ones (27 December)."""
from __future__ import annotations

import json
import math
import sys

import numpy as np
import torch
import torch.nn.functional as F

from . import model as M
from .exam import EXAM, MOCK, SETS, loud, read
from .front import BANDS, FS, HOP, LONG, STEP, Front
from .judge import centre, measures
from .scenes import Scenes, loudness, without_rumble
from .train import MEMORY, RUNS

N, DEV = LONG + int(9.0 * FS / STEP) * STEP, "cuda"


def load(name):
    s = torch.load(RUNS / name / "best.pt", map_location=DEV, weights_only=True)
    net = M.Gate(**s["config"]).to(DEV)
    net.load_state_dict(s["shown"])
    return net


class Sounds:
    def __init__(self, seed=1):
        self.t = torch.arange(N, device=DEV, dtype=torch.float64) / FS
        self.g = torch.Generator(DEV).manual_seed(seed)

    def phase(self, f):
        return 2 * math.pi * torch.cumsum(torch.as_tensor(f, device=DEV, dtype=torch.float64).expand(N) / FS, 0)

    def pulses(self, period, long, edge=0.003, start=1.5):
        w = (self.t - start) % period
        return torch.clamp(w / edge, 0, 1) * torch.clamp((long - w) / edge, 0, 1) * (self.t > start)

    def span(self, a=1.5, b=8.5, rise=0.06):
        return torch.clamp((self.t - a) / rise, 0, 1) * torch.clamp((b - self.t) / 0.12, 0, 1)

    def stack(self, p, slope, count, f0):
        return sum(torch.sin(h * p) * h ** -slope for h in range(1, count + 1) if h * f0 < 16000)

    def vowel(self, p, f0):
        y = 0
        for h in range(1, int(12000 / f0) + 1):
            a = sum(w / (1 + ((h * f0 - m) / b) ** 2) for m, b, w in ((600, 90, 1.0), (1100, 110, 0.6), (2500, 160, 0.25), (3300, 200, 0.15)))
            y = y + (a / h ** 0.6 + 0.01 / h) * torch.sin(h * p)
        return y

    def sway(self, share):
        v = torch.randn(1, 1, N // 480 + 2, device=DEV, generator=self.g, dtype=torch.float64)
        return 1 + share * F.interpolate(v, N, mode="linear", align_corners=True)[0, 0]

    def vibrato(self, cents):
        return 2 ** (cents / 1200 * torch.sin(2 * math.pi * 5.5 * self.t)) * self.sway(0.002)

    def noises(self):
        t, p, sine = self.t, self.phase, lambda f: torch.sin(self.phase(f))
        return {"beep 1 kHz": sine(1000.0) * self.pulses(0.6, 0.3), "beep 2.8 kHz": sine(2765.0) * self.pulses(0.6, 0.4), "metronome 1.5 kHz": sine(1500.0) * self.pulses(0.5, 0.025, 0.001),
                "telephone, two tones": (sine(770.0) + sine(1336.0)) * self.pulses(0.4, 0.2), "melody of a telephone": self.stack(p(440 * 2 ** (torch.floor(t / 0.25) * 5 % 12 / 12)), 1.0, 9, 880) * self.pulses(0.25, 0.22),
                "siren": sine(900 + 300 * torch.sin(2 * math.pi * 0.4 * t)) * self.span(), "motor starts, 118 Hz": self.stack(p(118.0), 0.8, 24, 118) * self.span(2.0, 7.0, 0.02), "whine starts, 640 Hz": self.stack(p(640.0), 1.2, 6, 640) * self.span(2.0, 7.0, 0.02)}

    def voices(self):
        d = {f"held note {f} Hz": self.vowel(self.phase(f * self.sway(0.002)), f) * self.span() * self.sway(0.05) for f in (100, 180, 300, 520, 880)}
        d["held note 300 Hz, vibrato"] = self.vowel(self.phase(300 * self.vibrato(40)), 300) * self.span()
        d.update({f"soft 'oo' {f} Hz": self.stack(self.phase(f * self.vibrato(15)), 3.0, 4, f) * self.span(rise=0.1) * self.sway(0.06) for f in (400, 800)})
        d.update({f"closed mouth {f} Hz": self.stack(self.phase(f * self.vibrato(12)), 2.0, 8, f) * self.span(rise=0.08) * self.sway(0.06) for f in (150, 280)})
        return d


def energies(net, front, x):
    """Energy per hop, sound and band behind and before the gates: LIVE 2.7 ms (hops of 128), STUDIO (512)."""
    T = (x.shape[1] - LONG) // STEP
    c, i = torch.tensor(centre(), device=DEV), torch.arange(2, 2 * T - 3, device=DEV)
    heard = front.listen(x)
    E = front.fast(front.spectra(x)).transpose(0, 1)
    y, z, refs = net.trunk(heard)
    odds, at = net.live_odds(y, refs, heard["quick"]), i[:, None] + c[None]
    e = E.permute(0, 2, 1)[at, torch.arange(BANDS, device=DEV)[None].expand_as(at)].transpose(1, 2)
    g = torch.exp(2 * net.exponent(2) * F.logsigmoid(odds[i][..., 2]))
    J, step = M.fine_plan(T, 0)
    step, X = step.to(DEV), net.fine.transform(x[:, 128:])[:, : J + 2]
    es = ((X[:, 1:-1].abs() ** 2) @ net.fine.gather).transpose(0, 1)
    gs = torch.exp(2 * net.exponent(-1) * F.logsigmoid(net.studio_odds(z[step // 2], refs[step], X[:, 1:-1], 0)))
    return (g, e), (gs, es)


def gains(net, front, x):
    """dB that the energy of every sound loses in LIVE 2.7 ms and in STUDIO; the same between 6 and 8.2 s."""
    (g, e), (gs, es) = energies(net, front, x)
    db = lambda g, e: 10 * torch.log10((g * e).sum((0, 2)) / e.sum((0, 2)))
    late = lambda v, hop: v[int(6.0 * FS / hop): int(8.2 * FS / hop)]
    return torch.stack([db(g, e), db(gs, es), db(late(g, HOP), late(e, HOP)), db(late(gs, 512), late(es, 512))])


def recorded():
    """Scales, arpeggios and long notes of singers that no training has heard, without rumble; breaths and lips alone are left out."""
    from scipy.signal import butter, resample_poly, sosfiltfilt
    high, root = butter(4, 75, "high", fs=FS, output="sos"), SETS / "VocalSet" / "extracted" / "FULL"
    level = lambda v: v / (loud(v) + 1e-9) * 0.05
    files = [p for s in ("female1", "female2", "male1", "male2") for k in ("scales", "arpeggios", "long_tones") for p in sorted((root / s / k).rglob("*.wav"))[::18] if p.parent.name not in ("inhaled", "lip_trill")]
    one = [level(sosfiltfilt(high, read(p)).astype(np.float64)) for p in files]
    x, women = np.concatenate(one), np.concatenate([v for v, p in zip(one, files) if "female" in str(p)])

    def closed(x, corner, power, floor):
        f = np.fft.rfftfreq(len(x), 1 / FS)
        return np.fft.irfft(np.fft.rfft(x) * ((1 + (f / corner) ** 2) ** -power + 10 ** (floor / 20)), len(x))
    # the m of speech and of songs, measured in PTDB and VocalSet: 0.7-1.5 kHz lie 26 to 34 dB under 100-500 Hz, 3-6 kHz 35 to 42 dB
    octave, more = resample_poly(women, 1, 2), resample_poly(women, 1, 3)
    return {"as they are": x, "mouth closed as in an m": closed(x, 350, 1.5, -22), "darker": closed(x, 350, 1.5, -30), "far darker than any m": closed(x, 300, 1.5, -48), "women, an octave higher": octave,
            "women, an octave and a half higher": more, "   and nearly one partial": closed(more, 1800, 1.5, -40)}


def lost(nets, front, x):
    """Per network, LIVE and STUDIO: dB of the whole, share of the half seconds that lose more than 3 and 10 dB (those within 30 dB of the loud ones)."""
    ahead, n = LONG + int(1.5 * FS), LONG + int(12.0 * FS / STEP) * STEP
    b = torch.zeros(-(-len(x) // (n - ahead)), n, device=DEV)
    for k, row in enumerate(b):
        v = torch.from_numpy(x[k * (n - ahead): (k + 1) * (n - ahead)]).float()
        row[ahead: ahead + len(v)] = v.to(DEV)
    b = b / loud(x) * 0.05 + 1e-5 * torch.randn(b.shape, device=DEV, generator=torch.Generator(DEV).manual_seed(3))
    rows = []
    for net in nets:
        parts = [energies(net, front, b[k: k + 4]) for k in range(0, len(b), 4)]
        for mode, hop in ((0, HOP), (1, 512)):
            w = round(0.5 * FS / hop)
            half = lambda v: v[: len(v) // w * w].sum(2).unflatten(0, (-1, w)).sum(1).flatten()
            after, before = (torch.cat([half(f(*p[mode])) for p in parts]) for f in (lambda g, e: g * e, lambda g, e: e))
            on = before > 1e-3 * before.sort().values[int(0.9 * len(before))]
            db = 10 * torch.log10(after / before)[on]
            rows += [10 * float(torch.log10(after[on].sum() / before[on].sum())), 100 * float((db < -3).float().mean()), 100 * float((db < -10).float().mean())]
    return rows


def kinds(seconds=16.0, count=16):
    """Voices without noise, and noises: always the same ones."""
    n = LONG + int(seconds * FS / STEP) * STEP
    S = Scenes("valid", DEV, 5, small=True)
    t = torch.arange(n, device=DEV) / FS
    hole = (1 - torch.clamp((t - 9.0) / 0.03, 0, 1) * torch.clamp((11.0 - t) / 0.03, 0, 1)) * (t > 1.0)
    speech = S.speech.varied(count, n, S.g)
    speech = speech / loudness(speech) * 0.05

    def real(kind):
        out = []
        for folder in (MOCK, EXAM):
            v = np.load(folder / "voice.npy", mmap_mode="r")
            out += [np.array(v[i][:n]) for i, r in enumerate(json.loads((folder / "scenes.json").read_text(encoding="utf-8"))) if r["voice"] == kind]
        return torch.from_numpy(np.stack(out[:count])).to(DEV)
    voices = {"speech": speech * hole, "computed whispers": S.whispered(speech) * hole, "real whispers": real("whisper"), "real shouts, laughter": real("calls")}
    return {k: v / loudness(without_rumble(v)) * 0.05 for k, v in voices.items()}, torch.cat([S.noises(8, n) for _ in range(count // 8)])


@torch.no_grad()
def main(names):
    torch.cuda.set_per_process_memory_fraction(MEMORY)
    front, nets, sounds = Front(DEV), [load(n) for n in names], Sounds()
    print(f"{'dB lost: LIVE 2.7 ms, STUDIO; the same after 4.5 s':50s}" + "".join(f"{n[:28]:>30s}" for n in names))
    for wish, some in (("away", sounds.noises()), ("stays", sounds.voices())):
        x = torch.stack([(v / v.abs().max() * 0.1).float() for v in some.values()])
        x = x + 1e-4 * torch.randn(x.shape, device=DEV, generator=torch.Generator(DEV).manual_seed(3))
        r = [torch.cat([gains(net, front, x[k: k + 4]) for k in range(0, len(x), 4)], 1) for net in nets]
        for m, label in enumerate(some):
            print(f"{wish:6s} {label:43s}" + "".join("   " + " ".join(f"{float(v):6.1f}" for v in q[:, m]) for q in r))
    print(f"\n{'recorded singers: dB lost, % of half seconds that lose more than 3 and 10 dB; LIVE, STUDIO':50s}")
    for label, x in recorded().items():
        r = lost(nets, front, x)
        print(f"stays  {label:43s}" + "".join("   " + " ".join(f"{v:6.2f}" if j % 3 == 0 else f"{v:5.1f}" for j, v in enumerate(r[6 * k: 6 * k + 6])) for k in range(len(nets))), flush=True)
    voices, noise = kinds()
    print(f"\n{'clear voice that is cut, %: LIVE 2.7 ms, STUDIO; beginnings, dB: LIVE, STUDIO':50s}")
    for ratio in (21, 12):
        for k, v in voices.items():
            z, row = noise[: len(v)] * 0.05 * 10 ** (-ratio / 20), []
            for net in nets:
                m = torch.cat([measures(front, net, v[i: i + 4] + z[i: i + 4], v[i: i + 4], skip=2.0).cpu() for i in range(0, len(v) - 3, 4)], 1).nanmean(1)
                row.append(f"   {m[2 - 1, 2]:6.1f} {m[-1, 2]:6.1f} {m[2 - 1, 3]:6.1f} {m[-1, 3]:6.1f}")
            print(f"noise {ratio:2d} dB under it, {k:26s}" + "".join(row))


if __name__ == "__main__":
    main(sys.argv[1:] or ["gate"])
