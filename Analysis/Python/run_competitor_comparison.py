"""Measured comparison with competing plug-ins (docs/MEASUREMENT_PROTOCOL.md section 4.13).

Every plug-in - ZYGOTE GATE's own VST3 included - goes through the same VST3 host (zygate_host:
JUCE's VST3 hosting, 48 kHz, stereo, 512-sample blocks, latency compensated with the latency the
plug-in reports), the same files and the same analysis. Parameters are set by name and the texts
actually set are stored with the results. Only plug-ins installed on this machine, with their own
licences, are used; nothing is redistributed.

Limiters (ceiling -1 dB, true peak where the plug-in has it, input drive +6 dB unless stated; oversampling
4x where it is the plug-in's true-peak setting; ZYGOTE GATE at 1x, because there the oversampling serves
only the soft clipper - its true-peak detection is 4x at every setting):
  true peak       worst output peak on the stress signals: 32x FFT reference, and the 4x reading of a
                  BS.1770 meter (what most meters show)
  THD             100 Hz sine at 6 dB of gain reduction
  IMD             SMPTE 60 Hz + 7 kHz (4:1), 6 dB over: sidebands at 7 kHz +- 60 / 120 Hz
  transients      drum-like bursts +4 dB over: energy change 3 ms before each hit (pre-dip) and over
                  the 100 ms after it, re the input times the drive
  loudness        integrated LUFS (BS.1770-4) of speech driven +6 dB into the ceiling, its true peak
  latency         reported, and the residual delay of the compensated output (cross-correlation)
  CPU             processing time / audio time, best of 3 passes, % of one core

Gates (speech of the PTDB-TUG speakers held out from the Voice Focus tuning, over -60 dBFS pink room
noise with clicks, thumps and rustle in the pauses; and synthetic reverberant speech for tails):
  output re input energy (dB) over labelled regions - voiced, soft voiced, unvoiced, word-initial
  unvoiced, the noise events, the pause noise (event samples excluded), reverberant tails - plus
  gate openings per second. Same intent for every gate (threshold 18 dB over the -60 dBFS floor,
  range 24 dB where there is one, attack 1.5 ms, hold 80 ms, release 250 ms, lookahead 1.5 ms where
  there is one); each competitor is also run at -6 and +6 dB of threshold so that the comparison can
  be made at equal speech preservation.

usage: python run_competitor_comparison.py [--only limiters|gates] [--write]
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import metrics, signals  # noqa: E402
import run_voice_gate as VG  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "build" / "release" / "Tools" / "zygate_host.exe"
OURS = ROOT / "build" / "release" / "Source" / "ZygoteGate_artefacts" / "Release" / "VST3" / "ZYGOTE GATE.vst3"
VST3 = Path("C:/Program Files/Common Files/VST3")
FS = 48000.0


# ------------------------------------------------------------------------------------------------
def host_render(path: Path, x: np.ndarray, sets: dict, name: str = "", repeats: int = 1, timeout: int = 900):
    """Renders x (channels, samples) through the plug-in; returns (output aligned to x, metadata)."""
    x = np.atleast_2d(x)
    if x.shape[0] == 1:
        x = np.vstack([x, x])
    with tempfile.TemporaryDirectory(prefix="zg_cmp_") as tmp:
        tmp = Path(tmp)
        src, dst, js = tmp / "in.wav", tmp / "out.wav", tmp / "meta.json"
        wavfile.write(src, int(FS), np.ascontiguousarray(x.T.astype(np.float32)))
        cmd = [str(HOST), "--render", str(path), "--in", str(src), "--out", str(dst), "--json", str(js),
               "--repeats", str(repeats), "--block", "512", "--warmup", "1.0", "--tail", "0.5"]
        if name:
            cmd += ["--name", name]
        for k, v in sets.items():
            cmd += ["--set", f"{k}={v}"]
        done = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        if done.returncode != 0:
            raise RuntimeError(f"{path.name}: {done.stderr.strip()[:400]}")
        _, y = wavfile.read(dst)
        meta = json.loads(js.read_text(encoding="utf-8"))
    y = y.T.astype(np.float64)[:, : x.shape[1]]
    return y, meta


def k_weight(x):
    """BS.1770 K-weighting at 48 kHz (the published coefficients)."""
    b1, a1 = [1.53512485958697, -2.69169618940638, 1.19839281085285], [1.0, -1.69065929318241, 0.73248077421585]
    b2, a2 = [1.0, -2.0, 1.0], [1.0, -1.99004745483398, 0.99007225036621]
    return lfilter(b2, a2, lfilter(b1, a1, x, axis=-1), axis=-1)


def lufs_integrated(x):
    """BS.1770-4 integrated loudness (400 ms blocks, 75 % overlap, -70 LUFS and -10 LU gates)."""
    z = k_weight(np.atleast_2d(x)) ** 2
    n, hop = int(0.4 * FS), int(0.1 * FS)
    blocks = np.array([z[:, i:i + n].mean(axis=1).sum() for i in range(0, z.shape[1] - n + 1, hop)])
    lk = -0.691 + 10 * np.log10(np.maximum(blocks, 1e-30))
    blocks = blocks[lk > -70.0]
    if not len(blocks):
        return -200.0
    rel = -0.691 + 10 * np.log10(blocks.mean()) - 10.0
    gated = blocks[-0.691 + 10 * np.log10(blocks) > rel]
    return float(-0.691 + 10 * np.log10(gated.mean()))


def residual_lag(x, y):
    """Delay of y re x by cross-correlation (0 when the reported latency is right)."""
    a, b = x[0][: int(4 * FS)], y[0][: int(4 * FS)]
    c = np.fft.irfft(np.fft.rfft(b, 2 * len(a)) * np.conj(np.fft.rfft(a, 2 * len(a))))
    k = int(np.argmax(np.abs(c)))
    return k if k < len(a) else k - 2 * len(a)


# ------------------------------------------------------------------------------------------------
# Plug-ins. "sets" are the parameter texts; everything else stays at the plug-in's default.
def ours(extra: dict) -> dict:
    return {"path": OURS, **extra}


LIMITERS = [
    ("ZYGOTE GATE 0.3, Standard", ours({"sets": {"Gate On": "Off", "Expander On": "Off", "Limiter On": "On", "Limiter Input": "6.0 dB",
                                                 "Limiter Threshold": "-1.0 dB", "Limiter Ceiling": "-1.0 dB", "True Peak": "On",
                                                 "Oversampling": "1x", "Latency Mode": "Standard"}})),
    ("ZYGOTE GATE 0.3, Compact TP", ours({"sets": {"Gate On": "Off", "Expander On": "Off", "Limiter On": "On", "Limiter Input": "6.0 dB",
                                                   "Limiter Threshold": "-1.0 dB", "Limiter Ceiling": "-1.0 dB", "True Peak": "On",
                                                   "Oversampling": "1x", "Latency Mode": "Compact TP"}})),
    ("FabFilter Pro-L 2", {"path": VST3 / "FabFilter" / "FabFilter Pro-L 2.vst3",
                           "sets": {"Gain": "6.00 dB", "Output Level": "-1.00 dBTP", "True Peak Limiting": "On", "Oversampling": "4x"}}),
    ("iZotope Ozone 12 Maximizer", {"path": VST3 / "iZotope" / "Ozone 12 Maximizer.vst3",
                                    "sets": {"MAX: Input Gain": "6,00", "MAX: Output Level": "-1,00"}}),
    ("Sonible smart:limit", {"path": VST3 / "Sonible" / "smartlimit.vst3",
                             "sets": {"Gain": "6.0", "Limit": "-1.0", "True Peak Limiting Enabled": "on"}}),
    ("Sonible pure:limit", {"path": VST3 / "Sonible" / "purelimit.vst3", "sets": {"Gain": "6.0", "Limit": "-1.0"}}),
    ("IK Multimedia Brickwall Limiter", {"path": VST3 / "IK Multimedia" / "Brickwall Limiter v6.vst3",
                                         "sets": {"Input": "6.0 dB", "Output Ceiling": "-1.0 dB"}}),
]


def gate_sets_ours(voice: float, expander: bool = False) -> dict:
    return {"Gate On": "On", "Expander On": "On" if expander else "Off", "Limiter On": "Off", "Gate Threshold Mode": "Adaptive",
            "Gate Floor Offset": "18.0 dB", "Gate Range": "24.0 dB", "Gate Attack": "1.5 ms", "Gate Hold": "80.0 ms",
            "Gate Release": "250.0 ms", "Gate Hysteresis": "8.0 dB", "Tail Preservation": "70 %", "Breath Preservation": "50 %",
            "Lookahead": "1.5 ms", "Voice Focus": f"{voice * 100:.0f} %"}


def gates(threshold_db: float):
    t = threshold_db
    return [
        # Classic, Pro-G's default style (its Vocal style does not close on steady noise 18 dB under the
        # threshold with these settings and lowers the loud part by 1-5 dB: measured, not a fair stand-in)
        ("FabFilter Pro-G (Classic)", {"path": VST3 / "FabFilter" / "FabFilter Pro-G.vst3",
                                     "sets": {"Style": "Classic", "Threshold": f"{t:.2f} dB", "Range": "24.00 dB", "Attack": "1.500 ms",
                                              "Hold": "80.00 ms", "Release": "250.0 ms", "Lookahead Enabled": "Enabled",
                                              "Lookahead": "1.500 ms"}}),
        ("iZotope Nectar 4 Gate", {"path": VST3 / "iZotope" / "Nectar 4 Gate.vst3",
                                   "sets": {"GATE: Open": f"{t:.2f}", "GATE: Close": "6,00", "GATE: Attack": "1,50",
                                            "GATE: Release": "250,00", "GATE: Ratio": "50,00"}}),
        ("iZotope Neutron 5 Gate", {"path": VST3 / "iZotope" / "Neutron 5 Gate.vst3",
                                    "sets": {f"G1 B{b} {k}": v for b in (1, 2, 3) for k, v in
                                             (("Open", f"{t:.2f}"), ("Close", "6,00"), ("Attack", "1,50"), ("Release", "250,00"),
                                              ("Hold", "0,08"), ("Ratio", "30,00"))}}),
    ]


VOICEGATE = [(f"Accentize VoiceGate 2 (sensitivity {s})", {"path": VST3 / "Accentize" / "Accentize-VoiceGate2.vst3",
                                                         "sets": {"Sensitivity": str(s), "Reduction": "24.0"}}) for s in (25, 50, 75)]


# ------------------------------------------------------------------------------------------------
def limiter_material():
    ns = {"__file__": str(Path(__file__).parent / "run_m12_measurements.py"), "__name__": "m12"}
    exec((Path(__file__).parent / "run_m12_measurements.py").read_text(encoding="utf-8").split("if __name__")[0], ns)
    stress = ns["limiter_stress_signals"](FS)
    gap = np.zeros(int(0.3 * FS))
    st = np.concatenate([np.concatenate([s, gap]) for s in stress.values()])
    t = np.arange(int(3 * FS)) / FS
    sine = 10 ** (-1 / 20) * np.sin(2 * np.pi * 100.0 * t)
    two = 0.8 * np.sin(2 * np.pi * 60.0 * t) + 0.2 * np.sin(2 * np.pi * 7000.0 * t)
    two *= 10 ** (-1 / 20) / np.max(np.abs(two))
    period = 0.25
    tr = signals.transient_bursts(FS, 4.0, period, -3, decay_s=0.04)[0] + signals.white_noise(FS, 4.0, -60, 4)[0]
    onsets = [int(k * period * FS) for k in range(1, int(4.0 / period) - 1)]
    clean, _, _ = VG.build("eval", per_speaker=2)
    speech = clean / np.max(np.abs(clean)) * 10 ** (-3 / 20)
    return {"stress": st, "sine": sine, "two": two, "transients": (tr, onsets), "speech": speech}


def thd_db(y):
    return metrics.thd_db(y[int(FS):], FS, 100.0)


def imd_db(y):
    seg = y[int(FS):]
    sp = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
    def amp(fr):
        i = int(round(fr * len(seg) / FS))
        return np.max(sp[i - 2:i + 3])
    side = np.sqrt(sum(amp(7000.0 + s) ** 2 for s in (-120.0, -60.0, 60.0, 120.0)))
    return float(20 * np.log10(side / amp(7000.0)))


def run_limiter(label, cfg, mat):
    out = {"plugin": label}
    sets = cfg["sets"]
    y, meta = host_render(cfg["path"], mat["stress"][None, :], sets)
    s = y[:, int(0.05 * FS):]
    out["true peak 32x dBTP"] = max(metrics.true_peak_db(s[0]), metrics.true_peak_db(s[1]))
    out["true peak 4x meter dBTP"] = max(metrics.true_peak_db(s[0], factor=4), metrics.true_peak_db(s[1], factor=4))
    out["sample peak dBFS"] = metrics.sample_peak_db(s)
    out["latency samples"] = meta["latency"]
    out["version"] = meta["version"]
    out["settings"] = meta["settings"]
    y, _ = host_render(cfg["path"], mat["sine"][None, :], sets)
    out["THD 100 Hz dB"] = float(thd_db(y[0]))
    y, _ = host_render(cfg["path"], mat["two"][None, :], sets)
    out["IMD SMPTE dB"] = imd_db(y[0])
    tr, onsets = mat["transients"]
    sets_tr = dict(sets)
    for k in list(sets_tr):  # +4 dB of drive for the transient test
        if sets_tr[k] in ("6.00 dB", "6,00", "6.0", "6.0 dB"):
            sets_tr[k] = sets_tr[k].replace("6", "4", 1)
    y, _ = host_render(cfg["path"], tr[None, :], sets_tr)
    xi = tr * 10 ** (4 / 20)
    pre, post = [], []
    for o in onsets:
        a = o - int(0.003 * FS)
        pre.append(10 * np.log10(np.mean(y[0][a:o] ** 2) / max(np.mean(xi[a:o] ** 2), 1e-30)))
        post.append(10 * np.log10(np.mean(y[0][o:o + int(0.1 * FS)] ** 2) / max(np.mean(xi[o:o + int(0.1 * FS)] ** 2), 1e-30)))
    out["pre-hit change dB"] = float(np.mean(pre))
    out["post-hit change dB"] = float(np.mean(post))
    y, meta = host_render(cfg["path"], mat["speech"][None, :], sets, repeats=3)
    out["speech LUFS"] = lufs_integrated(y)
    out["speech true peak dBTP"] = max(metrics.true_peak_db(y[0]), metrics.true_peak_db(y[1]))
    out["residual lag samples"] = residual_lag(np.vstack([mat["speech"]] * 2), y)
    out["CPU %"] = 100.0 * meta["best_seconds"] / meta["seconds_audio"]
    return out


def gate_material():
    clean, noise, events, m = VG.data("eval")
    mix = clean + noise + events
    ev = events != 0.0
    masks = {**{k: v for k, v in m.items() if k != "pauses"}, "events": ev, "pause noise": m["pauses"] & ~ev}
    sp = signals.speech_like(FS, 30.0, word_db=-16.0, floor_db=-60.0, seed=5, t60_s=0.4)
    tails = np.zeros(sp.x.shape[1], bool)
    for s in sp.segments:
        if s.label == "tail":
            tails[s.start:s.end] = True
    return {"mix": mix, "masks": masks, "synthetic": sp.x[0], "tails": tails}


def run_gate(label, cfg, mat):
    y, meta = host_render(cfg["path"], mat["mix"][None, :], cfg["sets"], repeats=3)
    x = mat["mix"]
    out = {"plugin": label, "version": meta["version"], "latency samples": meta["latency"], "settings": meta["settings"],
           "CPU %": 100.0 * meta["best_seconds"] / meta["seconds_audio"]}
    for k, mk in mat["masks"].items():
        out[k] = float(10 * np.log10(max(np.sum(y[0][mk] ** 2), 1e-30) / max(np.sum(x[mk] ** 2), 1e-30)))
    env_in = VG.env_db(x, 0.005)
    env_out = VG.env_db(y[0], 0.005)
    closed = (env_out - env_in) < -6.0
    out["openings per s"] = float(np.sum(np.diff(closed.astype(int)) == -1) / (len(x) / FS))
    y2, _ = host_render(cfg["path"], mat["synthetic"][None, :], cfg["sets"])
    t = mat["tails"]
    out["tails"] = float(10 * np.log10(max(np.sum(y2[0][t] ** 2), 1e-30) / max(np.sum(mat["synthetic"][t] ** 2), 1e-30)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="")
    ap.add_argument("--filter", default="", help="gates: run only the configurations whose label contains this")
    ap.add_argument("--write", action="store_true")
    args = ap.parse_args()
    results = {"limiters": [], "gates": []}
    if args.only in ("", "limiters"):
        mat = limiter_material()
        for label, cfg in LIMITERS:
            if args.filter and args.filter not in label:
                continue
            try:
                r = run_limiter(label, cfg, mat)
            except Exception as e:  # a plug-in that cannot be hosted is reported, not hidden
                r = {"plugin": label, "error": str(e)[:300]}
            results["limiters"].append(r)
            print(json.dumps(r, indent=None)[:900], flush=True)
    if args.only in ("", "gates"):
        mat = gate_material()
        cfgs = [("ZYGOTE GATE 0.3, Voice Focus 0 %", ours({"sets": gate_sets_ours(0.0)})),
                ("ZYGOTE GATE 0.3, Voice Focus 100 %", ours({"sets": gate_sets_ours(1.0)})),
                ("ZYGOTE GATE 0.3, Voice Focus 100 % + expander", ours({"sets": gate_sets_ours(1.0, expander=True)}))]
        for t in (-48.0, -42.0, -36.0):
            cfgs += [(f"{label} (threshold {t:.0f})", cfg) for label, cfg in gates(t)]
        cfgs += VOICEGATE
        if args.filter:
            cfgs = [c for c in cfgs if args.filter in c[0]]
        for label, cfg in cfgs:
            try:
                r = run_gate(label, cfg, mat)
            except Exception as e:
                r = {"plugin": label, "error": str(e)[:300]}
            results["gates"].append(r)
            print(json.dumps(r, indent=None)[:900], flush=True)
    if args.write:
        p = ROOT / "Analysis" / "Reports" / "competitor_comparison.json"
        old = json.loads(p.read_text(encoding="utf-8")) if p.exists() else {}
        for k, v in results.items():
            if not v:
                continue
            if args.filter:  # replace only the re-run entries (and drop the superseded Pro-G Vocal rows), in place
                fresh = {r["plugin"]: r for r in v}
                merged = [fresh.pop(r["plugin"], r) for r in old.get(k, []) if "Pro-G (Vocal)" not in r["plugin"]]
                old[k] = merged + list(fresh.values())
            else:
                old[k] = v
        p.write_text(json.dumps(old, indent=1), encoding="utf-8")
        print("written", p)


if __name__ == "__main__":
    main()
