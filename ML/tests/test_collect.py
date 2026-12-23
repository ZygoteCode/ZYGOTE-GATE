"""The rules that decide which recording is used for what, and the pools' file format, on made-up examples.

    python ML/tests/test_collect.py          on the processor, a few seconds; needs no collection on the disk"""
from __future__ import annotations

import sys
import tempfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml import collect as C, prepare as P  # noqa: E402

good = True


def check(name, value):
    global good
    good &= bool(value)
    print(f"{'ok  ' if value else 'FAIL'} {name}")


cc = "http://creativecommons.org/"
check("licences: CC0 and CC BY pass, NC, Sampling+ and unknown ones do not",
      [C.licence(cc + u) for u in ("publicdomain/zero/1.0/", "licenses/by/3.0/", "licenses/by/4.0/", "licenses/by-nc/3.0/", "licenses/sampling+/1.0/", "x")] == ["CC0 1.0", "CC BY 3.0", "CC BY 4.0", "", "", ""])
check("words: voices are noticed, look-alikes are not", all(C.speaks_of_voices(t) for t in ("Train, people talking", "male_voice.wav", "old TV", "Kids-playing")) and
      not any(C.speaks_of_voices(t) for t in ("public domain", "Yellowstone river", "crystal glass", "performance", "management", "embankment")))
kind = lambda *labels: C.kind_of({"labels": list(labels)})
check("kinds", [kind("Male_speech_and_man_speaking"), kind("Whispering", "Human_voice"), kind("Whispering", "Speech", "Human_voice"), kind("Laughter", "Human_voice", "Bird"), kind("Sigh", "Human_voice"),
                kind("Cough", "Respiratory_sounds"), kind("Breathing", "Respiratory_sounds"), kind("Crowd", "Human_voice"), kind("Piano", "Music"), kind("Trumpet"), kind("Slam"), kind("Giggle")] ==
      ["voice", "felt", "felt", "mixed", "breath", "sound", "breath", "crowd", "music", "music", "sound", "felt"])
check("numbers of DNS files", [C.number_of(Path(n)) for n in ("door_Freesound_validated_79711_9.wav", "mislabeled_munching_Freesound_validated_153524__eakoontz__eating-chips_11.wav", "fan_x.wav")] == ["79711", "153524", "fan_x"])
names = [f"author {i}" for i in range(20000)]
sides = [C.split_of(n) for n in names]
check(f"split: a tenth final ({sides.count('final') / 200:.1f} %), some valid ({sides.count('valid') / 200:.1f} %), the same every time",
      abs(sides.count("final") / 20000 - 0.1) < 0.01 and abs(sides.count("valid") / 20000 - 0.069) < 0.01 and sides == [C.split_of(n) for n in names])

rng = np.random.default_rng(1)
with tempfile.TemporaryDirectory() as t:
    path = Path(t) / "x.npy"
    f, parts = P.Flat(path), [rng.integers(-32767, 32768, n).astype(np.int16) for n in (5, 70000, 1, 123)]
    for x in parts:
        f.add(x)
    check("a pool has no name before it is complete", not path.exists())
    f.close()
    y = np.load(path, mmap_mode="r")
    check("numpy reads the pool back", y.dtype == np.int16 and np.array_equal(y, np.concatenate(parts)))
    del y

    import soundfile as sf
    n, fs = 44100, 44100
    knock = np.zeros((n, 2), np.float32)
    knock[9000:9400] = (rng.normal(0, 0.3, 400) * np.exp(-np.arange(400) / 60)).astype(np.float32)[:, None]
    steady = (rng.normal(0, 0.01, (n * 6, 1)) + 0.2).astype(np.float32)                          # with an offset
    for name, x in (("1", knock), ("2", steady), ("3", np.zeros((n, 1), np.float32))):
        sf.write(Path(t) / f"{name}.wav", x, fs, subtype="FLOAT")
    a, b, c = (P.tone((None, str(Path(t) / f"{i}.wav"), i)) for i in (1, 2, 3))
    peak = np.abs(a.astype(float)).max() / 32768
    check(f"a knock keeps its peak below full scale ({peak:.3f}) and gets a pause after it", 0.3 < peak <= 0.971 and 1.09 * P.FS < len(a) < 2.21 * P.FS and not a[-4000:].any())
    level = 20 * np.log10(np.sqrt(np.mean((b[960:-960] / 32768.0) ** 2)))
    check(f"steady noise: {level:.1f} dBFS, no offset, 48 kHz", abs(level + 26) < 0.3 and abs(np.mean(b)) < 5 and abs(len(b) - 6 * P.FS) < 3)
    check("silence is refused", c is None)
print("the rules hold" if good else "A RULE IS BROKEN")
sys.exit(0 if good else 1)
