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
from .front import send
from .prepare import CACHE, FS, REPAIR

SLICE = 1 << 20              # 21.8 s


class Pool:
    """Pieces of recordings in video memory; every refresh() exchanges the oldest one."""

    def __init__(self, names, slices, device, seed=0, hold=6, renew=True):
        self.device, self.slices = device, slices
        self.files, self.info = [], []
        for n, weight in names.items():
            path = CACHE / f"{n}.npy"
            if not path.exists():
                raise FileNotFoundError(f"{path.name} is missing: python -m zgml.prepare {n}")
            self.files.append(np.load(path, mmap_mode="r"))
            info = json.loads(path.with_suffix(".json").read_text(encoding="utf-8"))
            self.info.append({"pool": n, "share": weight, "hours": round(info["hours"], 2), "files": info["files"], "source": info["source"]})
        self.rng = np.random.default_rng(seed)
        size = np.array([len(f) for f in self.files])
        self.share = np.array([i["share"] for i in self.info]) / sum(i["share"] for i in self.info)
        self.data = torch.empty(slices, SLICE, dtype=torch.int16, device=device)
        for i in range(slices):                                                 # at first every pool gets its share exactly
            self.data[i] = torch.from_numpy(self._piece((i + 0.5) / slices)).to(device)
        self.turn, self.busy = 0, []
        self.free, self.ready = queue.Queue(), queue.Queue()
        self.live = renew and device.type == "cuda" and slices * SLICE < size.sum()   # (its thread keeps the pool alive to the end of the program)
        if self.live:
            for _ in range(hold):
                self.free.put(torch.empty(SLICE, dtype=torch.int16, pin_memory=True))
            threading.Thread(target=self._work, daemon=True).start()

    def _piece(self, u=None):
        f = self.files[min(len(self.files) - 1, int(np.searchsorted(np.cumsum(self.share), self.rng.random() if u is None else u)))]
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

    def joined(self, make, b, n, g, fade=960):
        """Longer than a slice: two pieces, faded into each other over 20 ms, for every scene at another place."""
        first = make(b, n * 5 // 8, g)
        second = make(b, n * 5 // 8, g)
        at = torch.randint(n * 3 // 8 + fade, n * 5 // 8 - fade, (b, 1), device=self.device, generator=g)
        t = torch.arange(n, device=self.device)[None]
        w = ((t - at) / fade + 0.5).clamp(0, 1)
        pad = torch.nn.functional.pad
        return pad(first, (0, n - first.shape[1])) * torch.cos(0.5 * math.pi * w) + pad(second, (n - second.shape[1], 0)) * torch.sin(0.5 * math.pi * w)

    def cut(self, b, n, g):
        if n >= SLICE:
            return self.joined(self.cut, b, n, g)
        return self.data.view(-1)[self.start(b, n, g) + torch.arange(n, device=self.device)].float() / 32768

    def varied(self, b, n, g, share=0.6, reach=0.27, taps=8):
        """A share of the pieces runs up to a fifth faster or slower: other pitches and vocal tracts than those recorded."""
        if int(n * 2 ** reach) + 2 * taps + 2 >= SLICE:
            return self.joined(lambda *a: self.varied(*a, share, reach, taps), b, n, g)
        u = torch.rand(2, b, device=self.device, generator=g)
        r = torch.where(u[0] < share, 2 ** ((2 * u[1] - 1) * reach), torch.ones(b, device=self.device))
        s = self.start(b, int(n * 2 ** reach) + 2 * taps + 2, g)[:, 0] + taps
        return synth.resample(self.data, s, r, n, taps)


def power_of_two(n):
    return 1 << math.ceil(math.log2(n))


def convolve(x, h):
    n = power_of_two(x.shape[-1] + h.shape[-1])
    return torch.fft.irfft(torch.fft.rfft(x, n) * torch.fft.rfft(h, n), n)[..., : x.shape[-1]]


def without_rumble(x, corner=80.0):
    """What the ear hears of it, roughly: nothing below 60 Hz, all above 100 Hz. Without this a truck in the distance made a noise count as loud
    although nobody would hear it, and in one scene of six the voice stood 6 dB further out of the noise than the ratio said."""
    n = power_of_two(x.shape[-1])
    f = torch.linspace(0, FS / 2, n // 2 + 1, device=x.device)
    return torch.fft.irfft(torch.fft.rfft(x, n) * (0.5 - 0.5 * torch.cos(math.pi * ((f - 0.75 * corner) / (0.5 * corner)).clamp(0, 1))), n)[..., : x.shape[-1]]


def loudness(x, frame=960):
    """RMS of the active parts (within 30 dB of the loudest 20 ms), batch x 1."""
    e = x.unfold(-1, frame, frame).pow(2).mean(-1)
    on = (e > e.amax(-1, keepdim=True) * 1e-3).float()
    return ((e * on).sum(-1, keepdim=True) / on.sum(-1, keepdim=True).clamp(min=1)).sqrt().clamp(min=1e-6)


def rms(x):
    return x.pow(2).mean(-1, keepdim=True).sqrt().clamp(min=1e-6)


# How often a piece comes from which pool of ML/cache (prepare.py). The books are the largest collection (34 h, 510 readers, 17 languages), but they
# are MP3 files from microphones at home, cut at 20 kHz or lower: voices from a studio stay in the majority.
VOICES = {"speech": 0.29, "avid": 0.26, "books": 0.33, "felt": 0.12}                             # felt: 20 minutes of whispers, shouts, laughter
SINGING = {"singing": 0.65, "songs": 0.35}                                                      # nine tenths of the first are exercises without words
NOISES = {"dns": 0.32, "sounds": 0.48, "crowds": 0.05, "notes": 0.15}


class Scenes:
    def __init__(self, split, device, seed=0, small=False, ahead=2):
        """ahead: so many steps are made at once. It costs the card nothing and halves the calls, which count when the processor is busy."""
        self.device, self.ahead = torch.device(device), ahead
        self.g = torch.Generator(self.device).manual_seed(seed)
        self.r = np.random.default_rng(seed + 1)
        k = 8 if small else 24 if split == "valid" else 48
        pool = lambda names, n, s: Pool({f"{x}.{split}": w for x, w in names.items()}, n, self.device, seed + s, renew=split == "train")
        self.speech, self.singing, self.noise = pool(VOICES, k, 2), pool(SINGING, k // 2, 3), pool(NOISES, k, 4)
        cache = REPAIR / "cache"
        rows = np.load(cache / "breaths.train.npy", mmap_mode="r")
        i = np.arange(len(rows))
        rows = rows[i[i % 10 == 3] if split == "valid" else i[i % 10 != 3][:: 8 if small else 2]]                      # the check hears other breaths
        self.breaths = torch.from_numpy(np.array(rows)).to(self.device)
        spaces = cache / f"spaces.{split}.npy"                                          # eight collections of measured rooms and many computed ones
        self.rooms = np.load(spaces if spaces.exists() else cache / f"rooms.{split}.npy", mmap_mode="r")
        names = json.loads(spaces.with_suffix(".json").read_text(encoding="utf-8"))["names"] if spaces.exists() else []
        self.measured = [i for i, n in enumerate(names) if not n.startswith("computed")] or list(range(len(self.rooms)))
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
        return send(torch.tensor([i for i in range(b) if self.r.random() < p], dtype=torch.long), self.device)

    def db(self, lo, hi, *shape):
        return 10 ** (self.u(lo, hi, *shape) / 20)

    # ---- voices
    def voice(self, b, n):
        sung = sum(self.r.random() < 0.28 for _ in range(b))
        x = torch.cat([p.varied(k, n, self.g) for p, k in ((self.speech, b - sung), (self.singing, sung)) if k])
        x = x / loudness(x) * 0.05
        i = self.some(0.1, b)
        if len(i):  # robots, and speech turned into singing
            x = x.index_copy(0, i, self.revoiced(x[i], self.u(0, 1, len(i), 1) < 0.24))
        i = self.some(0.14, b)
        if len(i):  # whispering, and breathy voices
            w = self.whispered(x[i])
            x = x.index_copy(0, i, torch.where(self.u(0, 1, len(i), 1) < 0.65, w, x[i] + w * self.u(0.1, 0.8, len(i), 1)))
        i = self.some(0.06, b)
        if len(i):  # a closed mouth: singers hum, and nothing in the collections does. Without it the network took a hummed melody for a motor
            f = torch.linspace(0, FS / 2, 1025, device=self.device)[None]
            low = (1 + (f / self.u(220, 600, len(i), 1)) ** 2) ** -self.u(0.8, 1.8, len(i), 1)
            y = self.zero_phase(x[i], low + 10 ** (self.u(-55, -30, len(i), 1) / 20))
            x = x.index_copy(0, i, y / loudness(y) * loudness(x[i]))
        breath = torch.zeros_like(x)
        i = self.some(0.45, b)
        if len(i):  # read sentences have few breaths, and a gate must treat them as a part of the voice
            breath = breath.index_copy(0, i, self.breathing(x[i]))
        i = self.some(0.06, b)
        if len(i):  # two people: both are wanted
            y = self.speech.varied(len(i), n, self.g)
            x = x.index_add(0, i, y / loudness(y) * 0.05 * self.db(-8, 1, len(i), 1))
        t = torch.arange(n, device=self.device) / FS
        i = self.some(0.55, b)
        for _ in range(max(1, round(n / FS / 4))):  # nobody speaks for a while: the scenes a gate is made for; as often in long scenes as in short ones
            if len(i):
                a, long = self.u(-0.5, n / FS, len(i), 1), self.u(0.5, 4.0, len(i), 1)
                stop = 1 - torch.clamp((t - a) / 0.03, 0, 1) * torch.clamp((a + long - t) / 0.03, 0, 1)
                x = x.index_copy(0, i, x[i] * stop)
        if n > 16 * FS:  # and sometimes for very long: the voice must be let through when it returns
            i = self.some(0.4, b)
            if len(i):
                long = self.u(8.0, min(20.0, 0.7 * n / FS), len(i), 1)
                a = self.u(0.0, 1.0, len(i), 1) * (n / FS - long - 2.0).clamp(min=0) + 1.0
                x = x.index_copy(0, i, x[i] * (1 - torch.clamp((t - a) / 0.03, 0, 1) * torch.clamp((a + long - t) / 0.03, 0, 1)))
        i = self.some(0.33, b)
        if len(i):  # nobody has spoken yet: how a recording begins
            a = self.u(1.0, min(4.0, 0.5 * n / FS), len(i), 1)
            x = x.index_copy(0, i, x[i] * torch.clamp((t - a) / 0.005, 0, 1))
        i = self.some(0.4, b)
        if len(i):  # phrases of different loudness
            k = max(2, round(n / FS / 1.5))
            x = x.index_copy(0, i, x[i] * 10 ** (torch.nn.functional.interpolate(self.n(len(i), 1, k) * 4, n, mode="linear", align_corners=True)[:, 0] / 20))
        x = x + breath
        i = self.some(0.05, b)
        if len(i):  # an overdriven microphone
            top = x[i].abs().amax(1, keepdim=True).clamp(min=1e-4) * self.u(0.15, 0.7, len(i), 1)
            x = x.index_copy(0, i, top * torch.tanh(x[i] / top))
        curve = self.curve(b, 5.0)                                                                      # the microphone and the room are the same for the breath
        x, breath = self.zero_phase(x, curve), self.zero_phase(breath, curve)
        i = self.some(0.35, b)
        if len(i):  # a room belongs to the voice: its tail must not be cut
            h = self.room(len(i))
            x, breath = x.index_copy(0, i, convolve(x[i], h)), breath.index_copy(0, i, convolve(breath[i], h))
        return x, breath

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

    def melody(self, b, n):
        """Pitch in Hz at every sample: notes of 0.15 to 1.5 s that glide into each other within 40 ms, most of them with vibrato."""
        k = max(4, round(n / FS / 0.45))
        ends = (self.u(0, n, b, k)).sort(1).values.contiguous()
        step = torch.randint(-5, 6, (b, k + 1), device=self.device, generator=self.g).float().cumsum(1)
        note = self.u(43, 74, b, 1) + (step - step.mean(1, keepdim=True)).clamp(-12, 12)                    # 98 to 590 Hz around the middle note
        t = torch.arange(n, device=self.device).float()[None].expand(b, -1).contiguous()
        p = note.gather(1, torch.searchsorted(ends, t))
        p = torch.nn.functional.avg_pool1d(torch.nn.functional.pad(p[:, None], (960, 960), mode="replicate"), 1921, 1)[:, 0]
        p = p + self.u(0, 0.6, b, 1) * torch.sin(2 * math.pi * self.u(4.5, 7.0, b, 1) * t / FS + self.u(0, 6.3, b, 1))
        return 440 * 2 ** ((p - 69) / 12)

    def envelope(self, x, size, lines):
        """Power of the sound x around every moment and frequency (batch x lines x frames) without its harmonics and without the noise under it;
        and the transform it was made with."""
        w = torch.hann_window(size, device=self.device).sqrt()
        spec = lambda v: torch.stft(v, size, size // 4, window=w, center=True, return_complex=True)
        P = spec(x).abs() ** 2
        P[:, :round(100 * size / FS) + 1] = 0
        P = (P - 4 * P.kthvalue(max(1, P.shape[2] // 10), 2, keepdim=True).values).clamp(min=0)
        E = torch.nn.functional.avg_pool1d(P.transpose(1, 2), lines, 1, lines // 2, count_include_pad=False).transpose(1, 2)
        back = lambda E, source: torch.istft(E.sqrt() * spec(source) / math.sqrt(size / 2), size, size // 4, window=w, center=True, length=x.shape[1])
        return E, back

    def revoiced(self, x, robot):
        """The same words with pulses of another pitch: one that never changes (a robot), or a melody. We have 550 speakers and 20 singers."""
        b, n = x.shape
        E, back = self.envelope(x, 1024, 2 * int(self.r.integers(3, 7)) + 1)          # 330 to 610 Hz hide the harmonics and leave the vowels
        pitch = torch.where(robot, self.u(70, 320, b, 1).expand(-1, n), self.melody(b, n))
        turns = torch.cumsum(pitch.double() / FS, 1)
        pulses = (turns.floor() > torch.nn.functional.pad(turns, (1, 0))[:, :-1].floor()).float()
        y = back(E, pulses / rms(pulses) + 0.1 * self.n(b, n))
        return y / loudness(y) * loudness(x)

    def whispered(self, x):
        """The same words without the vocal folds. Their pulses fall by 12 dB per octave, the noise that takes their place does not: vowels become
        bright and weak, while s, t and k stay what they were. Measured on 26 real whispers (docs/NEURAL_DATA.md): the first version, one filter
        for all sounds, was 16 dB too dark, and a network that had learned from it cut four times more of a real whisper than of a computed one."""
        b, n = x.shape
        E, back = self.envelope(x, 256, 3)                                             # 560 Hz; short windows keep a t sharp
        f = torch.arange(129, device=self.device) * FS / 256
        within = lambda lo, hi: E[:, (f >= lo) & (f < hi)].sum(1, keepdim=True)
        dark = within(300, 1600)
        dark = dark / (dark + 3 * within(3200, 12800) + 1e-12)                         # one for a vowel, near zero for an s
        top, slope, corner = self.u(2200, 5000, b, 1, 1), self.u(1.6, 3.6, b, 1, 1), self.u(150, 900, b, 1, 1)
        f = f[None, :, None]
        vowels = self.db(4, 14, b, 1, 1) ** 2 * (f / top).clamp(max=1) ** slope
        y = back(E * (dark * vowels + 1 - dark) * (f / corner) ** 2 / (1 + (f / corner) ** 2), self.n(b, n))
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

    def responses(self, b, stored=0.7):
        """Rooms: measured or computed ones from the disk with their tails at another level, and noise whose highs decay faster."""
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
        # one stored room in seven is a measured one, but every second one that is drawn
        pick = [self.measured[self.r.integers(len(self.measured))] if self.r.random() < 0.5 else self.r.integers(len(self.rooms)) for _ in range(b)]
        m = torch.from_numpy(self.rooms[np.sort(np.array(pick))].astype(np.float16))
        m = (m.pin_memory() if self.device.type == "cuda" else m).to(self.device, non_blocking=True).float()
        m[:, 48 + 120:] *= self.db(-12, 6, b, 1)
        return torch.where(self.u(0, 1, b, 1) < stored, m, h)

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
        """Mains hum and buzz, whines of coils and fans: harmonic series with a very steady pitch."""
        u, h = self.u(0, 1, b, 5), torch.arange(1, 25, device=self.device)[None]
        mains = torch.where(u[:, :1] < 0.5, 50.0, 60.0) * torch.where(u[:, 1:2] < 0.5, 1.0, 2.0)
        f0 = torch.where(u[:, 2:3] < 0.65, mains, 80 * 75 ** u[:, 3:4])
        a = h ** -self.u(0.3, 2.2, b, 1) * (f0 * h < 20000) * self.u(0.2, 1, b, 24)
        # steady within a few cents: a hum that swayed like a singer would teach the network to close on held notes
        y = synth.series(torch.cat([f0, 0.0002 * u[:, 4:5] * f0, self.u(0.1, 1, b, 1)], 1), a, self.u(0, 6.3, b, 24), n, FS)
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

    def beeps(self, b, n):
        """Timers, alarms, telephones, a metronome that leaks from headphones: tones of constant level that begin and end at once, one or up to three
        in turn, in groups; sirens. All other computed tones fade: a network that knew only those let every beep pass as if somebody sang."""
        t = torch.arange(n, device=self.device, dtype=torch.float64) / FS
        u = self.u(0, 1, b, 12)
        period = 0.12 * 15 ** u[:, :1]
        long = (period * 0.04 * 22 ** u[:, 1:2]).clamp(min=0.012)
        siren = u[:, 2:3] < 0.15
        period, long = torch.where(siren, n / FS + 1.0, period).double(), torch.where(siren, n / FS + 1.0, long).double()
        k = torch.floor((t + u[:, 3:4].double() * torch.where(siren, 0.0, period)) / period)
        since = t + u[:, 3:4].double() * torch.where(siren, 0.0, period) - k * period                             # time since this tone began
        tones = 300 * 25 ** torch.where(u[:, 4:5] < 0.5, u[:, 5:6].expand(-1, 3), u[:, 5:8])
        f = tones.double().gather(1, (k % 3).long())
        swing = 2 ** (self.u(0.1, 0.8, b, 1) * torch.sin(2 * math.pi * self.u(0.15, 5.0, b, 1) * t))
        turns = torch.where(siren, torch.cumsum(f * swing, 1) / FS, f * since)
        h = torch.arange(1, 7, device=self.device)
        a = h ** -self.u(0.3, 2.2, b, 1) * torch.where((u[:, 8:9] < 0.3) & (h % 2 == 0), 0.0, 1.0)
        a = torch.where(u[:, 9:10] < 0.45, (h == 1).float(), a)                                                # nearly half of them are pure
        y = sum(a[:, j - 1: j] * (f * j < 20000) * torch.sin(2 * math.pi * ((turns * j) % 1.0).float()) for j in range(1, 7))
        other = u[:, 10:11] < 0.2                                                                               # two tones at once, as a telephone
        y = y + other * torch.sin(2 * math.pi * ((turns * self.u(1.15, 2.4, b, 1).double()) % 1.0).float())
        group = 1 + torch.floor(6 * u[:, 11:12])
        edge = 0.0005 * 20 ** self.u(0, 1, b, 1)
        on = torch.clamp(since / edge, 0, 1) * torch.clamp((long - since) / edge, 0, 1) * ((k % (2 * group) < group) | (u[:, 0:1] < 0.4) | siren)
        y = (y * on).float() + 1e-6 * self.n(b, n)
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

    # kind of noise, how often it is in a scene, range of its level in dB. A floor may lie far below the events: a keyboard in a quiet room.
    KINDS = (("recorded", 0.72, -18, 0), ("recorded", 0.3, -24, 0), ("steady", 0.6, -45, 0), ("hum", 0.25, -40, 0), ("events", 0.4, -18, 15), ("beeps", 0.12, -20, 8), ("music", 0.15, -24, 0), ("babble", 0.08, -18, 0))

    def noises(self, b, n):
        """One to four of the kinds; together they have the loudness one above 80 Hz. The level may drift; a source may be switched on and off."""
        y = torch.zeros(b, n, device=self.device)
        t = torch.arange(n, device=self.device) / FS
        for kind, p, lo, hi in self.KINDS:
            i = self.some(p, b)
            if not len(i):
                continue
            v = getattr(self, kind)(len(i), n) * self.db(lo, hi, len(i), 1)
            j = self.some(0.35 if kind == "hum" else 0.12, len(i))
            if len(j):  # somebody turns on a fan, a car passes the open door: from nothing to all within 5 to 300 ms
                a, long, ramp = self.u(-0.3, 0.9, len(j), 1) * n / FS, self.u(0.15, 1.2, len(j), 1) * n / FS, self.u(0.005, 0.3, len(j), 1)
                v = v.index_copy(0, j, v[j] * (torch.clamp((t - a) / ramp, 0, 1) * torch.clamp((a + long - t) / ramp, 0, 1)))
            y = y.index_add(0, i, v)
        y = y + 1e-3 * self.n(b, n)
        i = self.some(0.3, b)
        if len(i):
            k = max(2, round(n / FS / 2))
            y = y.index_copy(0, i, y[i] * 10 ** (torch.nn.functional.interpolate(self.n(len(i), 1, k) * 4, n, mode="linear", align_corners=True)[:, 0] / 20))
        y = self.colour(y, 6.0)
        i = self.some(0.3, b)
        if len(i):
            y = y.index_copy(0, i, convolve(y[i], self.room(len(i))))
        return y / loudness(without_rumble(y))

    # ---- a scene
    @torch.no_grad()
    def make(self, b, n, times=1):
        """mix, voice, breath: batch x samples; the mix is the voice plus the noise. With times > 1 the voices and the noises serve that many
        calls, each time in other pairs and at another ratio."""
        if self.store is None or self.store["left"] == 0 or self.store["voice"].shape[1] != n or self.store["voice"].shape[0] < b:
            whole = b * self.ahead
            s, breath = self.voice(whole, n)
            self.store = {"voice": s, "breath": breath, "loud": loudness(without_rumble(s)), "noise": self.noises(whole, n), "left": times * whole // b, "at": 0}
        k = self.store
        whole = k["voice"].shape[0]
        if k["at"] % whole == 0:                                                               # everybody had a turn: other pairs
            k["pairs"] = send(torch.stack([torch.from_numpy(self.r.permutation(whole)) for _ in range(2)]), self.device)
        i, j = k["pairs"][:, k["at"] % whole: k["at"] % whole + b]
        k["at"] += b
        k["left"] -= 1
        s, breath, loud, v = k["voice"][i], k["breath"][i], k["loud"][i], k["noise"][j]
        alone = (self.u(0, 1, b, 1) >= 0.04).float()                                           # sometimes there is nobody at all
        s, breath = s * alone, breath * alone
        u = self.u(0, 1, b, 1)                                                                 # one in twelve is nearly clean, half of the others are difficult
        snr = torch.where(u < 0.08, self.u(50, 80, b, 1), torch.where(u < 0.54, self.u(-3, 25, b, 1), self.u(10, 45, b, 1)))
        some = (self.u(0, 1, b, 1) >= 0.04).float()                                              # and sometimes no noise at all: do no harm
        v = v * loud * 10 ** (-snr / 20) * torch.where(alone > 0, some, torch.ones_like(some))
        i = self.some(0.2, b)
        if len(i):                                                                            # recordings whose band ends early
            f = torch.linspace(0, FS / 2, 1025, device=self.device)[None]
            top, low = torch.exp(self.u(math.log(3400), math.log(19000), len(i), 1)), self.u(0, 250, len(i), 1)
            g = torch.sigmoid((top - f) / 60) * torch.sigmoid((f - low) / 25)
            s, v = s.index_copy(0, i, self.zero_phase(s[i], g)), v.index_copy(0, i, self.zero_phase(v[i], g))
        x = s + v
        c = torch.ones_like(x)                                                                 # one gain curve for voice and noise: their shares stay exact
        i = self.some(0.05, b)
        if len(i):  # the converter clips
            top = x[i].abs().amax(1, keepdim=True).clamp(min=1e-6) * self.u(0.1, 0.8, len(i), 1)
            c = c.index_copy(0, i, (top / x[i].abs().clamp(min=1e-9)).clamp(max=1))
        i = self.some(0.12, b)
        if len(i):  # the recorder or somebody at the desk changes the level
            k = max(2, round(x.shape[1] / FS / 1.5))
            c = c.index_copy(0, i, c[i] * 10 ** (torch.nn.functional.interpolate(self.n(len(i), 1, k) * 4, x.shape[1], mode="linear", align_corners=True)[:, 0] / 20))
        i = self.some(0.1, b)
        if len(i):  # two clips edited together: all fades out, for a moment there is nothing, all fades in; what the network knows of the noise must last
            t, long = torch.arange(x.shape[1], device=self.device) / FS, x.shape[1] / FS
            at, out = self.u(0.15, 0.85, len(i), 1) * long, 0.005 * 200 ** self.u(0, 1, len(i), 1)                    # fades of 5 ms to 1 s and of 3 to 300 ms
            hole, back = self.u(0.01, 0.15, len(i), 1), 0.003 * 100 ** self.u(0, 1, len(i), 1)
            c = c.index_copy(0, i, c[i] * (torch.clamp((at - t) / out, 0, 1) + torch.clamp((t - at - hole) / back, 0, 1)))
        k = c * (0.1 / rms(x * c))
        return x * k, s * k, breath * k
