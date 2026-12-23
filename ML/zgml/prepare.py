"""Collects what training reads: flat 48 kHz arrays of 16 bit, opened as memory maps.

    python -m zgml.prepare [extra] [new]        run inside ML/; writes ML/cache/<pool>.npy and .json

The voices, the singing, half of the noises, the breaths and the rooms were prepared by ZYGOTE REPAIR (same owner, same licence rules, same
split) and are read from its folder without a copy. `extra` adds the noises that REPAIR left aside because it wanted classes of equal size:
a gate needs exactly those (keys, doors, chairs, eating). `new` adds collections that were downloaded into ML/data after the owner's
approval (docs/NEURAL_DATA.md); a collection that is not there is skipped.

Kept apart for the final figures, never prepared here: a tenth of the noises (by hash of the file name), PTDB-TUG, vocadito, the rooms of the
ACE challenge."""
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


def read(path):
    import soundfile as sf
    from scipy.signal import resample_poly
    x, fs = sf.read(str(path), dtype="float32", always_2d=True)
    x = x[:, 0]
    if fs != FS:
        g = np.gcd(fs, FS)
        x = resample_poly(x, FS // g, fs // g).astype(np.float32)
    return x


def level(x, rms):
    return np.clip(x * (0.05 / (rms + 1e-9)) * 32768, -32767, 32767).astype(np.int16)


def sound(path):
    try:
        x = read(path)
    except Exception:
        return None
    r = float(np.sqrt(np.mean(x ** 2))) if len(x) else 0.0
    return None if len(x) < FS or r < 1e-4 else level(x, r)


def voice(path):
    """One recording, silence at the ends cut to 0.15 s, loud parts at -26 dBFS."""
    try:
        x = read(path)
    except Exception:
        return None
    n = 960
    c = np.cumsum(np.r_[np.zeros(n // 2 + 1), x.astype(np.float64) ** 2, np.zeros(n // 2)])
    e = (c[n:] - c[:-n])[: len(x)] / n
    on = np.flatnonzero(e > e.max() * 1e-4) if len(e) else []
    if len(on) < FS // 2:
        return None
    a, b = max(0, on[0] - 7200), on[-1] + 7200
    e = e[a:b]
    return level(x[a:b], float(np.sqrt(np.mean(e[e > e.max() * 1e-3]))))


def noise_class(p):
    return p.name.split("_Freesound")[0].rstrip("0123456789_")


def extra():
    """The files of the two DNS 5 parts that are not in REPAIR's noise pool and not held out."""
    files = [p for part in ("dns5_freesound", "dns5_freesound_1") for p in (REPAIR / "data" / part).rglob("*.wav") if share(p.name, 10) != 0]
    files.sort(key=lambda p: share(p.name, 1 << 30))
    count, rest = {}, []
    for p in files:
        k = noise_class(p)
        if k in ("breath_spit", "mislabeled_munching"):
            continue                                          # breaths belong to the voice
        count[k] = count.get(k, 0) + (k != "munching")
        if k == "munching" or 900 < count[k] <= 900 + {"door": 1100}.get(k, 10 ** 6):
            rest.append(p)
    source = "DNS Challenge 5, Freesound part (CC0 1.0), files not used by ZYGOTE REPAIR"
    yield "extra.train", sound, [p for p in rest if share(p.name, 13) != 5], source
    yield "extra.valid", sound, [p for p in rest if share(p.name, 13) == 5][:80], source


def new():
    """Collections fetched after approval, unpacked below ML/data/<name>."""
    d = DATA / "avid"
    if d.exists():
        f = sorted(d.rglob("*.wav"))
        yield "avid.train", voice, f, "AVID (CC BY 4.0)"
    d = DATA / "thorsten_emotional"
    if d.exists():
        yield "thorsten.train", voice, sorted(d.rglob("*.wav")) + sorted(d.rglob("*.flac")), "Thorsten-Voice emotional (CC0 1.0)"
    d = DATA / "arca23k"
    if d.exists():
        wanted = json.loads((d / "selected.json").read_text(encoding="utf-8"))   # clips under CC0 or CC BY without voices
        f = [p for p in sorted(d.rglob("*.wav")) if p.stem in wanted]
        yield "arca.train", sound, [p for p in f if share(p.name, 10) != 0 and share(p.name, 13) != 5], "ARCA23K, clips under CC0 and CC BY 4.0"
        yield "arca.valid", sound, [p for p in f if share(p.name, 10) != 0 and share(p.name, 13) == 5][:400], "ARCA23K, clips under CC0 and CC BY 4.0"


def main():
    CACHE.mkdir(parents=True, exist_ok=True)
    jobs = [j for name in (sys.argv[1:] or ["extra", "new"]) for j in {"extra": extra, "new": new}[name]()]
    with ProcessPoolExecutor(4) as pool:
        for name, convert, files, source in jobs:
            parts = [a for a in pool.map(convert, files, chunksize=16) if a is not None]
            if not parts:
                print(f"{name}: nothing found", flush=True)
                continue
            starts = np.cumsum([0] + [len(a) for a in parts])
            x = np.lib.format.open_memmap(CACHE / f"{name}.npy", "w+", np.int16, (int(starts[-1]),))
            for a, s in zip(parts, starts):
                x[s: s + len(a)] = a
            x.flush()
            (CACHE / f"{name}.json").write_text(json.dumps({"source": source, "files": len(parts), "hours": round(starts[-1] / FS / 3600, 3)}), encoding="utf-8")
            print(f"{name}: {len(parts)} files, {starts[-1] / FS / 3600:.2f} h, {source}", flush=True)


if __name__ == "__main__":
    main()
