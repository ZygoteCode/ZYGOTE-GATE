"""Training scenes, mixed on the graphics card at every step: what the network hears, the voice it should keep, the breaths in it.

A new scene every time: no pair of voice and noise comes back. What the collections lack is generated: hum, whistles, clicks, thumps, rustle,
music that leaks from headphones, babble, whispered and robot voices. (Whatever a network never heard as a voice it takes for noise; that
lesson, and several of the generators, come from ZYGOTE REPAIR.)

The processor draws all decisions (which scenes get a room, a pause, ...) and the card all signals, so that nobody has to wait for an answer
from the card. The recorded material lives in a ring in video memory; a thread refills it from the disk."""
from __future__ import annotations

import json
import math
import queue
import threading

import numpy as np
import torch

from . import synth
from .prepare import CACHE, FS, REPAIR

SLICE = 1 << 20              # 21.8 s


class Pool:
    """Pieces of recordings in video memory; every refresh() exchanges the oldest one."""

    def __init__(self, names, slices, device, seed=0, hold=6, renew=True):
        self.device, self.slices = device, slices
        self.files, self.info = [], []
        for n in names:
            folder = next((f for f in (CACHE, REPAIR / "cache") if (f / f"{n}.npy").exists()), None)
            if folder is None:
                continue
            self.files.append(np.load(folder / f"{n}.npy", mmap_mode="r"))
            info = json.loads((folder / f"{n}.json").read_text())
            self.info.append({"pool": n, "hours": round(info["hours"], 2), "files": info["files"], "source": info["source"]})
        assert self.files, f"none of {names} is prepared"
        self.rng = np.random.default_rng(seed)
        size = np.array([len(f) for f in self.files], dtype=float)
        self.share = size ** 0.7 / (size ** 0.7).sum()                       # small collections a little more often than their size
        self.data = torch.empty(slices, SLICE, dtype=torch.int16, device=device)
        for i in range(slices):
            self.data[i] = torch.from_numpy(self._piece()).to(device)
        self.turn, self.busy = 0, []
        self.free, self.ready = queue.Queue(), queue.Queue()
        self.live = renew and device.type == "cuda" and slices * SLICE < size.sum()   # (its thread keeps the pool alive to the end of the program)
        if self.live:
            for _ in range(hold):
                self.free.put(torch.empty(SLICE, dtype=torch.int16, pin_memory=True))
            threading.Thread(target=self._work, daemon=True).start()

    def _piece(self):
        f = self.files[self.rng.choice(len(self.files), p=self.share)]
        if len(f) <= SLICE:
            return np.resize(np.asarray(f), SLICE)
        a = int(self.rng.integers(0, len(f) - SLICE))
        return np.array(f[a: a + SLICE])

    def _work(self):
        while True:
            b = self.free.get()
            b.numpy()[:] = self._piece()
            self.ready.put(b)

    def refresh(self):
        while self.busy and self.busy[0][0].query():
            self.free.put(self.busy.pop(0)[1])
        if not self.live or self.ready.empty():
            return
        b = self.ready.get()
        self.data[self.turn].copy_(b, non_blocking=True)
        e = torch.cuda.Event()
        e.record()
        self.busy.append((e, b))
        self.turn = (self.turn + 1) % self.slices

    def start(self, b, length, g):
        """Random places with `length` samples of one slice behind them."""
        i = torch.randint(0, self.slices, (b, 1), device=self.device, generator=g)
        return i * SLICE + torch.randint(0, SLICE - length, (b, 1), device=self.device, generator=g)

    def cut(self, b, n, g):
        if n >= SLICE:                                       # longer than a slice: two pieces, one after the other
            return torch.cat([self.cut(b, n // 2, g), self.cut(b, n - n // 2, g)], 1)
        return self.data.view(-1)[self.start(b, n, g) + torch.arange(n, device=self.device)].float() / 32768

    def varied(self, b, n, g, share=0.6, reach=0.27, taps=8):
        """A share of the pieces runs up to a fifth faster or slower: other pitches and vocal tracts than those recorded."""
        if int(n * 2 ** reach) + 2 * taps + 2 >= SLICE:
            return torch.cat([self.varied(b, n // 2, g, share, reach, taps), self.varied(b, n - n // 2, g, share, reach, taps)], 1)
        u = torch.rand(2, b, device=self.device, generator=g)
        r = torch.where(u[0] < share, 2 ** ((2 * u[1] - 1) * reach), torch.ones(b, device=self.device))
        s = self.start(b, int(n * 2 ** reach) + 2 * taps + 2, g)[:, 0] + taps
        return synth.resample(self.data, s, r, n, taps)


def power_of_two(n):
    return 1 << math.ceil(math.log2(n))


def convolve(x, h):
    n = power_of_two(x.shape[-1] + h.shape[-1])
    return torch.fft.irfft(torch.fft.rfft(x, n) * torch.fft.rfft(h, n), n)[..., : x.shape[-1]]


def loudness(x, frame=960):
    """RMS of the active parts (within 30 dB of the loudest 20 ms), batch x 1."""
    e = x.unfold(-1, frame, frame).pow(2).mean(-1)
    on = (e > e.amax(-1, keepdim=True) * 1e-3).float()
    return ((e * on).sum(-1, keepdim=True) / on.sum(-1, keepdim=True).clamp(min=1)).sqrt().clamp(min=1e-6)


def rms(x):
    return x.pow(2).mean(-1, keepdim=True).sqrt().clamp(min=1e-6)


VOICES, SINGING = ("speech", "avid", "thorsten"), ("singing",)
NOISES = ("noise", "extra", "arca")


class Scenes:
    def __init__(self, split, device, seed=0, small=False):
        self.device = torch.device(device)
        self.g = torch.Generator(self.device).manual_seed(seed)
        self.r = np.random.default_rng(seed + 1)
        k = 8 if small or split == "valid" else 48
        pool = lambda names, n, s: Pool([f"{x}.{split}" for x in names], n, self.device, seed + s, renew=split == "train")
        self.speech, self.singing, self.noise = pool(VOICES, k, 2), pool(SINGING, k // 2, 3), pool(NOISES, k, 4)
        cache = REPAIR / "cache"
        self.breaths = torch.from_numpy(np.load(cache / "breaths.train.npy", mmap_mode="r")[:: 8 if small else 2].copy()).to(self.device)
        self.rooms = torch.from_numpy(np.load(cache / f"rooms.{split}.npy")).to(self.device)
        self.bank = torch.cat([self.responses(8) for _ in range(4 if small else 32)])        # rooms in store; some are renewed at every step
        self.turn, self.store = 0, None

    def info(self):
        return {k: getattr(self, k).info for k in ("speech", "singing", "noise")}

    def refresh(self):
        self.turn += 1
        self.speech.refresh()
        self.noise.refresh()
        if self.turn % 2:
            self.singing.refresh()
        if self.turn % 4 == 0:
            i = (self.turn // 4 * 8) % len(self.bank)
            self.bank[i: i + 8] = self.responses(8)

    # ---- chance
    def u(self, lo, hi, *shape):
        return lo + (hi - lo) * torch.rand(shape, device=self.device, generator=self.g)

    def n(self, *shape):
        return torch.randn(shape, device=self.device, generator=self.g)

    def some(self, p, b):
        """Indices of the scenes that something happens to (drawn by the processor)."""
        return torch.tensor([i for i in range(b) if self.r.random() < p], dtype=torch.long, device=self.device)

    def db(self, lo, hi, *shape):
        return 10 ** (self.u(lo, hi, *shape) / 20)

    # ---- voices
    def voice(self, b, n):
        sung = sum(self.r.random() < 0.28 for _ in range(b))
        x = torch.cat([p.varied(k, n, self.g) for p, k in ((self.speech, b - sung), (self.singing, sung)) if k])
        x = x / loudness(x) * 0.05
        x, own = self.purified(x)
        i = self.some(0.16, b)
        if len(i):  # whispering (half of them), breathy voices, robots
            robot = self.u(0, 1, len(i), 1) < 0.22
            w = self.revoiced(x[i], robot)
            x = x.index_copy(0, i, torch.where(robot | (self.u(0, 1, len(i), 1) < 0.65), w, x[i] + w * self.u(0.1, 0.8, len(i), 1)))
        breath = torch.zeros_like(x)
        i = self.some(0.45, b)
        if len(i):  # read sentences have few breaths, and a gate must treat them as a part of the voice
            breath = breath.index_copy(0, i, self.breathing(x[i]))
        i = self.some(0.06, b)
        if len(i):  # two people: both are wanted
            y = self.purified(self.speech.varied(len(i), n, self.g))[0]
            x = x.index_add(0, i, y / loudness(y) * 0.05 * self.db(-8, 1, len(i), 1))
        t = torch.arange(n, device=self.device) / FS
        i = self.some(0.55, b)
        for _ in range(2 if n > 6 * FS else 1):  # nobody speaks for a while: the scenes a gate is made for
            if len(i):
                a, long = self.u(-0.5, n / FS, len(i), 1), self.u(0.5, 4.0, len(i), 1)
                stop = 1 - torch.clamp((t - a) / 0.03, 0, 1) * torch.clamp((a + long - t) / 0.03, 0, 1)
                x, own = x.index_copy(0, i, x[i] * stop), own.index_copy(0, i, own[i] * stop)
        i = self.some(0.4, b)
        if len(i):  # phrases of different loudness
            k = max(2, round(n / FS / 1.5))
            x = x.index_copy(0, i, x[i] * 10 ** (torch.nn.functional.interpolate(self.n(len(i), 1, k) * 4, n, mode="linear", align_corners=True)[:, 0] / 20))
        x = x + breath
        i = self.some(0.05, b)
        if len(i):  # an overdriven microphone
            top = x[i].abs().amax(1, keepdim=True).clamp(min=1e-4) * self.u(0.15, 0.7, len(i), 1)
            x = x.index_copy(0, i, top * torch.tanh(x[i] / top))
        curve = self.curve(b, 5.0)
        x, own = self.zero_phase(x, curve), self.zero_phase(own, curve)
        i = self.some(0.35, b)
        if len(i):  # a room belongs to the voice: its tail must not be cut
            x = x.index_copy(0, i, convolve(x[i], self.room(len(i))))
        return x, breath, own

    def purified(self, x, size=1024, hop=256):
        """(voice without the background of its recording, that background). Studio recordings hiss too, 50 to 70 dB below the voice. Left in
        the voice it would teach the gate to stay open in the pauses. Floor of a line: the level that 15 % of the frames do not reach, but at
        least 25 dB below the loud ones (a held note has no quiet frames and is no background)."""
        w = torch.hann_window(size, device=self.device).sqrt()
        X = torch.stft(x, size, hop, window=w, center=True, return_complex=True)
        P = torch.nn.functional.avg_pool2d((X.real ** 2 + X.imag ** 2)[:, None], (3, 5), 1, (1, 2), count_include_pad=False)[:, 0]
        order = P.sort(2).values
        k = P.shape[2]
        floor = torch.minimum(order[..., int(0.15 * k)], order[..., int(0.95 * k)] * 10 ** -2.5)[..., None]
        g = (1 - 4 * floor / P.clamp(min=1e-20)).clamp(min=0).sqrt()
        y = torch.istft(X * g, size, hop, window=w, center=True, length=x.shape[1])
        return y, x - y

    def breathing(self, x):
        """Recorded breaths in the gaps between the words, 10 to 32 dB below them."""
        b, n = x.shape
        loud, length = loudness(x), self.breaths.shape[1]
        y = torch.zeros_like(x)
        if n <= length:
            return y
        e = torch.nn.functional.avg_pool1d(x[:, None] ** 2, 960, 480)
        busy = torch.nn.functional.max_pool1d((e > (0.08 * loud[:, None]) ** 2).float(), 5, 1, 2)
        gap = 1 - torch.nn.functional.interpolate(busy, n, mode="linear", align_corners=False)[:, 0]
        k = max(2, round(0.8 * n / FS))
        i = torch.randint(0, len(self.breaths), (b, k), device=self.device, generator=self.g)
        at = torch.randint(0, n - length, (b, k, 1), device=self.device, generator=self.g) + torch.arange(length, device=self.device)
        y.scatter_add_(1, at.view(b, -1), (self.breaths[i].float() * (loud * self.db(-32, -10, b, k) / (0.05 * 32768))[..., None]).view(b, -1))
        return y * gap

    def revoiced(self, x, robot):
        """The same words with another source: noise that follows the envelope of the voice in time and frequency, weaker at the bottom
        (whispering), or pulses of one pitch (robot)."""
        b, n = x.shape
        size, hop = 1024, 256
        w = torch.hann_window(size, device=self.device).sqrt()
        spec = lambda v: torch.stft(v, size, hop, window=w, center=True, return_complex=True)
        P = spec(x).abs() ** 2                                                        # batch x lines x frames
        P[:, :3] = 0
        P = (P - 4 * P.kthvalue(max(1, P.shape[2] // 10), 2, keepdim=True).values).clamp(min=0)
        wide = 2 * int(self.r.integers(5, 10)) + 1                                     # 500 to 900 Hz hide every harmonic
        E = torch.nn.functional.avg_pool1d(P.transpose(1, 2), wide, 1, wide // 2, count_include_pad=False).transpose(1, 2)
        f = torch.arange(size // 2 + 1, device=self.device)[None, :, None] * FS / size
        corner = self.u(250, 1400, b, 1, 1)
        E = torch.where(robot[:, :, None], E, E * (f / corner) ** 2 / (1 + (f / corner) ** 2))
        turns = torch.arange(n, device=self.device)[None] * self.u(70, 320, b, 1) / FS
        pulses = (turns.floor() > torch.nn.functional.pad(turns, (1, 0))[:, :-1].floor()).float()
        noise = self.n(b, n)
        N = spec(torch.where(robot, pulses / rms(pulses) + 0.1 * noise, noise)) / math.sqrt(size / 2)
        y = torch.istft(E.sqrt() * N, size, hop, window=w, center=True, length=n)
        return y / loudness(y) * loudness(x)

    # ---- filters
    def colour(self, x, spread):
        return self.zero_phase(x, self.curve(x.shape[0], spread))

    def curve(self, b, spread):
        """Random smooth equaliser: other microphones, other distances. Gains at 1025 lines."""
        size = 2048
        curve = torch.nn.functional.interpolate(self.n(b, 1, 10) * spread / 2, size // 2 + 1, mode="linear", align_corners=True)[:, 0]
        f = torch.linspace(0, 1, size // 2 + 1, device=self.device)
        p = (torch.log2(f * 1000 + 1) / math.log2(1001) * (size // 2)).long()              # the knots lie evenly on a logarithmic axis
        return 10 ** (curve[:, p] / 20)

    def zero_phase(self, x, gain):
        """Filter with the given gain at 1025 lines."""
        size = 2 * (gain.shape[-1] - 1)
        h = torch.roll(torch.fft.irfft(gain, size), size // 2, -1) * torch.hann_window(size, device=self.device)
        return convolve(torch.nn.functional.pad(x, (0, size // 2)), h)[:, size // 2:]

    def shaped(self, b, n, power):
        """Gaussian noise of unit power with the given power spectrum (a function of the frequency in Hz, batch x lines)."""
        size = power_of_two(n)
        s = torch.fft.rfft(self.n(b, size))
        f = torch.linspace(0, FS / 2, s.shape[1], device=self.device).clamp(min=5.0)
        y = torch.fft.irfft(s * torch.sqrt(power(f)), size)[:, :n]
        return y / rms(y)

    def room(self, b):
        return self.bank[torch.randint(0, len(self.bank), (b,), device=self.device, generator=self.g)]

    def responses(self, b, measured=0.45):
        """Rooms: measured ones, and synthetic ones whose highs decay faster."""
        n = self.rooms.shape[1]
        t = torch.arange(n, device=self.device) / FS
        t60, split = self.u(0.15, 1.4, b, 1), self.u(0.35, 1.0, b, 1)
        low = self.shaped(b, n, lambda f: 1 / (1 + (f[None] / 2500) ** 4))
        high = self.shaped(b, n, lambda f: (f[None] / 2500) ** 4 / (1 + (f[None] / 2500) ** 4) * 0.5)
        begin = self.u(0.002, 0.02, b, 1)
        tail = (low * torch.exp(-6.908 * t / t60) + high * torch.exp(-6.908 * t / (t60 * split))) * torch.clamp((t - begin) / 0.01, 0, 1)
        k = torch.zeros(b, n, device=self.device)
        i = (self.u(0.001, 0.05, b, 12) * FS).long()
        k.scatter_add_(1, i, self.n(b, 12) * torch.exp(-i / FS / 0.025) * 0.5)
        norm = lambda v: v / v.pow(2).sum(1, keepdim=True).sqrt().clamp(min=1e-6)
        h = torch.roll(norm(norm(tail) + 0.6 * norm(k)) * self.db(-12, 6, b, 1), 48, 1)
        h[:, 48] += 1.0
        m = self.rooms[torch.randint(0, len(self.rooms), (b,), device=self.device, generator=self.g)].clone()
        m[:, 48 + 120:] *= self.db(-12, 6, b, 1)
        return torch.where(self.u(0, 1, b, 1) < measured, m, h)

    # ---- noises, every one of unit power
    def recorded(self, b, n):
        x = self.noise.cut(b, n, self.g)
        return x / rms(x)

    def steady(self, b, n):
        """Hiss, air, traffic from far away: a slope and a few broad hills in the spectrum."""
        slope, at, width, high = self.u(-2.4, 0.6, b, 1), self.u(5, 13.5, b, 3), self.u(0.15, 1.2, b, 3), self.u(0, 18, b, 3)

        def power(f):
            l = torch.log2(f)[None, None]
            hills = (high[..., None] * torch.exp(-0.5 * ((l - at[..., None]) / width[..., None]) ** 2)).sum(1)
            return (f[None] / 1000) ** slope * 10 ** (hills / 10)
        return self.shaped(b, n, power)

    def hum(self, b, n):
        """Mains hum and buzz, whines of coils and fans: harmonic series with a slightly unsteady pitch."""
        u, h = self.u(0, 1, b, 5), torch.arange(1, 25, device=self.device)[None]
        mains = torch.where(u[:, :1] < 0.5, 50.0, 60.0) * torch.where(u[:, 1:2] < 0.5, 1.0, 2.0)
        f0 = torch.where(u[:, 2:3] < 0.65, mains, 80 * 75 ** u[:, 3:4])
        a = h ** -self.u(0.3, 2.2, b, 1) * (f0 * h < 20000) * self.u(0.2, 1, b, 24)
        y = synth.series(torch.cat([f0, 0.003 * u[:, 4:5] * f0, self.u(0.1, 3, b, 1)], 1), a, self.u(0, 6.3, b, 24), n, FS)
        return y / rms(y)

    def events(self, b, n):
        """Clicks, knocks, rustles, beeps: a few short sounds at random times. Loudness counts where they sound."""
        base = torch.stack([self.shaped(b, n, lambda f: (f[None] / 3000) ** 2 / (1 + (f[None] / 3000) ** 2)), self.shaped(b, n, lambda f: torch.exp(-0.5 * (torch.log2(f[None] / 1500) / 0.9) ** 2)),
                            self.shaped(b, n, lambda f: 1 / (1 + (f[None] / 160) ** 4))])
        k = max(4, round(1.2 * n / FS))
        kind = torch.randint(0, 5, (b, k), device=self.device, generator=self.g)
        long = (kind == 1) | (kind == 4)
        u = self.u(0, 1, b, k, 5)
        rise = 2e-4 * 40 ** u[..., 1]
        fall = torch.where(long, 0.05 * 8 ** u[..., 2], 0.002 * 40 ** u[..., 2])
        f = torch.where(kind == 3, 45 * 9 ** u[..., 3], 200 * 35 ** u[..., 3])
        y = synth.events(torch.stack([u[..., 0] * n / FS, rise, fall, self.db(-15, 5, b, k), kind.float(), f, 2 * u[..., 4]], -1), base, FS)
        return y / loudness(y)

    def music(self, b, n):
        """What leaks from headphones or from the next room: notes with harmonics, drums; thin or dull."""
        voices = torch.stack([self.u(0.12, 0.7, b, 3), self.u(0.002, 0.03, b, 3), self.u(0.06, 1.2, b, 3), self.u(0.6, 2.2, b, 3), self.u(0, 1, b, 3)], -1)
        notes = 55 * 2 ** (torch.randint(0, 48, (b, 256), device=self.device, generator=self.g) / 12)
        on = (self.u(0, 1, b, 1) < 0.6).float()
        drums = torch.cat([self.u(0.2, 0.6, b, 1), 2 * on, on * self.u(0, 1, b, 1), on * self.u(0, 0.4, b, 1)], 1)
        y = synth.music(voices, notes, drums, self.shaped(b, n, lambda f: 1 / (1 + (1200 / f[None]) ** 2)), FS)
        f = torch.linspace(1, FS / 2, 1025, device=self.device)[None]
        thin = self.u(0, 1, b, 1) < 0.6
        gain = torch.where(thin, (f / self.u(300, 1500, b, 1)) ** 2 / (1 + (f / 700) ** 2), 1 / (1 + (f / self.u(300, 3000, b, 1)) ** 2)).clamp(max=1)
        y = self.zero_phase(y, gain)
        return y / rms(y)

    def babble(self, b, n):
        """Many people further away."""
        y = self.speech.varied(7 * b, n, self.g, taps=4).view(7, b, n).sum(0)
        y = convolve(y, self.room(b))
        return y / rms(y)

    def noises(self, b, n):
        """One to four of the kinds at random levels, of unit power together; the level may drift."""
        y = torch.zeros(b, n, device=self.device)
        for p, make in ((0.72, self.recorded), (0.3, self.recorded), (0.6, self.steady), (0.25, self.hum), (0.4, self.events), (0.15, self.music), (0.08, self.babble)):
            i = self.some(p, b)
            if len(i):
                y = y.index_add(0, i, make(len(i), n) * self.db(-18, 0, len(i), 1))
        y = y + 1e-3 * self.n(b, n)
        i = self.some(0.3, b)
        if len(i):
            k = max(2, round(n / FS / 2))
            y = y.index_copy(0, i, y[i] * 10 ** (torch.nn.functional.interpolate(self.n(len(i), 1, k) * 4, n, mode="linear", align_corners=True)[:, 0] / 20))
        y = self.colour(y, 6.0)
        i = self.some(0.3, b)
        if len(i):
            y = y.index_copy(0, i, convolve(y[i], self.room(len(i))))
        return y / loudness(y)

    # ---- a scene
    @torch.no_grad()
    def make(self, b, n, times=1):
        """mix, voice, breath: batch x samples; the mix is the voice plus the noise. With times > 1 the voices and the noises serve that many
        calls, each time in other pairs and at another ratio."""
        if self.store is None or self.store["left"] == 0 or self.store["voice"].shape[1] != n or self.store["voice"].shape[0] < b:
            whole = b * (1 if times == 1 else 2)
            s, breath, own = self.voice(whole, n)
            self.store = {"voice": s, "breath": breath, "own": own, "loud": loudness(s), "noise": self.noises(whole, n), "left": times * whole // b, "at": 0}
        k = self.store
        whole = k["voice"].shape[0]
        if k["at"] % whole == 0:                                                               # everybody had a turn: other pairs
            k["pairs"] = torch.stack([torch.from_numpy(self.r.permutation(whole)) for _ in range(2)]).to(self.device)
        i, j = k["pairs"][:, k["at"] % whole: k["at"] % whole + b]
        k["at"] += b
        k["left"] -= 1
        s, breath, own, loud, v = k["voice"][i], k["breath"][i], k["own"][i], k["loud"][i], k["noise"][j]
        alone = (self.u(0, 1, b, 1) >= 0.04).float()                                           # sometimes there is nobody at all
        s, breath, own = s * alone, breath * alone, own * alone
        snr = torch.where(self.u(0, 1, b, 1) < 0.08, self.u(50, 80, b, 1), self.u(-3, 45, b, 1))   # one in twelve is nearly clean
        v = v * loud * 10 ** (-snr / 20) + own
        i = self.some(0.2, b)
        if len(i):                                                                            # recordings whose band ends early
            f = torch.linspace(0, FS / 2, 1025, device=self.device)[None]
            top, low = torch.exp(self.u(math.log(3400), math.log(19000), len(i), 1)), self.u(0, 250, len(i), 1)
            g = torch.sigmoid((top - f) / 60) * torch.sigmoid((f - low) / 25)
            s, v = s.index_copy(0, i, self.zero_phase(s[i], g)), v.index_copy(0, i, self.zero_phase(v[i], g))
        x = s + v
        k = 0.1 / rms(x)
        return x * k, s * k, breath * k
