"""Study: does a 3-band downward expander beat the wideband one on speech in noise?

Shadow measurement: the gains are computed on the mixture (speech + noise) and then applied
separately to the speech and to the noise through the same band split, so noise reduction and
speech distortion are measured exactly (the processing is linear once the gain trajectory is fixed).
Band split: subtractive (low = LR4 low-pass 250 Hz, high = (x - low) minus its LR4 low-pass at
4 kHz, mid = the rest): the bands sum to the input exactly. Floors: oracle values measured on the
noise alone (the most favourable case for the multiband expander). Same curve, attack and release
as the wideband Adaptive expander: T = F + 10 dB, R = 1 + range / 10, K = 6 dB, range 15 dB,
attack 3 ms, release 150 ms, RMS detector 10 ms (AES17 scale).
Run: .venv/Scripts/python.exe Analysis/Python/research/multiband_expander_study.py"""
import sys
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfilt

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zg import signals  # noqa: E402

FS = 48000.0


def lr4_lp(x, fc):
    sos = butter(2, fc, "low", fs=FS, output="sos")
    return sosfilt(sos, sosfilt(sos, x))


SPLIT = "subtractive"


def split(x):
    if SPLIT == "ideal":
        # brickwall (zero-phase, offline): the most favourable band separation possible
        X = np.fft.rfft(x)
        f = np.fft.rfftfreq(len(x), 1.0 / FS)
        return [np.fft.irfft(X * m, len(x)) for m in ((f < 250.0), (f >= 250.0) & (f < 4000.0), (f >= 4000.0))]
    low = lr4_lp(x, 250.0)
    rest = x - low
    mid = lr4_lp(rest, 4000.0)
    high = rest - mid
    return [low, mid, high]


def rms_db_env(x, tau=0.010):
    a = np.exp(-1.0 / (tau * FS))
    from scipy.signal import lfilter
    e = lfilter([1 - a], [1, -a], 2.0 * x * x)
    return 10 * np.log10(np.maximum(e, 1e-15))


def expander_gain(level_db, floor_db, offset=10.0, rng=15.0, knee=6.0, att=0.003, rel=0.150):
    t = floor_db + offset
    r = 1.0 + rng / offset
    s = r - 1.0
    half = knee / 2
    g = np.where(level_db <= t - half, -s * (t - level_db), 0.0)
    m = (level_db > t - half) & (level_db < t + half)
    d = t + half - level_db
    g = np.where(m, -s * d * d / (2 * knee), g)
    g = np.maximum(g, -rng)
    aa, ar = np.exp(-1 / (att * FS)), np.exp(-1 / (rel * FS))
    out = np.empty_like(g)
    y = 0.0
    for i, v in enumerate(g):
        y = v + (aa if v > y else ar) * (y - v)
        out[i] = y
    return out


def seg_db(x, segs):
    e = sum(float(np.sum(x[a:b] ** 2)) for a, b in segs)
    n = sum(b - a for a, b in segs)
    return 10 * np.log10(max(e / max(n, 1), 1e-30))


def run(noise_kind, floor_db):
    rows = {"wideband": [], "3-band": []}
    for seed in (31, 32, 33, 34):
        sp = signals.speech_like(FS, 20.0, word_db=-18, floor_db=-150, seed=seed, t60_s=0.2)
        speech = sp.x[0]
        n = len(speech)
        noise = (signals.white_noise if noise_kind == "white" else signals.pink_noise)(FS, n / FS, floor_db, seed + 50)[0][:n]
        mix = speech + noise
        words = [(g.start, g.end) for g in sp.segments if g.label == "word"]
        cons = [(g.start, g.end) for g in sp.segments if g.label == "consonant"]
        pauses = [(g.start, g.end) for g in sp.segments if g.label == "pause"]
        # wideband
        f_all = float(np.median(rms_db_env(noise)))
        g = 10 ** (expander_gain(rms_db_env(mix), f_all) / 20)
        rows["wideband"].append((speech * g, noise * g, speech, noise, words, cons, pauses))
        # 3-band
        sb, nb, mb = split(speech), split(noise), split(mix)
        so, no = np.zeros(n), np.zeros(n)
        for b in range(3):
            fb = float(np.median(rms_db_env(nb[b])))
            gb = 10 ** (expander_gain(rms_db_env(mb[b]), fb) / 20)
            so += sb[b] * gb
            no += nb[b] * gb
        rows["3-band"].append((so, no, speech, noise, words, cons, pauses))
    out = {}
    for k, items in rows.items():
        nr_words = np.mean([seg_db(no, w) - seg_db(ni, w) for so, no, si, ni, w, c, p in items])
        nr_pause = np.mean([seg_db(no, p) - seg_db(ni, p) for so, no, si, ni, w, c, p in items])
        sp_loss = np.mean([seg_db(so, w) - seg_db(si, w) for so, no, si, ni, w, c, p in items])
        cons_loss = np.mean([seg_db(so, c) - seg_db(si, c) for so, no, si, ni, w, c, p in items if c])
        # HF speech loss during words (high band only): spectral dulling of the voice
        hf_loss = np.mean([seg_db(split(so)[2], w) - seg_db(split(si)[2], w) for so, no, si, ni, w, c, p in items])
        # noise modulation inside words: std of the 20 ms noise level (pumping/'breathing')
        mod = np.mean([np.mean([np.std(rms_db_env(no, 0.02)[a + 480:b]) for a, b in w if b - a > 960]) for so, no, si, ni, w, c, p in items])
        out[k] = dict(noise_red_words=nr_words, noise_red_pauses=nr_pause, speech_change=sp_loss, consonant_change=cons_loss,
                      speech_hf_change=hf_loss, noise_mod_words_std=mod)
    return out


RESULTS: dict = {}

if __name__ == "__main__":
    split_kinds = [a for a in sys.argv[1:] if not a.startswith("--")] or ["subtractive", "ideal"]
    for SPLIT in split_kinds:
      globals()["SPLIT"] = SPLIT
      for kind, fl in (("white", -60.0), ("pink", -60.0), ("white", -50.0)):
        res = run(kind, fl)
        RESULTS[f"synthetic speech, split {SPLIT}, {kind} noise {fl:.0f} dBFS"] = res
        print(f"--- split {SPLIT}: {kind} noise at {fl} dBFS")
        for k, v in res.items():
            print(f"{k:9s} " + "  ".join(f"{m}={val:+.2f}" for m, val in v.items()))


# ---------------------------------------------------------------------------------------------
# Real speech (PTDB-TUG microphone recordings, read from the local copy kept in ZYGOTE-TUNE;
# nothing is redistributed): 4 female + 4 male speakers, 4 sentences each, 0.6-1.2 s gaps.
PTDB = Path(__file__).resolve().parents[4] / "ZYGOTE-TUNE" / "Research" / "Datasets" / "PTDB-TUG" / "extracted" / "SPEECH DATA"


def real_corpus(seed=1):
    from scipy.io import wavfile
    from scipy.signal import resample_poly
    rng = np.random.default_rng(seed)
    parts, active = [], []
    pos = 0
    for gender, ids in (("FEMALE", ("F01", "F03", "F05", "F07")), ("MALE", ("M01", "M03", "M05", "M07"))):
        for spk in ids:
            files = sorted((PTDB / gender / "MIC" / spk).glob("*.wav"))[:4]
            for f in files:
                sr, x = wavfile.read(f)
                x = x.astype(np.float64) / (32768.0 if x.dtype == np.int16 else 1.0)
                if x.ndim > 1:
                    x = x[:, 0]
                if sr != int(FS):
                    x = resample_poly(x, int(FS), sr)
                x = x / (np.max(np.abs(x)) + 1e-12) * 10 ** (-6 / 20)   # peak -6 dBFS
                gap = np.zeros(int(rng.uniform(0.6, 1.2) * FS))
                parts += [x, gap]
                active.append((pos, pos + len(x)))
                pos += len(x) + len(gap)
    return np.concatenate(parts), active


def run_real(noise_kind, floor_db):
    speech, utt = real_corpus()
    n = len(speech)
    env = rms_db_env(speech, 0.02)
    peak = np.max(env)
    act = env > peak - 35.0                       # speech-active samples (clean-speech energy)
    gaps = np.ones(n, bool)
    for a, b in utt:
        gaps[a:b] = False
    noise = (signals.white_noise if noise_kind == "white" else signals.pink_noise)(FS, n / FS, floor_db, 77)[0][:n]
    mix = speech + noise
    res = {}
    f_all = float(np.median(rms_db_env(noise)))
    g = 10 ** (expander_gain(rms_db_env(mix), f_all) / 20)
    outs = {"wideband": (speech * g, noise * g)}
    sb, nb, mb = split(speech), split(noise), split(mix)
    so, no = np.zeros(n), np.zeros(n)
    for b in range(3):
        fb = float(np.median(rms_db_env(nb[b])))
        gb = 10 ** (expander_gain(rms_db_env(mb[b]), fb) / 20)
        so += sb[b] * gb
        no += nb[b] * gb
    outs["3-band"] = (so, no)

    def m(x, mask):
        return 10 * np.log10(max(np.mean(x[mask] ** 2), 1e-30))

    for k, (so, no) in outs.items():
        hs, hi = split(so)[2], split(speech)[2]
        res[k] = dict(noise_red_speech=m(no, act) - m(noise, act), noise_red_gaps=m(no, gaps) - m(noise, gaps),
                      speech_change=m(so, act) - m(speech, act), speech_hf_change=m(hs, act) - m(hi, act))
    return res


if __name__ == "__main__" and PTDB.exists():
    for SPLIT in ([a for a in sys.argv[1:] if not a.startswith("--")] or ["subtractive", "ideal"]):
        globals()["SPLIT"] = SPLIT
        for kind, fl in (("white", -60.0), ("pink", -60.0), ("white", -50.0)):
            res = run_real(kind, fl)
            RESULTS[f"real speech (PTDB-TUG), split {SPLIT}, {kind} noise {fl:.0f} dBFS"] = res
            print(f"--- REAL speech, split {SPLIT}: {kind} noise at {fl} dBFS")
            for k, v in res.items():
                print(f"{k:9s} " + "  ".join(f"{mm}={val:+.2f}" for mm, val in v.items()))
    if "--write" in sys.argv:
        import json as _json
        out = Path(__file__).resolve().parents[2] / "Reports" / "multiband_expander_study.json"
        out.write_text(_json.dumps(RESULTS, indent=1, default=float))
