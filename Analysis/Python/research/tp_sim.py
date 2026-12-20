"""Research-support simulations for ZYGOTE GATE limiter notes.
Usage: python -I tp_sim.py <path-to-bs1770-text>
All numbers printed are computed here (no external data except the BS.1770
Annex 2 example coefficients parsed from the extracted Recommendation text).
"""
import sys, re, math
import numpy as np
from numpy.lib.stride_tricks import sliding_window_view as swv

FS = 48000

def db(x):
    return 20 * np.log10(np.maximum(np.abs(x), 1e-30))

def kaiser_beta(A):
    if A > 50: return 0.1102 * (A - 8.7)
    if A >= 21: return 0.5842 * (A - 21) ** 0.4 + 0.07886 * (A - 21)
    return 0.0

def kaiser_taps(A, fpass, fstop, fs):
    dw = 2 * math.pi * (fstop - fpass) / fs
    N = math.ceil((A - 8) / (2.285 * dw)) + 1
    if N % 2 == 0: N += 1
    return N

def kaiser_lpf(A, fpass, fstop, fs):
    N = kaiser_taps(A, fpass, fstop, fs)
    n = np.arange(N) - (N - 1) / 2
    fc = (fpass + fstop) / 2
    h = 2 * fc / fs * np.sinc(2 * fc / fs * n) * np.kaiser(N, kaiser_beta(A))
    return h / h.sum()

def fftconv(a, b):
    n = len(a) + len(b) - 1
    nfft = 1 << (n - 1).bit_length()
    return np.fft.irfft(np.fft.rfft(a, nfft) * np.fft.rfft(b, nfft), nfft)[:n]

def upsample(x, L, h):
    z = np.zeros(len(x) * L); z[::L] = x
    y = fftconv(z, h * L); d = (len(h) - 1) // 2
    return y[d:d + len(z)]

def downsample(y, L, h):
    f = fftconv(y, h); d = (len(h) - 1) // 2
    return f[d:d + len(y)][::L]

H8 = None
# Reference "true peak" meter: 32x, Kaiser, A=120 dB, pass 22 kHz, stop 26 kHz
H_REF = kaiser_lpf(120, 22000, 26000, FS * 32)
def tp_ref(x):
    return np.max(np.abs(upsample(x, 32, H_REF)))

# ---------------------------------------------------------------- BS.1770
def bs1770_filter(path):
    lines = open(path, encoding='utf-8', errors='replace').read().splitlines()
    i0 = next(i for i, l in enumerate(lines) if 'order 48, 4-phase' in l)
    rows = []
    for l in lines[i0:i0 + 40]:
        nums = re.findall(r'-?\d\.\d{6,}', l)
        if len(nums) == 4: rows.append([float(v) for v in nums])
    C = np.array(rows)
    assert C.shape == (12, 4), C.shape
    h = np.zeros(48)
    for k in range(12):
        for p in range(4):
            h[4 * k + p] = C[k, p]
    return C, h

def bs1770_report(path):
    C, h = bs1770_filter(path)
    print('BS.1770 example filter: taps', len(h), 'symmetric:', np.allclose(h, h[::-1]),
          'phase sums', np.round(C.sum(0), 5), 'DC gain/4', round(h.sum() / 4, 5))
    f = np.arange(0, 96001, 10.0)
    w = np.exp(-2j * np.pi * np.outer(f, np.arange(48)) / 192000)
    H = np.abs(w @ h) / 4
    for fp in (16000, 18000, 20000, 21000):
        pb = H[f <= fp]
        print(f'  passband 0-{fp/1000:.0f} kHz: max {db(pb.max()):+.3f} dB, min {db(pb.min()):+.3f} dB')
    for fsb in (24000, 26000, 28000, 30000):
        print(f'  max gain above {fsb/1000:.0f} kHz: {db(H[f >= fsb].max()):+.1f} dB')
    # tone accuracy of the 4x BS.1770 meter
    for fs in (48000, 44100):
        worst_u, worst_o = 0, -99
        wu_f = wo_f = None
        for ftone in np.concatenate([np.linspace(50, 20000, 300), [fs / 4, fs / 6, fs / 8]]):
            if ftone > 20000: continue
            for ph in np.linspace(0, 2 * np.pi, 24, endpoint=False):
                n = np.arange(1024)
                x = np.sin(2 * np.pi * ftone / fs * n + ph)
                ys = [np.convolve(x, C[:, p])[48:1000] for p in range(4)]
                m = db(max(np.max(np.abs(y)) for y in ys))
                if m < worst_u: worst_u, wu_f = m, ftone
                if m > worst_o: worst_o, wo_f = m, ftone
        print(f'  fs={fs}: tones 50 Hz-20 kHz: worst reading {worst_u:+.3f} dB at {wu_f:.0f} Hz,'
              f' max reading {worst_o:+.3f} dB at {wo_f:.0f} Hz (true amplitude 0 dB)')
    # EBU Tech 3341 cases 15-19 (stereo tones -> mono here)
    n = np.arange(48000)
    cases = [(15, 0.5, 4, 0.0), (16, 0.5, 4, 45.0), (17, 0.5, 6, 60.0), (18, 0.5, 8, 67.5), (19, 1.41, 4, 45.0)]
    for cid, amp, div, ph in cases:
        x = amp * np.sin(2 * np.pi * n / div + np.deg2rad(ph))
        m = max(np.max(np.abs(np.convolve(x, C[:, p])[48:-48])) for p in range(4))
        print(f'  Tech3341 case {cid}: sample peak {db(np.max(np.abs(x))):+.2f} dBFS, BS.1770-4x reading {db(m):+.2f} dBTP, 32x ref {db(tp_ref(fade(x[:8000]))):+.2f}')
    return C, h

# --------------------------------------------------------- halfband latency
def latency_table():
    print('Linear-phase halfband cascade latency estimates (Kaiser formula, pass 20 kHz):')
    for fs in (44100, 48000):
        for A in (80, 100, 120):
            tot = 0.0; parts = []
            for s in range(1, 4):
                fsH = fs * 2 ** s
                # stage s doubles the rate to fsH; images of the 0..20k band start at fsH/2 - 20k
                fstop = fsH / 2 - 20000
                N = kaiser_taps(A, 20000, fstop, fsH)
                lat_base = (N - 1) / 2 / 2 ** s  # one filter, in base-rate samples
                tot += 2 * lat_base  # up + down
                parts.append((N, round(2 * lat_base, 2)))
                if s in (1, 2, 3):
                    print(f'  fs={fs} A={A} dB: up to {2**s}x: stage taps {[p[0] for p in parts]},'
                          f' up+down latency {tot:.1f} base samples = {1000*tot/fs:.3f} ms')

# ------------------------------------------------------------ test signals
def bandlimit(x, lo, hi, fs=FS):
    X = np.fft.rfft(x); f = np.fft.rfftfreq(len(x), 1 / fs)
    X[(f < lo) | (f > hi)] = 0
    return np.fft.irfft(X, len(x))

def fade(x, ms=10):
    n = int(FS * ms / 1000); w = np.ones(len(x))
    w[:n] = np.linspace(0, 1, n); w[-n:] = np.linspace(1, 0, n)
    return x * w

def signals(rng):
    n = np.arange(FS)
    S = {}
    x = np.sqrt(2) * np.sin(2 * np.pi * n / 4 + np.pi / 4)
    S['fs/4@45deg'] = fade(x) * 2.0  # sample peaks +6 dBFS, true peak +9 dB
    sq = sum(np.sin(2 * np.pi * k * 1000 * n / FS) / k for k in range(1, 20, 2))
    S['bl-square1k'] = fade(sq / np.max(np.abs(sq))) * 2.0
    # speech-like bursts
    x = np.zeros(FS); t = 0
    while t < FS - 6000:
        L = int(rng.uniform(0.05, 0.3) * FS)
        env = np.minimum(1, np.arange(L) / (0.005 * FS)) * np.exp(-np.arange(L) / (0.6 * L))
        seg = bandlimit(rng.standard_normal(L), 100, 8000) * env * rng.uniform(0.3, 1)
        x[t:t + L] += seg[:max(0, min(L, FS - t))]
        t += L + int(rng.uniform(0.02, 0.15) * FS)
    for t in rng.integers(2000, FS - 3000, 6):  # sibilant bursts
        L = 2400; seg = bandlimit(rng.standard_normal(L), 5000, 12000) * np.hanning(L)
        x[t:t + L] += 0.8 * seg / np.max(np.abs(seg))
    for t in rng.integers(2000, FS - 3000, 4):  # plosive LF bumps
        L = 960; x[t:t + L] += 1.2 * np.sin(np.pi * np.arange(L) / L) ** 2 * np.sin(2 * np.pi * 90 * np.arange(L) / FS)
    S['speech-like'] = x / np.max(np.abs(x)) * 10 ** (9 / 20)
    imp = np.zeros(FS); imp[np.arange(1000, FS - 1000, 4800)] = 1
    imp = bandlimit(imp, 0, 20000)
    S['bl-clicks'] = imp / np.max(np.abs(imp)) * 2.0
    # band-limited clicks centred at random fractional sample offsets (peak between samples)
    X = np.zeros(FS // 2 + 1, complex); f = np.fft.rfftfreq(FS, 1 / FS)
    for t0 in np.arange(1000, FS - 1000, 4800) + rng.uniform(0, 1, len(np.arange(1000, FS - 1000, 4800))):
        X += np.exp(-2j * np.pi * f * t0 / FS)
    X[f > 20000] = 0
    fc = np.fft.irfft(X, FS)
    S['bl-clicks-frac'] = fc / np.max(np.abs(fc)) * 2.0
    # 1 kHz + 19 kHz bursts (strong HF content, 4x detector under-read stress)
    n2 = np.arange(FS)
    hb = (np.sin(2 * np.pi * 1000 * n2 / FS) + 0.8 * np.sin(2 * np.pi * 19000.37 * n2 / FS + 1.0)) * (np.sin(2 * np.pi * 3 * n2 / FS) ** 2)
    S['1k+19k'] = hb / np.max(np.abs(hb)) * 2.0
    pad = np.zeros(4800)
    return {k: np.concatenate([pad, fade(v), pad]) for k, v in S.items()}

# ---------------------------------------------------------------- limiter
def gain_envelope(r, B, W, rel_ms):
    """r: required gain per sample (<=1). Min-hold over W samples, instant-attack
    one-pole release (never above held gain), then B-tap moving average.
    Apply to input delayed by D = B-1 (requires W >= B)."""
    rp = np.concatenate([np.ones(W - 1), r])
    m = swv(rp, W).min(axis=1)
    a = math.exp(-1.0 / (rel_ms * 1e-3 * FS))
    e = np.empty_like(m); prev = 1.0
    for i, mi in enumerate(m):
        v = a * prev + (1 - a) * mi
        prev = mi if mi < v else v
        e[i] = prev
    cs = np.concatenate([[0.0], np.cumsum(e)])
    g = (cs[B:] - cs[:-B]) / B
    g = np.concatenate([np.full(B - 1, e[0]), g])  # length matches
    return g

def limit(x, c, B, mode, rel_ms=50.0, h4=None):
    D = B - 1
    if mode == 'sample':
        det = np.abs(x)
    else:  # 'tpL': L-times interpolated detection, +/- L/2 sub-samples around each sample
        L = 4 if mode == 'tp4' else 8
        xL = upsample(x, L, h4 if L == 4 else H8)
        aL = np.abs(np.concatenate([np.zeros(L // 2), xL, np.zeros(L // 2)]))
        det = np.maximum(np.abs(x), swv(aL, L + 1)[::L][:len(x)].max(axis=1))
    r = np.minimum(1.0, c / np.maximum(det, 1e-12))
    g = gain_envelope(r, B, B, rel_ms)
    xd = np.concatenate([np.zeros(D), x])[:len(x)]
    return g * xd

def limit_os(x, c, B, h4):
    """Detection AND gain at 4x, then decimate (downsampling filter may overshoot)."""
    x4 = upsample(x, 4, h4)
    r = np.minimum(1.0, c / np.maximum(np.abs(x4), 1e-12))
    B4 = 4 * B
    g = gain_envelope(r, B4, B4, 50.0 * 4)  # 4x rate: scale so release is 50 ms real time
    xd = np.concatenate([np.zeros(B4 - 1), x4])[:len(x4)]
    return downsample(g * xd, 4, h4)

def main():
    path = sys.argv[1]
    bs1770_report(path)
    latency_table()
    rng = np.random.default_rng(20261220)
    S = signals(rng)
    c = 10 ** (-1 / 20)
    h4 = kaiser_lpf(100, 20000, 28000, FS * 4)
    global H8
    H8 = kaiser_lpf(100, 20000, 28000, FS * 8)
    print('detector 4x Kaiser interpolator taps:', len(h4))
    print('Input signals (sample peak / 32x true peak, dBFS):')
    for k, x in S.items():
        print(f'  {k:12s} SP {db(np.max(np.abs(x))):+6.2f}  TP {db(tp_ref(x)):+6.2f}')
    print('Limiter results, ceiling -1.00 dBFS; values = output (peak - ceiling) in dB [SP, TP32x]:')
    for B_ms in (0.5, 1.5, 5.0):
        B = int(round(B_ms * 1e-3 * FS))
        for k, x in S.items():
            out = {}
            y1 = limit(x, c, B, 'sample'); out['sample'] = y1
            y2 = limit(x, c, B, 'tp4', h4=h4); out['tp4'] = y2
            y3 = limit(x, c, B, 'tp8', h4=h4); out['tp8'] = y3
            y5 = limit_os(x, c, B, h4); out['os4gain'] = y5
            s = ', '.join(f'{m}[{db(np.max(np.abs(v)))-db(c):+.3f},{db(tp_ref(v))-db(c):+.3f}]' for m, v in out.items())
            print(f'  B={B_ms}ms {k:12s} {s}')
    print('Hard clip at 4x then decimate (clip level -1 dBFS), [SP, TP] re ceiling:')
    for k, x in S.items():
        x4 = upsample(x, 4, h4)
        y = downsample(np.clip(x4, -c, c), 4, h4)
        yt = downsample(c * np.tanh(x4 / c), 4, h4)
        yb = np.clip(x, -c, c)
        print(f'  {k:12s} clip4x [{db(np.max(np.abs(y)))-db(c):+.3f},{db(tp_ref(y))-db(c):+.3f}]'
              f'  tanh4x [{db(np.max(np.abs(yt)))-db(c):+.3f},{db(tp_ref(yt))-db(c):+.3f}]'
              f'  clip1x [{db(np.max(np.abs(yb)))-db(c):+.3f},{db(tp_ref(yb))-db(c):+.3f}]')

def gain_env_w(r, B, W, rel_ms):
    rp = np.concatenate([np.ones(W - 1), r])
    m = swv(rp, W).min(axis=1)
    a = math.exp(-1.0 / (rel_ms * 1e-3 * FS))
    e = np.empty_like(m); prev = 1.0
    for i, mi in enumerate(m):
        v = a * prev + (1 - a) * mi
        prev = mi if mi < v else v
        e[i] = prev
    cs = np.concatenate([[0.0], np.cumsum(e)])
    g = (cs[B:] - cs[:-B]) / B
    return np.concatenate([np.full(B - 1, e[0]), g])

def flat_experiment():
    global H8
    rng = np.random.default_rng(20261220)
    S = signals(rng)
    c = 10 ** (-1 / 20)
    H8 = kaiser_lpf(100, 20000, 28000, FS * 8)
    K = int(math.ceil((len(H8) - 1) / 2 / 8))
    print('internal 8x meter taps', len(H8), 'half-support K =', K, 'base samples')
    def meter8(v):
        return np.max(np.abs(upsample(v, 8, H8)))
    def det8(v):
        xL = upsample(v, 8, H8)
        aL = np.abs(np.concatenate([np.zeros(4), xL, np.zeros(4)]))
        return np.maximum(np.abs(v), swv(aL, 9)[::8][:len(v)].max(axis=1))
    def lim(v, B, W, D):
        r = np.minimum(1.0, c / np.maximum(det8(v), 1e-12))
        g = gain_env_w(r, B, W, 50.0)
        vd = np.concatenate([np.zeros(D), v])[:len(v)]
        return g * vd
    B = 24  # 0.5 ms
    print('B=0.5 ms; columns: [SP-c dB, internal8x-c dB, ref32x-c dB]; max(|y|/c)-1 (sample mode)')
    for k, x in S.items():
        y0 = lim(x, B, B, B - 1)                 # plain: W=B, D=B-1
        y1 = lim(x, B, B + 2 * K, B - 1 + K)     # flat gain over meter support
        y2 = lim(y1, B, B + 2 * K, B - 1 + K)    # second pass
        rs = np.minimum(1.0, c / np.maximum(np.abs(x), 1e-12))
        ys = gain_env_w(rs, B, B, 50.0) * np.concatenate([np.zeros(B - 1), x])[:len(x)]
        f = lambda v: f'[{db(np.max(np.abs(v)))-db(c):+.4f},{db(meter8(v))-db(c):+.4f},{db(tp_ref(v))-db(c):+.4f}]'
        print(f'  {k:14s} plain{f(y0)} flat{f(y1)} flat2pass{f(y2)}  sampleMode excess={np.max(np.abs(ys))/c-1:.2e}')

if __name__ == '__main__':
    if len(sys.argv) > 2 and sys.argv[2] == 'flat':
        flat_experiment()
    else:
        main()
