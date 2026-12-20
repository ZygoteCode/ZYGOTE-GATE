"""M12 measurement campaign (docs/MEASUREMENT_PROTOCOL.md).

Renders controlled test signals through ZYGOTE GATE (zygate_render, --proc zsca) and through the
conventional baselines, measures every quantity listed in the protocol and writes
Analysis/Reports/M12_REPORT.md plus M12_results.json. All numbers come from this run; nothing is
typed in by hand.

Run: .venv\\Scripts\\python.exe Analysis\\Python\\run_m12_measurements.py
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import metrics, render, signals  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
REPORTS = ROOT / "Analysis" / "Reports"
FS = 48000.0
RESULTS: dict = {}


def zsca(x, settings, fs=FS, **kw):
    return render.render("zsca", x, fs, settings, **kw)


def only(module: str, extra: dict | None = None) -> dict:
    """Settings with only one module enabled (from the Vocal Cleanup defaults)."""
    s = {"defaults": "Vocal Cleanup", "gate.on": int(module == "gate"), "exp.on": int(module == "exp"),
         "lim.on": int(module == "lim"), "lookahead": 0, "floorMode": "Manual", "floorValue": -100,
         "gate.breath": 0, "exp.character": "Custom"}
    s.update(extra or {})
    return s


# ----------------------------------------------------------------------------------------------
def gate_thresholds():
    """Slow level ramp up and down: levels where the gate opens and closes."""
    n = int(12 * FS)
    t = np.arange(n) / FS
    lvl = np.where(t < 6, -80 + 60 * t / 6, -20 - 60 * (t - 6) / 6)
    x = (10 ** (lvl / 20) * np.sin(2 * np.pi * 1000 * t))[None, :]
    out = {}
    for det in ("Peak", "RMS", "Hybrid"):
        r = zsca(x, only("gate", {"gate.threshold": -50, "gate.hysteresis": 6, "gate.range": 60, "gate.attack": 0.5,
                                  "gate.hold": 0, "gate.release": 20, "gate.detector": det, "gate.preserve": 0}))
        g = r.column("gate_gain")
        up = np.argmax(g[: int(6 * FS)] > -30)
        down = int(6 * FS) + np.argmax(g[int(6 * FS):] < -30)
        out[det] = {"open_level_db": float(lvl[up]), "close_level_db": float(lvl[down])}
    RESULTS["gate_thresholds"] = out
    return out


def gate_timing():
    """Tone burst after silence: attack, hold and release durations against the settings."""
    x = np.concatenate([signals.white_noise(FS, 0.5, -90, 1)[0],
                        signals.stepped_sine(FS, [-20], step_s=0.4)[0][0],
                        signals.white_noise(FS, 0.8, -90, 2)[0]])[None, :]
    rows = []
    for att, hold, rel in ((1.0, 50.0, 100.0), (5.0, 100.0, 300.0), (0.2, 20.0, 50.0)):
        r = zsca(x, only("gate", {"gate.threshold": -50, "gate.range": 60, "gate.attack": att, "gate.hold": hold,
                                  "gate.release": rel, "gate.preserve": 0, "gate.detector": "Peak"}))
        g = r.column("gate_gain")
        onset = int(0.5 * FS)
        opened = onset + np.argmax(g[onset:] >= -0.01)
        start_open = onset + np.argmax(g[onset:] > -59.9)
        offset = int(0.9 * FS)
        det = r.column("close_level")
        below = offset + np.argmax(det[offset:] < -56.0)       # detector under the close threshold
        closing = offset + np.argmax(g[offset:] < -0.01)
        closed = closing + np.argmax(g[closing:] <= -59.9)
        rows.append({"attack_set_ms": att, "attack_meas_ms": 1000 * (opened - start_open) / FS,
                     "hold_set_ms": hold, "hold_meas_ms": 1000 * (closing - below) / FS,
                     "release_set_ms": rel, "release_meas_ms": 1000 * (closed - closing) / FS,
                     "range_meas_db": float(-g[-100])})
    RESULTS["gate_timing"] = rows
    return rows


def click_metric(y, a, b, fs=FS):
    """Energy above 8 kHz in a window around a gate opening, relative to a steady 1 kHz tone."""
    seg = y[a:b] * np.hanning(b - a)
    spec = np.abs(np.fft.rfft(seg)) ** 2
    f = np.fft.rfftfreq(b - a, 1 / fs)
    return float(10 * np.log10(np.sum(spec[f > 8000]) / max(np.sum(spec), 1e-30) + 1e-30))


def gate_clicks():
    """Opening on a 1 kHz tone: high-frequency splatter of the gain change, ZSCA linear ramp vs the
    baseline's one-pole ramp, for comparable opening times."""
    x = np.concatenate([np.zeros(int(0.3 * FS)), signals.stepped_sine(FS, [-12], step_s=0.3)[0][0]])[None, :]
    onset = int(0.3 * FS)
    res = {}
    for att in (0.2, 1.0, 3.0):
        z = zsca(x, only("gate", {"gate.threshold": -40, "gate.range": 80, "gate.attack": att, "gate.preserve": 0,
                                  "gate.detector": "Peak"}))
        b = render.render("gate", x, FS, {"threshold": -40, "range": 80, "attack": att / 2.2, "hold": 50, "release": 100})
        res[f"{att} ms"] = {"zsca_hf_splatter_db": click_metric(z.output[0], onset - 480, onset + 1440),
                            "baseline_hf_splatter_db": click_metric(b.output[0], onset - 480, onset + 1440)}
    RESULTS["gate_clicks"] = res
    return res


def speech_corpus_comparison():
    """Labelled synthetic speech: tail, word, consonant, breath and pause behaviour, chatter."""
    corpus = []
    for seed, floor, t60 in ((7, -66, 0.25), (8, -60, 0.4), (9, -70, 0.15), (10, -56, 0.3)):
        corpus.append((seed, floor, t60, signals.speech_like(FS, 20.0, word_db=-18, floor_db=floor, seed=seed, t60_s=t60,
                                                         late_tail_threshold_db=-50.0)))

    def evaluate(y, s, gain_db=None):
        x = s.x[0]
        d = {"word": [], "tail": [], "late_tail": [], "consonant": [], "breath": [], "pause": []}
        for g in s.segments:
            if g.end - g.start < 100:
                continue
            d[g.label].append(metrics.segment_rms_db(y, g.start, g.end) - metrics.segment_rms_db(x, g.start, g.end))
        out = {k: float(np.mean(v)) if v else None for k, v in d.items()}
        # Pumping: standard deviation of the output level (20 ms) inside pauses.
        env = metrics.envelope_db(y, FS, 0.02)
        stds = [float(np.std(env[g.start + 2400:g.end])) for g in s.segments if g.label == "pause" and g.end - g.start > 4800]
        out["pause_level_std_db"] = float(np.mean(stds)) if stds else None
        if gain_db is not None:
            closed = gain_db < -3.0
            out["transitions_per_s"] = float(np.sum(np.abs(np.diff(closed.astype(int)))) / (len(gain_db) / FS))
        return out

    # Gate threshold well above the floor (robust gating), short hold: the condition in which a
    # classic gate cuts word endings. Same threshold/range/hold/release for every gate.
    base = {"gate.threshold": -38, "gate.range": 40, "gate.hold": 30, "gate.release": 100, "gate.attack": 1,
            "gate.breath": 0, "lookahead": 1.5, "floorMode": "Auto"}
    configs = {}
    for name, proc, settings in [
        ("ZSCA gate, preserve 0 %", "zsca", only("gate", {**base, "gate.preserve": 0})),
        ("ZSCA gate, preserve 60 %", "zsca", only("gate", {**base, "gate.preserve": 0.6})),
        ("ZSCA gate, preserve 100 %", "zsca", only("gate", {**base, "gate.preserve": 1.0})),
        ("ZSCA gate, preserve 60 %, breath 60 %", "zsca", only("gate", {**base, "gate.preserve": 0.6, "gate.breath": 0.6})),
        ("ZSCA gate + expander (coordinated)", "zsca", {**only("gate", {**base, "gate.preserve": 0.6}), "exp.on": 1,
                                                       "exp.character": "Adaptive", "exp.range": 15}),
        ("ZSCA gate + expander (serial)", "zsca", {**only("gate", {**base, "gate.preserve": 0.6}), "exp.on": 1,
                                                  "exp.character": "Adaptive", "exp.range": 15, "coordination": "Serial"}),
        ("Baseline gate", "gate", {"threshold": -38, "hysteresis": 6, "range": 40, "attack": 0.45, "hold": 30, "release": 100 / 4.6}),
        ("Baseline gate, long release", "gate", {"threshold": -38, "hysteresis": 6, "range": 40, "attack": 0.45, "hold": 30, "release": 400 / 4.6}),
        ("Baseline expander", "expander", {"threshold": -38, "ratio": 2.5, "knee": 8, "range": 40, "attack": 3, "release": 150}),
    ]:
        rows = []
        for seed, floor, t60, s in corpus:
            r = render.render(proc, s.x, FS, settings)
            gain = r.column("gate_gain") if proc == "zsca" else r.column("gain_db")
            rows.append(evaluate(r.output[0], s, gain))
        keys = rows[0].keys()
        configs[name] = {k: (float(np.mean([r[k] for r in rows if r[k] is not None])) if any(r[k] is not None for r in rows) else None) for k in keys}
    RESULTS["speech_corpus"] = configs
    return configs


# ----------------------------------------------------------------------------------------------
def expander_curve():
    levels = list(range(-80, 1, 5))
    x, segs = signals.stepped_sine(FS, levels, step_s=0.4)
    out = {}
    for label, extra, theory in [
        ("Custom 2:1 hard", {"exp.ratio": 2, "exp.knee": 0, "exp.range": 60}, (2.0, 0.0)),
        ("Custom 4:1 knee 12", {"exp.ratio": 4, "exp.knee": 12, "exp.range": 60}, (4.0, 12.0)),
    ]:
        r = zsca(x, only("exp", {"exp.threshold": -40, "exp.attack": 1, "exp.release": 20, **extra}))
        meas, theo = [], []
        for g in segs:
            a, b = g.start + int(0.25 * FS), g.end
            meas.append(metrics.segment_rms_db(r.output[0], a, b) - metrics.segment_rms_db(x[0], a, b))
            ratio, knee = theory
            xdb = g.level_db
            s = ratio - 1
            if knee > 0 and abs(xdb + 40) < knee / 2:
                theo.append(-s * (-40 + knee / 2 - xdb) ** 2 / (2 * knee))
            elif xdb <= -40 - knee / 2:
                theo.append(max(-s * (-40 - xdb), -60))
            else:
                theo.append(0.0)
        out[label] = {"levels": levels, "measured_gain_db": [round(v, 2) for v in meas],
                      "theory_gain_db": [round(v, 2) for v in theo],
                      "max_abs_error_db": float(np.max(np.abs(np.array(meas) - np.array(theo))))}
    RESULTS["expander_curve"] = out
    return out


def floor_tracking():
    """Pink floor -70 dBFS, speech bursts, then the floor steps to -55 dBFS at 15 s."""
    sp = signals.speech_like(FS, 30.0, word_db=-18, floor_db=-120, seed=21).x[0]
    noise = np.concatenate([signals.pink_noise(FS, 15, -70, 31)[0], signals.pink_noise(FS, 15, -55, 32)[0]])
    x = (sp + noise)[None, :]
    r = zsca(x, {"defaults": "Podcast", "gate.on": 0, "exp.on": 0, "lim.on": 0, "hpf": 20})
    floor = r.column("floor")
    conf = r.column("floor_confidence")
    # Reference: the floor detector scale is AES17 (pink at -70 dBFS RMS reads about -67 dBFS).
    ref_a, ref_b = -70 + 3.01, -55 + 3.01
    first = floor[int(5 * FS):int(15 * FS)]
    t_follow = None
    for i in range(int(15 * FS), len(floor), 480):
        if abs(floor[i] - ref_b) < 3:
            t_follow = (i - 15 * FS) / FS
            break
    out = {"error_db_5_15s_mean": float(np.mean(first) - ref_a), "error_db_5_15s_max": float(np.max(np.abs(first - ref_a))),
           "time_to_follow_15dB_step_s": t_follow, "error_db_25_30s": float(np.mean(floor[int(25 * FS):]) - ref_b),
           "confidence_mean_after_5s": float(np.mean(conf[int(5 * FS):]))}
    RESULTS["floor_tracking"] = out
    return out


# ----------------------------------------------------------------------------------------------
def limiter_stress_signals(fs):
    rng = np.random.default_rng(5)
    n = int(2 * fs)
    t = np.arange(n) / fs
    sig = {
        "bright noise bursts": np.concatenate([np.zeros(int(0.1 * fs)), rng.normal(0, 0.5, int(0.4 * fs)), np.zeros(int(0.1 * fs)), rng.normal(0, 0.7, n - int(0.6 * fs))]),
        "sine 11.025 kHz + noise": 0.8 * np.sin(2 * np.pi * 11025 * t + 0.4) + 0.2 * rng.normal(size=n),
        "sine 15.5 kHz AM": 0.9 * np.sin(2 * np.pi * 15500 * t) * np.sin(2 * np.pi * 3 * t),
        "impulses": np.zeros(n),
        "speech + drive": signals.speech_like(fs, 6.0, word_db=-6, floor_db=-60, seed=3).x[0][: n] * 3.0,
    }
    sig["impulses"][::int(0.1 * fs)] = 1.2
    return sig


def limiter_peaks():
    rows = []
    for fs in (44100.0, 48000.0, 96000.0):
        for name, s in limiter_stress_signals(fs).items():
            x = s[None, :]
            row = {"fs": fs, "signal": name, "input_tp_db": metrics.true_peak_db(x)}
            for label, proc, st in [
                ("ZSCA sample-peak", "zsca", only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.truePeak": 0, "lim.input": 6})),
                ("ZSCA true-peak 4x", "zsca", only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.truePeak": 1, "lim.os": "4x", "lim.input": 6})),
                ("ZSCA true-peak 8x", "zsca", only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.truePeak": 1, "lim.os": "8x", "lim.input": 6})),
                ("Baseline simple", "limiter-simple", {"ceiling": -1, "attack": 0.1, "release": 50}),
                ("Baseline lookahead", "limiter-lookahead", {"ceiling": -1, "lookahead": 1.5, "release": 50}),
            ]:
                xin = x * (2.0 if proc != "zsca" else 1.0)  # same +6 dB drive for the baselines
                r = render.render(proc, xin, fs, st)
                y = r.output[:, int(0.05 * fs):]
                row[label] = {"sample_peak_db": metrics.sample_peak_db(y), "true_peak_db": metrics.true_peak_db(y)}
            rows.append(row)
    summary = {}
    for label in ("ZSCA sample-peak", "ZSCA true-peak 4x", "ZSCA true-peak 8x", "Baseline simple", "Baseline lookahead"):
        summary[label] = {"max_sample_peak_db": max(r[label]["sample_peak_db"] for r in rows),
                          "max_true_peak_db": max(r[label]["true_peak_db"] for r in rows)}
    RESULTS["limiter_peaks"] = {"rows": rows, "summary": summary}
    return summary


def limiter_distortion():
    """THD of a sustained tone limited by 6 dB, and SMPTE IMD (60 Hz + 7 kHz, 4:1) limited by 6 dB."""
    out = {}
    for f0 in (100.0, 1000.0):
        n = int(3 * FS)
        t = np.arange(n) / FS
        x = (10 ** (5 / 20) * np.sin(2 * np.pi * f0 * t))[None, :]  # +5 dBFS peak into a -1 dBFS ceiling: 6 dB GR
        row = {}
        for label, proc, st in [
            ("ZSCA transient 0 %", "zsca", only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.transient": 0, "lim.release": 60, "lim.truePeak": 0})),
            ("ZSCA transient 100 %", "zsca", only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.transient": 1, "lim.release": 60, "lim.truePeak": 0})),
            ("Baseline lookahead", "limiter-lookahead", {"ceiling": -1, "lookahead": 1.5, "release": 60}),
            ("Baseline simple", "limiter-simple", {"ceiling": -1, "attack": 0.1, "release": 60}),
        ]:
            r = render.render(proc, x, FS, st)
            seg = r.output[0, int(1.5 * FS):int(2.5 * FS)]
            row[label] = metrics.thd_db(seg, FS, f0)
        out[f"THD {int(f0)} Hz, 6 dB GR (dB)"] = row
    n = int(3 * FS)
    t = np.arange(n) / FS
    x = (10 ** (5 / 20) * (0.8 * np.sin(2 * np.pi * 60 * t) + 0.2 * np.sin(2 * np.pi * 7000 * t)))[None, :]
    row = {}
    for label, proc, st in [
        ("ZSCA transient 0 %", "zsca", only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.transient": 0, "lim.release": 60, "lim.truePeak": 0})),
        ("ZSCA transient 100 %", "zsca", only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.transient": 1, "lim.release": 60, "lim.truePeak": 0})),
        ("Baseline lookahead", "limiter-lookahead", {"ceiling": -1, "lookahead": 1.5, "release": 60}),
    ]:
        r = render.render(proc, x, FS, st)
        seg = r.output[0, int(1.5 * FS):int(2.5 * FS)]
        spec = np.abs(np.fft.rfft(seg * np.blackman(len(seg))))
        f = np.fft.rfftfreq(len(seg), 1 / FS)
        hf = spec[np.argmin(np.abs(f - 7000))]
        side = sum(spec[np.argmin(np.abs(f - (7000 + k * 60)))] ** 2 + spec[np.argmin(np.abs(f - (7000 - k * 60)))] ** 2 for k in (1, 2, 3))
        row[label] = float(10 * np.log10(side / hf ** 2))
    out["SMPTE IMD 60 Hz + 7 kHz, 6 dB GR (dB)"] = row
    RESULTS["limiter_distortion"] = out
    return out


def limiter_response_and_latency():
    x = signals.log_sweep(FS, 4.0, 20, 20000, -12)
    out = {}
    for os_ in ("1x", "4x", "8x"):
        for soft in (0, 0.2):
            r = zsca(x, only("lim", {"lim.ceiling": -1, "lim.os": os_, "lim.softClip": soft}))
            y, xx = r.output[0, int(0.2 * FS):int(3.8 * FS)], x[0, int(0.2 * FS):int(3.8 * FS)]
            X, Y = np.fft.rfft(xx), np.fft.rfft(y)
            f = np.fft.rfftfreq(len(xx), 1 / FS)
            band = (f > 40) & (f < 18000)
            resp = 20 * np.log10(np.abs(Y[band]) / np.abs(X[band]))
            out[f"OS {os_}, soft clip {int(soft * 100)} %"] = {"latency_samples": r.latency,
                                                                 "response_dev_db": float(np.max(np.abs(resp)))}
    RESULTS["limiter_response"] = out
    return out


# ----------------------------------------------------------------------------------------------
def stereo_image():
    x = signals.asymmetric_stereo(FS, 10.0)
    out = {}
    for link in (0.0, 0.5, 1.0):
        r = zsca(x, {"defaults": "Vocal Cleanup", "link": link, "lim.link": 1.0})
        gl = r.output[0] / np.where(np.abs(x[0]) > 1e-4, x[0], np.nan)
        gr = r.output[1] / np.where(np.abs(x[1]) > 1e-4, x[1], np.nan)
        diff = 20 * np.log10(np.abs(gl) / np.abs(gr))
        diff = diff[np.isfinite(diff)]
        out[f"link {int(link * 100)} %"] = {"interchannel_gain_diff_p95_db": float(np.percentile(np.abs(diff), 95)),
                                            "interchannel_gain_diff_max_db": float(np.max(np.abs(diff)))}
    RESULTS["stereo_image"] = out
    return out


def transient_preservation():
    """Drum-like bursts limited by about 6 dB: energy lost just before each hit (pre-dip of the
    lookahead ramp) and in the 100 ms after it (depth and recovery of the gain), output peak."""
    period = 0.25
    x = signals.transient_bursts(FS, 4.0, period, -3, decay_s=0.04) + signals.white_noise(FS, 4.0, -60, 4)
    onsets = [int(k * period * FS) for k in range(1, int(4.0 / period) - 1)]
    out = {}
    for label, proc, st in [
        ("ZSCA transient awareness 100 %", "zsca", {**only("lim", {"lim.input": 4, "lim.transient": 1, "lim.release": 30}), "mode": "Transient Control"}),
        ("ZSCA transient awareness 0 %", "zsca", {**only("lim", {"lim.input": 4, "lim.transient": 0, "lim.release": 30}), "mode": "Transient Control"}),
        ("Baseline lookahead limiter", "limiter-lookahead", {"ceiling": -1, "lookahead": 1.5, "release": 30}),
    ]:
        xin = x * (10 ** (4 / 20) if proc != "zsca" else 1.0)
        r = render.render(proc, xin, FS, st)
        y, xi = r.output[0], (xin[0] * (10 ** (4 / 20) if proc == "zsca" else 1.0))
        pre, post = [], []
        for o in onsets:
            a = o - int(0.003 * FS)
            pre.append(10 * np.log10(np.mean(y[a:o] ** 2) / max(np.mean(xi[a:o] ** 2), 1e-30)))
            post.append(10 * np.log10(np.mean(y[o:o + int(0.1 * FS)] ** 2) / max(np.mean(xi[o:o + int(0.1 * FS)] ** 2), 1e-30)))
        out[label] = {"pre_hit_change_db": float(np.mean(pre)), "post_hit_100ms_change_db": float(np.mean(post)),
                      "output_peak_db": metrics.sample_peak_db(y[int(0.1 * FS):])}
    RESULTS["transients"] = out
    return out


def cpu():
    exe = ROOT / "build" / "release" / "Tools" / "zygate_perf.exe"
    done = subprocess.run([str(exe)], capture_output=True, text=True)
    RESULTS["cpu_raw"] = done.stdout
    return done.stdout


# ----------------------------------------------------------------------------------------------
def fmt(v, nd=2):
    return "-" if v is None else f"{v:.{nd}f}"


def write_report():
    L = []
    L.append("# M12 - Misure e confronto con le baseline\n")
    L.append("Generato da `Analysis/Python/run_m12_measurements.py` (motore DSP 0.1.0). Tutti i valori provengono da "
             "questa esecuzione; i segnali sono sintetici e deterministici (seed fissi). Corpus vocale reale: non ancora "
             "disponibile (vedi limiti).\n")
    g = RESULTS["gate_thresholds"]
    L.append("## Gate - soglie e isteresi (rampa lenta di sinusoide 1 kHz, soglia -50 dBFS, isteresi 6 dB)\n")
    L.append("| Detector | Livello di apertura (dBFS) | Livello di chiusura (dBFS) |\n|---|---|---|")
    for k, v in g.items():
        L.append(f"| {k} | {fmt(v['open_level_db'])} | {fmt(v['close_level_db'])} |")
    L.append("\n## Gate - attack, hold, release, range (burst a -20 dBFS)\n")
    L.append("| Attack imp./mis. (ms) | Hold imp./mis. (ms) | Release imp./mis. (ms) | Range mis. (dB) |\n|---|---|---|---|")
    for r in RESULTS["gate_timing"]:
        L.append(f"| {r['attack_set_ms']} / {fmt(r['attack_meas_ms'])} | {r['hold_set_ms']} / {fmt(r['hold_meas_ms'])} | "
                 f"{r['release_set_ms']} / {fmt(r['release_meas_ms'])} | {fmt(r['range_meas_db'])} |")
    L.append("\n## Gate - click all'apertura (energia > 8 kHz relativa, tono 1 kHz; più basso = meno click)\n")
    L.append("| Attack | ZSCA (curva S) | Baseline (one-pole, stessa durata 10-90 %) |\n|---|---|---|")
    for k, v in RESULTS["gate_clicks"].items():
        L.append(f"| {k} | {fmt(v['zsca_hf_splatter_db'], 1)} dB | {fmt(v['baseline_hf_splatter_db'], 1)} dB |")
    L.append("\n## Corpus vocale sintetico etichettato (4 voci x 20 s, floor -56...-70 dBFS, T60 0.15-0.4 s; gate a -38 dBFS, hold 30 ms, release 100 ms)\n")
    L.append("Variazione di livello (output - input, dB) per tipo di segmento; `pause std` = deviazione standard del livello "
             "in pausa (pumping/chatter, più basso è meglio); `transizioni/s` = cambi aperto/chiuso del gate.\n")
    L.append("| Configurazione | Parole | Code | Code tarde | Consonanti finali | Respiri | Pause | pause std | transizioni/s |\n|---|---|---|---|---|---|---|---|---|")
    for k, v in RESULTS["speech_corpus"].items():
        L.append(f"| {k} | {fmt(v['word'])} | {fmt(v['tail'])} | {fmt(v['late_tail'])} | {fmt(v['consonant'])} | {fmt(v['breath'])} | {fmt(v['pause'])} | "
                 f"{fmt(v['pause_level_std_db'])} | {fmt(v.get('transitions_per_s'))} |")
    L.append("\n## Expander - curva statica (sinusoide a gradini, soglia -40 dBFS)\n")
    for k, v in RESULTS["expander_curve"].items():
        L.append(f"- {k}: errore massimo rispetto alla teoria {fmt(v['max_abs_error_db'])} dB")
    f = RESULTS["floor_tracking"]
    L.append("\n## Dynamic Floor Management (rumore rosa -70 dBFS + parlato, gradino a -55 dBFS a 15 s)\n")
    L.append(f"- errore medio 5-15 s: {fmt(f['error_db_5_15s_mean'])} dB (max {fmt(f['error_db_5_15s_max'])} dB)")
    L.append(f"- tempo per seguire il gradino di +15 dB: {fmt(f['time_to_follow_15dB_step_s'])} s; errore 25-30 s: {fmt(f['error_db_25_30s'])} dB")
    L.append(f"- confidenza media dopo 5 s: {fmt(f['confidence_mean_after_5s'])}")
    L.append("\n## Limiter - picchi massimi su segnali di stress (ceiling -1 dBFS, +6 dB di drive, 44.1/48/96 kHz)\n")
    L.append("| Limiter | Sample peak max (dBFS) | True peak max (dBTP, riferimento 32x) |\n|---|---|---|")
    for k, v in RESULTS["limiter_peaks"]["summary"].items():
        L.append(f"| {k} | {fmt(v['max_sample_peak_db'], 3)} | {fmt(v['max_true_peak_db'], 3)} |")
    L.append("\n## Limiter - distorsione con 6 dB di riduzione\n")
    for k, row in RESULTS["limiter_distortion"].items():
        L.append(f"- {k}: " + ", ".join(f"{n} {fmt(v, 1)}" for n, v in row.items()))
    L.append("\n## Limiter - risposta in frequenza senza riduzione e latenza (48 kHz)\n")
    L.append("| Configurazione | Latenza (campioni) | Deviazione max 40 Hz-18 kHz (dB) |\n|---|---|---|")
    for k, v in RESULTS["limiter_response"].items():
        L.append(f"| {k} | {v['latency_samples']} | {fmt(v['response_dev_db'], 3)} |")
    L.append("\n## Stereo - differenza di guadagno tra i canali (segnale asimmetrico)\n")
    for k, v in RESULTS["stereo_image"].items():
        L.append(f"- {k}: p95 {fmt(v['interchannel_gain_diff_p95_db'])} dB, max {fmt(v['interchannel_gain_diff_max_db'])} dB")
    L.append("\n## Transienti (burst percussivi, circa 6 dB di riduzione)\n")
    for k, v in RESULTS["transients"].items():
        L.append(f"- {k}: 3 ms prima del colpo {fmt(v['pre_hit_change_db'])} dB, 100 ms dopo {fmt(v['post_hit_100ms_change_db'])} dB, picco in uscita {fmt(v['output_peak_db'])} dBFS")
    L.append("\n## CPU (zygate_perf, questa macchina)\n\n```\n" + RESULTS["cpu_raw"].strip() + "\n```\n")
    L.append("## Limiti di queste misure\n")
    L.append("- Segnali sintetici: il corpus vocale reale con licenza adeguata non è ancora stato acquisito; le conclusioni "
             "percettive richiedono ascolti in A/B a loudness allineata (MEASUREMENT_PROTOCOL sezione 6).\n"
             "- Le baseline sono implementazioni di riferimento da manuale, non prodotti commerciali.\n"
             "- La CPU dipende dalla macchina.\n")
    (REPORTS / "M12_REPORT.md").write_text("\n".join(L) + "\n", encoding="utf-8")
    (REPORTS / "M12_results.json").write_text(json.dumps(RESULTS, indent=1, default=float), encoding="utf-8")


def main():
    REPORTS.mkdir(parents=True, exist_ok=True)
    for step in (gate_thresholds, gate_timing, gate_clicks, speech_corpus_comparison, expander_curve, floor_tracking,
                 limiter_peaks, limiter_distortion, limiter_response_and_latency, stereo_image, transient_preservation, cpu):
        print(f"== {step.__name__}", flush=True)
        res = step()
        print(json.dumps(res, indent=1, default=float)[:1500] if not isinstance(res, str) else res, flush=True)
    write_report()
    print("report written:", REPORTS / "M12_REPORT.md")


if __name__ == "__main__":
    main()
