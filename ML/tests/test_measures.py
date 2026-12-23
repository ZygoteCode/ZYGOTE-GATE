"""Do the measures say what their names say? Made-up scenes with outputs whose faults are known.        python ML/tests/test_measures.py"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zgml.measures import FS, measure  # noqa: E402

good = True


def check(name, fine, value):
    global good
    good &= bool(fine)
    print(f"{'ok  ' if fine else 'FAIL'} {name:104s} {value}")


rng = np.random.default_rng(4)
t = np.arange(12 * FS) / FS
tones = sum(np.sin(2 * np.pi * 150 * h * (t + 0.002 * np.sin(2 * np.pi * 3 * t)) + h) / h ** 0.7 for h in range(1, 60)) * (1 + 0.4 * np.sin(2 * np.pi * 4 * t)) * 0.02
phrases = [(1.0, 2.6, 1.0), (3.4, 4.6, 0.12), (5.6, 7.2, 1.0), (8.4, 9.4, 0.12), (10.2, 11.2, 0.12)]                    # the second, fourth and fifth 18 dB softer
gate = np.zeros_like(t)
for a, b, g in phrases:
    gate += g * np.clip((t - a) / 0.004, 0, 1) * np.clip((b - t) / 0.05, 0, 1) * ((t >= a) & (t < b))
s = (tones * gate).astype(np.float32)
hiss = (rng.standard_normal(len(t)) * 2e-4).astype(np.float32)
rumble = (np.sin(2 * np.pi * 45 * t) * 0.01).astype(np.float32)
x = s + hiss
m = lambda y, x=x, **k: measure(x, s, y, slow=False, **k)
a = m(x)
check("untouched: nothing taken, nothing lost", abs(a["pause"]) < 0.01 and a["cut"] == 0 and a["gone"] == 0 and abs(a["begin"]) < 0.3, {k: round(a[k], 2) for k in ("pause", "cut", "gone", "begin")})
a = m(s)
check("the clean voice: pauses 45 dB down or more (a trace of the low cut's ringing remains), nothing lost", a["pause"] < -45 and a["cut"] < 0.01 and a["gone"] == 0 and a["late"] == 0, {k: round(a[k], 2) for k in ("pause", "cut", "gone", "late")})
a, b = m(1e-3 * x), m(1e-3 * x, gain=0.0)
check("everything 60 dB down: with the scene's own gain it looks perfect, with that of the product it is lost", a["cut"] < 0.01 and b["cut"] > 99 and b["gone"] == 100, f"cut {a['cut']:.1f} and {b['cut']:.1f} %")
soft = np.where((t > 3.3) & (t < 4.8) | (t > 8.3) & (t < 9.6) | (t > 10.1) & (t < 11.4), 0.05, 1.0).astype(np.float32)
a = m(x * soft)
check("the three soft phrases of five swallowed", 55 < a["gone"] < 65 and a["begin"] < -5, f"gone {a['gone']:.0f} %, cut {a['cut']:.1f} %")
late = np.ones_like(t)
for q, _, _ in phrases:
    late[int(q * FS): int((q + 0.05) * FS)] = 0.1
a = m(x * late.astype(np.float32))
check("every phrase opens 50 ms late", 40 <= a["late"] <= 60 and a["begin"] < -8, f"late {a['late']:.0f} ms, begin {a['begin']:.1f} dB")
a = m(s + hiss, x=s + hiss + rumble)
check("a low cut alone earns nothing", abs(a["pause"]) < 1.0, f"pause {a['pause']:.2f} dB")
a, b = m(s + 0.1 * hiss), m(s + 0.1 * hiss * (rng.random(len(t) // 1024 + 1) < 0.1).repeat(1024)[: len(t)] * 3.2)
check("20 dB less noise; what is left in shreds sounds worse than even hiss", abs(a["pause"] + 20) < 0.3 and b["wobble"] > a["wobble"] + 3, f"pause {a['pause']:.1f} dB, wobble {a['wobble']:.1f} and {b['wobble']:.1f}")
a, b = m(s + 1e-4 * hiss), m(s)
check("nobody hears the difference between -80 dB and nothing", abs(a["pause"] - b["pause"]) < 0.01 and abs(a["music"] - b["music"]) < 0.1, f"music {a['music']:.2f} and {b['music']:.2f}")
print("the measures are honest" if good else "A MEASURE LIES")
sys.exit(0 if good else 1)
