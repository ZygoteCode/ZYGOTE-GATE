"""What the preparation takes out of a "clean" voice before it becomes the target: rumble, hum and hiss of its recording, but no part of the voice.

    python ML/tests/test_purified.py          on the processor, a few seconds"""
from __future__ import annotations

import math
import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml.prepare import FS, purified  # noqa: E402

clean = lambda x: torch.from_numpy(purified(x.numpy()))
torch.set_num_threads(2)
torch.manual_seed(1)
good, n = True, 6 * FS
t = torch.arange(n) / FS
db = lambda a, b: 10 * math.log10(float(a.pow(2).mean()) / float(b.pow(2).mean()) + 1e-14)


def check(name, value, limit):
    global good
    good &= value < limit
    print(f"{'ok  ' if value < limit else 'FAIL'} {name:72s} {value:7.1f} dB (limit {limit})")


tone = sum(torch.sin(2 * math.pi * 130 * h * t + 1.7 * h) / h for h in range(1, 40)) * 0.05          # a low voice, held
hiss = 3e-4 * torch.randn(n)
rumble = 0.01 * torch.sin(2 * math.pi * 17 * t) * (1 + 0.5 * torch.sin(2 * math.pi * 0.4 * t)) + 0.004 * torch.sin(2 * math.pi * 31 * t)
hum = 1e-3 * torch.sin(2 * math.pi * 100 * t) + 5e-4 * torch.sin(2 * math.pi * 300 * t)
ramp = lambda a, b: torch.clamp((t - a) / 0.02, 0, 1) * torch.clamp((b - t) / 0.02, 0, 1)
words = ramp(0.3, 1.2) + 0.1 * ramp(1.6, 2.4) + ramp(2.7, 4.0) + 0.3 * ramp(4.6, 5.7)                  # one phrase is 20 dB softer
pause = (words == 0) & (torch.nn.functional.max_pool1d((words > 0).float()[None, None], 2881, 1, 1440)[0, 0] == 0)
y = clean(tone * words + hiss + rumble + hum)
check("pauses: what is left of rumble, hum and hiss", db(y[pause], (hiss + rumble + hum)[pause]), -45)
for name, a, b in (("loud", 0.35, 1.15), ("soft", 1.65, 2.35)):
    i = slice(int(a * FS), int(b * FS))
    check(f"{name} phrase: error against the voice alone", db(y[i] - (tone * words)[i], (tone * words)[i]), -34 if name == "loud" else -14)
f = torch.fft.rfft(torch.randn(n)) * (torch.linspace(0, FS / 2, n // 2 + 1) > 5000)
s = torch.fft.irfft(f, n) * ramp(2.38, 2.50)                                                            # an "s" that ends the soft phrase, 38 dB below the loud ones
s = s / s[int(2.42 * FS): int(2.48 * FS)].pow(2).mean().sqrt() * (tone * words)[int(0.35 * FS): int(1.15 * FS)].pow(2).mean().sqrt() * 10 ** (-38 / 20)
y = clean(tone * words + s + hiss / 3 + rumble + hum)                                                      # 16 dB above the hiss
i = slice(int(2.42 * FS), int(2.48 * FS))
check("a weak consonant after the soft phrase: error", db(y[i] - (tone * words + s)[i], s[i]), -12)
i = slice(FS // 10, n - FS // 10)
y = clean(tone + hiss)                                                                                  # no pause at all
check("a note held from the first to the last moment stays: error", db(y[i] - tone[i], tone[i]), -34)
check("nothing in, nothing out", 0.0 if clean(torch.zeros(FS)).any() else -200.0, -100)
print("the background goes, the voice stays" if good else "SOMETHING IS WRONG")
sys.exit(0 if good else 1)
