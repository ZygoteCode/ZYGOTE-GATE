"""v0.3.0 measurement campaign: the whole v0.2 campaign again on the v0.3 engine (every M12 and v0.2
measurement), plus the v0.3 measurements (docs/MEASUREMENT_PROTOCOL.md sections 4.11-4.14): latency
and true peak per sample rate against v0.2.0, the frequency response per rate, the delta listen of
the limiter, and the separate studies read from their JSON files (run them first):
regression_vs_v020.json (run_regression_vs_v020.py --write), voice_gate_eval.json
(run_voice_gate.py --write), multiband_limiter_study.json (research/multiband_limiter_study.py
--write), cpu_v030.json (run_cpu_comparison.py), competitor_comparison.json
(run_competitor_comparison.py --write).
The v0.2.0 renderer (built from the git tag) is taken from ZYGATE_RENDER_V020 or the default path.
Writes Analysis/Reports/V030_REPORT.md and V030_results.json.
Run: .venv/Scripts/python.exe Analysis/Python/run_v030_measurements.py [--report-only]
(--report-only rewrites the report from V030_results.json and the studies' files without measuring.)"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path

import numpy as np
from scipy.signal import csd, welch

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zg import metrics, render, signals  # noqa: E402

HERE = Path(__file__).resolve().parent
V020 = {"__file__": str(HERE / "run_v020_measurements.py"), "__name__": "v020"}
exec(compile((HERE / "run_v020_measurements.py").read_text(encoding="utf-8").rsplit('if __name__ == "__main__":', 1)[0],
             "run_v020_measurements.py", "exec"), V020)
M12 = V020["M12"]
FS = V020["FS"]
ROOT = V020["ROOT"]
REPORTS = ROOT / "Analysis" / "Reports"
RESULTS = V020["RESULTS"]
only = V020["only"]
REF = Path(os.environ.get("ZYGATE_RENDER_V020", "C:/Users/nmjuk/AppData/Local/Temp/claude/s/510497243393/scratchpad/gate_v020/build/Tools/zygate_render.exe"))


def with_renderer(exe):
    """Context: render with another zygate_render (None = the current build)."""
    class _C:
        def __enter__(self):
            self.old = os.environ.get("ZYGATE_RENDER")
            if exe is None:
                os.environ.pop("ZYGATE_RENDER", None)
            else:
                os.environ["ZYGATE_RENDER"] = str(exe)

        def __exit__(self, *a):
            if self.old is None:
                os.environ.pop("ZYGATE_RENDER", None)
            else:
                os.environ["ZYGATE_RENDER"] = self.old
    return _C()


def guard_delay_samples(fs: float) -> float:
    """Low-frequency group delay (samples) of the band guard the limiter designs at fs: the same
    band selection (LimiterEngine::tpBandFor) and Chebyshev-II design (Cheby2Lowpass::design), in
    Python. Used to read the integer latency of paths that keep the guard in the signal."""
    import math

    def design(order, att, stop):
        n = 2 * (order // 2)
        eps = 1.0 / math.sqrt(10 ** (att / 10.0) - 1.0)
        mu = math.asinh(1.0 / eps) / n
        ws = 2.0 * math.tan(math.pi * stop)
        bil = lambda z: (2.0 + z) / (2.0 - z)
        sos = []
        for k in range(order // 2):
            th = math.pi * (2 * k + 1) / (2 * n)
            q = complex(-math.sinh(mu) * math.sin(th), math.cosh(mu) * math.cos(th))
            pole, zero = bil(ws / q), bil(complex(0.0, ws / math.cos(th)))
            b = [1.0, -2 * zero.real, abs(zero) ** 2]
            a = [1.0, -2 * pole.real, abs(pole) ** 2]
            g = (1 + a[1] + a[2]) / sum(b)
            sos.append([x * g for x in b] + a)
        return sos

    def gd(sos):
        return sum((b1 + 2 * b2) / (b0 + b1 + b2) - (a1 + 2 * a2) / (1 + a1 + a2) for b0, b1, b2, _, a1, a2 in sos)

    order, stop = 14, 0.475
    if 20947.5 < 0.475 * fs - 1e-6:
        wp = math.tan(math.pi * 20450.0 / fs)
        v = math.acosh(math.sqrt((10 ** 8 - 1) / (10 ** (0.1 * 0.0111) - 1)))
        hz = 20947.5
        while hz < 0.475 * fs:
            n = math.ceil(v / math.acosh(math.tan(math.pi * hz / fs) / wp))
            n += n & 1
            if n <= 16 and gd(design(n, 80.0, hz / fs)) / fs <= 12.5e-6:
                order, stop = n, hz / fs
                break
            hz += 25.0
    return gd(design(order, 80.0, stop))


def lf_delay_samples(y: np.ndarray, pos: int, fs: float) -> float:
    """Delay of an impulse response at 50 Hz-1 kHz (unwrapped phase slope), in samples."""
    h = y[pos: pos + 16384]
    H = np.fft.rfft(h, 1 << 17)
    f = np.fft.rfftfreq(1 << 17, 1.0 / fs)
    band = (f > 50.0) & (f < 1000.0)
    slope = np.polyfit(2 * np.pi * f[band], np.unwrap(np.angle(H[band])), 1)[0]
    return float(-slope * fs)


def latency_table():
    """Reported latency of the Podcast defaults per mode and rate, checked against the measured
    delay of an impulse. Standard and Compact: guard on (the default band) with true peak off, so the
    guard is out of the path and the delay is an integer (Standard does not change latency with the
    true-peak switch). Compact TP keeps the guard in the path: its delay at low frequencies minus the
    guard's group delay. Guard-off rows: the full-band interpolators selected above 44.1 kHz."""
    rows = []
    for fs in (44100.0, 48000.0, 96000.0):
        x = np.zeros((1, int(0.3 * fs)))
        x[0, 3000] = 0.25
        cases = [(lm, os_, 1) for lm in ("Standard", "Compact", "Compact TP", "Zero") for os_ in ("1x", "4x", "8x")
                 if not (lm == "Zero" and os_ != "1x")]
        cases += [("Standard", "1x", 0), ("Compact TP", "1x", 0)]
        for lm, os_, guard in cases:
            st = {"defaults": "Podcast", "gate.on": 0, "exp.on": 0, "lim.on": 1, "lim.input": 0, "lim.tpGuard": guard,
                  "lim.truePeak": 0 if (guard and lm != "Compact TP") else 1, "latencyMode": lm, "lim.os": os_}
            old = None
            if lm != "Compact TP" and REF.exists():
                with with_renderer(REF):
                    old = render.render("zsca", x, fs, st).latency
            r = render.render("zsca", x, fs, st)
            if lm == "Compact TP" and guard:
                measured = round(lf_delay_samples(r.raw_output[0], 3000, fs) - guard_delay_samples(fs), 2)
            else:
                measured = int(np.argmax(np.abs(r.raw_output[0]))) - 3000
            rows.append({"fs": fs, "mode": lm, "os": os_, "guard": bool(guard), "v020": old, "v030": r.latency, "measured": measured})
    RESULTS["latency_table"] = rows
    return rows


def latency_modes_v030():
    """v0.2's latency-mode table (48 kHz, Podcast defaults, lookahead 1.5 ms), with the guard on
    and true peak off for the integer-delay check (the default band; see latency_table)."""
    out = {}
    x = np.zeros((1, int(0.3 * FS)))
    x[0, 2000] = 0.25
    for label, extra in [("Standard, true peak 1x", {"latencyMode": "Standard"}), ("Standard, 4x", {"latencyMode": "Standard", "lim.os": "4x"}),
                         ("Standard, 8x", {"latencyMode": "Standard", "lim.os": "8x"}), ("Compact (sample peak)", {"latencyMode": "Compact"}),
                         ("Zero", {"latencyMode": "Zero"}), ("Standard, fixed latency", {"latencyMode": "Standard", "fixedLatency": 1})]:
        st = {"defaults": "Podcast", "gate.on": 0, "exp.on": 0, "lim.on": 1, "lim.input": 0, "lim.tpGuard": 1, "lim.truePeak": 0, **extra}
        r = render.render("zsca", x, FS, st)
        delay = int(np.argmax(np.abs(r.raw_output[0]))) - 2000
        out[label] = {"reported_samples": r.latency, "measured_samples": delay, "ms": round(1000.0 * r.latency / FS, 2)}
    RESULTS["latency_modes"] = out
    return out


def tp_rates():
    """Worst true peak (32x) on the M12 stress signals and on dense limited noise, v0.2.0 vs v0.3."""
    rows = []
    for fs in (44100.0, 48000.0, 96000.0):
        t = np.arange(int(fs)) / fs
        n1 = signals.white_noise(fs, 1.0, -9.0, 16)[0]
        dense = np.vstack([0.7 * np.sin(2 * np.pi * 11025 * t + 0.4) + 0.2 * n1, 0.8 * np.sin(2 * np.pi * 15500 * t) * np.sin(2 * np.pi * 3 * t)])
        for os_ in ("4x", "8x"):
            row = {"fs": fs, "os": os_}
            for label, exe in (("v020", REF if REF.exists() else None), ("v030", None)):
                if label == "v020" and exe is None:
                    continue
                with with_renderer(exe):
                    worst = -99.0
                    for s in M12["limiter_stress_signals"](fs).values():
                        r = render.render("zsca", s[None, :], fs, only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.truePeak": 1,
                                                                             "lim.input": 6, "lim.os": os_, "lim.tpGuard": 1}))
                        worst = max(worst, metrics.true_peak_db(r.output[:, int(0.05 * fs):]))
                    st = {"gate.on": 0, "exp.on": 0, "lim.on": 1, "lim.input": 9, "lim.threshold": -1, "lim.ceiling": -1, "lim.release": 60,
                          "lim.lookahead": 1.5, "lim.truePeak": 1, "lim.os": os_, "lim.tpGuard": 1, "lookahead": 0}
                    y = render.render("zsca", dense, fs, st).output[:, int(0.1 * fs):]
                    row[f"{label} stress"] = worst
                    row[f"{label} dense noise"] = max(metrics.true_peak_db(y[0]), metrics.true_peak_db(y[1]))
            # Compact TP (v0.3 only)
            worst = -99.0
            for s in M12["limiter_stress_signals"](fs).values():
                r = render.render("zsca", s[None, :], fs, {**only("lim", {"lim.ceiling": -1, "lim.threshold": -1, "lim.truePeak": 1, "lim.input": 6,
                                                                          "lim.os": os_, "lim.tpGuard": 1}), "latencyMode": "Compact TP"})
                worst = max(worst, metrics.true_peak_db(r.output[:, int(0.05 * fs):]))
            row["v030 Compact TP stress"] = worst
            rows.append(row)
    RESULTS["tp_rates"] = rows
    return rows


def exact_response(fs: float, settings: dict, exe=None):
    """Magnitude response without gain reduction, exact: periodic white noise (2^16-sample block
    repeated), one whole period analysed in steady state, H = Y / X per FFT bin. (Welch's
    Pxy/Pxx over short segments reads the band guard's group delay near 20 kHz - a few samples - as
    a loss of a few thousandths of a dB: part of every output segment comes from input outside its
    window. Measured: 0.0047 dB with 16384-point segments where the exact response is 0.00003 dB.)"""
    n = 1 << 16
    blk = np.random.default_rng(3).standard_normal(n) * 0.1
    x = np.tile(blk, 6)[None, :]
    with with_renderer(exe):
        r = render.render("zsca", x, fs, settings)
    seg = slice(4 * n, 5 * n)
    h = np.fft.rfft(r.output[0][seg]) / np.fft.rfft(x[0][seg])
    f = np.fft.rfftfreq(n, 1.0 / fs)
    band = (f >= 20.0) & (f <= 20000.0)
    dev = 20 * np.log10(np.abs(h[band]))
    return {"latency_samples": r.latency, "max_dev_db": float(np.max(np.abs(dev))), "at_20k_db": float(dev[-1])}


def limiter_response_and_latency():
    """v0.2's response table (48 kHz, OS 1/4/8x, soft clip 0/20 %), with the exact method."""
    out = {}
    for os_ in ("1x", "4x", "8x"):
        for soft in (0, 0.2):
            r = exact_response(FS, only("lim", {"lim.ceiling": -1, "lim.os": os_, "lim.softClip": soft}))
            out[f"OS {os_}, soft clip {int(soft * 100)} %"] = {"latency_samples": r["latency_samples"], "response_dev_db": r["max_dev_db"]}
    RESULTS["limiter_response"] = out
    return out


def response_rates():
    """Exact magnitude response, true peak + guard, 4x, per rate, v0.2.0 and v0.3."""
    rows = []
    for fs in (44100.0, 48000.0, 96000.0):
        st = only("lim", {"lim.truePeak": 1, "lim.tpGuard": 1, "lim.os": "4x", "lim.ceiling": -1, "lim.threshold": -1})
        row = {"fs": fs, **exact_response(fs, st)}
        if REF.exists():
            old = exact_response(fs, st, REF)
            row["v020_max_dev_db"] = old["max_dev_db"]
        rows.append(row)
    RESULTS["response_rates"] = rows
    return rows


def delta_guard():
    """Limiter delta listen with true peak + guard on a quiet signal (no gain reduction): RMS of the
    delta re the signal, v0.2.0 vs v0.3."""
    out = {}
    fs = 48000.0
    x = signals.white_noise(fs, 2.0, -30.0, 41)
    st = {"gate.on": 0, "exp.on": 0, "lim.on": 1, "lim.truePeak": 1, "lim.tpGuard": 1, "delta": "Limiter"}
    for label, exe in (("v020", REF if REF.exists() else None), ("v030", None)):
        if label == "v020" and exe is None:
            continue
        with with_renderer(exe):
            y = render.render("zsca", x, fs, st).output[0][int(0.1 * fs):]
        out[label] = float(20 * np.log10(np.sqrt(np.mean(y ** 2)) + 1e-30) - (-30.0))
    RESULTS["delta_guard"] = out
    return out


def load(name):
    p = REPORTS / name
    return json.loads(p.read_text(encoding="utf-8")) if p.exists() else None


fmt = V020["fmt"]


def section_v030():
    L = ["\n# Novità v0.3\n"]
    L.append("## Latenza per modalità e frequenza di campionamento (preset Podcast, lookahead 1.5 ms + finestra 1.5 ms)\n")
    L.append("Misurata = ritardo dell'impulso. Standard e Compact con la guardia accesa (banda di default) e il true peak spento, così "
             "la guardia è fuori dal percorso e il ritardo è intero (in Standard la latenza non dipende dall'interruttore true peak); "
             "Compact TP con la guardia nel percorso: ritardo alle basse frequenze (pendenza della fase, 50 Hz-1 kHz) meno il ritardo "
             "di gruppo della guardia. Righe 'guardia spenta': sopra 44.1 kHz la catena true peak usa gli interpolatori a banda intera "
             "della v0.2.\n")
    L.append("| fs | Modalità | OS | Guardia | v0.2.0 | v0.3 | ms (v0.3) | Misurata |\n|---|---|---|---|---|---|---|---|")
    for r in RESULTS["latency_table"]:
        L.append(f"| {r['fs'] / 1000:.1f} kHz | {r['mode']} | {r['os']} | {'accesa' if r.get('guard', True) else 'spenta'} | "
                 f"{r['v020'] if r['v020'] is not None else '-'} | {r['v030']} | {1000 * r['v030'] / r['fs']:.2f} | {r['measured']} |")
    L.append("\n## True peak per frequenza di campionamento (ceiling -1 dBTP, riferimento FFT 32x)\n")
    L.append("Segnali di stress di M12 con +6 dB di drive; 'rumore denso' = sinusoide 11.025 kHz + rumore bianco con +9 dB di drive.\n")
    L.append("| fs | OS | Stress v0.2.0 | Stress v0.3 | Rumore denso v0.2.0 | Rumore denso v0.3 | Compact TP v0.3 (stress) |\n|---|---|---|---|---|---|---|")
    for r in RESULTS["tp_rates"]:
        L.append(f"| {r['fs'] / 1000:.1f} kHz | {r['os']} | {fmt(r.get('v020 stress'), 4)} | {fmt(r['v030 stress'], 4)} | "
                 f"{fmt(r.get('v020 dense noise'), 4)} | {fmt(r['v030 dense noise'], 4)} | {fmt(r['v030 Compact TP stress'], 4)} |")
    L.append("\n## Risposta in frequenza senza riduzione (true peak 4x + band guard; rumore periodico, un periodo a regime, Y/X esatto)\n")
    for r in RESULTS["response_rates"]:
        L.append(f"- {r['fs'] / 1000:.1f} kHz: deviazione massima 20 Hz - 20 kHz {fmt(r['max_dev_db'], 5)} dB (v0.2.0: "
                 f"{fmt(r.get('v020_max_dev_db'), 5)} dB), a 20 kHz {fmt(r['at_20k_db'], 5)} dB")
    d = RESULTS["delta_guard"]
    L.append("\n## Delta listen del limiter (true peak + guard, rumore a -30 dBFS, nessuna riduzione)\n")
    L.append(f"- delta re segnale: v0.2.0 {fmt(d.get('v020'), 1)} dB, v0.3 {fmt(d['v030'], 1)} dB (la v0.2 conteneva la risposta di fase "
             f"della guardia)")
    presets = {}
    for f in (ROOT / "Presets" / "Factory").rglob("*.json"):
        p = json.loads(f.read_text(encoding="utf-8"))
        presets[p["name"]] = p["parameters"]
    reg = load("regression_vs_v020.json")
    if reg:
        L.append("\n## Regressione contro v0.2.0 (`run_regression_vs_v020.py`: ogni preset di fabbrica e ogni modalità di latenza; "
                 "programma di 6 s con parlato, rumore rosa forte, colpi e sweep fino a 20 kHz)\n")
        L.append("Uscite allineate per la latenza riportata e confrontate campione per campione; true peak con riferimento FFT 32x. "
                 "'Oltre il ceiling' conta solo i casi con limiter e true peak attivi in modalità Standard "
                 "(in Compact e Zero il limiter controlla il sample peak; Compact TP non esiste nella v0.2.0).\n")

        def ceiling_and_tp(name):
            """(ceiling, true-peak control active). Compact and Zero have no true-peak control (sample peak only)."""
            if name.startswith("["):  # [defaults Vocal Cleanup, <mode>, TP <0|1>]
                return -1.0, name.endswith("TP 1]") and ", Standard," in name
            q = presets.get(name, {})
            standard = q.get("latencyMode", "Standard") in (None, "Standard")
            return float(q.get("limCeiling", -1.0)), standard and bool(q.get("limOn", False)) and bool(q.get("limTruePeak", False))

        by = {}
        for r in reg:
            by.setdefault(r["fs"], []).append(r)
        for fs, rs in sorted(by.items()):
            ident = sum(r["identical"] for r in rs)
            dif = [r for r in rs if not r["identical"]]
            worst_null = max((r["null_db"] for r in dif), default=None)
            tp_d = [r["tp_new"] - r["tp_ref"] for r in rs]
            n_up = sum(d > 1e-3 for d in tp_d)
            over_ref, over_new = [], []
            pk_over = 0
            for r in rs:
                c, tp_on = ceiling_and_tp(r["name"])
                if r["peak_new"] > max(r["peak_ref"], c) + 1e-4:
                    pk_over += 1
                if tp_on:
                    over_ref.append(r["tp_ref"] - c)
                    over_new.append(r["tp_new"] - c)
            cause = ("cambia solo la tolleranza della verifica true peak" if fs <= 44100.0 else
                     "passa la nuova band guard: ritardo frazionario e fase diversi, quindi qui la differenza campione per campione "
                     "misura la fase (sweep fino a 20 kHz), non il livello")
            L.append(f"- {fs / 1000:.1f} kHz: {ident}/{len(rs)} bit-identici; negli altri {cause} (differenza peggiore "
                     f"{fmt(worst_null, 1)} dB sotto il segnale). True peak: {n_up} casi più alti di oltre 0.001 dB (massimo "
                     f"{fmt(max(tp_d), 4)} dB), miglioramento massimo {fmt(-min(tp_d), 4)} dB; oltre il ceiling al massimo "
                     f"{fmt(max(over_ref), 4)} dB nella v0.2.0 e {fmt(max(over_new), 4)} dB nella v0.3. Sample peak sopra il ceiling e "
                     f"sopra la v0.2.0: {pk_over} casi.")
    vg = load("voice_gate_eval.json")
    if vg:
        L.append("\n## Voice Focus (`run_voice_gate.py`, parlanti PTDB-TUG esclusi dalla taratura)\n")
        L.append("Cambio d'energia (dB) per regione rispetto all'ingresso, misura shadow (limiter spento).\n")
        keys = ["voiced", "soft voiced", "unvoiced", "onset unvoiced", "events", "pauses", "transitions/s", "synthetic tail"]
        L.append("| Preset | Voice Focus | Voce | Voce debole | Non sonora | Consonanti iniziali | Eventi | Pause | Commutazioni/s | "
                 "Code (sintetiche) |")
        L.append("|---|---|---|---|---|---|---|---|---|---|")
        for r in vg:
            preset, _, setting = r["configuration"].partition(" | ")
            if preset not in presets:
                continue  # a preset measured during tuning and then removed
            setting = setting.replace("voice ", "").replace("as stored", "come nel preset")
            L.append(f"| {preset} | {setting} | " + " | ".join(fmt(r.get(k)) for k in keys) + " |")
    mb = load("multiband_limiter_study.json")
    if mb:
        L.append("\n## Studio limiter multibanda (`research/multiband_limiter_study.py`): non adottato\n")
        for k, v in mb.items():
            if "wideband" in v and isinstance(v["wideband"], dict):
                w, b = v["wideband"], v["two-band"]
                L.append(f"- {k}: voce (250 Hz-4 kHz) durante gli eventi bassi, wideband {fmt(w['mid change during events dB'])} / due bande "
                         f"{fmt(b['mid change during events dB'])} dB; loudness {fmt(w['integrated LUFS'])} / {fmt(b['integrated LUFS'])} LUFS")
            elif "wideband dB" in v:
                L.append(f"- {k}: wideband {fmt(v['wideband dB'])} dB, due bande {fmt(v['two-band dB'])} dB")
    cpu = load("cpu_v030.json")
    if cpu:
        L.append("\n## CPU (`run_cpu_comparison.py`: v0.2.0 e v0.3 alternati, minimo di ogni configurazione, 48 kHz stereo, % di un core)\n")
        L.append("| Configurazione | v0.2.0 | v0.3 | Variazione | v0.3 solo SSE2 |\n|---|---|---|---|---|")
        for k in cpu["v0.3 (AVX)"]:
            a = cpu["v0.2.0"].get(k)
            b = cpu["v0.3 (AVX)"][k]
            c = cpu["v0.3 (SSE2 only)"].get(k)
            L.append(f"| {k} | {fmt(a)} | {fmt(b)} | {(f'{100 * (b / a - 1):+.0f} %' if a else '-')} | {fmt(c)} |")
    cmp_ = load("competitor_comparison.json")
    if cmp_:
        L.append("\n## Confronto con i concorrenti (`run_competitor_comparison.py`)\n")
        L.append("Stesso host VST3 (JUCE), 48 kHz, blocchi da 512, stessi file; plug-in installati su questa macchina con le loro licenze.\n")
        lim = [r for r in cmp_.get("limiters", []) if "error" not in r]
        if lim:
            L.append("### Limiter (ceiling -1 dB, +6 dB di drive)\n")
            L.append("| Plug-in | True peak 32x (dBTP) | Lettura meter 4x (dBTP) | THD 100 Hz (dB) | IMD SMPTE (dB) | Pre-colpo (dB) | Dopo il colpo (dB) | "
                     "Loudness parlato (LUFS) | Latenza (campioni) | CPU (%) |")
            L.append("|---|---|---|---|---|---|---|---|---|---|")
            for r in lim:
                L.append(f"| {r['plugin']} {r.get('version', '')} | {fmt(r['true peak 32x dBTP'], 3)} | {fmt(r['true peak 4x meter dBTP'], 3)} | "
                         f"{fmt(r['THD 100 Hz dB'], 1)} | {fmt(r['IMD SMPTE dB'], 1)} | {fmt(r['pre-hit change dB'])} | {fmt(r['post-hit change dB'])} | "
                         f"{fmt(r['speech LUFS'])} | {r['latency samples']} | {fmt(r['CPU %'])} |")
        gat = [r for r in cmp_.get("gates", []) if "error" not in r]
        if gat:
            L.append("\n### Gate (parlato reale con click, colpi e fruscii nelle pause; cambio d'energia per regione, dB)\n")
            keys = ["voiced", "soft voiced", "onset unvoiced", "events", "pause noise", "tails", "openings per s", "latency samples", "CPU %"]
            L.append("| Plug-in | Voce | Voce debole | Consonanti iniziali | Eventi | Rumore nelle pause | Code | Aperture/s | Latenza | CPU (%) |")
            L.append("|---|---|---|---|---|---|---|---|---|---|")
            for r in gat:
                L.append(f"| {r['plugin']} | " + " | ".join(fmt(r.get(k)) if k != "latency samples" else str(r.get(k)) for k in keys) + " |")
        err = [r for r in cmp_.get("limiters", []) + cmp_.get("gates", []) if "error" in r]
        for r in err:
            L.append(f"\n- {r['plugin']}: non misurabile in questo host ({r['error'][:160]})")
    return "\n".join(L) + "\n"


def write_report():
    scratch = REPORTS / "_v020_tmp"
    scratch.mkdir(exist_ok=True)
    V020["REPORTS"] = scratch
    V020["write_report"]()
    base = (scratch / "V020_REPORT.md").read_text(encoding="utf-8")
    for f in scratch.iterdir():
        f.unlink()
    scratch.rmdir()
    base = base.replace("rumore bianco -20 dBFS, funzione di trasferimento Pxy/Pxx su tutto il segnale, band guard attiva)",
                        "rumore bianco periodico, un periodo a regime, Y/X esatto per bin; band guard attiva)")
    base = base.replace("Deviazione max 40 Hz-18 kHz (dB)", "Deviazione max 20 Hz-20 kHz (dB)")
    base = base.replace("conterebbe anche il rumore bianco sopra 0.475 fs tolto dalla guardia, -0.22 dB)",
                        "conterebbe anche il rumore bianco sopra la banda audio tolto dalla guardia)")
    cpu_head = "## CPU (zygate_perf, migliore di 5 ripetizioni, questa macchina)"
    if cpu_head in base:
        pre, _, rest = base.partition(cpu_head)
        rest = rest.split("```", 2)[-1] if rest.count("```") >= 2 else rest
        base = pre + "## CPU\n\nMisurata con v0.2.0 e v0.3 alternati sulla stessa macchina: vedi la sezione CPU tra le novità v0.3.\n" + rest
    base = base.replace("# v0.2.0 - Misure", "# v0.3.0 - Misure").replace("sul motore DSP 0.2.0", "sul motore DSP 0.3.0") \
               .replace("(motore DSP 0.2.0)", "(motore DSP 0.3.0)")
    base = base.replace("Generato da `Analysis/Python/run_v020_measurements.py`",
                        "Generato da `Analysis/Python/run_v030_measurements.py` (che ripete tutta la campagna v0.2)")
    head, _, tail = base.partition("## Limiti di queste misure")
    text = head + section_v030() + "\n## Limiti di queste misure" + tail
    text = text.replace("- Le baseline sono implementazioni di riferimento da manuale, non prodotti commerciali.",
                        "- Le baseline di M12 sono implementazioni di riferimento da manuale; i prodotti commerciali sono nella sezione "
                        "del confronto, con le loro impostazioni documentate.")
    (REPORTS / "V030_REPORT.md").write_text(text, encoding="utf-8")
    (REPORTS / "V030_results.json").write_text(json.dumps(RESULTS, indent=1, default=float), encoding="utf-8")


def main():
    REPORTS.mkdir(parents=True, exist_ok=True)
    if "--report-only" in sys.argv:
        # rewrite the report from V030_results.json and the studies' JSON files, without measuring again
        stored = json.loads((REPORTS / "V030_results.json").read_text(encoding="utf-8"))
        RESULTS.update(stored)
        if M12["RESULTS"] is not RESULTS:
            M12["RESULTS"].update(stored)
        write_report()
        print("report rewritten:", REPORTS / "V030_REPORT.md")
        return
    steps = [M12[n] for n in ("gate_thresholds", "gate_timing", "gate_clicks", "speech_corpus_comparison", "expander_curve", "floor_tracking",
                              "limiter_peaks", "limiter_distortion")]
    steps += [limiter_response_and_latency]
    steps += [V020[n] for n in ("stereo_image", "transient_preservation", "limiter_peaks_guard")]
    steps += [latency_modes_v030]
    steps += [V020[n] for n in ("loudness_accuracy", "consonant_cue", "duck_mode", "adaptive_threshold", "ceiling_safe_output")]
    # CPU: the alternated v0.2/v0.3 comparison (cpu_v030.json) replaces the single, load-dependent run
    RESULTS["cpu_raw"] = "see the section 'CPU' below: v0.2.0 and v0.3 alternated (run_cpu_comparison.py)"
    steps += [latency_table, tp_rates, response_rates, delta_guard]
    for step in steps:
        print(f"== {step.__name__}", flush=True)
        res = step()
        print(json.dumps(res, indent=1, default=float)[:900] if not isinstance(res, str) else res[:900], flush=True)
    write_report()
    print("report written:", REPORTS / "V030_REPORT.md")


if __name__ == "__main__":
    main()
