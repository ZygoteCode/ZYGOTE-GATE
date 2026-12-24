"""Organises the recordings that the network learns from: which may be used, for what, on which side of the split, and who made them.
(run inside ML/; docs/NEURAL_DATA.md)

    python -m zgml.collect look          measures every clip of ARCA23K and of the CC0 part of FSD50K   -> ML/cache/look.*
    python -m zgml.collect sounds        licences, duplicates, hidden voices, roles, splits              -> ML/cache/sounds.json
    python -m zgml.collect avid          AVID: levels, speakers, splits                                  -> ML/cache/avid.json
    python -m zgml.collect report        what was kept and why; docs/data/sounds_used.csv with the authors
    python -m zgml.collect check         every pool that training reads: hours, levels, band, clipping, silence

ARCA23K was downloaded for this network. FSD50K's CC0 part and the DNS noises lie on ZYGOTE REPAIR's disk and are only read.

A gate for voices learns "voice" and "not voice". ARCA23K was made to study wrong labels, so its labels alone will not do: a recording of a
train with people talking would teach the gate to close on speech. Three sieves, each one strict because there is plenty of material:

  licence   only CC0 and CC BY (no NC, no Sampling+)
  words     clips whose titles, tags or descriptions speak of voices are left out
  sound     a small statistical classifier looks at every second of the rest, and clips with a stretch that sounds like a voice are left out.
            It is fitted to clips whose labels were checked by people (FSD50K), to ARCA's own speech and singing, and to clean voices.

Whispers, shouts, screams, laughter and crying are voices: they join the voices if the recording is clean enough. (Users complain that voice
cleaners mute them.) Coughs, sneezes, burps and chewing are not. Breaths and sighs stay out: the network treats breaths apart.

Splits go by author, not by clip: a tenth of the authors serves the final figures only, and none of their sounds is in a training pool. The DNS
files tell only the number of the recording; they go by that number, or by its author where another collection names one."""
from __future__ import annotations

import csv
import io
import json
import re
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

from .archives import Archive
from .prepare import CACHE, DATA, FS, REPAIR, ROOT, share

DOWN = DATA / "downloads"
ARCA, AVID, FSD = DOWN / "arca23k", DOWN / "avid", REPAIR / "data" / "fsd50k_cc0"

SPOKEN = {"Male_speech_and_man_speaking", "Female_speech_and_woman_speaking", "Child_speech_and_kid_speaking", "Female_singing", "Male_singing", "Singing", "Speech", "Conversation", "Speech_synthesizer"}
FELT = {"Screaming", "Giggle", "Crying_and_sobbing", "Laughter", "Chuckle_and_chortle", "Shout", "Yell", "Whispering"}
CROWD = {"Crowd", "Chatter", "Applause", "Cheering"}                                      # many people far away: a gate should close on them
BODY = {"Burping_and_eructation", "Chewing_and_mastication", "Cough", "Sneeze", "Fart", "Finger_snapping", "Clapping"}      # "male cough", "mouth": said of the sound itself
BREATH = {"Breathing", "Sigh", "Gasp", "Respiratory_sounds"}
MUSIC = {"Acoustic_guitar", "Bass_guitar", "Bowed_string_instrument", "Crash_cymbal", "Electric_guitar", "Gong", "Harp", "Organ", "Piano", "Rattle_(instrument)", "Snare_drum", "Trumpet",
         "Wind_chime", "Wind_instrument_and_woodwind_instrument"}
LEFT_OUT = {"Scratching_(performance_technique)"}                                         # records with voices on them
WRONG = {"72842", "72843", "219450", *map(str, range(180395, 180415))}                      # laughter among the noises, coughs that growl like a voice
# Two people who whisper are kept for the exam and two for the checks: their clips had all fallen to the training side. (None of their sounds is a noise.)
WHISPERERS = {"carmsie": "final", "pjhodson": "final", "RaspberryTickle": "valid", "germanio": "valid"}
MOST = {"music": 160, "sound": 330, "Fart": 80, "Burping_and_eructation": 100}               # clips per class, so that 2252 woodwinds do not outweigh the rest
WORDS = re.compile(r"\b(voices?|vocals?|vox|speech|speak(?:s|er|ers|ing)?|spoken|talk(?:s|ed|ing|er|ers)?|conversations?|sing(?:s|ing|er|ers)?|sung|lyrics?|choirs?|chant(?:s|ing)?|acapella|"
                   r"a cappella|rap|rapper|beat ?box(?:er|ing)?|narrat(?:or|ion|ing)|announce(?:r|rs|ment|ments)?|males?|females?|man|men|woman|women|girls?|boys?|child|children|childrens|kids?|toddler|"
                   r"baby|babies|people|persons?|crowds?|audience|radio|television|tv|laugh(?:s|ing|ter)?|giggl(?:e|es|ing)|shout(?:s|ing)?|scream(?:s|ing)?|yell(?:s|ing)?|whisper(?:s|ing)?|cry|cries|"
                   r"crying|moan(?:s|ing)?|grunt(?:s|ing)?|groan(?:s|ing)?|humming|mouth|throat|dialog(?:ue|ues)?|teacher|lady|guy|poem|prayer|muezzin|monks?|opera|soprano|tenor|vocal(?:oid|ist))\b", re.I)


# Coughs, burps and applause are described with words like "male" or "mouth". These words mean that somebody also speaks or sings.
SAID = re.compile(r"\b(speech|speak(?:s|ing)?|spoken|talk(?:s|ed|ing)?|conversations?|sing(?:s|ing|er|ers)?|sung|lyrics?|choirs?|chant(?:s|ing)?|acapella|a cappella|narrat(?:or|ion|ing)|"
                  r"announce(?:r|rs|ment|ments)?|attention|vocals?|vox|says?|saying|said|words?|phrases?|dialog(?:ue|ues)?|interview|laugh(?:s|ing|ter)?|scream(?:s|ing)?|shout(?:s|ing)?|"
                  r"yell(?:s|ing)?|moan(?:s|ing)?|whisper(?:s|ing)?|goo+l+)\b", re.I)


def licence(url):
    return "CC0 1.0" if "/zero/" in url else "CC BY 3.0" if "/by/3.0" in url else "CC BY 4.0" if "/by/4.0" in url else ""


def speaks_of_voices(*texts):
    return bool(WORDS.search(re.sub(r"[_\-./,;:()\[\]]+", " ", " ".join(texts))))


def number_of(path):
    """The number that Freesound gave to the recording of a DNS file; its name if there is none."""
    m = re.search(r"_(\d{3,7})_(?:\d+$|_)", path.stem)
    return m.group(1) if m else path.stem


def split_of(author):
    return "final" if share(author, 10) == 0 else "valid" if share(author, 13) == 5 else "train"


def too_near(numbers, reach=3):
    """People upload series, and their recordings get neighbouring numbers. Which numbers of a training side lie so close to a kept one? (Where both
    authors are known, 96 % of the direct neighbours are by the same one.) numbers: {number: split}."""
    kept = {int(n) for n, s in numbers.items() if n.isdigit() and s != "train"}
    return {n for n, s in numbers.items() if s == "train" and n.isdigit() and any(int(n) + d in kept for d in range(-reach, reach + 1))}


def items():
    """Every clip that its licence lets us use: number -> facts from the lists of the two collections. FSD50K goes first: people checked its labels."""
    import zipfile
    out = {}
    if (FSD / "clips.json").exists():
        for k, v in json.loads((FSD / "clips.json").read_text(encoding="utf-8")).items():
            path = FSD / v["kind"] / f"{k}.flac"
            if path.exists() and path.stat().st_size > 100 and v["licence"] == "CC0 1.0":     # some hundred files there are empty
                out[k] = {"from": "FSD50K", "name": path.as_posix(), "labels": v["labels"], "licence": v["licence"], "author": v["uploader"], "title": v["title"], "words": speaks_of_voices(v["title"])}
    if (ARCA / "ARCA23K.metadata.zip").exists():
        clips = json.loads(zipfile.ZipFile(ARCA / "ARCA23K.metadata.zip").read("ARCA23K.metadata/train.json"))
        table = zipfile.ZipFile(ARCA / "ARCA23K.ground_truth.zip").read("ARCA23K.ground_truth/train.csv").decode()
        label = {r["fname"]: r["label"] for r in csv.DictReader(io.StringIO(table))}
        for k, v in clips.items():
            if licence(v["license"]) and k not in out:
                out[k] = {"from": "ARCA23K", "name": f"ARCA23K.audio/{k}.wav", "labels": [label[k]], "licence": licence(v["license"]), "author": v["username"], "title": v["name"],
                          "words": speaks_of_voices(v["name"], v["description"], *v["tags"])}
    return out


_texts: dict = {}


def text_of(k, row):
    """Title, description and tags of a clip, as plain words."""
    import zipfile
    if not _texts and (ARCA / "ARCA23K.metadata.zip").exists():
        for n, v in json.loads(zipfile.ZipFile(ARCA / "ARCA23K.metadata.zip").read("ARCA23K.metadata/train.json")).items():
            _texts[n] = " ".join([v["name"], v["description"], *v["tags"]])
    return re.sub(r"[_\-./,;:()\[\]]+", " ", f"{row['title']} {_texts.get(k, '')}")


def place(row):
    """(archive or None, member or file), what decode() wants."""
    return (ARCA / "ARCA23K.audio.zip" if row["from"] == "ARCA23K" else None), row["name"]


# ------------------------------------------------------------------------------------------------ sound: features of every second
HOP, SIZE, BANDS = 256, 1024, 24                               # at half the rate of the recording


def features(x, fs):
    """x: mono. One row per half second (window 1 s): what tells a voice from other sounds: harmonic, with a pitch in the range of voices that
    moves, in syllables, with the spectrum of a mouth."""
    from scipy.fft import irfft, rfft
    from scipy.signal import resample_poly
    x = np.asarray(x, np.float32)
    if fs >= 32000:
        x, fs = resample_poly(x, 1, 2).astype(np.float32), fs / 2
    if len(x) < SIZE + HOP:
        x = np.pad(x, (0, SIZE + HOP - len(x)))
    f = np.lib.stride_tricks.sliding_window_view(x, SIZE)[::HOP] * np.hanning(SIZE).astype(np.float32)
    P = np.abs(rfft(f)) ** 2
    hz = np.fft.rfftfreq(SIZE, 1 / fs)
    edge = 80 * (8000 / 80) ** (np.arange(BANDS + 1) / BANDS)
    c = np.concatenate([np.zeros((len(P), 1)), np.cumsum(P, 1)], 1)
    k = np.searchsorted(hz, edge)
    k = np.maximum(k, k[0] + np.arange(BANDS + 1))
    L = 10 * np.log10((c[:, k[1:]] - c[:, k[:-1]]) / (k[1:] - k[:-1]) + 1e-9)
    level = 10 * np.log10(P.sum(1) + 1e-9)
    r = irfft(np.cbrt(np.where(hz < 5000, P, 0).astype(np.float32)))
    lo, hi = int(fs / 420), min(int(fs / 75), SIZE // 2)
    a = r[:, lo:hi] / np.maximum(r[:, :1], 1e-9)
    harmonic, pitch = a.max(1), np.log2(fs / (lo + a.argmax(1)))
    n, step = int(fs / HOP), int(fs / HOP / 2)
    top, rows = level.max(), []
    for s in range(0, max(1, len(level) - n // 2), step):
        w = slice(s, s + n)
        on = level[w] > top - 35
        if on.sum() < 8:
            continue
        l, h, p = L[w][on], harmonic[w][on], pitch[w][on]
        voiced = h > 0.45
        e = level[w] - level[w].mean()
        m = np.abs(np.fft.rfft(e * np.hanning(len(e)), 2 * n)) ** 2
        q = p[voiced] if voiced.sum() > 3 else np.array([7.5, 7.5])
        shape = l.mean(0)
        rows.append(np.r_[(shape - shape.mean()) / 10, l.std(0).reshape(6, 4).mean(1) / 5, h.mean() * 3, voiced.mean() * 2, np.median(q) - 7.5, min(q.std(), 1.0) * 3, min(np.abs(np.diff(q)).mean(), 0.5) * 10,
                          np.log10(m[4:17].sum() / (m[1:].sum() + 1e-9) + 1e-3), np.log10(e.std() + 0.1), on.mean(), harmonic[w].std() * 5])
    return np.array(rows, np.float32) if rows else np.zeros((0, BANDS + 15), np.float32)


_open: dict = {}


def decode(where, name):
    """(samples x channels, rate) of a member of an archive, or of a file if `where` is None."""
    import soundfile as sf
    if where is None:
        return sf.read(str(name), dtype="float32", always_2d=True)
    a = _open.get(where) or _open.setdefault(where, Archive(where))
    return sf.read(io.BytesIO(a.read(name)), dtype="float32", always_2d=True)


def looked(job):
    """Per clip: facts, and features of its first 40 s."""
    where, name = job
    try:
        x, fs = decode(where, name)
    except Exception as e:
        return name, {"error": str(e)[:80]}, None
    return name, facts_of(x, fs), features(x.mean(1)[: 40 * fs], fs)


def facts_of(x, fs):
    """span: dB between the loud and the quiet moments; band: the frequency below which 99.999 % of the energy lies."""
    y = x.mean(1)
    n = max(1, int(0.02 * fs))
    e = (y[: len(y) // n * n].reshape(-1, n) ** 2).mean(1) if len(y) >= n else np.array([float((y ** 2).mean())]) if len(y) else np.zeros(1)
    s = np.abs(np.fft.rfft(y[: 1 << 18] * np.hanning(min(len(y), 1 << 18)))) ** 2 if len(y) > 2048 else np.ones(9)
    c = np.cumsum(s) / max(s.sum(), 1e-20)
    return {"seconds": round(len(y) / fs, 3), "rate": fs, "channels": x.shape[1], "peak": round(float(np.abs(x).max()) if len(x) else 0.0, 4), "rms": float(np.sqrt((y ** 2).mean())) if len(y) else 0.0,
            "clipped": round(float((np.abs(x) > 0.999).mean()) if len(x) else 0.0, 5), "span": round(float(10 * np.log10((np.percentile(e, 95) + 1e-12) / (np.percentile(e, 10) + 1e-12))), 1),
            "band": int(np.searchsorted(c, 0.99999) * fs / 2 / len(c))}


def clean(r):
    """May this recording of a voice serve as what the gate has to keep? In training the limits are softer: shouts, laughter and whispers are rare, and
    what lies under them is taken out (prepare.purified). Checks and exam keep to the strict ones."""
    span, band, clipped, longest = (20, 5000, 0.01, 60) if r["split"] == "train" else (30, 7000, 0.002, 25)
    return r["span"] >= span and r["band"] >= band and r["clipped"] < clipped and 0.4 <= r["seconds"] <= longest


# ------------------------------------------------------------------------------------------------ the classifier: random features and least squares
def context(x, m=2):
    """Every window together with what surrounds it within a second: mean, spread, and the strongest signs of a voice."""
    p = np.pad(x, ((m, m), (0, 0)), mode="edge")
    a = np.stack([p[i: i + len(x)] for i in range(2 * m + 1)])
    return np.concatenate([x, a.mean(0), a.std(0), a.max(0)[:, BANDS + 6:]], 1)


class Sieve:
    """Tells windows of voice from others: 600 random kinks of the standardised features, weights in closed form (ridge regression)."""

    def __init__(self, voices, others, seed=1, width=600, ridge=30.0):
        rng = np.random.default_rng(seed)
        every = np.concatenate([x[:: max(1, len(x) // 12)] for x in voices + others])
        self.m, self.s = every.mean(0), every.std(0) + 1e-3
        self.A, self.b = rng.normal(0, 0.3, (every.shape[1], width)).astype(np.float32), rng.uniform(-1.5, 1.5, width).astype(np.float32)
        n = width + every.shape[1] + 1
        H, r = ridge * np.eye(n), np.zeros(n)
        for group, sign in ((voices, 1.0), (others, -1.0)):                                       # both sides weigh the same
            rows = np.concatenate([x[:: max(1, len(x) // 12)] for x in group])
            for i in range(0, len(rows), 20000):
                F = self._kinks(rows[i: i + 20000]).astype(np.float64)
                H += F.T @ F * (len(every) / 2 / len(rows))
                r += F.sum(0) * (sign * len(every) / 2 / len(rows))
        self.w = np.linalg.solve(H, r)

    def _kinks(self, X):
        Z = ((X - self.m) / self.s).astype(np.float32)
        return np.concatenate([np.maximum(0, Z @ self.A + self.b), Z, np.ones((len(Z), 1), np.float32)], 1)

    def __call__(self, x):
        """The strongest evidence for a voice in a clip, sustained for three windows (2 s)."""
        if not len(x):
            return -9.0
        y = self._kinks(x) @ self.w
        return float(np.convolve(np.pad(y, 1, mode="edge"), np.ones(3) / 3, "valid").max())


def clean_voices(seed=5):
    """Features of 6 s pieces of voices with 3 to 40 dB less noise, from ZYGOTE REPAIR's pools: people who talk or sing in a recording of
    something else sound like this."""
    rng, out = np.random.default_rng(seed), []
    noise = np.load(REPAIR / "cache" / "noise.train.npy", mmap_mode="r")
    for pool, pieces in (("speech", 90), ("singing", 80), ("books", 80)):
        path = REPAIR / "cache" / f"{pool}.train.npy"
        d = np.load(path, mmap_mode="r") if path.exists() else []
        for _ in range(pieces if len(d) else 0):
            i, j = int(rng.integers(0, len(d) - 6 * FS)), int(rng.integers(0, len(noise) - 6 * FS))
            out.append(context(features(d[i: i + 6 * FS].astype(np.float32) / 32768 + noise[j: j + 6 * FS].astype(np.float32) / 32768 * 10 ** (-rng.uniform(3, 40) / 20), FS)))
    return [out[i] for i in rng.permutation(len(out))]


# ------------------------------------------------------------------------------------------------ every clip is measured once
def look():
    """Facts and features of all clips, one file per collection, so that the rules can change without reading 20 GB again."""
    CACHE.mkdir(parents=True, exist_ok=True)
    every = items()
    for source in sorted({r["from"] for r in every.values()}):
        if source not in (sys.argv[2:] or [source]):
            continue
        ids = [k for k, r in every.items() if r["from"] == source]
        facts, feats = {}, []
        with ProcessPoolExecutor(3) as pool:
            for i, (k, (_, f, x)) in enumerate(zip(ids, pool.map(looked, [place(every[k]) for k in ids], chunksize=16))):
                facts[k] = {**f, "windows": 0 if x is None else len(x)}
                feats.append(np.zeros((0, BANDS + 15), np.float32) if x is None else x)
                if (i + 1) % 2000 == 0:
                    print(f"{source}: {i + 1} of {len(ids)}", flush=True)
        np.save(CACHE / f"look.{source}.npy", np.concatenate(feats).astype(np.float16))
        (CACHE / f"look.{source}.json").write_text(json.dumps(facts), encoding="utf-8")
        bad = [f["error"] for f in facts.values() if "error" in f]
        print(f"{source}: {len(ids)} clips, {sum(f.get('seconds', 0) for f in facts.values()) / 3600:.1f} h, {len(bad)} unreadable {sorted(set(bad))[:3]}", flush=True)


def measured():
    """(rows with their facts, features per clip) of everything that look() has seen."""
    every, rows, feats = items(), {}, {}
    for source in ("FSD50K", "ARCA23K"):
        if not (CACHE / f"look.{source}.json").exists():
            continue
        x, at = np.load(CACHE / f"look.{source}.npy").astype(np.float32), 0
        for k, f in json.loads((CACHE / f"look.{source}.json").read_text(encoding="utf-8")).items():
            if k in every:
                rows[k], feats[k] = {**every[k], **f}, x[at: at + f["windows"]]
            at += f["windows"]
    return rows, feats


def kind_of(r):
    """What the labels say: voice, felt, breath, crowd, body, music, sound."""
    l = set(r["labels"])
    voiced = l & (SPOKEN | FELT | {"Human_voice"})
    if l & CROWD and not l & SPOKEN:
        return "crowd"
    if voiced:
        other = l - SPOKEN - FELT - {"Human_voice", "Human_group_actions"}
        return "breath" if l & BREATH else "mixed" if other else "felt" if l & FELT else "voice"
    return "breath" if l & (BREATH - {"Respiratory_sounds"}) else "sound" if l & BODY else "music" if l & (MUSIC | {"Music", "Musical_instrument"}) else "sound"


def sounds():
    """Adds to every clip: kind, split, whether another collection has it, and how much it sounds like a voice (0 no, 1 maybe, 2 surely)."""
    rows, feats = measured()
    dns = {number_of(p) for part in ("dns5_freesound", "dns5_freesound_1") for p in (REPAIR / "data" / part).rglob("*.wav")}
    for k, r in rows.items():
        r["kind"], r["split"], r["twice"] = kind_of(r), split_of(r["author"]), k in dns
    feats = {k: context(x) for k, x in feats.items() if len(x)}
    held = lambda k: share("sieve" + rows[k]["author"], 4) == 0                              # a quarter of the authors only tests the sieve
    spoken = [k for k in feats if rows[k]["kind"] in ("voice", "felt")]
    others = [k for k in feats if rows[k]["kind"] in ("sound", "music") and not rows[k]["words"] and rows[k]["labels"][0] not in LEFT_OUT]
    voices, dirty = clean_voices(), set()
    cut = int(0.6 * len(voices))
    for turn in range(3):                                                                  # what the last sieve took for a voice is no longer an example of the opposite
        sieve = Sieve(voices[:cut] + [feats[k] for k in spoken if not held(k)], [feats[k] for k in others if not held(k) and k not in dirty])
        maybe, surely = np.quantile([sieve(x) for x in voices[cut:]], [0.08, 0.5])
        score = {k: sieve(x) for k, x in feats.items()}
        dirty = {k for k in others if rows[k]["from"] == "ARCA23K" and score[k] > surely}
    for k in rows:
        rows[k]["voice"] = int(score.get(k, -9) > maybe) + int(score.get(k, -9) > surely)
    share_of = lambda ks, v: f"{100 * np.mean([rows[k]['voice'] >= v for k in ks]):5.1f} %"
    print(f"limits: {maybe:.2f} finds 92 % and {surely:.2f} finds 50 % of clean voices with noise. Clips above them, authors that the sieve did not learn from:")
    for source in ("ARCA23K", "FSD50K"):
        for name, ks in (("speech, singing", [k for k in spoken if rows[k]["kind"] == "voice"]), ("screams, laughter, ...", [k for k in spoken if rows[k]["kind"] == "felt"]),
                         ("sounds", [k for k in others if rows[k]["kind"] == "sound"]), ("music", [k for k in others if rows[k]["kind"] == "music"])):
            ks = [k for k in ks if held(k) and rows[k]["from"] == source]
            if ks:
                print(f"  {source:8s} {name:24s} {share_of(ks, 1)}  {share_of(ks, 2)}   ({len(ks)} clips)")
    alike = {}
    for k in others:
        if rows[k]["from"] == "FSD50K":
            alike.setdefault(rows[k]["labels"][0], []).append(rows[k]["voice"] >= 1)
    alike = sorted(c for c, v in alike.items() if len(v) >= 10 and np.mean(v) > 0.25)
    print("classes that sound like voices even where people checked the labels:", ", ".join(alike))
    for r in rows.values():
        r["alike"] = r["labels"][0] in alike
    (CACHE / "sounds.json").write_text(json.dumps(rows), encoding="utf-8")


# ------------------------------------------------------------------------------------------------ AVID
def measure(job):
    """What the split and the levels need to know about a recording of AVID."""
    where, name = job
    try:
        x, fs = decode(where, name)
    except Exception as e:
        return name, {"error": str(e)[:80]}
    y, n = x[:, 0], int(0.02 * fs)
    if len(y) < 10 * n:
        return name, {"error": "too short"}
    e = (y[: len(y) // n * n].reshape(-1, n) ** 2).mean(1)
    m = min(len(y), 1 << 17)
    P = np.abs(np.fft.rfft(y[:m] * np.hanning(m))) ** 2
    q = lambda hz: P[int(hz / fs * m):].sum() / max(P[int(50 / fs * m):].sum(), 1e-20)
    return name, {"seconds": round(len(y) / fs, 3), "rate": fs, "channels": x.shape[1], "peak": float(np.abs(y).max()), "loud": float(np.sqrt(e[e > e.max() * 1e-3].mean())),
                  "span": round(float(10 * np.log10((np.percentile(e, 95) + 1e-12) / (np.percentile(e, 5) + 1e-12))), 1), "above4k": float(q(4000)), "above16k": float(q(16000))}


def avid():
    """The full-band part holds the microphone alone (the electroglottograph is only in the raw part); checked below by the treble and by the
    printed sound pressure levels, which the recorded level has to follow. Two women and two men check during training, two and two serve the
    final figures only."""
    path = next(AVID.glob("Repositoty*.zip"))
    a = Archive(path)
    names = {Path(n).name: n for n in a.names if n.lower().endswith(".wav") and not n.startswith("__MACOSX")}
    labels = {}
    for n in a.names:
        if n.lower().endswith("_fullband.csv") and not n.startswith("__MACOSX"):
            labels.update({r["Filename"]: r for r in csv.DictReader(io.StringIO(a.read(n).decode("utf-8-sig")))})
    print(f"{len(names)} recordings, {len(labels)} labels, {len(set(names) & set(labels))} belong together", flush=True)
    with ProcessPoolExecutor(3) as pool:
        facts = {Path(n).name: f for n, f in pool.map(measure, [(path, n) for n in names.values()], chunksize=32)}
    rows = {n: {"where": names[n], "speaker": int(labels[n]["Speaker_ID"]), "woman": labels[n]["Gender"] == "Female", "force": labels[n]["Intensity_category_label"],
                "spl": float(labels[n]["L_eqZF"]), **facts[n]} for n in names if n in labels}
    bad = {n: r["error"] for n, r in rows.items() if "error" in r}
    rows = {n: r for n, r in rows.items() if "error" not in r}
    of = lambda key, **want: np.array([r[key] for r in rows.values() if all(r[k] == v for k, v in want.items())])
    print(f"unreadable: {len(bad)} {list(bad.items())[:3]}; rates {set(of('rate'))}, channels {set(of('channels'))}, {of('seconds').sum() / 3600:.2f} h; peaks at full scale: {(of('peak') > 0.999).sum()}")
    people = {}
    for r in rows.values():
        people.setdefault(r["speaker"], r["woman"])
    split = {}
    for woman in (True, False):
        for i, p in enumerate(sorted((p for p in people if people[p] == woman), key=lambda p: share(f"avid{p}", 1 << 30))):
            split[p] = "final" if i < 2 else "valid" if i < 4 else "train"
    db = lambda v: 20 * np.log10(v + 1e-9)
    residual = []
    for p in sorted(people):
        e = db(of("loud", speaker=p)) - of("spl", speaker=p)
        residual.extend(e - np.median(e))
    print(f"level of the recording minus printed sound pressure level, spread within a speaker: {np.std(residual):.2f} dB (the throat sensor would not follow); 95 % within {np.percentile(np.abs(residual), 95):.2f} dB")
    print(f"share of the energy above 4 kHz: median {np.median(of('above4k')):.1e}, lowest percentile {np.percentile(of('above4k'), 1):.1e}")
    for f in ("soft", "normal", "loud", "veryloud"):
        rel = np.concatenate([db(of("loud", speaker=p, force=f)) - np.median(db(of("loud", speaker=p, force="normal"))) for p in people])
        print(f"  {f:9s} {len(rel)} files, {of('seconds', force=f).sum() / 3600:.2f} h, level against the speaker's normal voice: {np.percentile(rel, 5):+.1f} / {np.median(rel):+.1f} / {np.percentile(rel, 95):+.1f} dB, loud to quiet {np.median(of('span', force=f)):.0f} dB")
    for k in ("train", "valid", "final"):
        q = [p for p in people if split[p] == k]
        print(f"  {k}: speakers {sorted(q) if k != 'train' else len(q)}, {sum(people[p] for p in q)} women, {sum(of('seconds', speaker=p).sum() for p in q) / 3600:.2f} h")
    CACHE.mkdir(parents=True, exist_ok=True)
    (CACHE / "avid.json").write_text(json.dumps({n: {**r, "split": split[r["speaker"]]} for n, r in rows.items()}), encoding="utf-8")
    print("written", CACHE / "avid.json")


# ------------------------------------------------------------------------------------------------ what is used, for what
def choose():
    """(rows, role of every clip): sound, music, crowd, felt, or the reason why it stays out."""
    rows = json.loads((CACHE / "sounds.json").read_text(encoding="utf-8"))
    for r in rows.values():
        r["split"] = WHISPERERS.get(r["author"], r["split"])
    out, count = {}, {}
    for k in sorted(rows, key=lambda k: share(k, 1 << 30)):                             # in an order that depends on nothing but the number of the clip
        r = rows[k]
        c, kind = r["labels"][0], r["kind"]
        if "error" in r or r["seconds"] < 0.15 or r["rms"] < 1e-4:
            why = "unreadable, silent or too short"
        elif r["twice"]:
            why = "already among the DNS noises"
        elif k in WRONG and kind != "felt":
            why = "sounds like a voice"
        elif kind in ("voice", "mixed", "breath") or c in LEFT_OUT:
            why = {"mixed": "a voice together with something else", "breath": "breaths"}.get(kind, "speech, singing, turntables")
        elif kind == "felt":
            why = "felt" if clean(r) and (r["voice"] >= 1 or r["from"] == "FSD50K") else "a voice, but not clean enough"
        elif kind == "crowd":
            why = "crowd"
        elif r["words"] and not set(r["labels"]) & BODY:
            why = "its texts speak of voices"
        elif set(r["labels"]) & BODY and (r["voice"] >= 1 or SAID.search(text_of(k, r))):
            why = "a voice beside the sound"
        elif r["voice"] >= (2 if r["from"] == "FSD50K" or r["alike"] else 1):                                  # strict where the label may be wrong
            why = "sounds like a voice"
        elif count.get((r["split"], c), 0) >= MOST.get(c, MOST[kind]) // (1 if r["split"] == "train" else 5):
            why = "enough of its class"
        else:
            count[r["split"], c] = count.get((r["split"], c), 0) + 1
            why = kind
        out[k] = why
    return rows, out


USED = ("sound", "music", "crowd", "felt")


def report():
    rows, role = choose()
    for source in ("ARCA23K", "FSD50K"):
        mine = [k for k in rows if rows[k]["from"] == source]
        n = {}
        for k in mine:
            a = n.setdefault(role[k], [0, 0.0])
            a[0] += 1
            a[1] += rows[k].get("seconds", 0) / 3600
        print(f"{source}, {len(mine)} clips with a usable licence, {sum(h for _, h in n.values()):.1f} h:")
        for w, (a, h) in sorted(n.items(), key=lambda t: (t[0] not in USED, -t[1][0])):
            print(f"  {w:38s} {a:6d} clips {h:6.2f} h")
    used = [k for k, w in role.items() if w in USED]
    path = ROOT / "docs" / "data" / "sounds_used.csv"
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["freesound_id", "collection", "author", "licence", "role", "split", "class", "title"])      # CC BY asks for the title too
        for k in sorted(used, key=int):
            r = rows[k]
            w.writerow([k, r["from"], r["author"], r["licence"], role[k], r["split"], r["labels"][0], "" if r["licence"].startswith("CC0") else " ".join(r["title"].split())])
    people = {s: {rows[k]["author"] for k in used if rows[k]["split"] == s} for s in ("train", "valid", "final")}
    assert not people["train"] & people["final"] and not people["train"] & people["valid"] and not people["valid"] & people["final"]
    print(f"{path.relative_to(ROOT).as_posix()}: {len(used)} clips, {path.stat().st_size / 1024:.0f} KB; authors {({s: len(v) for s, v in people.items()})}, nobody on two sides")
    c = {}
    for k in used:
        c[rows[k]["labels"][0]] = c.get(rows[k]["labels"][0], 0) + 1
    print(f"{len(c)} classes:", ", ".join(f"{a} {b}" for a, b in sorted(c.items(), key=lambda t: -t[1])))


def check(seconds=4, pieces=120):
    """Looks at random pieces of every pool. All figures are medians, or shares of the pieces."""
    from .scenes import NOISES, SINGING, VOICES
    rng, total = np.random.default_rng(11), {}
    print(f"{'pool':16s} {'hours':>6s} {'files':>6s}  level dBFS (5/50/95 %)  floor  band kHz (5/50/95 %)  clipped  silent")
    for kind, names in (("voices", VOICES), ("singing", SINGING), ("noises", NOISES)):
        for split in ("train", "valid", "final"):
            for n in names:
                path = CACHE / f"{n}.{split}.npy"
                if not path.exists():
                    print(f"{n}.{split}: not there")
                    continue
                d, info = np.load(path, mmap_mode="r"), json.loads(path.with_suffix(".json").read_text(encoding="utf-8"))
                assert d.dtype == np.int16 and abs(len(d) / FS / 3600 - info["hours"]) < 1e-2
                total[kind, split] = total.get((kind, split), 0) + info["hours"]
                rows = []
                for _ in range(pieces):
                    i = int(rng.integers(0, max(1, len(d) - seconds * FS)))
                    x = d[i: i + seconds * FS].astype(np.float32) / 32768
                    e = 10 * np.log10((x[: len(x) // 960 * 960].reshape(-1, 960) ** 2).mean(1) + 1e-10)
                    P = np.cumsum(np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2)
                    loud = 10 * np.log10(np.mean(10 ** (e[e > e.max() - 30] / 10)))
                    rows.append((loud, np.percentile(e, 5), np.searchsorted(P, 0.99999 * P[-1]) / len(x) * FS / 1000, (np.abs(x) > 0.9995).mean() > 1e-4, e.max() < -70))
                r = np.array(rows, float)
                q = lambda c: "/".join(f"{v:.0f}" for v in np.percentile(r[:, c], [5, 50, 95]))
                print(f"{n + '.' + split:16s} {info['hours']:6.2f} {info['files']:6d}  {q(0):>22s}  {np.median(r[:, 1]):5.0f}  {q(2):>20s}  {100 * r[:, 3].mean():5.1f} %  {100 * r[:, 4].mean():4.1f} %", flush=True)
    print("hours:", ", ".join(f"{k} {s} {h:.1f}" for (k, s), h in total.items()))


if __name__ == "__main__":
    {"look": look, "sounds": sounds, "avid": avid, "report": report, "check": check}[sys.argv[1]]()
