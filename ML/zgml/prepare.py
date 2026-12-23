"""Collects what training reads: flat 48 kHz arrays of 16 bit, opened as memory maps.

    python -m zgml.prepare [pool ...]        run inside ML/; writes ML/cache/<pool>.npy and .json; no names: all pools

  what the gate has to keep, every recording freed from its own background first (purified):
    speech   VCTK and TSP: sentences from a studio
    books    LibriVox: readers in 17 languages
    avid     50 speakers, each soft, normal, loud and very loud
    felt     ARCA23K and FSD50K: whispers, shouts, screams, laughter, crying
    singing  VocalSet: scales, arpeggios, long notes, and a little of the next
    songs    VocalSet: only the excerpts of songs, with words
  what it has to remove:
    dns      noises of the DNS Challenge 5: doors, keys, fans, chairs, eating
    sounds   ARCA23K and FSD50K: everything that is neither voice nor instrument
    notes    the same collections: instruments, what a singer's microphone hears of the band
    crowds   FSD50K: many people far away, applause

collect.py decides which clip goes where (docs/NEURAL_DATA.md) and has to run first. Archives are read as they were downloaded; what ZYGOTE
REPAIR collected (same owner, same licence rules) is read from its folder and never changed there.

Pools called `.final` serve the final figures; training never opens them. Nobody who recorded a sound is on two sides of the split, as far as
the collections name the authors. PTDB-TUG, vocadito and the rooms of the ACE challenge are kept for the final figures as a whole."""
from __future__ import annotations

import hashlib
import json
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
REPAIR = ROOT.parent / "ZYGOTE-REPAIR" / "ML"
CACHE, DATA = ROOT / "ML" / "cache", ROOT / "ML" / "data"
FS = 48000


def share(name, parts=100):
    return int(hashlib.md5(name.encode()).hexdigest(), 16) % parts


SIZE, HOP = 1024, 256
WINDOW = np.sqrt(np.hanning(SIZE + 1)[:-1]).astype(np.float32)


def _lines(x):
    """(sound without what lies below 45 to 75 Hz, its spectra, their smoothed power, power of 140 Hz to 9.4 kHz per frame)"""
    from scipy.fft import irfft, next_fast_len, rfft
    from scipy.ndimage import uniform_filter
    n = next_fast_len(len(x) + 4096, real=True)
    f = np.linspace(0, FS / 2, n // 2 + 1, dtype=np.float32)
    y = irfft(rfft(x.astype(np.float32), n) * (0.5 - 0.5 * np.cos(np.pi * np.clip((f - 45) / 30, 0, 1))), n)[: len(x)].astype(np.float32)
    p = np.pad(y, (SIZE - HOP, SIZE))
    k = (len(p) - SIZE) // HOP + 1
    X = rfft(np.lib.stride_tricks.sliding_window_view(p, SIZE)[::HOP][:k] * WINDOW, axis=1)
    P = X.real ** 2 + X.imag ** 2
    e = P[:, 3:200].sum(1)
    return y, X, uniform_filter(P, (5, 3), mode="nearest"), e


def _pauses(e):
    """Frames in the middle of 43 ms or more that lie 35 dB below the phrases or, in a noisy recording, near its lowest level."""
    from scipy.ndimage import minimum_filter1d
    loud = e[e > e.max() * 1e-3].mean()
    return np.flatnonzero(minimum_filter1d((e <= np.clip(4 * np.quantile(e, 0.05), loud * 10 ** -3.5, loud * 10 ** -2.5)).astype(np.uint8), 9, mode="nearest"))


def background(x):
    """Median power of every line in the pauses of a recording, or None if it has less than a tenth of a second of them."""
    _, _, P, e = _lines(x)
    rest = _pauses(e) if e.max() > 0 else []
    return np.median(P[rest[:: max(1, len(rest) // 1500)]], 0) if len(rest) >= 20 else None


def purified(x, known=None):
    """A voice without the background of its recording. Studios hiss, hum and rumble too, 20 to 70 dB below the voice; left in the voice, that
    would teach the gate to stay open in the pauses. The background is
      - everything below 45 to 75 Hz, where no voice has a tone;
      - in every line of the spectrum, the median power of the pauses. A line opens at four times that power. The median, because weak
        consonants lie in the pauses too;
      - at least `known`, the background of other recordings of the same person at the same microphone: sentences that were cut out tightly
        have no pauses of their own.
    A recording without any pause and nothing known: the level that a tenth of the frames do not reach, at least 30 dB below the loud ones, since
    nothing else tells a held note from a hum."""
    from scipy.fft import irfft
    y, X, P, e = _lines(x)
    if e.max() <= 0:
        return np.zeros_like(y)
    k, rest = len(X), _pauses(e)
    if len(rest) >= 12:
        floor = np.median(P[rest[:: max(1, len(rest) // 1500)]], 0)
    elif known is None:
        low, high = np.quantile(P[:: max(1, k // 1500)], [0.1, 0.95], axis=0)
        floor = np.minimum(low, high * 1e-3)
    else:
        floor = known
    if known is not None:
        floor = np.maximum(floor, known)
    X = X * np.sqrt(np.maximum(0, 1 - 4 * 1.15 * floor / np.maximum(P, 1e-20)))
    out = np.zeros(k * HOP + SIZE, np.float32)
    for j in range(4):
        part = (irfft(X[j::4], SIZE, axis=1).astype(np.float32) * WINDOW).ravel()
        out[j * HOP: j * HOP + len(part)] += part
    return out[SIZE - HOP: SIZE - HOP + len(x)] / 2


def inside(x):
    """Where a recording begins and ends without the silence at its ends, of which 0.15 s stay."""
    n = 960
    c = np.cumsum(np.r_[np.zeros(n // 2 + 1), x.astype(np.float64) ** 2, np.zeros(n // 2)])
    e = (c[n:] - c[:-n])[: len(x)] / n
    on = np.flatnonzero(e > e.max() * 1e-4) if len(e) else []
    return (max(0, on[0] - 7200), min(len(x), on[-1] + 7200)) if len(on) >= FS // 4 else None


def tone(job):
    """A clip of a sound: its loud parts at -26 dBFS, but never beyond full scale (a knock is short and high); short ends faded. Short clips are
    followed by a pause, so that single events stay single."""
    from .collect import decode
    from scipy.signal import resample_poly
    where, name, seed = job[:3]
    try:
        x, fs = decode(where, name)
    except Exception:
        return None
    x = x.mean(1)
    if fs != FS:
        g = np.gcd(fs, FS)
        x = resample_poly(x, FS // g, fs // g).astype(np.float32)
    x = x[: 40 * FS] - float(np.mean(x[: 40 * FS]))
    if len(x) < FS // 8 or not np.isfinite(x).all():
        return None
    if job[3:] == ("voice",):
        x = purified(x)
    n = 480
    e = np.sqrt((x[: len(x) // n * n].reshape(-1, n) ** 2).mean(1))
    if e.max() < 1e-5:
        return None
    loud = float(np.sqrt((e[e > e.max() * 10 ** -1.5] ** 2).mean()))
    x = x * min(0.05 / loud, 0.97 / float(np.abs(x).max()))
    r = np.linspace(0, 1, 240, dtype=np.float32)
    x[:240] *= r
    x[-240:] *= r[::-1]
    rest = int(np.random.default_rng(seed).uniform(0.1, 1.2) * FS) if len(x) < 5 * FS else 0
    return np.clip(np.pad(x, (0, rest)) * 32768, -32767, 32767).astype(np.int16)


_rooms: dict = {}


def studio_of(where, speaker, readings):
    """The background of a speaker of AVID, from the pauses of his long readings."""
    from .collect import decode
    from scipy.signal import resample_poly
    if speaker not in _rooms:
        found = []
        for name in readings:
            x, fs = decode(where, name)
            g = np.gcd(fs, FS)
            b = background(resample_poly(x[:, 0], FS // g, fs // g).astype(np.float32))
            if b is not None:
                found.append(b)
        _rooms[speaker] = np.median(found, 0) if found else None
    return _rooms[speaker]


def spoken(job):
    """Recordings of one speaker of AVID, one after the other: silence at the ends cut, one gain for the speaker, so that soft and very loud
    phrases (18 dB apart) keep their distance: a gate that knows only level phrases closes on the soft ones."""
    from .collect import decode
    from scipy.signal import resample_poly
    where, names, gain, speaker, readings = job
    room, out = studio_of(where, speaker, readings), []
    for name in names:
        x, fs = decode(where, name)
        g = np.gcd(fs, FS)
        x = resample_poly(x[:, 0], FS // g, fs // g).astype(np.float32)
        ends = inside(x)
        if ends is None:
            continue
        x = purified(x[ends[0]: ends[1]], room) * gain
        r = np.linspace(0, 1, 240, dtype=np.float32)
        x[:240] *= r
        x[-240:] *= r[::-1]
        out.append(np.clip(x * 32768, -32767, 32767).astype(np.int16))
    return np.concatenate(out) if out else None


def again(job):
    """A recording out of a pool of ZYGOTE REPAIR (levels and cuts are its own), freed from its background."""
    path, a, b = job
    x = purified(np.load(path, mmap_mode="r")[a: b].astype(np.float32) / 32768)
    r = np.linspace(0, 1, min(240, len(x) // 2), dtype=np.float32)
    x[: len(r)] *= r
    x[len(x) - len(r):] *= r[::-1]
    return np.clip(x * 32768, -32767, 32767).astype(np.int16)


def song(job):
    """A recording of somebody who sings, from its own file: silence at the ends cut, freed from its background, its loud parts at -26 dBFS."""
    from .collect import decode
    from scipy.signal import resample_poly
    x, fs = decode(None, job[0])
    g = np.gcd(fs, FS)
    x = resample_poly(x[:, 0], FS // g, fs // g).astype(np.float32)
    ends = inside(x)
    if ends is None:
        return None
    x = purified(x[ends[0]: ends[1]])
    e = (x[: len(x) // 960 * 960].reshape(-1, 960) ** 2).mean(1)
    x = x * min(0.05 / float(np.sqrt(e[e > e.max() * 1e-3].mean())), 0.97 / float(np.abs(x).max()))
    r = np.linspace(0, 1, 240, dtype=np.float32)
    x[:240] *= r
    x[-240:] *= r[::-1]
    return np.clip(x * 32768, -32767, 32767).astype(np.int16)


def pools():
    """(name, conversion, jobs, source) of every pool."""
    from . import collect as C
    mix = lambda name: share(name, 1 << 30)                                                  # an order that depends on nothing but the name
    rows, role = C.choose()
    author = {k: r["author"] for k, r in rows.items()}
    files = [p for part in ("dns5_freesound", "dns5_freesound_1") for p in (REPAIR / "data" / part).rglob("*.wav")]
    numbers = {C.number_of(p): C.split_of(author.get(C.number_of(p), C.number_of(p))) for p in files}
    near = C.too_near(numbers)
    count, jobs = {}, {}
    for p in sorted(files, key=lambda p: mix(p.name)):
        c, number = p.name.split("_Freesound")[0].rstrip("0123456789_"), C.number_of(p)
        split = numbers[number]
        if number in near:
            continue
        count[split, c] = count.get((split, c), 0) + 1
        if c not in ("breath_spit", "mislabeled_munching") and count[split, c] <= {"train": 2000}.get(split, 60):      # breaths belong to the voice; 5640 doors are too many
            jobs.setdefault(split, []).append((None, str(p), mix(p.name)))
    for split in ("train", "valid", "final"):
        yield f"dns.{split}", tone, jobs[split], "DNS Challenge 5, Freesound part (CC0 1.0)"
    for name, kind, source in (("sounds", "sound", "ARCA23K (CC0 1.0, CC BY 3.0) and FSD50K (CC0 1.0)"), ("notes", "music", "ARCA23K (CC0 1.0, CC BY 3.0) and FSD50K (CC0 1.0), instruments"),
                               ("crowds", "crowd", "FSD50K (CC0 1.0), crowds and applause"), ("felt", "felt", "ARCA23K (CC0 1.0, CC BY 3.0) and FSD50K (CC0 1.0): whispers, shouts, screams, laughter, crying")):
        for split in ("train", "valid", "final"):
            jobs = [(*C.place(rows[k]), int(k), *(("voice",) if kind == "felt" else ())) for k in sorted(rows, key=mix) if role[k] == kind and rows[k]["split"] == split]
            yield f"{name}.{split}", tone, jobs, source + "; docs/data/sounds_used.csv"
    if (CACHE / "avid.json").exists():
        rows = json.loads((CACHE / "avid.json").read_text(encoding="utf-8"))
        rows = {n: r for n, r in rows.items() if r["rate"] >= 44100 and r["peak"] < 0.999}   # a few files are clipped or have half the band
        path = next(C.AVID.glob("Repositoty*.zip"))
        for split in ("train", "valid", "final"):
            jobs = []
            for p in sorted({r["speaker"] for r in rows.values() if r["split"] == split}, key=lambda p: mix(f"avid{p}")):
                mine = sorted((n for n, r in rows.items() if r["speaker"] == p), key=mix)            # soft and loud in any order
                gain = min(0.05 / float(np.median([rows[n]["loud"] for n in mine if rows[n]["force"] == "normal"])), 0.97 / max(rows[n]["peak"] for n in mine))
                readings = sorted(rows[n]["where"] for n in mine if "para" in n and rows[n]["force"] in ("soft", "normal"))[:6]
                jobs += [(path, [rows[n]["where"] for n in mine[i: i + 16]], gain, p, readings) for i in range(0, len(mine), 16)]
            yield f"avid.{split}", spoken, jobs, "AVID, Aalto Vocal Intensity Database (CC BY 4.0)"
    root = ROOT.parent / "ZYGOTE-TUNE" / "Research" / "Datasets" / "VocalSet" / "extracted" / "FULL"
    who = lambda p: p.relative_to(root).parts[0]
    songs = sorted((p for p in root.glob("*/excerpts/**/*.wav") if "spoken" not in p.parts), key=lambda p: mix(p.name))
    for split in ("train", "valid"):                                                          # the same singers on the same sides as in `singing`
        mine = [p for p in songs if (split == "valid") == (who(p) in ("female3", "male3")) and who(p) not in ("female1", "female2", "male1", "male2")]
        if mine:
            yield f"songs.{split}", song, [(str(p),) for p in mine], "VocalSet (CC BY 4.0), excerpts of songs"
    for name in ("speech", "singing", "books"):
        for split in ("train", "valid", "final"):
            path = REPAIR / "cache" / f"{name}.{split}.npy"
            if path.exists():
                info = json.loads(path.with_suffix(".json").read_text(encoding="utf-8"))
                yield f"{name}.{split}", again, [(str(path), a, b) for a, b in zip(info["starts"][:-1], info["starts"][1:])], info["source"]


class Flat:
    """Writes one long array of 16 bit piece by piece, so that a pool of any length needs no memory. It gets its name when it is complete."""

    def __init__(self, path):
        self.path, self.n = path, 0
        self.f = open(path.with_suffix(".part"), "wb")
        self.f.write(self._head())

    def _head(self):
        return b"\x93NUMPY\x01\x00" + (118).to_bytes(2, "little") + ("{'descr': '<i2', 'fortran_order': False, 'shape': (%d,), }" % self.n).ljust(117).encode() + b"\n"

    def add(self, x):
        self.f.write(x.astype("<i2").tobytes())
        self.n += len(x)

    def close(self):
        self.f.seek(0)
        self.f.write(self._head())
        self.f.close()
        self.path.with_suffix(".part").replace(self.path)


def main():
    """Arguments: names of pools (sounds or sounds.train); none: all."""
    CACHE.mkdir(parents=True, exist_ok=True)
    only = sys.argv[1:]
    with ProcessPoolExecutor(3) as pool:
        for name, convert, jobs, source in pools():
            if (only and name not in only and name.split(".")[0] not in only) or not jobs:
                continue
            out, used, size = Flat(CACHE / f"{name}.npy"), 0, [len(j[1]) if convert is spoken else 1 for j in jobs]
            for a, k in zip(pool.map(convert, jobs, chunksize=8), size):
                if a is not None:
                    out.add(a)
                    used += k
            out.close()
            (CACHE / f"{name}.json").write_text(json.dumps({"source": source, "files": used, "hours": round(out.n / FS / 3600, 3)}), encoding="utf-8")
            print(f"{name}: {used} of {sum(size)} files, {out.n / FS / 3600:.2f} h, {source}", flush=True)


if __name__ == "__main__":
    main()
