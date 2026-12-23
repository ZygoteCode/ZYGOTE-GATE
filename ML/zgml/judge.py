"""What a good gate is, as a number (docs/NEURAL_DESIGN.md, section 7).

  gates     every gate answers a question about odds: how much of this band is voice? The logistic loss is a proper score for it. Every band
            and moment counts with its loudness (power 0.3), those in the pauses at least a quarter, and voice that is taken away 1.42 times
            as much as noise that stays (ITU-T P.835 ratings: 0.644 against 0.452); the odds therefore settle ln 1.42 = 1.5 dB on the side of
            the voice.
  sound     the spectrum of what comes out, compressed with exponent 0.3 (Braun and Tashev 2021), missing voice counted twice
            (Eskimez et al. 2022), behind the real filters: LIVE without delay on magnitudes only, because its filter must shift phases;
            LIVE with delay and STUDIO also in phase. This loss wants the voice at its level, sqrt(S / (S + N)), the first one wants the
            probability S / (S + N): the power rule of the network (model.py) serves both.
  floor     what a closed gate lets through differs from scene to scene (-40 to -10 dB) and stands in the target as well: a user who sets the
            range to 15 dB gets a network that knows such sounds
  presence  is there a voice, is it a breath

Losses of odds never reach zero: even perfect odds cost something where voice and noise overlap. `report` therefore tells how far the network
has come between the plain gate it starts as (0 %) and the best odds that could be given (100 %).

No PESQ anywhere: networks trained on it score high and sound worst (de Oliveira et al. 2024)."""
from __future__ import annotations

import math

import torch
import torch.nn.functional as F

from .front import BANDS, FS, HOP, LONG, STEP, centre, centres, send
from .model import AHEAD, FINE_LINES, LIVE, fine_plan
from .scenes import loudness
from .shape import DELAYS, OPTIONS, SIZE

VOICE_COUNTS = 0.644 / 0.452
C = 0.3
TERMS = {"gates": 1.0, "live": 2.0, "studio": 0.5, "lines": 0.5, "sound": 3.0, "presence": 0.1, "early": 0.3}      # weights of the parts


def odds_loss(odds, share, weight, bound=True):
    """(loss, the smallest value it could have); without bound the second one is zero."""
    e = VOICE_COUNTS * share * F.softplus(-odds) + (1 - share) * F.softplus(odds)
    n = weight.sum().clamp(min=1e-6)
    if not bound:
        return (e * weight).sum() / n, 0.0
    with torch.no_grad():
        q = (VOICE_COUNTS * share / (VOICE_COUNTS * share + 1 - share)).clamp(1e-7, 1 - 1e-7)
        least = (-(VOICE_COUNTS * share * q.log() + (1 - share) * (1 - q).log()) * weight).sum() / n
    return (e * weight).sum() / n, least


def small(z):
    """Compressed magnitude, with a finite slope at zero."""
    return (z.real ** 2 + z.imag ** 2 + 1e-8) ** (C / 2)


def sound_loss(Y, S, phase, settle):
    """Y, S: scenes x lines x frames, normalised. phase: per scene, share of the loss that looks at the phase as well."""
    a, b = small(Y), small(S)
    d = b - a
    turn = Y / (Y.abs() + 1e-4) * a - S / (S.abs() + 1e-4) * b
    p = phase[:, None, None]
    return (((1 - p) * d ** 2 + F.relu(d) ** 2 + p * (turn.real ** 2 + turn.imag ** 2)) * settle).mean()


class Judge:
    """The gates of the look-aheads are judged on all scenes; the sound of LIVE on the first `through` of them, STUDIO on the others (both on
    all of them would not fit the memory of the card, and the trunk that they share is what learning is about)."""

    def __init__(self, front, shape, through=4):
        self.front, self.shape, self.through = front, shape, through
        self.terms = dict(TERMS)
        self.centre = torch.tensor(centre(), device=front.long.device)                                   # hops between a sound and the frame that tells about it
        self.ahead = torch.tensor(LIVE, device=front.long.device)
        self.windows = {n: torch.hann_window(n, device=front.long.device) / math.sqrt(0.375 * n) for n in (2048, 512)}

    def settle(self, frames, step):
        """The trackers begin anywhere: the first moments of a scene count less."""
        return torch.clamp(0.1 + torch.arange(frames, device=self.front.long.device) * step / 0.6, max=1.0)

    def weight(self, power, whole):
        r = power / whole.clamp(min=1e-12)
        return r.clamp(max=1e4) ** C + 0.25 * (r > 1e-7)

    def __call__(self, net, x, s, breath, rng, details=False):
        """x, s, breath: batch x (LONG + 2 T HOP). rng: numpy generator for the choices of this step. Returns the loss and its parts; with
        details also the smallest possible values of the parts and what the gates do to voice and noise."""
        front, B = self.front, x.shape[0]
        T = (x.shape[1] - LONG) // STEP
        device = x.device
        with torch.no_grad():
            heard = front.listen(x)
            Es, Ev = (front.fast(front.spectra(v)).transpose(0, 1) for v in (s, x - s))                    # hops x batch x bands
            Eb = front.fast(front.spectra(breath)).sum(-1).transpose(0, 1)
            whole = (Es + Ev).mean((0, 2), keepdim=True)
            scale = 1.0 / torch.where(loudness(s) > 1e-5, loudness(s), loudness(x))
            low = send(torch.tensor(np_choice(rng, B), dtype=x.dtype), device)                                # gain of a closed gate, per scene
        early = [] if net.config["early"] and self.terms["early"] > 0 else None
        y, z, refs = net.trunk(heard, early)
        # ---- LIVE: all look-aheads at once
        odds = net.live_odds(y, refs, heard["quick"])                                                       # entry i: hop i + 1 has been heard
        i = torch.arange(2, 2 * T - 3, device=device)
        with torch.no_grad():
            at = i[:, None, None] + 2 - self.ahead[None, None] + self.centre[None, :, None]
            band = torch.arange(BANDS, device=device)[None, :, None].expand_as(at)
            es, ev = (E.permute(0, 2, 1)[at, band].permute(0, 3, 1, 2) for E in (Es, Ev))                  # hops x batch x bands x look-aheads
            share = es / (es + ev + 1e-20)
            weight = self.weight(es + ev, whole[..., None]) * self.settle(len(i), HOP / FS)[:, None, None, None]
        live, live0 = odds_loss(odds[2: 2 * T - 3], share, weight, details)
        # ---- the gates that could be read after the first blocks, against the sound 5.3 ms ago
        first, first0 = live.new_zeros(()), live.new_zeros(())
        if early:
            t = torch.arange(1, T - 2, device=device)                                                        # step t has heard hop 2 t + 1
            with torch.no_grad():
                at1 = 2 * t[:, None] + self.centre[None]
                b1 = torch.arange(BANDS, device=device)[None].expand_as(at1)
                e1, v1 = (E.permute(0, 2, 1)[at1, b1].transpose(1, 2) for E in (Es, Ev))
                w1 = self.weight(e1 + v1, whole) * self.settle(len(t), STEP / FS)[:, None, None]
            for o in early:
                a, b = odds_loss(o[1: T - 2], e1 / (e1 + v1 + 1e-20), w1, details)
                first, first0 = first + a / len(early), first0 + b / len(early)
        # ---- the sound of some of the scenes behind the real filter, each with another look-ahead
        k = min(self.through, B)
        rest = slice(k, B) if B > k else slice(0, B)
        which = [int(v) for v in rng.integers(0, len(OPTIONS), k)]
        M = 2 * T - 3
        mean = torch.zeros(k, len(LIVE))                                                                    # which gates each scene hears: one, or the mean of two (1.3 ms)
        for j, w in enumerate(which):
            for h in OPTIONS[w][1:]:
                mean[j, h] += 0.5
        mean = send(mean, device)
        l = F.logsigmoid((odds[2: 2 + M, :k] * mean[None, :, None]).sum(-1)).transpose(0, 1) * (mean @ net.exponents()[:, : len(LIVE)].T)[:, None]
        r = low[:k, None, None]
        h = self.shape.impulse(torch.log(r + (1 - r) * torch.exp(l)), which)
        out = self.shape.apply(x[:k, 4 * HOP: 4 * HOP + SIZE - HOP + M * HOP], h)
        with torch.no_grad():
            begin = send(torch.tensor([[LONG + 4 * HOP - DELAYS[w]] for w in which]), device)
            place = begin + torch.arange(out.shape[1], device=device)
            want = s[:k].gather(1, place)
            want = want + low[:k, None] * (x[:k].gather(1, place) - want)
            phase = send(torch.tensor([0.3 if DELAYS[w] else 0.0 for w in which]), device)
        heard_live = 0.0
        for n, w in self.windows.items():
            Y, S = (torch.stft(v * scale[:k], n, n // 4, window=w, center=False, return_complex=True) for v in (out, want))
            heard_live = heard_live + 0.5 * sound_loss(Y, S, phase, self.settle(Y.shape[2], n // 4 / FS))
        # ---- STUDIO
        option = int(rng.integers(0, len(AHEAD)))
        J, step = fine_plan(T, option)                                                                       # every second step: a slice costs less than a list of indices
        first_ = int(step[0])
        with torch.no_grad():
            X, S = (net.fine.transform(v[rest, 128:])[:, : J + 2] for v in (x, s))
            Si = S[:, 1:-1]
            Vi = X[:, 1:-1] - Si
            ps, pv = (v.real ** 2 + v.imag ** 2 for v in (Si, Vi))
            settle = self.settle(J, 512 / FS)[:, None, None]
            eb, vb = ps @ net.fine.gather, pv @ net.fine.gather
            line = lambda a: a[..., 1: FINE_LINES].transpose(0, 1) * net.fine.power
        tokens = z[first_ // 2: first_ // 2 + J, rest]
        bands = net.studio_odds(tokens, refs[first_: first_ + 2 * J: 2, rest], X[:, 1:-1], option)
        lines, sound = net.fine(X, tokens[:, :, :BANDS], bands, net.exponent(-1), low[rest])
        es, ev = eb.transpose(0, 1), vb.transpose(0, 1)
        studio, studio0 = odds_loss(bands, es / (es + ev + 1e-20), self.weight(es + ev, (es + ev).mean((0, 2), keepdim=True)) * settle, details)
        es, ev = line(ps), line(pv)
        fine, fine0 = odds_loss(lines[..., 1: FINE_LINES], es / (es + ev + 1e-20), self.weight(es + ev, (es + ev).mean((0, 2), keepdim=True)) * settle, details)
        r = scale[rest][:, :, None] / math.sqrt(768)
        heard_studio = sound_loss((sound * r).transpose(1, 2), ((Si + low[rest][:, None, None] * Vi) * r).transpose(1, 2), torch.full((sound.shape[0],), 0.3, device=device), self.settle(J, 512 / FS))
        # ---- presence
        with torch.no_grad():
            e = 10 * torch.log10(Es[1::2].sum(-1) + 1e-12)
            top = e.kthvalue(max(1, int(0.95 * T)), 0).values
            there = torch.sigmoid((e - top + 38) / 2) * (top > -90)
            blown = there * (Eb[1::2] > 0.5 * Es[1::2].sum(-1)).float()
            # Only the breaths that were put in are labelled. A soft sound far from any word may be a breath of the recording: nobody knows, no judgement.
            word = F.max_pool1d((e > top - 25).float().T[:, None], 2 * 15 + 1, 1, 15)[:, 0].T
            sure = 1 - ((e < top - 12) & (e > top - 50) & (word < 0.5) & (blown < 0.1)).float()
        p = net.voice(y)
        m = self.settle(T, STEP / FS)[:, None]
        presence = ((F.binary_cross_entropy_with_logits(p[..., 0], there, reduction="none") + F.binary_cross_entropy_with_logits(p[..., 1], blown, reduction="none") * sure) * m).mean()
        parts = [live, heard_live, studio, fine, heard_studio, presence, first]
        total = sum(self.terms[n] * v for n, v in zip(TERMS, parts))
        parts = torch.stack(parts).detach()
        if not details:
            return total, parts
        with torch.no_grad():                                                                               # what the gates do to voice and noise, in decibels
            zero = live.new_zeros(())
            least = torch.stack([live0, zero, studio0, fine0, zero, zero, first0 + zero])
            j = [(torch.exp(F.logsigmoid(odds[i][..., n]) * net.exponent(n)), Es.permute(0, 2, 1)[at[..., n], band[..., n]].permute(0, 2, 1), Ev.permute(0, 2, 1)[at[..., n], band[..., n]].permute(0, 2, 1)) for n in range(len(LIVE))]
            j.append((torch.exp(F.logsigmoid(bands) * net.exponent(-1)), eb.transpose(0, 1), vb.transpose(0, 1)))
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
        return total, parts, least, torch.stack(rows)                                                       # error after, before; voice lost; noise left in the pauses


MEASURES = ("pause", "under", "cut", "begin", "end")


@torch.no_grad()
def measures(front, net, x, s, skip=5.0):
    """What the gates do to every scene, without the sound: outputs x scenes x MEASURES (the outputs are the look-aheads of LIVE, then STUDIO with the
    short one). Voice and noise are known, so their share of the output is known too: voice times gain, noise times gain. The definitions follow
    measures.py: noise left in the pauses and under the voice (dB), voice that comes out 3 dB too low (%), beginnings and ends of phrases (dB)."""
    T = (x.shape[1] - LONG) // STEP
    heard = front.listen(x)
    Es, Ev = (front.fast(front.spectra(v)).transpose(0, 1) for v in (s, x - s))
    y, z, refs = net.trunk(heard)
    odds = net.live_odds(y, refs, heard["quick"])
    c = torch.tensor(centre(), device=x.device)
    outs, i = [], torch.arange(2, 2 * T - 3, device=x.device)
    for n, d in enumerate(LIVE):
        at = (i[:, None] + 2 - d + c[None])
        b = torch.arange(BANDS, device=x.device)[None].expand_as(at)
        es, ev = (E.permute(0, 2, 1)[at, b].transpose(1, 2) for E in (Es, Ev))
        outs.append((torch.exp(2 * net.exponent(n) * F.logsigmoid(odds[i][..., n])), es, ev, HOP))
    J, step = fine_plan(T, 0)
    step = step.to(x.device)
    X, S = (net.fine.transform(v[:, 128:])[:, : J + 2] for v in (x, s))
    es, ev = (((v.real ** 2 + v.imag ** 2) @ net.fine.gather).transpose(0, 1) for v in (S[:, 1:-1], (X - S)[:, 1:-1]))
    o = net.studio_odds(z[step // 2], refs[step], X[:, 1:-1], 0)
    outs.append((torch.exp(2 * net.exponent(-1) * F.logsigmoid(o)), es, ev, 512))
    rows = []
    for g, es, ev, hop in outs:                                                                              # frames x scenes x bands; g: gain of the power
        k = int(skip * FS / hop)
        g, es, ev = g[k:], es[k:], ev[k:]
        e = 10 * torch.log10(es.sum(-1) + 1e-14)
        top = e.kthvalue(int(0.97 * len(e)), 0).values
        there = top > -90
        active, silent = e > top - 35, e < top - 50
        far = lambda m, before, after: F.max_pool1d(F.pad(m.float().T[:, None], (after, before)), before + after + 1, 1)[:, 0].T > 0    # m within so many frames
        t = lambda ms: max(1, round(ms * FS / 1000 / hop))
        pause = (silent & ~far(~silent, t(25), t(100))) | ~there
        q = lambda a, b, m: 10 * torch.log10((a * m).sum((0, 2)) / (b * m).sum((0, 2)).clamp(min=1e-20) + 1e-6)     # (nobody hears what lies below -60 dB)
        heard_ = torch.tensor([v >= 100 for v in centres()], device=x.device)
        nan = torch.full_like(top, float("nan"))
        some = lambda v, m, n=20: torch.where(m.sum((0, 2) if m.dim() == 3 else 0) >= n, v, nan)
        noisy = (ev > 10 * es) & active[..., None] & there[None, :, None] & heard_
        still = pause[..., None] & heard_
        clear = (es > 10 * ev) & (es > 1e-3 * es.sum(-1, keepdim=True)) & active[..., None] & there[None, :, None]
        w = es ** 0.3 * clear
        rows_ = [some(torch.where((ev * pause[..., None]).sum((0, 2)) > 1e-9 * (es + ev).sum((0, 2)), q(g * ev, ev, still), nan), pause), some(q(g * ev, ev, noisy), noisy, 50),
                 some(100 * (w * (g < 0.5)).sum((0, 2)) / w.sum((0, 2)).clamp(min=1e-9), clear, 50)]
        fresh = active & (F.pad((~active).float().T[:, None], (t(100), 0)).unfold(-1, t(100) + 1, 1)[..., :-1].amin(-1)[:, 0].T > 0)
        begin = (F.max_pool1d(F.pad(fresh.float().T[:, None], (t(40) - 1, 0)), t(40), 1)[:, 0].T > 0) & active & there
        fall = (e < top - 15) & (e > top - 45) & (F.pad((e < top - 45).float().T[:, None], (0, t(150))).unfold(-1, t(150) + 1, 1).amax(-1)[:, 0].T > 0) & there
        audible = es > 2 * ev
        for m in (begin, fall):
            m = audible & m[..., None]
            rows_.append(some(q(g * es, es, m), m, 40))
        rows.append(torch.stack(rows_, -1))
    return torch.stack(rows)


def np_choice(rng, n):
    """Half of the scenes close to -40 dB, the others to something between -36 and -10 dB."""
    return [0.01 if rng.random() < 0.5 else 10 ** (-rng.uniform(10, 36) / 20) for _ in range(n)]
