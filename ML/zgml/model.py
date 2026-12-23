"""The network of ZYGOTE GATE (docs/NEURAL_DESIGN.md). It does not make sound: it sets the thresholds of a bank of gates.

A gate with a soft knee is a logistic function of the level: sigmoid(slope (level - threshold)). For a voice of power S over a noise of power
N the share of the voice, S / (S + N), is the same function of ln(S / N). So the network answers, per band, in the terms of a gate: where the
threshold lies (relative to the levels that its trackers hold), how steep the curve is, how fast it closes. The gates themselves are signal
processing and follow the sound every 2.7 ms.

  trackers    8 envelope detectors per band with learned rise and fall times; all later stages see only differences to them
  trunk       one step every 5.3 ms: 32 band tokens + 4 for the whole spectrum, 3 blocks (blocks.py). Between the blocks the 4 tokens of the
              whole spectrum turn the channels of all bands up and down
  steering    after each block but the last: 4 more trackers per band whose speed the network controls (a noise floor that waits while
              somebody speaks)
  live heads  thresholds for 0, 1, 2, 4 hops of look-ahead (0 to 10.7 ms), all from the same step
  studio      more blocks on every second step, then the same idea per spectral line (Fine), with 10.7 or 53 ms beyond the 32 ms of its transform
  power rule  the gain is a power of the share, sigmoid(odds) ^ p with a learned p per band. p = 1 is the gain of Wiener, which gives the smallest
              error of the waveform; p = 1/2 gives the voice its level back. The odds stay what they are: an estimate of probabilities

Before training the network is a plain spectral gate: a slow noise floor, 12 dB above it the gain is one half."""
from __future__ import annotations

import math

import torch
import torch.nn as nn

from . import kernels as K
from .blocks import Block
from .front import BANDS, FS, HOP, LAGS, LINES, LONG, STEP, centre, centres, db, shares, soft

WIDE = 4                     # tokens for the whole spectrum
TOKENS = BANDS + WIDE
LIVE = (0, 1, 2, 4)          # hops of look-ahead of the live heads
NEPER = math.log(10) / 10    # one decibel of power as a natural logarithm

# STUDIO: 1536-sample window (32 ms) in a transform of 2048, one frame every 512 samples.
FINE_SIZE, FINE_WINDOW, FINE_HOP = 2048, 1536, 512
FINE_LINES = 342             # lines with their own gate (up to 8 kHz); above, the gates of the bands
AHEAD = (512, 2560)          # samples the trunk hears beyond the end of the frame it answers
AROUND = 5                   # lines on each side for the local mean


NEAR = 8                     # lines of the long spectrum that a band token sees around its own centre


def near_lines():
    """bands x NEAR: numbers of the lines (0 is the line at 47 Hz) around the centre of each band, and 1 where they exist."""
    c = torch.tensor(centres(), dtype=torch.float64)
    first = torch.round(c / (FS / LONG)).long() - 1 - NEAR // 2
    at = first[:, None] + torch.arange(NEAR)[None]
    return at.clamp(0, LINES - 1), ((at >= 0) & (at < LINES)).float()


def logit(share):
    return math.log(share / (1 - share))


def rate(seconds, step=STEP / FS):
    return logit(1 - math.exp(-step / seconds))


HALF = True                  # False: 32 bit everywhere (tests)


def narrow(x):
    """16 bit for the large tensors on the graphics card; the precision of x elsewhere."""
    return torch.float16 if HALF and x.is_cuda and x.dtype == torch.float32 else x.dtype


def lin(layer, x):
    """The layer in the precision of its input (the weights themselves stay in 32 bit)."""
    return torch.nn.functional.linear(x, layer.weight.to(x.dtype), None if layer.bias is None else layer.bias.to(x.dtype))


class _Unit(torch.autograd.Function):
    @staticmethod
    def forward(ctx, x):
        y, r = K.unit_forward(x.contiguous().view(-1, *x.shape[-2:]))
        ctx.save_for_backward(y, r)
        return y.view(x.shape)

    @staticmethod
    def backward(ctx, d):
        y, r = ctx.saved_tensors
        return K.unit_backward(torch.zeros_like(y), d.contiguous().view_as(y), y, r).view(d.shape)


def unit(x):
    return _Unit.apply(x) if x.is_cuda and x.dtype != torch.float64 else K.unit_plain(x)


class Fine(nn.Module):
    """The gates of the spectral lines. The same small network for every line; what it knows about its surroundings comes from the trunk.

    y = G x + 4 q (1 - q) sum_(3 frames x 3 lines) c x, with the share q and the gain G = q^p: the short filter restores what a gain cannot, and
    vanishes where the gate is open or closed, so that a clean voice passes untouched."""
    TRACKS, CONTEXT, INNER = 4, 12, 32

    def __init__(self, channels):
        super().__init__()
        k = self.TRACKS
        self.steer = nn.Linear(channels, k)
        self.context = nn.Linear(channels, self.CONTEXT)
        step = FINE_HOP / FS
        self.g = nn.Parameter(torch.tensor([rate(0.4, step), rate(1.5, step), rate(0.1, step), rate(0.6, step)]).repeat(BANDS, 1))
        self.kappa = nn.Parameter(torch.tensor([-0.5, -0.5, 0.4, 0.0]).repeat(BANDS, 1))
        self.f1 = nn.Linear(k + 6 + self.CONTEXT, self.INNER)
        self.f2 = nn.Linear(self.INNER, self.INNER)
        self.f3 = nn.Linear(self.INNER, 1 + 18)
        nn.init.zeros_(self.steer.weight), nn.init.zeros_(self.steer.bias)
        nn.init.zeros_(self.f3.weight), nn.init.zeros_(self.f3.bias)
        # At the start the correction of a line is its own level over its slow floor, against that of the band.
        s = shares(FINE_SIZE).float()
        self.register_buffer("spread", s.T, persistent=False)                       # bands x all lines
        self.register_buffer("window", torch.sin(math.pi * (torch.arange(FINE_WINDOW) + 0.5) / FINE_WINDOW), persistent=False)
        g = shares(FINE_SIZE).clone()
        g[0] = 0
        w2 = float((torch.sin(math.pi * (torch.arange(FINE_WINDOW, dtype=torch.float64) + 0.5) / FINE_WINDOW) ** 2).sum())
        self.power = 2.0 / (FINE_SIZE * w2)
        self.register_buffer("gather", (g * self.power).float(), persistent=False)  # all lines x bands

    def transform(self, x):
        """batch x samples -> batch x frames x lines (complex); frame j holds the samples from 512 j on."""
        return torch.fft.rfft(x.unfold(-1, FINE_WINDOW, FINE_HOP) * self.window, FINE_SIZE)

    def forward(self, X, tokens, band, power, floor=None):
        """X: batch x (frames + 2) x lines, complex (one frame more on each side); tokens: frames x batch x bands x channels;
        band: log-odds of the bands, frames x batch x bands; power: exponent per band; floor: gain of a closed gate, per scene (none: 0).
        Returns log-odds per line, and the output spectrum."""
        n = FINE_LINES
        low = X[..., : n + AROUND]
        L = db((low.real ** 2 + low.imag ** 2) * self.power).transpose(0, 1)             # time first
        now = L[1:-1]
        s = self.spread[:, :n]
        g = (lin(self.steer, tokens).to(L.dtype) + self.g).transpose(2, 3) @ s                      # frames x batch x tracks x lines
        h = K.tracks(g.transpose(2, 3), now[..., :n].contiguous(), (self.kappa.T @ s).T, young=K.YOUNG * STEP // FINE_HOP)
        c = torch.nn.functional.pad(torch.cat([now[..., :1].expand(*now.shape[:-1], AROUND), now], -1).cumsum(-1), (1, 0))
        mean = (c[..., 2 * AROUND + 1:] - c[..., :-2 * AROUND - 1]) / (2 * AROUND + 1)
        m = now[..., :n]
        side = torch.cat([now[..., :1], now[..., : n - 1]], -1)
        d = torch.stack([L[:-2, :, :n] - m, L[2:, :, :n] - m, side - m, now[..., 1: n + 1] - m, m - mean], -1)          # (nothing here has a gradient)
        about, above = (band @ self.spread).split((n, self.spread.shape[1] - n), -1)
        f = torch.cat([soft(m[..., None] - h), soft(d), (about / 4)[..., None], (lin(self.context, tokens).to(L.dtype).transpose(2, 3) @ s).transpose(2, 3)], -1).to(narrow(L))
        more_, w = lin(self.f3, torch.relu(lin(self.f2, torch.relu(lin(self.f1, f))))).to(L.dtype).split((1, 18), -1)
        odds = torch.cat([about + 4 * more_[..., 0], above], -1).transpose(0, 1)
        q = torch.sigmoid(odds[..., :n])
        G = torch.exp(torch.nn.functional.logsigmoid(odds) * (power @ self.spread))
        more = 4 * q * (1 - q)
        if floor is not None:                                                       # floor x + (1 - floor) (what the network makes of x)
            f = floor[:, None, None]
            G, more = f + (1 - f) * G, (1 - f) * more
        w = torch.view_as_complex(torch.tanh(w.transpose(0, 1)).unflatten(-1, (9, 2)).contiguous())
        around = torch.nn.functional.pad(X[..., : n + 1], (1, 0)).unfold(1, 3, 1).unfold(2, 3, 1).flatten(3)                        # number 3 x frame + line of the neighbours
        t = more * (w * around).sum(-1)
        return odds.transpose(0, 1), X[:, 1:-1] * G + torch.nn.functional.pad(t, (0, X.shape[-1] - n))


class Gate(nn.Module):
    TRACKS, STEERED = 8, 4

    def __init__(self, channels=64, blocks=3, across=72, inner=0, studio=0, volume=True, near=True, late=0, early=True):
        """inner: 0 means twice the channels. studio: blocks for STUDIO alone, on every second step. volume: the whole-spectrum tokens scale the
        channels between the blocks. near: every band sees the spectral lines around its centre. late: steps between the last sound the
        thresholds of LIVE know and their use (1 lets the plug-in spread its work evenly). early: training also judges the gates that
        could be read after every block; the plug-in does not contain them."""
        super().__init__()
        inner = inner or 2 * channels
        self.config = dict(channels=channels, blocks=blocks, across=across, inner=inner, studio=studio, volume=volume, near=near, late=late, early=early)
        C, k = channels, self.TRACKS
        #                      averages: fast, middle, slow   peaks: fast, slow     floors: fast, slow, very slow
        g = torch.tensor([rate(0.02), rate(0.2), rate(2.0), rate(0.15), rate(3.0), rate(0.3), rate(1.5), rate(6.0)])
        s = torch.tensor([0.0, 0.0, 0.0, 0.4, 0.4, -0.5, -0.5, -0.5])
        self.g, self.kappa = nn.Parameter(g.repeat(BANDS + 1, 1)), nn.Parameter(s.repeat(BANDS + 1, 1))  # the last row: the whole spectrum
        self.enter = nn.Linear(k + 3, C, bias=False)
        self.place = nn.Parameter(0.3 * torch.randn(TOKENS, C))
        if near:
            self.near = nn.Parameter(torch.zeros(BANDS, NEAR, C))
            at, there = near_lines()
            self.register_buffer("near_at", at, persistent=False), self.register_buffer("near_there", there, persistent=False)
        self.side1, self.side2 = nn.Linear(LINES + LAGS + k + 1, 64), nn.Linear(64, WIDE * C)
        self.blocks = nn.ModuleList([Block(C, TOKENS, across, inner, STEP / FS) for _ in range(blocks)] + [Block(C, TOKENS, across, inner, 2 * STEP / FS) for _ in range(studio)])
        self.depth, self.studio_blocks = blocks, studio
        if volume:
            self.volume = nn.ModuleList(nn.Linear(WIDE * C, C) for _ in range(blocks + studio - 1))
            self.scale = nn.ParameterList(nn.Parameter(torch.ones(BANDS, C)) for _ in range(blocks + studio - 1))
            self.shift = nn.ParameterList(nn.Parameter(torch.zeros(BANDS, C)) for _ in range(blocks + studio - 1))
            for m in self.volume:
                nn.init.zeros_(m.weight), nn.init.zeros_(m.bias)
        n = self.STEERED
        self.steer = nn.ModuleList(nn.Linear(C, n, bias=False) for _ in range(blocks - 1))
        self.back = nn.ModuleList(nn.Linear(n, C, bias=False) for _ in range(blocks - 1))
        self.sg = nn.ParameterList(nn.Parameter(torch.tensor([rate(0.4), rate(1.5), rate(0.1), rate(0.6)]).repeat(BANDS, 1)) for _ in range(blocks - 1))
        self.sk = nn.ParameterList(nn.Parameter(torch.tensor([-0.5, -0.5, 0.4, 0.0]).repeat(BANDS, 1)) for _ in range(blocks - 1))
        for m in self.steer:
            nn.init.normal_(m.weight, 0, 0.02)
        # heads: shares of the trackers in the reference level, then (shift, slope, release) for each look-ahead
        r = k + n * (blocks - 1)
        self.references = r
        self.live, self.live0 = nn.Linear(C, r + 3 * len(LIVE), bias=False), nn.Parameter(torch.zeros(BANDS, r + 3 * len(LIVE)))
        self.studio, self.studio0 = nn.Linear(C, r + 2 * len(AHEAD), bias=False), nn.Parameter(torch.zeros(BANDS, r + 2 * len(AHEAD)))
        with torch.no_grad():
            for w in (self.live.weight, self.studio.weight):
                w.zero_()
            for p in (self.live0, self.studio0):
                p[:, 6] = 4.0                                                      # the slow floor
            i, j = r, r + len(LIVE)
            self.live0[:, i:j] = -12 * NEPER
            self.live0[:, j + len(LIVE):] = rate(0.05, HOP / FS)
            self.studio0[:, r: r + len(AHEAD)] = -12 * NEPER
        self.fall = nn.Parameter(torch.full((BANDS * len(LIVE), 1), 0.8))           # the gates open faster than they close
        self.power = nn.Parameter(torch.zeros(BANDS, len(LIVE) + 1))                 # ln(2 p): exponents of the live gates, and of STUDIO
        if early:                                                                    # reference shares, shift, slope after every block but the last
            self.early = nn.ModuleList(nn.Linear(C, k + n * i + 2) for i in range(blocks - 1))
            for m in self.early:
                nn.init.zeros_(m.weight), nn.init.zeros_(m.bias)
                with torch.no_grad():
                    m.bias[6], m.bias[-2] = 4.0, -12 * NEPER
        self.presence = nn.Linear(WIDE * C, 2)                                      # voice, breath
        self.fine = Fine(C)
        late = torch.tensor([[max(0, d - 1 - c) for d in LIVE] for c in centre()])                  # bands x look-aheads
        self.register_buffer("late", late, persistent=False)

    def exponents(self):
        """bands x (look-aheads + 1): the powers that turn the share of the voice into a gain; the last column belongs to STUDIO."""
        return 0.5 * torch.exp(torch.clamp(self.power, -1.5, 1.2))

    def exponent(self, i):
        """Those of one output; i: number of a look-ahead, -1: STUDIO."""
        return self.exponents()[:, i]

    def turned(self, i, x, wide, more=0.0):
        """Between two blocks: `more` is added to the bands, the whole-spectrum tokens (wide, at unit power) set the volume of every channel, and
        every band has a gain and an offset of its own. Always a new tensor: the next block works in place."""
        bands, whole = x.split((BANDS, WIDE), 2)
        bands = bands + more
        if self.config["volume"]:
            w = 2 * torch.sigmoid(lin(self.volume[i], wide.flatten(2)))
            bands = bands * (w[:, :, None] * self.scale[i].to(x.dtype)) + self.shift[i].to(x.dtype)
        return torch.cat([bands, whole], 2)

    def trunk(self, heard, early=None):
        """Everything that is common to all outputs: tokens (steps x batch x TOKENS x C), those of STUDIO (every second step), and the levels of
        all trackers of the bands. early: a list that receives the log-odds of the bands (steps x batch x bands) after every block but the last."""
        level, total, side, fast = heard["level"], heard["total"], heard["side"], heard["quick"]
        T, B = total.shape
        n = narrow(level)
        h = K.tracks(self.g, torch.cat([level, total[..., None]], 2), self.kappa, young=K.YOUNG)
        d = soft(torch.cat([level, total[..., None]], 2)[..., None] - h)
        # the two hops of this step (the newest one, and the one before it) against the long window, and the band against the whole
        own = torch.stack([fast[1::2] - level, fast[:-1:2] - level, level - total[..., None]], -1)
        x = lin(self.enter, torch.cat([d[:, :, :BANDS], soft(own)], -1).to(n))
        if self.config["near"]:
            lines = (side[..., :LINES][..., self.near_at] * self.near_there).to(n)                       # steps x batch x bands x NEAR
            x = x + torch.einsum("tbfl,flc->tbfc", lines, self.near.to(n))
        rise = soft(total - torch.cat([total[:1], total[:-1]]))
        wide = lin(self.side2, torch.relu(lin(self.side1, torch.cat([side, d[:, :, BANDS], rise[..., None]], -1).to(n))))
        x = torch.cat([x, wide.view(T, B, WIDE, -1)], 2) + self.place.to(n)
        refs = [h[:, :, :BANDS]]
        for i in range(self.depth):
            x = self.blocks[i](x)
            y = unit(x)                                                                                    # whoever reads the stream sees it at unit power
            if i < self.depth - 1:
                own, wide = y.split((BANDS, WIDE), 2)
                if early is not None and self.config["early"]:
                    r = torch.cat(refs, -1)
                    o, shift, slope = lin(self.early[i], own).float().split((r.shape[-1], 1, 1), -1)
                    early.append(shift[..., 0] + NEPER * 1.15 * torch.exp(torch.clamp(slope[..., 0], -3, 3)) * (level - (torch.softmax(o, -1) * r).sum(-1)))
                t = K.tracks(lin(self.steer[i], own).to(level.dtype) + self.sg[i], level, self.sk[i], young=K.YOUNG)
                refs.append(t)
                x = self.turned(i, x, wide, lin(self.back[i], soft(level[..., None] - t).to(n)))
        z, u = x[::2], y[::2]
        for i in range(self.depth, self.depth + self.studio_blocks):
            z = self.blocks[i](self.turned(i - 1, z, u[:, :, BANDS:]))
            u = unit(z)
        return y, u, torch.cat(refs, -1)

    def head(self, layer, bias, y, refs, options):
        """reference level, and the remaining outputs split by option."""
        o = layer(y[:, :, :BANDS].to(layer.weight.dtype)) + bias
        r = self.references
        shares_, o = o.split((r, o.shape[-1] - r), -1)
        return (torch.softmax(shares_, -1) * refs).sum(-1), o.unflatten(-1, (-1, options))

    def live_odds(self, y, refs, fast):
        """Log-odds of the gates at every hop: hops x batch x bands x look-aheads. Entry m belongs to hop m + 1 of `fast`; with d hops of
        look-ahead it is the gain of the sound d - 1 hops before that (d = 0: of the next hop, which nobody has heard yet)."""
        n = len(LIVE)
        level, o = self.head(self.live, self.live0, y, refs, n)
        if self.config["late"]:                                                    # the thresholds are those of an earlier step, the sound is the newest
            k = self.config["late"]
            level, o = torch.cat([level[:1].expand(k, -1, -1), level[:-k]]), torch.cat([o[:1].expand(k, -1, -1, -1, -1), o[:-k]])
        level = level.repeat_interleave(2, 0)
        shift, slope, release = (v.repeat_interleave(2, 0) for v in o.unbind(-2))
        m = level.shape[0]
        slope = NEPER * 1.15 * torch.exp(torch.clamp(slope, -3, 3))
        past = torch.nn.functional.pad(fast.permute(1, 2, 0), (4, 0), mode="replicate").permute(2, 0, 1)
        at = torch.arange(1, m + 1, device=fast.device)[:, None, None] + 4 - self.late[None]                      # hops x bands x look-aheads
        band = torch.arange(BANDS, device=fast.device)[None, :, None]
        sound = past.permute(0, 2, 1)[at, band.expand_as(at)].permute(0, 3, 1, 2)                                     # hops x batch x bands x n
        odds = shift + slope * (sound - level[..., None])
        B = odds.shape[1]
        return K.tracks(release.reshape(m, B, -1, 1), odds.reshape(m, B, -1), self.fall, K.FALL).view(m, B, BANDS, n)

    def studio_odds(self, y, refs, X, option):
        """Log-odds of the bands for the frames X (batch x frames x lines) of the fine transform; y and refs at the steps that answer them."""
        level, o = self.head(self.studio, self.studio0, y, refs, len(AHEAD))
        band = db((X.real ** 2 + X.imag ** 2) @ self.fine.gather).transpose(0, 1)
        slope = NEPER * 1.15 * torch.exp(torch.clamp(o[..., 1, option], -3, 3))
        return o[..., 0, option] + slope * (band - level)

    def voice(self, y):
        return lin(self.presence, y[:, :, BANDS:].flatten(2).to(self.presence.weight.dtype))


def fine_plan(steps, option):
    """Frames of the fine transform that a scene of so many steps allows, and the trunk step that answers each of them. The transform starts
    at sample 128 of what the front end hears; frame j ends at 128 + 512 j + 1536 and is answered AHEAD samples later."""
    first = 2 + AHEAD[option] // STEP
    frames = (steps - 1 - first) // 2            # frames 1 .. frames have a neighbour on both sides
    return frames, first + 2 * torch.arange(1, frames + 1)

def count(net):
    return sum(p.numel() for p in net.parameters())
