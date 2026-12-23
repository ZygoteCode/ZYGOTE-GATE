"""Sound generators of the training scenes as single CUDA kernels. In PyTorch each of them took dozens of passes over the signal, and the
scenes cost four times as much as the network. Parameters are drawn by the caller (scenes.py); nothing here is random."""
from __future__ import annotations

import torch

SOURCE = r"""
#define PI 3.14159265358979f

// Recordings (16 bit) at another speed: windowed sinc over 2 T neighbours. start, rate: one per row.
__global__ void resample(const short* pool, const long long* start, const double* rate, float* out, int rows, int n, int T)
{
    const long long all = (long long) rows * n, lanes = (long long) gridDim.x * blockDim.x;
    for (long long i = (long long) blockIdx.x * blockDim.x + threadIdx.x; i < all; i += lanes) {
        const int r = (int) (i / n);
        const double at = (double) (i % n) * rate[r];
        const long long q = (long long) at;
        const float f = (float) (at - (double) q), s = sinpif(f);
        const short* x = pool + start[r] + q;
        float y = 0.0f;
        for (int j = 1 - T; j <= T; ++j) {
            const float d = f - j, w = cospif(0.5f * d / T);
            y += (float) x[j] * w * w * (fabsf(d) < 1e-5f ? 1.0f : ((j & 1) ? -s : s) / (PI * d));
        }
        out[i] = y * (1.0f / 32768.0f);
    }
}

// A harmonic series with a pitch that sways: sum_h a[h] sin(2 pi h c(t) + p[h]), c(t) = f0 t + depth sin(2 pi sway t).
// f: rows x 3 (f0, depth in cycles, sway); a, p: rows x H.
__global__ void series(const float* f, const float* a, const float* p, float* out, int rows, int n, int H, int fs)
{
    const long long all = (long long) rows * n, lanes = (long long) gridDim.x * blockDim.x;
    for (long long i = (long long) blockIdx.x * blockDim.x + threadIdx.x; i < all; i += lanes) {
        const int r = (int) (i / n);
        const double t = (double) (i % n) / fs;
        double c = f[3 * r] * t + f[3 * r + 1] * sinpif(2.0f * (float) fmod(f[3 * r + 2] * t, 1.0));
        c -= floor(c);
        float s1, c1, s = 0.0f, k = 1.0f, y = 0.0f;
        sincospif(2.0f * (float) c, &s1, &c1);
        for (int h = 0; h < H; ++h) {
            const float u = s * c1 + k * s1;                   // rotation by one harmonic
            k = k * c1 - s * s1;
            s = u;
            float sp, cp;
            sincosf(p[r * H + h], &sp, &cp);
            y += a[r * H + h] * (s * cp + k * sp);
        }
        out[i] = y;
    }
}

// Short sounds: E per row. e: rows x E x 7 = time, rise, decay (s), level, kind, frequency, phase. Kinds 0, 1, 2: the noises in `base`
// (3 x rows x n); 3: a knock (tone plus noise 1); 4: a tone.
__global__ void events(const float* e, const float* base, float* out, int rows, int n, int E, int fs)
{
    const long long all = (long long) rows * n, lanes = (long long) gridDim.x * blockDim.x;
    for (long long i = (long long) blockIdx.x * blockDim.x + threadIdx.x; i < all; i += lanes) {
        const int r = (int) (i / n);
        const float t = (float) (i % n) / fs;
        float y = 0.0f;
        for (int k = 0; k < E; ++k) {
            const float* q = e + (r * E + k) * 7;
            const float d = t - q[0];
            if (d < -q[1] || d > 9.0f * q[2]) continue;
            const float w = d < 0.0f ? 1.0f + d / q[1] : __expf(-d / q[2]);
            const int kind = (int) q[4];
            float c;
            if (kind < 3) c = base[kind * all + i];
            else {
                c = sinpif(2.0f * fmodf(q[5] * d, 1.0f) + q[6]);
                if (kind == 3) c += 0.4f * base[all + i];
            }
            y += c * w * q[3];
        }
        out[i] = y;
    }
}

// Music: V voices of notes with harmonics, a kick, and noise for snare and hats. v: rows x V x 5 = step, rise, decay (s), fall of the
// harmonics, level; notes: rows x 256 (Hz); d: rows x 4 = beat (s), kick, snare, hats; air: rows x n.
__global__ void music(const float* v, const float* notes, const float* d, const float* air, float* out, int rows, int n, int V, int fs)
{
    const long long all = (long long) rows * n, lanes = (long long) gridDim.x * blockDim.x;
    for (long long i = (long long) blockIdx.x * blockDim.x + threadIdx.x; i < all; i += lanes) {
        const int r = (int) (i / n);
        const float t = (float) (i % n) / fs;
        float y = 0.0f;
        for (int k = 0; k < V; ++k) {
            const float* q = v + (r * V + k) * 5;
            const int at = (int) (t / q[0]);
            const float l = t - at * q[0], f = notes[r * 256 + ((at + 61 * k) & 255)];
            const float w = __expf(-l / q[2]) * fminf(1.0f, l / q[1]) * q[4];
            float s1, c1, s = 0.0f, c = 1.0f, z = 0.0f;
            sincospif(2.0f * fmodf(f * l, 1.0f), &s1, &c1);
            for (int h = 1; h <= 12 && f * h < 14000.0f; ++h) {
                const float u = s * c1 + c * s1;
                c = c * c1 - s * s1;
                s = u;
                z += s * powf((float) h, -q[3]);
            }
            y += w * z;
        }
        const float* q = d + 4 * r;
        const float l = fmodf(t, q[0]), b = fmodf(t + 0.5f * q[0], q[0]), c = fmodf(t, 0.25f * q[0]);
        y += q[1] * sinpif(2.0f * (55.0f * l + 3.0f * (1.0f - __expf(-30.0f * l)))) * __expf(-l / 0.09f);
        y += air[i] * (q[2] * __expf(-b / 0.07f) + q[3] * __expf(-c / 0.025f));
        out[i] = y;
    }
}
"""

_made: dict = {}


def _run(name, rows, n, args):
    if name not in _made:
        _made[name] = torch.cuda._compile_kernel(SOURCE, name)
    _made[name](grid=(max(1, min(240, (rows * n + 255) // 256)), 1, 1), block=(256, 1, 1), args=args)


def resample(pool, start, rate, n, taps=8):
    out = torch.empty(len(start), n, device=pool.device)
    _run("resample", len(start), n, [pool, start.contiguous(), rate.double().contiguous(), out, len(start), n, taps])
    return out


def series(f, a, p, n, fs):
    out = torch.empty(len(f), n, device=f.device)
    _run("series", len(f), n, [f.contiguous(), a.contiguous(), p.contiguous(), out, len(f), n, a.shape[1], fs])
    return out


def events(e, base, fs):
    out = torch.empty(base.shape[1:], device=e.device)
    _run("events", *out.shape, [e.contiguous(), base.contiguous(), out, *out.shape, e.shape[1], fs])
    return out


def music(v, notes, d, air, fs):
    out = torch.empty_like(air)
    _run("music", *air.shape, [v.contiguous(), notes.contiguous(), d.contiguous(), air.contiguous(), out, *air.shape, v.shape[1], fs])
    return out
