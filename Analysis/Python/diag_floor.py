"""Diagnostic: noise-floor estimate and confidence on synthetic labelled speech."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import render, signals  # noqa: E402

fs = 48000.0
s = signals.speech_like(fs, 12.0, word_db=-18.0, floor_db=-66.0)
r = render.render("zsca", s.x, fs, {"defaults": "Podcast"})
floor = r.column("floor")
conf = r.column("floor_confidence")
act = r.column("activity")
for t in (1, 2, 3, 4, 6, 8, 10, 11.5):
    i = int(t * fs)
    print(f"t={t:5.1f}s floor={floor[i]:7.2f} conf={conf[i]:.2f} active={act[i]:.0f}")
print("pause fraction (labelled):", sum(g.end - g.start for g in s.segments if g.label == "pause") / s.x.shape[1])
