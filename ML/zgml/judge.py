"""What a good gate is, as a number (docs/NEURAL_DESIGN.md, section 7).

  gates     every gate answers a question about odds: how much of this band is voice? The logistic loss is a proper score for it: it is
            smallest at the true share. Every band and moment counts with its loudness (power 0.3), those in the pauses at least a quarter,
            and voice that is taken away 1.42 times as much as noise that stays (ITU-T P.835 ratings: 0.644 against 0.452).
  sound     the spectrum of what comes out, compressed with exponent 0.3 (Braun and Tashev 2021), missing voice counted twice
            (Eskimez et al. 2022). LIVE is judged behind its real minimum-phase filter, so on magnitudes only; STUDIO also in phase.
  presence  is there a voice, is it a breath

No PESQ anywhere: networks trained on it score high and sound worst (de Oliveira et al. 2024)."""
from __future__ import annotations

import math

import torch
import torch.nn.functional as F

from .front import BANDS, FS, HOP, LONG, STEP, quick
from .model import AHEAD, FINE_LINES, LIVE, fine_plan
from .scenes import loudness
from .shape import SIZE

VOICE_COUNTS = 0.644 / 0.452
LEAST = 0.01                 # what a closed gate lets through while the sound is judged (-40 dB)
C = 0.3


def odds_loss(odds, share, weight):
    e = VOICE_COUNTS * share * F.softplus(-odds) + (1 - share) * F.softplus(odds)
    return (e * weight).sum() / weight.sum().clamp(min=1e-6)


def small(z):
    """Compressed magnitude, with a finite slope at zero."""
    return (z.real ** 2 + z.imag ** 2 + 1e-8) ** (C / 2)


class Judge:
    """The gates of the look-aheads are judged on all scenes; the sound of LIVE on the first `through` of them, STUDIO on the others (both on
    all of them would not fit the memory of the card, and the trunk that they share is what learning is about)."""

    def __init__(self, front, shape, through=4):
        self.front, self.shape, self.through = front, shape, through
        self.centre = torch.tensor([round(2 * (1 - float(v))) for v in quick()], device=front.long.device)  # hops between a sound and the frame whose window is centred on it
        self.windows = {n: torch.hann_window(n, device=front.long.device) / math.sqrt(0.375 * n) for n in (2048, 512)}

    def settle(self, frames, step):
        """The trackers begin anywhere: the first moments of a scene count less."""
        return torch.clamp(0.1 + torch.arange(frames, device=self.front.long.device) * step / 0.6, max=1.0)

    def weight(self, power, whole):
        r = power / whole.clamp(min=1e-12)
        return r.clamp(max=1e4) ** C + 0.25 * (r > 1e-7)

    def __call__(self, net, x, s, breath, rng, details=False):
        """x, s, breath: batch x (LONG + 2 T HOP). rng: numpy generator for the choices of this step."""
        front, B = self.front, x.shape[0]
        T = (x.shape[1] - LONG) // STEP
        with torch.no_grad():
            heard = front.listen(x)
            Es, Ev = (front.fast(front.spectra(v)).transpose(0, 1) for v in (s, x - s))                    # hops x batch x bands
            Eb = front.fast(front.spectra(breath)).sum(-1).transpose(0, 1)
            whole = (Es + Ev).mean((0, 2), keepdim=True)
            scale = 1.0 / torch.where(loudness(s) > 1e-5, loudness(s), loudness(x))
        y, refs = net.trunk(heard)
        # ---- LIVE: all look-aheads at once
        odds = net.live_odds(y, refs, heard["quick"])                                                       # entry i: hop i + 1 has been heard
        i = torch.arange(2, 2 * T - 3, device=x.device)
        with torch.no_grad():
            at = i[:, None, None] + 2 - torch.tensor(LIVE, device=x.device)[None, None] + self.centre[None, :, None]
            band = torch.arange(BANDS, device=x.device)[None, :, None].expand_as(at)
            es, ev = (E.permute(0, 2, 1)[at, band].permute(0, 3, 1, 2) for E in (Es, Ev))                  # hops x batch x bands x look-aheads
            share = es / (es + ev + 1e-20)
            weight = self.weight(es + ev, whole[..., None]) * self.settle(len(i), HOP / FS)[:, None, None, None]
        live = odds_loss(odds[i], share, weight)
        # the sound of some of the scenes behind the real filter, each with another look-ahead
        k = min(self.through, B)
        rest = slice(k, B) if B > k else slice(0, B)
        which = [int(v) for v in rng.integers(0, len(LIVE), k)]
        M = 2 * T - 3
        l = torch.stack([odds[2: 2 + M, j, :, w] for j, w in enumerate(which)])                              # scenes x hops x bands
        h = self.shape.impulse(torch.log(LEAST + (1 - LEAST) * torch.sigmoid(l)))
        first = [(4 - LIVE[w]) * HOP for w in which]
        out = self.shape.apply(torch.stack([x[j, a: a + SIZE - HOP + M * HOP] for j, a in enumerate(first)]), h)
        want = torch.stack([s[j, LONG + a: LONG + a + out.shape[1]] for j, a in enumerate(first)])
        heard_live = 0.0
        for n, w in self.windows.items():
            Y, S = (torch.stft(v * scale[:k], n, n // 4, window=w, center=False, return_complex=True) for v in (out, want))
            d = small(S) - small(Y)
            heard_live = heard_live + 0.5 * ((d ** 2 + F.relu(d) ** 2) * self.settle(d.shape[2], n // 4 / FS)).mean()
        # ---- STUDIO
        option = int(rng.integers(0, len(AHEAD)))
        J, step = fine_plan(T, option)
        step = step.to(x.device)
        with torch.no_grad():
            X, S = (net.fine.transform(v[rest, 128:])[:, : J + 2] for v in (x, s))
            Si = S[:, 1:-1]
            Vi = X[:, 1:-1] - Si
            ps, pv = (v.real ** 2 + v.imag ** 2 for v in (Si, Vi))
            settle = self.settle(J, 512 / FS)[:, None, None]
            eb, vb = ps @ net.fine.gather, pv @ net.fine.gather
            line = lambda a: a[..., 1: FINE_LINES].transpose(0, 1) * net.fine.power
        tokens = y[step][:, rest]
        bands = net.studio_odds(tokens, refs[step][:, rest], X[:, 1:-1], option)
        lines, sound = net.fine(X, tokens[:, :, :BANDS], bands)
        es, ev = eb.transpose(0, 1), vb.transpose(0, 1)
        studio = odds_loss(bands, es / (es + ev + 1e-20), self.weight(es + ev, (es + ev).mean((0, 2), keepdim=True)) * settle)
        es, ev = line(ps), line(pv)
        fine = odds_loss(lines[..., 1: FINE_LINES], es / (es + ev + 1e-20), self.weight(es + ev, (es + ev).mean((0, 2), keepdim=True)) * settle)
        r = scale[rest][:, :, None] / math.sqrt(768)
        Y, S = sound * r, Si * r
        a, b = small(Y), small(S)
        d = b - a
        turn = Y / (Y.abs() + 1e-4) * a - S / (S.abs() + 1e-4) * b
        heard_studio = ((0.7 * d ** 2 + F.relu(d) ** 2 + 0.3 * (turn.real ** 2 + turn.imag ** 2)) * settle.transpose(0, 1)).mean()
        # ---- presence
        with torch.no_grad():
            e = 10 * torch.log10(Es[1::2].sum(-1) + 1e-12)
            top = e.kthvalue(max(1, int(0.95 * T)), 0).values
            there = torch.sigmoid((e - top + 38) / 2) * (top > -90)
            blown = there * (Eb[1::2] > 0.5 * Es[1::2].sum(-1)).float()
        p = net.voice(y)
        m = self.settle(T, STEP / FS)[:, None]
        presence = ((F.binary_cross_entropy_with_logits(p[..., 0], there, reduction="none") + F.binary_cross_entropy_with_logits(p[..., 1], blown, reduction="none")) * m).mean()
        parts = torch.stack([live, heard_live, studio, fine, heard_studio, presence])
        total = live + 2.0 * heard_live + 0.5 * studio + 0.5 * fine + 3.0 * heard_studio + 0.1 * presence
        if not details:
            return total, parts.detach()
        with torch.no_grad():                                                                               # what the gates do to voice and noise, in decibels
            j = [(torch.sigmoid(odds[i][..., n]), Es.permute(0, 2, 1)[at[..., n], band[..., n]].permute(0, 2, 1), Ev.permute(0, 2, 1)[at[..., n], band[..., n]].permute(0, 2, 1)) for n in range(len(LIVE))]
            j.append((torch.sigmoid(bands), eb.transpose(0, 1), vb.transpose(0, 1)))
            rows = []
            for g, es, ev in j:
                skip = g.shape[0] // 8
                g, es, ev = g[skip:], es[skip:], ev[skip:]
                quiet = es.sum(-1, keepdim=True) < 1e-6 * es.sum(-1, keepdim=True).amax(0, keepdim=True)
                q = lambda a, c: 10 * torch.log10(a.sum((0, 2)) / c.sum((0, 2)).clamp(min=1e-20) + 1e-9)
                has = es.sum((0, 2)) > 0
                left, there_is = (g ** 2 * ev * quiet).sum(), (ev * quiet).sum()                       # (a batch without a pause says nothing about pauses)
                rows.append(torch.stack([q((1 - g) ** 2 * es + g ** 2 * ev, es)[has].mean(), q(ev, es)[has].mean(), q((1 - g) ** 2 * es, es)[has].mean(),
                                         torch.where(there_is > 0, 10 * torch.log10(left / there_is.clamp(min=1e-20) + 1e-9), torch.full_like(left, float("nan")))]))
        return total, parts.detach(), torch.stack(rows)                                                     # error after, before; voice lost; noise left in the pauses
