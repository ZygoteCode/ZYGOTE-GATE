"""v0.2.0 measurement campaign: every M12 measurement again (on the v0.2 engine) plus the measurements
of the features added in v0.2 (docs/MEASUREMENT_PROTOCOL.md sections 4.6-4.10). Writes
Analysis/Reports/V020_REPORT.md and V020_results.json. Results of the separate studies are read
from their own JSON files (run them first): floor_stress_results.json (run_floor_stress.py),
real_recordings_results*.json (run_real_recordings.py), multiband_expander_study.json
(research/multiband_expander_study.py).
Run: .venv/Scripts/python.exe Analysis/Python/run_v020_measurements.py"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import metrics, render, signals  # noqa: E402

HERE = Path(__file__).resolve().parent
M12 = {"__file__": str(HERE / "run_m12_measurements.py"), "__name__": "m12"}
exec(compile((HERE / "run_m12_measurements.py").read_text(encoding="utf-8").split('if __name__ == "__main__":')[0],
             "run_m12_measurements.py", "exec"), M12)

FS = M12["FS"]
ROOT = M12["ROOT"]
REPORTS = ROOT / "Analysis" / "Reports"
RESULTS = M12["RESULTS"]
only = M12["only"]


def limiter_response_and_latency():
    """Frequency response without gain reduction and latency (48 kHz). v0.2 method: white noise at
    -20 dBFS and the cross-spectral transfer function H = Pxy / Pxx (Welch, 16384-point segments) over
    the whole signal. (The M12 sweep method analysed a window that the sweep leaves at 14 kHz, so above
    it only leakage was compared; with the band guard's phase response that read as a 4.3 dB
    'deviation' that is not in the signal.)"""
    from scipy.signal import csd, welch
    x = signals.white_noise(FS, 8.0, -20.0, 3)
    out = {}
    for os_ in ("1x", "4x", "8x"):
        for soft in (0, 0.2):
            r = render.render("zsca", x, FS, only("lim", {"lim.ceiling": -1, "lim.os": os_, "lim.softClip": soft}), columns=["limiter_gr"])
            f, pxy = csd(x[0], r.output[0], fs=FS, nperseg=16384)
            _, pxx = welch(x[0], fs=FS, nperseg=16384)
            h = 20 * np.log10(np.abs(pxy / pxx))
            band = (f > 40) & (f < 18000)
            out[f"OS {os_}, soft clip {int(soft * 100)} %"] = {"latency_samples": r.latency, "response_dev_db": float(np.max(np.abs(h[band])))}
    RESULTS["limiter_response"] = out
    return out


def stereo_image():
    """M12 measurement with the band guard off: the per-sample ratio output / input that this metric
    uses is only the applied gain when the path is a pure gain; the guard is a linear low-pass applied
    identically to both channels (the image is unaffected), but it breaks that ratio."""
    x = signals.asymmetric_stereo(FS, 10.0)
    out = {}
    for link in (0.0, 0.5, 1.0):
        r = render.render("zsca", x, FS, {"defaults": "Vocal Cleanup", "link": link, "lim.link": 1.0, "lim.tpGuard": 0}, columns=["gate_gain"])
        with np.errstate(invalid="ignore", divide="ignore"):
            gl = r.output[0] / np.where(np.abs(x[0]) > 1e-4, x[0], np.nan)
            gr = r.output[1] / np.where(np.abs(x[1]) > 1e-4, x[1], np.nan)
            diff = 20 * np.log10(np.abs(gl) / np.abs(gr))
        diff = diff[np.isfinite(diff)]
        out[f"link {int(link * 100)} %"] = {"interchannel_gain_diff_p95_db": float(np.percentile(np.abs(diff), 95)),
                                            "interchannel_gain_diff_max_db": float(np.max(np.abs(diff)))}
    RESULTS["stereo_image"] = out
    return out


def transient_preservation():
    """M12 measurement with the band guard off: the energy metric compares output and input, and the
    guard removes the -60 dBFS white noise above 0.475 fs that fills the pre-hit window
    (10 log10(0.95) = -0.22 dB), which is not part of the limiter's pre-dip."""
    period = 0.25
    x = signals.transient_bursts(FS, 4.0, period, -3, decay_s=0.04) + signals.white_noise(FS, 4.0, -60, 4)
    onsets = [int(k * period * FS) for k in range(1, int(4.0 / period) - 1)]
    out = {}
    for label, proc, st in [
        ("ZSCA transient awareness 100 %", "zsca", {**only("lim", {"lim.input": 4, "lim.transient": 1, "lim.release": 30, "lim.tpGuard": 0}), "mode": "Transient Control"}),
        ("ZSCA transient awareness 0 %", "zsca", {**only("lim", {"lim.input": 4, "lim.transient": 0, "lim.release": 30, "lim.tpGuard": 0}), "mode": "Transient Control"}),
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


def limiter_peaks_guard():
    """True peak with and without the band guard on the M12 stress signals."""
    rows = []
    for fs in (44100.0, 48000.0, 96000.0):
        for name, s in M12["limiter_stress_signals"](fs).items():
            row = {"fs": fs, "signal": name}
            for label, st in [("4x, guard on", {"lim.os": "4x", "lim.tpGuard": 1}), ("4x, guard off", {"lim.os": "4x", "lim.tpGuard": 0}),
                              ("8x, guard on", {"lim.os": "8x", "lim.tpGuard": 1}), ("8x, guard off", {"lim.os": "8x", "lim.tpGuard": 0})]:
                r = render.render("zsca", s[None, :], fs, only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.truePeak": 1, "lim.input": 6, **st}))
                row[label] = metrics.true_peak_db(r.output[:, int(0.05 * fs):])
            rows.append(row)
    summary = {k: max(r[k] for r in rows) for k in ("4x, guard on", "4x, guard off", "8x, guard on", "8x, guard off")}
    RESULTS["limiter_peaks_guard"] = {"rows": rows, "summary": summary}
    return summary


def latency_modes():
    """Reported latency and measured impulse delay (48 kHz, Podcast defaults, gate lookahead and
    limiter window 1.5 ms; band guard off for the integer-delay check)."""
    out = {}
    x = np.zeros((1, int(0.3 * FS)))
    x[0, 2000] = 0.25
    for label, extra in [("Standard, true peak 1x", {"latencyMode": "Standard"}), ("Standard, 4x", {"latencyMode": "Standard", "lim.os": "4x"}),
                         ("Standard, 8x", {"latencyMode": "Standard", "lim.os": "8x"}), ("Compact (sample peak)", {"latencyMode": "Compact"}),
                         ("Zero", {"latencyMode": "Zero"}), ("Standard, fixed latency", {"latencyMode": "Standard", "fixedLatency": 1})]:
        st = {"defaults": "Podcast", "gate.on": 0, "exp.on": 0, "lim.on": 1, "lim.input": 0, "lim.tpGuard": 0, **extra}
        r = render.render("zsca", x, FS, st)
        delay = int(np.argmax(np.abs(r.raw_output[0]))) - 2000
        out[label] = {"reported_samples": r.latency, "measured_samples": delay, "ms": round(1000.0 * r.latency / FS, 2)}
    RESULTS["latency_modes"] = out
    return out


def loudness_accuracy():
    """Integrated loudness reported by the plugin's meter (render metadata) on EBU Tech 3341 cases."""
    out = {}
    t = np.arange(int(80 * FS)) / FS
    tone = np.sin(2 * np.pi * 1000.0 * t)
    cases = {
        "case 1: 1 kHz at -23 dBFS (20 s)": np.concatenate([10 ** (-23 / 20) * tone[: int(20 * FS)]]),
        "case 3: -36 / -23 / -36 dBFS (10 / 60 / 10 s)": np.concatenate([10 ** (-36 / 20) * tone[: int(10 * FS)], 10 ** (-23 / 20) * tone[: int(60 * FS)],
                                                                          10 ** (-36 / 20) * tone[: int(10 * FS)]]),
    }
    for name, x in cases.items():
        r = render.render("zsca", np.vstack([x, x]), FS, {"gate.on": 0, "exp.on": 0, "lim.on": 0}, columns=["floor"])
        out[name] = {"integrated_lufs": r.meta.get("lufs_integrated"), "expected_lufs": -23.0}
    RESULTS["loudness_accuracy"] = out
    return out


def consonant_cue():
    """A weak plosive burst 150 ms after a vowel (fast gate settings, preservation 30 %): output level
    of the burst relative to the input, with and without the consonant cue."""
    fs = FS
    rng = np.random.default_rng(5)
    t = np.arange(int(0.3 * fs)) / fs
    vowel = sum(np.sin(2 * np.pi * 160 * k * t) / k for k in range(1, 20))
    vowel = vowel / np.max(np.abs(vowel)) * 10 ** (-12 / 20)
    burst = np.diff(rng.normal(size=int(0.025 * fs) + 1))
    burst = burst / np.std(burst) * 10 ** (-47 / 20)
    x = np.concatenate([np.zeros(int(0.5 * fs)), vowel, np.zeros(int(0.15 * fs)), burst, np.zeros(int(0.5 * fs))])
    x = x + signals.white_noise(fs, len(x) / fs, -72, 6)[0][: len(x)]
    b0 = int((0.5 + 0.3 + 0.15) * fs)
    b1 = b0 + len(burst)
    base = only("gate", {"gate.detector": "RMS", "gate.threshold": -30, "gate.hold": 20, "gate.release": 100, "gate.preserve": 0.3,
                         "gate.breath": 0, "lookahead": 1.5, "floorMode": "Auto"})
    out = {}
    for label, extra in [("with consonant cue", {}), ("without (v0.1 behaviour)", {"diag.consonantCue": 0})]:
        r = render.render("zsca", x[None, :], fs, {**base, **extra}, columns=["gate_gain"])
        out[label] = metrics.segment_rms_db(r.output[0], b0, b1) - metrics.segment_rms_db(x, b0, b1)
    RESULTS["consonant_cue"] = out
    return out


def duck_mode():
    """Music bed (330 Hz tone) ducked by a vocal key on the external sidechain (threshold -40,
    range 12 dB, hold 50 ms, release 200 ms)."""
    fs = FS
    n = int(3.0 * fs)
    t = np.arange(n) / fs
    music = 0.1 * np.sin(2 * np.pi * 330 * t)
    key = np.zeros(n)
    tk = np.arange(int(0.7 * fs)) / fs
    v = sum(np.sin(2 * np.pi * 180 * k * tk) / k for k in range(1, 20))
    key[int(0.8 * fs): int(1.5 * fs)] = v / np.max(np.abs(v)) * 10 ** (-10 / 20)
    st = only("gate", {"gate.function": "Duck", "gate.threshold": -40, "gate.range": 12, "gate.hold": 50, "gate.release": 200,
                       "gate.preserve": 0.5, "sidechain": "External"})
    r = render.render("zsca", np.vstack([music, music]), fs, st, sidechain=np.vstack([key, key]), columns=["gate_gain"])
    y = r.output[0]
    ref = metrics.rms_db(music)
    env = metrics.envelope_db(y, fs, 0.01) - metrics.envelope_db(music, fs, 0.01)
    during = float(np.median(env[int(1.0 * fs): int(1.4 * fs)]))
    back = next((i / fs - 1.5 for i in range(int(1.5 * fs), n, 48) if env[i] > -0.5), None)
    out = {"attenuation_during_key_db": during, "range_set_db": -12.0, "back_within_0p5db_after_key_end_s": back,
           "before_key_db": float(np.median(env[int(0.2 * fs): int(0.7 * fs)]))}
    RESULTS["duck_mode"] = out
    return out


def adaptive_threshold():
    """Noise at -50 dBFS RMS for 6 s, then a vowel: the adaptive threshold (offset 18 dB) keeps the
    gate closed on the noise and opens on the voice; an absolute -50 dBFS threshold chatters."""
    fs = FS
    x = signals.white_noise(fs, 8.0, -50.0, 9)[0]
    t = np.arange(int(0.6 * fs)) / fs
    v = sum(np.sin(2 * np.pi * 150 * k * t) / k for k in range(1, 20))
    x[int(6.0 * fs): int(6.6 * fs)] += v / np.max(np.abs(v)) * 10 ** (-10 / 20)
    out = {}
    for label, st in [("adaptive, offset 18 dB", {"gate.thresholdMode": "Adaptive", "gate.offset": 18}),
                      ("absolute -50 dBFS", {"gate.thresholdMode": "Absolute", "gate.threshold": -50})]:
        r = render.render("zsca", x[None, :], fs, only("gate", {"gate.range": 30, "floorMode": "Auto", "lookahead": 1.5, **st}),
                          columns=["gate_gain", "gate_threshold", "floor"])
        g = r.column("gate_gain")
        closed = g < -3.0
        out[label] = {"noise_change_db": metrics.segment_rms_db(r.output[0], int(4 * fs), int(5.8 * fs)) - metrics.segment_rms_db(x, int(4 * fs), int(5.8 * fs)),
                      "voice_change_db": metrics.segment_rms_db(r.output[0], int(6.1 * fs), int(6.5 * fs)) - metrics.segment_rms_db(x, int(6.1 * fs), int(6.5 * fs)),
                      "transitions_per_s_in_noise": float(np.sum(np.abs(np.diff(closed[int(2 * fs): int(5.8 * fs)].astype(int)))) / 3.8),
                      "threshold_at_5s_db": float(r.column("gate_threshold")[int(5 * fs)]), "floor_at_5s_db": float(r.column("floor")[int(5 * fs)])}
    RESULTS["adaptive_threshold"] = out
    return out


def ceiling_safe_output():
    """Output gain +6 dB after a -1 dBFS sample-peak limiter on loud noise."""
    x = signals.white_noise(FS, 2.0, -6.0, 21)
    out = {}
    for label, safe in [("Safe Output on", 1), ("Safe Output off", 0)]:
        r = render.render("zsca", x, FS, only("lim", {"lim.truePeak": 0, "lim.ceiling": -1, "lim.threshold": -1, "outputGain": 6, "outputSafe": safe}),
                          columns=["limiter_gr"])
        out[label] = metrics.sample_peak_db(r.output[:, int(0.1 * FS):])
    RESULTS["ceiling_safe_output"] = out
    return out


def cpu():
    exe = ROOT / "build" / "release" / "Tools" / "zygate_perf.exe"
    done = subprocess.run([str(exe), "--repeats", "5"], capture_output=True, text=True)
    RESULTS["cpu_raw"] = done.stdout
    return done.stdout


def load_json(name):
    f = REPORTS / name
    return json.loads(f.read_text()) if f.exists() else None


def fmt(v, nd=2):
    return "-" if v is None else f"{v:.{nd}f}"


def write_report():
    L = []
    L.append("# v0.2.0 - Misure\n")
    L.append("Generato da `Analysis/Python/run_v020_measurements.py` sul motore DSP 0.2.0. Comprende tutte le misure di M12 "
             "ripetute e le misure delle funzioni nuove; i risultati degli studi separati sono letti dai loro file JSON. "
             "Segnali sintetici deterministici (seed fissi) e, dove indicato, registrazioni reali (PTDB-TUG, VocalSet: copie "
             "locali, nessuna ridistribuzione).\n")
    # reuse the M12 writer for the common part (into a scratch folder: the v0.1 M12 report is kept)
    scratch = REPORTS / "_m12_tmp"
    scratch.mkdir(exist_ok=True)
    M12["REPORTS"] = scratch
    M12["write_report"]()
    common = (scratch / "M12_REPORT.md").read_text(encoding="utf-8").split("\n", 3)[3]
    for f in scratch.iterdir():
        f.unlink()
    scratch.rmdir()
    common = common.split("## CPU (zygate_perf")[0]
    common = common.replace("## Limiter - risposta in frequenza senza riduzione e latenza (48 kHz)",
                            "## Limiter - risposta in frequenza senza riduzione e latenza (48 kHz; rumore bianco -20 dBFS, "
                            "funzione di trasferimento Pxy/Pxx su tutto il segnale, band guard attiva)")
    common = common.replace("(motore DSP 0.1.0)", "(motore DSP 0.2.0)")
    common = common.replace("## Stereo - differenza di guadagno tra i canali (segnale asimmetrico)",
                            "## Stereo - differenza di guadagno tra i canali (segnale asimmetrico; band guard spenta: la metrica "
                            "uscita/ingresso campione per campione vale solo per un percorso a puro guadagno)")
    common = common.replace("## Transienti (burst percussivi, circa 6 dB di riduzione)",
                            "## Transienti (burst percussivi, circa 6 dB di riduzione; band guard spenta: la metrica d'energia "
                            "conterebbe anche il rumore bianco sopra 0.475 fs tolto dalla guardia, -0.22 dB)")
    L.append(common)

    s = RESULTS["limiter_peaks_guard"]["summary"]
    L.append("\n## True peak e band guard (stessi segnali di stress, ceiling -1 dBTP, +6 dB di drive, 44.1/48/96 kHz)\n")
    L.append("| Configurazione | True peak max (dBTP, riferimento FFT 32x) |\n|---|---|")
    for k, v in s.items():
        L.append(f"| {k} | {fmt(v, 3)} |")
    L.append("\n## Modalità di latenza (48 kHz, preset Podcast, lookahead 1.5 ms)\n")
    L.append("| Modalità | Riportata (campioni) | Misurata (impulso) | ms |\n|---|---|---|---|")
    for k, v in RESULTS["latency_modes"].items():
        L.append(f"| {k} | {v['reported_samples']} | {v['measured_samples']} | {v['ms']} |")
    L.append("\n## Loudness (meter integrato del plugin, casi EBU Tech 3341)\n")
    for k, v in RESULTS["loudness_accuracy"].items():
        L.append(f"- {k}: {fmt(v['integrated_lufs'])} LUFS (atteso {v['expected_lufs']})")
    L.append("\n## Consonant cue (burst debole 150 ms dopo una vocale, impostazioni veloci)\n")
    for k, v in RESULTS["consonant_cue"].items():
        L.append(f"- {k}: livello del burst {fmt(v)} dB rispetto all'ingresso")
    d = RESULTS["duck_mode"]
    L.append("\n## Duck (tappeto 330 Hz, key vocale sul sidechain esterno, range 12 dB)\n")
    L.append(f"- prima della key {fmt(d['before_key_db'])} dB, durante {fmt(d['attenuation_during_key_db'])} dB (range {d['range_set_db']} dB), "
             f"ritorno entro 0.5 dB {fmt(d['back_within_0p5db_after_key_end_s'])} s dopo la fine della key (hold 50 ms + release 200 ms)")
    L.append("\n## Soglia adattiva (rumore bianco -50 dBFS, poi una vocale)\n")
    for k, v in RESULTS["adaptive_threshold"].items():
        L.append(f"- {k}: rumore {fmt(v['noise_change_db'])} dB, voce {fmt(v['voice_change_db'])} dB, transizioni/s nel rumore "
                 f"{fmt(v['transitions_per_s_in_noise'])}, soglia a 5 s {fmt(v['threshold_at_5s_db'])} dBFS (floor {fmt(v['floor_at_5s_db'])})")
    L.append("\n## Uscita sicura (+6 dB di output gain, limiter sample peak a -1 dBFS)\n")
    for k, v in RESULTS["ceiling_safe_output"].items():
        L.append(f"- {k}: picco d'uscita {fmt(v, 3)} dBFS")

    fs_ = load_json("floor_stress_results.json")
    if fs_:
        L.append("\n## Floor tracking su programma continuo (`run_floor_stress.py`, rumore rosa -60 dBFS, floor vero -57 dB AES17)\n")
        L.append("| Segnale | Errore medio (dB) | Errore max (dB) | Tempo oltre +6 dB | Guadagno sul programma (media / 5° perc., dB) |\n|---|---|---|---|---|")
        for r in fs_:
            if "floor_error_mean_db" in r:
                L.append(f"| {r['signal']} | {fmt(r['floor_error_mean_db'])} | {fmt(r['floor_error_max_db'])} | {fmt(r['time_floor_over_6db_pct'], 1)} % | "
                         f"{fmt(r['downward_gain_on_program_mean_db'])} / {fmt(r['downward_gain_on_program_p5_db'])} |")
            else:
                L.append(f"| {r['signal']} | ronzio acquisito in {fmt(r['time_to_acquire_hum_s'])} s | floor finale {fmt(r['floor_at_35_40s_db'])} dB "
                         f"(ronzio {fmt(r['hum_aes17_db'])}) | - | - |")
    mb = load_json("multiband_expander_study.json")
    if mb:
        L.append("\n## Studio expander multibanda (`research/multiband_expander_study.py`, misura shadow)\n")
        L.append("| Condizione | Rumore in meno durante il parlato, wideband / 3 bande (dB) | Pause, wideband / 3 bande (dB) | Alte del parlato, 3 bande (dB) |\n|---|---|---|---|")
        for k, v in mb.items():
            w, b = v["wideband"], v["3-band"]
            nr = "noise_red_speech" if "noise_red_speech" in w else "noise_red_words"
            pz = "noise_red_gaps" if "noise_red_gaps" in w else "noise_red_pauses"
            L.append(f"| {k} | {fmt(w[nr])} / {fmt(b[nr])} | {fmt(w[pz])} / {fmt(b[pz])} | {fmt(b['speech_hf_change'])} |")
    for name, title in (("real_recordings_results.json", "prima della ritaratura"), ("real_recordings_results_after.json", "dopo la ritaratura")):
        rr = load_json(name)
        if rr:
            L.append(f"\n## Preset su registrazioni reali, {title} (`run_real_recordings.py`)\n")
            L.append("| Categoria | Preset | Materiale | Rumore (dBFS) | Voce (dB) | Voce debole (dB) | Pause (dB) | Transizioni/s |\n|---|---|---|---|---|---|---|---|")
            for r in rr:
                L.append(f"| {r['category']} | {r['name']} | {r['material']} | {fmt(r['noise_dbfs'], 0)} | {fmt(r['speech_db'])} | {fmt(r['soft_speech_db'])} | "
                         f"{fmt(r['pause_db'])} | {fmt(r['transitions_per_s'])} |")
    L.append("\n## CPU (zygate_perf, migliore di 5 ripetizioni, questa macchina)\n\n```\n" + RESULTS["cpu_raw"].strip() + "\n```\n")
    L.append("## Limiti di queste misure\n")
    L.append("- Le registrazioni reali usate sono parlato in studio (PTDB-TUG) e canto (VocalSet) con rumore aggiunto: "
             "nessun ascolto in cieco è stato eseguito (MEASUREMENT_PROTOCOL sezione 6).\n"
             "- Le baseline sono implementazioni di riferimento da manuale, non prodotti commerciali.\n"
             "- La CPU dipende dalla macchina e dal carico: i confronti tra versioni sono stati misurati uno dopo l'altro "
             "sulla stessa macchina.\n")
    (REPORTS / "V020_REPORT.md").write_text("\n".join(L) + "\n", encoding="utf-8")
    (REPORTS / "V020_results.json").write_text(json.dumps(RESULTS, indent=1, default=float), encoding="utf-8")


def main():
    REPORTS.mkdir(parents=True, exist_ok=True)
    steps = [M12[n] for n in ("gate_thresholds", "gate_timing", "gate_clicks", "speech_corpus_comparison", "expander_curve", "floor_tracking",
                              "limiter_peaks", "limiter_distortion")]
    steps += [limiter_response_and_latency]
    steps += [stereo_image, transient_preservation]
    steps += [limiter_peaks_guard, latency_modes, loudness_accuracy, consonant_cue, duck_mode, adaptive_threshold, ceiling_safe_output, cpu]
    for step in steps:
        print(f"== {step.__name__}", flush=True)
        res = step()
        print(json.dumps(res, indent=1, default=float)[:1200] if not isinstance(res, str) else res, flush=True)
    M12["RESULTS"]["cpu_raw"] = RESULTS["cpu_raw"]
    write_report()
    print("report written:", REPORTS / "V020_REPORT.md")


if __name__ == "__main__":
    main()
