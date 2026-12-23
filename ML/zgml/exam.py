"""The exam: 124 fixed scenes with voices, noises and rooms that no training ever hears, and what every system makes of them.
(run inside ML/; nothing here needs a graphics card)

    python -m zgml.exam make                    writes the first 108 scenes             -> ML/cache/exam        (once: outputs of other products hang on it)
    python -m zgml.exam more                    adds 16: whispers, and soft phrases after loud ones
    python -m zgml.exam rehearse                writes the scenes that training is checked with -> ML/cache/mock
    python -m zgml.exam score [system ...]      measures outputs (ML/cache/exam/out/<system>.npy); prints the tables; --quick: 44 scenes that stand for all
    python -m zgml.exam table [system ...]      prints them again, also by kind of voice

A scene: 5 s of noise in which a system may get used to it (not judged), 2 s more of it, then a voice with natural pauses and one longer
pause, 17 s in all. Six ratios of voice to noise from 3 to 35 dB, spread evenly over the kinds of voices and noises. Speech: PTDB-TUG, four
speakers of AVID (soft, normal, very loud), readers of LibriVox; singing: vocadito, four singers of VocalSet; shouts, laughter; four
scenes without anybody, twelve without any noise; then two people who whisper, and four who speak softly after loud phrases, with the distances
of up to 18 dB that the recordings have. A third of the voices stands in a real room. `who` tells the person: `sure` resamples people, not
scenes, to see whether a difference between two systems is real."""
from __future__ import annotations

import json
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

from .measures import NAMES, measure
from .prepare import CACHE, FS, REPAIR, ROOT, inside, purified, tone

EXAM = CACHE / "exam"
SETS = ROOT.parent / "ZYGOTE-TUNE" / "Research" / "Datasets"
RUNIN, LENGTH, LEAD = 5 * FS, 17 * FS, 7 * FS
RATIOS = (3, 9, 15, 21, 28, 35)
VOICES = ["ptdb"] * 20 + ["books"] * 18 + ["soft"] * 4 + ["normal"] * 4 + ["veryloud"] * 4 + ["singer"] * 12 + ["vocadito"] * 22 + ["calls"] * 8 + ["nobody"] * 4
MORE = ["whisper", "soft after loud"] * 8                                                        # scenes 108 to 123
QUICK = [i for i in range(108) if i % 9 in (0, 4, 8)] + [108, 111, 112, 115, 116, 119, 120, 123]    # rooms, dry voices and all kinds in the right shares
SPOILT = (60, 85)                                                                               # somebody speaks in their noise: they say nothing about noise
CLEAN = ["ptdb"] * 3 + ["books"] * 2 + ["soft"] * 2 + ["singer"] * 1 + ["vocadito"] * 3 + ["calls"] * 1
NOISES = ["events"] * 34 + ["doors, keys, fans"] * 20 + ["steady"] * 14 + ["hum"] * 6 + ["instruments"] * 12 + ["crowd"] * 6 + ["two"] * 4


def loud(x, frame=960):
    e = (x[: len(x) // frame * frame].reshape(-1, frame) ** 2).mean(1)
    return float(np.sqrt(e[e > e.max() * 1e-3].mean())) if len(e) and e.max() > 0 else 0.0


def read(path):
    import soundfile as sf
    from scipy.signal import resample_poly
    x, fs = sf.read(str(path), dtype="float32", always_2d=True)
    g = np.gcd(fs, FS)
    return resample_poly(x[:, 0], FS // g, fs // g).astype(np.float32) if fs != FS else x[:, 0]


def faded(x, a=240, b=1440):
    x = x.copy()
    a, b = min(a, len(x) // 4), min(b, len(x) // 4)
    x[:a] *= np.linspace(0, 1, a, dtype=np.float32)
    x[len(x) - b:] *= np.linspace(1, 0, b, dtype=np.float32) ** 2
    return x


class Voices:
    def __init__(self, rng, split="final"):
        self.rng = rng
        root = SETS / "PTDB-TUG" / "extracted" / "SPEECH DATA"
        self.ptdb = [sorted(p.glob("*.wav")) for p in sorted(root.glob("*/MIC/*"))]
        self.singers = [sorted((SETS / "VocalSet" / "extracted" / "FULL" / s).rglob("*.wav")) for s in ("female1", "female2", "male1", "male2")]
        self.vocadito = sorted((SETS / "vocadito" / "extracted" / "Audio").glob("*.wav"))
        rows = json.loads((CACHE / "avid.json").read_text(encoding="utf-8"))
        self.avid = {n: r for n, r in rows.items() if r["split"] == split and r["rate"] >= 44100 and r["peak"] < 0.999 and "sen" in n}
        self.turn, self.who = {}, ""
        self.singer_of = {}
        table = SETS / "vocadito" / "extracted" / "vocadito_metadata.csv"
        if table.exists():                                                            # the same singer may have several excerpts
            for line in table.read_text(encoding="utf-8").splitlines()[1:]:
                c = line.split(",")
                self.singer_of[c[0].strip()] = c[1].strip()

    def pieces(self, kind):
        """Recordings of one person, freed from their own background, one after the other until the scene is full."""
        from .collect import AVID, decode
        rng, k = self.rng, self.turn.get(kind, 0)
        self.turn[kind] = k + 1
        self.who = f"{kind} {k}"
        if kind in ("ptdb", "singer"):
            k = k % (20 if kind == "ptdb" else 4)
            files, self.who = (self.ptdb if kind == "ptdb" else self.singers)[k], f"{kind} {k}"
            while True:
                x = read(files[int(rng.integers(len(files)))])
                e = inside(x)
                if e:
                    yield purified(x[e[0]: e[1]])
        elif kind == "vocadito":
            p = self.vocadito[(7 * k) % len(self.vocadito)]
            x, self.who = purified(read(p)), "vocadito " + self.singer_of.get(p.stem.split("_")[1], p.stem)
            while True:
                n = int(rng.uniform(3, 5) * FS)
                a = int(rng.integers(0, max(1, len(x) - n)))
                yield x[a: a + n]
        elif kind in ("soft", "normal", "veryloud"):
            people = sorted({r["speaker"] for r in self.avid.values()})
            names, self.who = [n for n, r in self.avid.items() if r["speaker"] == people[k % 4] and r["force"] == kind], f"avid {people[k % 4]}"
            path = next(AVID.glob("Repositoty*.zip"))
            from scipy.signal import resample_poly
            while True:
                x = resample_poly(decode(path, self.avid[names[int(rng.integers(len(names)))]]["where"])[0][:, 0], 160, 147).astype(np.float32)
                e = inside(x)
                if e:
                    yield purified(x[e[0]: e[1]], self.studio(people[k % 4]))
        else:
            d = np.load(CACHE / ("books.final.npy" if kind == "books" else "felt.final.npy"), mmap_mode="r")
            a = int((k * 0.618034 % 1) * (len(d) - 20 * FS))                              # spread over the whole pool: other people every time
            while True:
                n = int(rng.uniform(2.5, 5) * FS)
                yield d[a: a + n].astype(np.float32) / 32768
                a = (a + n) % (len(d) - 6 * FS)

    def studio(self, speaker):
        """The background of a speaker of AVID; his sentences are too short to tell it."""
        from .collect import AVID
        from .prepare import studio_of
        mine = sorted(r["where"] for n, r in json.loads((CACHE / "avid.json").read_text(encoding="utf-8")).items() if r["speaker"] == speaker and "para" in n and r["force"] in ("soft", "normal") and r["rate"] >= 44100)
        return studio_of(next(AVID.glob("Repositoty*.zip")), speaker, mine[:6])

    def line(self, kind):
        """17 s: silence, phrases with gaps, a longer pause in the middle."""
        s, at, half = np.zeros(LENGTH, np.float32), LEAD, False
        for x in self.pieces(kind):
            if len(x) < FS // 3 or np.abs(x).max() < 1e-4:
                continue
            x = x / (loud(x) + 1e-9) * 0.05
            left = int(16.7 * FS) - at
            if left < FS // 2:
                break
            x = faded(x[:left], b=240 if len(x) <= left else 4800)
            s[at: at + len(x)] += x
            at += len(x)
            if not half and at > 10.5 * FS:
                at, half = at + int(self.rng.uniform(1.2, 2.0) * FS), True
            else:
                at += int(self.rng.uniform(0.15, 0.7) * FS)
        return s


class Noises:
    """One source per scene, as in a real recording: long clips go on for the whole scene, short ones come again at irregular times over a
    quiet room."""

    def __init__(self, rng, split="final"):
        from . import collect as C
        self.rng, self.C = rng, C
        self.rows, role = C.choose()
        final = lambda kind: sorted(k for k, w in role.items() if w == kind and self.rows[k]["split"] == split)
        self.clips = {k: list(rng.permutation(final(w))) for k, w in (("events", "sound"), ("instruments", "music"), ("crowd", "crowd"))}
        author = lambda n: self.rows[n]["author"] if n in self.rows else n
        files = [p for part in ("dns5_freesound", "dns5_freesound_1") for p in sorted((REPAIR / "data" / part).rglob("*.wav")) if C.split_of(author(C.number_of(p))) == split]
        self.clips["doors, keys, fans"] = [files[i] for i in rng.permutation(len(files)) if not files[i].name.startswith(("breath", "mislabeled"))]

    def clip(self, kind):
        while True:
            k = self.clips[kind].pop()                                                    # no clip serves twice as long as there are others
            self.clips[kind].insert(0, k)
            x = tone((None, str(k), 1) if isinstance(k, Path) else (*self.C.place(self.rows[k]), int(k)))
            if x is None:
                continue
            x = np.trim_zeros(x.astype(np.float32) / 32768)
            if len(x) > FS // 5 and loud(x) > 1e-4:
                return x

    def fill(self, x):
        rng, out = self.rng, np.zeros(LENGTH + len(x) + FS, np.float32)
        if len(x) >= 4 * FS:                                                             # goes on: the repetition is faded over 50 ms
            at, f = 0, 2400
            x = x.copy()
            x[:f] *= np.sqrt(np.linspace(0, 1, f, dtype=np.float32))
            x[-f:] *= np.sqrt(np.linspace(1, 0, f, dtype=np.float32))
            while at < LENGTH:
                out[at: at + len(x)] += x
                at += len(x) - f
            return out[:LENGTH]
        at = int(rng.uniform(0, 0.8) * FS)
        while at < LENGTH:
            out[at: at + len(x)] += x * 10 ** (rng.uniform(-6, 3) / 20)
            at += len(x) + int(rng.uniform(0.1, 1.6) * FS)
        return out[:LENGTH] + self.make("steady") * np.float32(loud(x) * 10 ** (-rng.uniform(22, 35) / 20))

    def make(self, kind):
        rng = self.rng
        if kind == "instruments":
            return sum(self.fill(self.clip(kind)) * 10 ** (-rng.uniform(0, 10) / 20) for _ in range(3))
        if kind in self.clips:
            return self.fill(self.clip(kind))
        t = np.arange(LENGTH) / FS
        if kind == "hum":
            f, x = float(rng.choice([50.0, 60.0])), np.zeros(LENGTH)
            for h in range(1, 40):
                x += np.sin(2 * np.pi * f * h * t + rng.uniform(0, 6.3)) * h ** -rng.uniform(0.6, 1.4)
            x = x + 0.05 * np.std(x) * rng.standard_normal(LENGTH)
        elif kind == "steady":
            F = np.fft.rfftfreq(LENGTH, 1 / FS)
            g = np.interp(np.log2(np.maximum(F, 20)), np.linspace(4.3, 14.6, 9), rng.uniform(-9, 9, 9) - np.linspace(0, rng.uniform(0, 36), 9))
            x = np.fft.irfft(np.fft.rfft(rng.standard_normal(LENGTH)) * 10 ** (g / 20), LENGTH)
        else:
            a, b = self.make("steady"), self.make("events")
            x = a / loud(a) + b / loud(b)
        return (x / (loud(x) + 1e-9)).astype(np.float32)


def make():
    EXAM.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(2026)
    voices, noises = Voices(rng), Noises(rng)
    rooms = sorted((REPAIR / "data" / "ace_single").rglob("*RIR*.wav"))
    n = len(VOICES)
    assert n == len(NOISES) == 96
    order, at = rng.permutation(n), rng.permutation(n)
    plan = [(VOICES[i], NOISES[order[i]], RATIOS[at[i] % len(RATIOS)]) for i in range(n)] + [(v, "none", None) for v in CLEAN]
    out = {k: np.lib.format.open_memmap(EXAM / f"{k}.npy", "w+", np.float32, (len(plan), LENGTH)) for k in ("mix", "voice")}
    rows = []
    for i, (kind, noise, ratio) in enumerate(plan):
        v = noises.make(noise) if ratio is not None else np.zeros(LENGTH, np.float32)
        v = v / (loud(v) + 1e-9)
        level, room = 10 ** (rng.uniform(-27, -19) / 20), ""
        if kind == "nobody":
            s, voices.who = np.zeros(LENGTH, np.float32), "nobody"
        else:
            s = voices.line(kind)
            if i % 3 == 1:                                                       # a third of the voices stands in a real room
                p = rooms[int(rng.integers(len(rooms)))]
                h = read(p)
                k = int(np.abs(h).argmax())
                h = h[max(0, k - 48): k + int(1.2 * FS)] / np.abs(h).max()
                s, room = _convolve(s, h)[min(48, k):][:LENGTH], p.parent.parent.name
            s = s / loud(s) * level
        x = s + v * level * 10 ** (-(ratio or 0) / 20)
        k = min(1.0, 0.98 / float(np.abs(x).max()))
        out["mix"][i], out["voice"][i] = x * k, s * k
        rows.append({"voice": kind, "who": voices.who, "noise": noise, "ratio": ratio, "room": room})
        if i % 18 == 17:
            print(f"{i + 1} scenes", flush=True)
    (EXAM / "scenes.json").write_text(json.dumps(rows, indent=0), encoding="utf-8")


def placed(rng, pieces, length=LENGTH, lead=LEAD, gap=(0.15, 0.7)):
    """Phrases (at the level they have) one after the other, with gaps and a longer pause in the middle."""
    s, at, half = np.zeros(length, np.float32), lead, False
    for x in pieces:
        left = int(length - 0.3 * FS) - at
        if left < FS // 2:
            break
        x = faded(x[:left], b=240 if len(x) <= left else 4800)
        s[at: at + len(x)] += x
        at += len(x)
        if not half and at > lead + 0.35 * (length - lead):
            at, half = at + int(rng.uniform(1.2, 2.0) * FS), True
        else:
            at += int(rng.uniform(*gap) * FS)
    return s


def whispers(rng, rows, role, split, first=0):
    """Clips of the people who whisper and are kept for this side, cut into phrases of at most 5 s."""
    from . import collect as C
    mine = sorted((k for k, w in role.items() if w == "felt" and rows[k]["author"] in C.WHISPERERS and rows[k]["split"] == split), key=int)
    for j in range(200):
        k = mine[(first + j) % len(mine)]
        x = tone((*C.place(rows[k]), int(k), "voice"))
        if x is None:
            continue
        x = np.trim_zeros(x.astype(np.float32) / 32768)
        for a in range(0, max(1, len(x) - FS), 5 * FS):
            yield x[a: a + 5 * FS] / (loud(x) + 1e-9) * 0.05


def after_loud(rng, voices, speaker):
    """Sentences of one speaker of AVID with one gain: loud ones first, soft and normal ones after them."""
    from .collect import AVID, decode
    from scipy.signal import resample_poly
    path, room = next(AVID.glob("Repositoty*.zip")), voices.studio(speaker)
    mine = {f: sorted(n for n, r in voices.avid.items() if r["speaker"] == speaker and r["force"] == f) for f in ("soft", "normal", "loud", "veryloud")}
    level = float(np.median([voices.avid[n]["loud"] for n in mine["normal"]]))
    for f in ["veryloud", "soft", "normal", "soft", "loud", "soft", "soft", "normal"] * 6:
        x = resample_poly(decode(path, voices.avid[mine[f][int(rng.integers(len(mine[f])))]]["where"])[0][:, 0], 160, 147).astype(np.float32)
        e = inside(x)
        if e:
            yield purified(x[e[0]: e[1]], room) * (0.05 / level)


def more():
    """Appends the scenes of MORE; the first 108 stay as they are, bit for bit."""
    mix, voice, rows = scenes()
    mix, voice, rows = np.array(mix[:108]), np.array(voice[:108]), [{k: v for k, v in r.items() if k != "n"} for r in rows[:108]]
    rng = np.random.default_rng(2027)
    voices, noises = Voices(rng), Noises(rng)
    rooms = sorted((REPAIR / "data" / "ace_single").rglob("*RIR*.wav"))
    people = sorted({r["speaker"] for r in voices.avid.values()})
    kinds = ["doors, keys, fans", "steady", "events", "events", "hum", "steady", "two", "doors, keys, fans"]
    new = {"mix": [], "voice": []}
    for j, kind in enumerate(MORE):
        if kind == "whisper":
            s, who, ratio = placed(rng, whispers(rng, noises.rows, noises.C.choose()[1], "final", 3 * j)), "whisper", (9, 15, 21, 28)[j // 2 % 4]
        else:                                                                    # (the ratio is that of the loud phrases)
            p = people[j // 2 % 4]
            s, who, ratio = placed(rng, after_loud(rng, voices, p)), f"avid {p}", (21, 28, 35, 24)[j // 2 % 4]
        room = ""
        if j % 3 == 1:
            p = rooms[int(rng.integers(len(rooms)))]
            h = read(p)
            k = int(np.abs(h).argmax())
            h = h[max(0, k - 48): k + int(1.2 * FS)] / np.abs(h).max()
            s, room = _convolve(s, h)[min(48, k):][:LENGTH], p.parent.parent.name
        level = 10 ** (rng.uniform(-27, -19) / 20)
        s = s / loud(s) * level
        noise = kinds[j // 2]
        v = noises.make(noise)
        x = s + v / (loud(v) + 1e-9) * level * 10 ** (-ratio / 20)
        k = min(1.0, 0.98 / float(np.abs(x).max()))
        new["mix"].append((x * k).astype(np.float32)), new["voice"].append((s * k).astype(np.float32))
        rows.append({"voice": kind, "who": who, "noise": noise, "ratio": ratio, "room": room})
    for name, old in (("mix", mix), ("voice", voice)):
        np.save(EXAM / f"{name}.new.npy", np.concatenate([old, np.stack(new[name])]))
        (EXAM / f"{name}.new.npy").replace(EXAM / f"{name}.npy")
    (EXAM / "scenes.json").write_text(json.dumps(rows, indent=0), encoding="utf-8")
    print(len(rows), "scenes")


MOCK = CACHE / "mock"
REHEARSAL = {"speech": 14, "books": 12, "soft after loud": 12, "singing": 9, "songs": 9, "calls": 5, "whisper": 3, "nobody": 4, "no noise": 8}


def rehearse():
    """The same kind of scenes from the people, noises and rooms that are kept for checks during training; nothing here is in the exam."""
    MOCK.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(77)
    noises, pools = Noises(rng, "valid"), {"speech": "speech", "books": "books", "singing": "singing", "songs": "songs", "calls": "felt", "no noise": "speech"}
    voices, role = Voices(rng, "valid"), noises.C.choose()[1]
    people = sorted({r["speaker"] for r in voices.avid.values()})
    names = json.loads((REPAIR / "cache" / "spaces.valid.json").read_text(encoding="utf-8"))["names"]
    rooms, measured = np.load(REPAIR / "cache" / "spaces.valid.npy", mmap_mode="r"), [i for i, n in enumerate(names) if not n.startswith("computed")]
    plan = [k for k, n in REHEARSAL.items() for _ in range(n)]
    kinds = ["events"] * 24 + ["doors, keys, fans"] * 16 + ["steady"] * 10 + ["hum"] * 4 + ["instruments"] * 8 + ["crowd"] * 4 + ["two"] * 10
    order, at = rng.permutation(len(plan)), rng.permutation(len(plan))
    out = {k: np.lib.format.open_memmap(MOCK / f"{k}.npy", "w+", np.float32, (len(plan), LENGTH)) for k in ("mix", "voice")}
    rows = []
    for i, kind in enumerate(plan):
        ratio = None if kind == "no noise" else RATIOS[at[i] % len(RATIOS)]
        s, level = np.zeros(LENGTH, np.float32), 10 ** (rng.uniform(-27, -19) / 20)
        if kind in ("soft after loud", "whisper"):
            lead = int(rng.uniform(0.3, 4.0) * FS)
            s = placed(rng, after_loud(rng, voices, people[i % len(people)]) if kind != "whisper" else whispers(rng, noises.rows, role, "valid", i), lead=lead, gap=(0.15, 1.2))
        elif kind != "nobody":
            d = np.load(CACHE / f"{pools[kind] if kind != 'no noise' or i % 2 else 'singing'}.valid.npy", mmap_mode="r")
            a, b = int(rng.uniform(0.3, 2.5) * FS), int(rng.uniform(0.3, 1.0) * FS)
            place = int((i * 0.618034 % 1) * max(1, len(d) - LENGTH))
            x = np.resize(np.array(d[place: place + LENGTH]), LENGTH).astype(np.float32) / 32768
            half = int(rng.uniform(6, 9) * FS)
            s[a: half] = faded(x[: half - a], b=2400)
            gap = half + int(rng.uniform(1.0, 3.0) * FS)
            s[gap: LENGTH - b] = faded(x[half: half + LENGTH - b - gap], b=2400)
        if kind != "nobody":
            if i % 3 == 1:
                s = _convolve(s, rooms[measured[int(rng.integers(len(measured)))]].astype(np.float32))[48:][:LENGTH]
            s = s / loud(s) * level
        v = np.zeros(LENGTH, np.float32)
        if ratio is not None:
            v = noises.make(kinds[order[i]])
            v = v / (loud(v) + 1e-9) * level * 10 ** (-ratio / 20)
        k = min(1.0, 0.98 / float(np.abs(s + v).max()))
        out["mix"][i], out["voice"][i] = (s + v) * k, s * k
        rows.append({"voice": kind, "noise": kinds[order[i]] if ratio is not None else "none", "ratio": ratio})
    (MOCK / "scenes.json").write_text(json.dumps(rows, indent=0), encoding="utf-8")
    print(len(plan), "scenes for the checks during training", flush=True)


def _convolve(x, h):
    from scipy.signal import fftconvolve
    return fftconvolve(x, h)[: len(x) + 64].astype(np.float32)


def scenes():
    return np.load(EXAM / "mix.npy", mmap_mode="r"), np.load(EXAM / "voice.npy", mmap_mode="r"), [{**r, "n": i} for i, r in enumerate(json.loads((EXAM / "scenes.json").read_text(encoding="utf-8")))]


def _one(job):
    system, i, gain = job
    x, s, _ = scenes()
    y = x[i] if system == "input" else np.load(EXAM / "out" / f"{system}.npy", mmap_mode="r")[i]
    return measure(x[i, RUNIN:], s[i, RUNIN:], np.array(y[RUNIN:]), gain=gain)


def score(names, workers=3, quick=False):
    """quick: the scenes of QUICK. Every system is measured with one gain; a scene may differ from it by 6 dB (measures.py)."""
    folder = EXAM / "scores"
    folder.mkdir(parents=True, exist_ok=True)
    n = len(scenes()[2])
    with ProcessPoolExecutor(workers) as pool:
        for name in names:
            there = n if name == "input" else len(np.load(EXAM / "out" / f"{name}.npy", mmap_mode="r"))
            todo = [i for i in (QUICK if quick else range(n)) if i < there]                        # (older outputs lack the scenes that were added)
            some = dict(zip(todo, pool.map(_one, [(name, i, None) for i in todo], chunksize=2)))
            own = {i: r["gain"] for i, r in some.items() if np.isfinite(r["gain"])}
            whole = float(np.median(list(own.values())))
            far = [i for i in own if abs(own[i] - whole) > 6]
            some.update(zip(far, pool.map(_one, [(name, i, float(np.clip(own[i], whole - 6, whole + 6))) for i in far])))
            for i in SPOILT:
                if i in some:
                    some[i].update(dict.fromkeys(("pause", "under", "wobble", "music", "open", "extra"), float("nan")))
            rows = [some.get(i, dict.fromkeys(NAMES, float("nan"))) for i in range(n)]
            (folder / f"{name}.json").write_text(json.dumps(rows), encoding="utf-8")
            table([name], head=name == names[0])
            if far:
                print(f"     its gain is {whole:+.1f} dB; {len(far)} scenes differ from it by more than 6 dB")


def sure(a, b, measure_, pick=lambda i: i["ratio"] is not None, rounds=2000):
    """Difference b - a of a measure and its 95 % range. People are drawn again, not scenes: two scenes of one person are not two opinions."""
    info, rng = scenes()[2], np.random.default_rng(1)
    ra, rb = (json.loads((EXAM / "scores" / f"{n}.json").read_text(encoding="utf-8")) for n in (a, b))
    people = {}
    for i, p, q in zip(info, ra, rb):
        if pick(i) and np.isfinite(p[measure_]) and np.isfinite(q[measure_]):
            people.setdefault(i["who"], []).append(q[measure_] - p[measure_])
    d = [np.array(v) for v in people.values()]
    boot = [np.concatenate([d[k] for k in rng.integers(len(d), size=len(d))]).mean() for _ in range(rounds)]
    return float(np.concatenate(d).mean()), float(np.percentile(boot, 2.5)), float(np.percentile(boot, 97.5))


KINDS = {"speech": ("ptdb", "books", "normal"), "soft after loud": ("soft after loud",), "whisper": ("whisper",), "soft": ("soft",), "loud": ("veryloud",), "singing": ("singer", "vocadito"), "calls": ("calls",)}


def table(names, head=True, pick=lambda i: i["ratio"] is not None, label=""):
    info = scenes()[2]
    if head:
        print(f"{label:30s}" + "".join(f"{k:>8s}" for k in NAMES))
    for name in names:
        rows = json.loads((EXAM / "scores" / f"{name}.json").read_text(encoding="utf-8"))
        rows = [r for r, i in zip(rows, info) if pick(i)]
        with np.errstate(all="ignore"):
            import warnings
            warnings.simplefilter("ignore")
            print(f"{name[:29]:30s}" + "".join(f"{np.nanmean([r[k] for r in rows]):8.2f}" for k in NAMES), flush=True)


if __name__ == "__main__":
    names = sys.argv[2:]
    if sys.argv[1] == "make":
        make()
    elif sys.argv[1] == "more":
        more()
    elif sys.argv[1] == "rehearse":
        rehearse()
    elif sys.argv[1] == "score":
        score([n for n in names if n != "--quick"] or ["input"] + sorted(p.stem for p in (EXAM / "out").glob("*.npy")), quick="--quick" in names)
    elif sys.argv[1] == "table":
        names = names or sorted(p.stem for p in (EXAM / "scores").glob("*.json"))
        table(names, label="all scenes with noise")
        table(names, pick=lambda i: i["ratio"] is None, label="no noise at all")
        for k, v in KINDS.items():
            table(names, pick=lambda i: i["voice"] in v and i["ratio"] is not None, label=k)
        for r in ((3, 9), (15, 21), (28, 35)):
            table(names, pick=lambda i: i["ratio"] in r, label=f"{r[0]} to {r[1]} dB")
