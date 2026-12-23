"""The passes of the network that no library offers, as CUDA kernels compiled at run time (torch.cuda._compile_kernel, NVRTC).

Why own kernels. On a graphics card the matrix products of a small recurrent network are cheap; what costs is the loop over
time (one call per frame and layer) and every separate pass over the activations. Here

  * the time loop of a recurrent layer runs inside ONE kernel: every sequence is one thread that walks through its frames,
    which is possible because the recurrence couples no cells (docs/NEURAL_DESIGN.md, section 3);
  * normalisation, transposition, activation and their gradients are one pass each, with 16-bit numbers in memory and 32-bit
    arithmetic in between.

Every kernel has a plain PyTorch counterpart below (for any device and precision); ML/tests/test_kernels.py compares them.

The ballistic cell (all quantities per cell; the first state is the first input):

    e[t] = v[t] - h[t-1]                       innovation
    z[t] = sigmoid(g[t] + g0 + kappa e[t])     share of it that is taken over
    h[t] = h[t-1] + z[t] e[t]

kappa = 0: average with a time constant that the input steers; kappa > 0: rises faster than it falls (a peak detector with
attack and release); kappa < 0: falls faster than it rises (a noise floor); g -> -infinity: hold.

The trackers of a level (decibels) are the same cell with the innovation limited to +-REACH inside the sigmoid: without the limit a
noise floor would never follow a noise that rose by 20 dB."""
from __future__ import annotations

import torch

REACH = (-4.0, 4.0)     # decibels: how far the innovation of a level tracker may turn its speed (kappa 0.4: five times faster or slower)
YOUNG = 24              # steps (128 ms): so long a tracker takes at least 1 / (t + 1) of every innovation, the mean of all it has heard. Otherwise a slow
                        # floor would remember for ten seconds what the level happened to be in the one moment in which it began
FALL = (-1.0, 4.0)      # log-odds, for the gates: they may open much faster than they close, but a gate that has far to fall must not wait for it

SOURCE = r"""
typedef unsigned short half_t;
__device__ __forceinline__ float rd(const half_t* p) { half_t h = *p; float f; asm("cvt.f32.f16 %0, %1;" : "=f"(f) : "h"(h)); return f; }
__device__ __forceinline__ float rd(const float* p) { return *p; }
__device__ __forceinline__ void wr(half_t* p, float f) { half_t h; asm("cvt.rn.f16.f32 %0, %1;" : "=h"(h) : "f"(f)); *p = h; }
__device__ __forceinline__ void wr(float* p, float f) { *p = f; }
__device__ __forceinline__ float logistic(float x) { return 1.0f / (1.0f + __expf(-x)); }

// ---- ballistic cells of the trunk. gv: steps x tokens x 2 cells (first the gates g, then the values v); y: steps x tokens x cells,
// y = h where h > 0 and h / 4 elsewhere (the activation is part of the pass, and h can be read back from y without loss).
// The inputs of AHEAD frames are asked for at once: the wait for the memory, not the arithmetic, limits a loop over time.
#define AHEAD 4
template <typename T> __global__ void cells_forward(const T* gv, const float* g0, const float* kappa, T* y, int steps, int tokens, int cells)
{
    const int m = blockIdx.x * blockDim.x + threadIdx.x;
    if (m >= tokens * cells) return;
    const int c = m % cells;
    const float k = kappa[c], b = g0[c];
    const T* p = gv + (size_t) (m / cells) * 2 * cells + c;
    const size_t in = (size_t) tokens * 2 * cells, out = (size_t) tokens * cells;
    y += m;
    float h = rd(p + cells);
    int t = 0;
    for (; t + AHEAD <= steps; t += AHEAD, p += AHEAD * in, y += AHEAD * out) {
        float g[AHEAD], v[AHEAD];
        #pragma unroll
        for (int u = 0; u < AHEAD; ++u) { g[u] = rd(p + u * in); v[u] = rd(p + u * in + cells); }
        #pragma unroll
        for (int u = 0; u < AHEAD; ++u) {
            const float e = v[u] - h;
            h += logistic(g[u] + b + k * e) * e;
            wr(y + u * out, h > 0.0f ? h : 0.25f * h);
        }
    }
    for (; t < steps; ++t, p += in, y += out) {
        const float e = rd(p + cells) - h;
        h += logistic(rd(p) + b + k * e) * e;
        wr(y, h > 0.0f ? h : 0.25f * h);
    }
}

// dy: gradient of y; dgv: gradient of gv; sums: 2 x tokens x cells, the gradients of g0 and kappa per sequence.
template <typename T> __global__ void cells_backward(const T* gv, const float* g0, const float* kappa, const T* y, const T* dy, T* dgv, float* sums,
                                                     int steps, int tokens, int cells)
{
    const int m = blockIdx.x * blockDim.x + threadIdx.x;
    if (m >= tokens * cells) return;
    const int c = m % cells;
    const float k = kappa[c], b = g0[c];
    const size_t in = (size_t) tokens * 2 * cells, out = (size_t) tokens * cells, at = (size_t) (m / cells) * 2 * cells + c;
    float a = 0.0f, sg = 0.0f, sk = 0.0f, now = rd(y + m + (steps - 1) * out);
    int t = steps - 1;
    while (t >= 0) {
        const int n = t + 1 >= AHEAD && (t + 1) % AHEAD == 0 ? AHEAD : 1;
        float g[AHEAD], v[AHEAD], d[AHEAD], w[AHEAD];
        if (n == AHEAD) {
            #pragma unroll
            for (int u = 0; u < AHEAD; ++u) {
                g[u] = rd(gv + at + (t - u) * in);
                v[u] = rd(gv + at + cells + (t - u) * in);
                d[u] = rd(dy + m + (t - u) * out);
                w[u] = t - u > 0 ? rd(y + m + (t - u - 1) * out) : 0.0f;
            }
        } else {
            g[0] = rd(gv + at + t * in);
            v[0] = rd(gv + at + cells + t * in);
            d[0] = rd(dy + m + t * out);
            w[0] = t > 0 ? rd(y + m + (t - 1) * out) : 0.0f;
        }
        for (int u = 0; u < n; ++u, --t) {
            a += d[u] * (now > 0.0f ? 1.0f : 0.25f);
            const float before = w[u], h = t > 0 ? (before > 0.0f ? before : 4.0f * before) : v[u];
            const float e = v[u] - h, z = logistic(g[u] + b + k * e), s = z * (1.0f - z) * e;
            const float dg = a * s;
            float dv = a * (z + k * s);          // dh/dv = z + kappa s, dh/dh(-1) = 1 - dh/dv
            a -= dv;
            if (t == 0) dv += a;
            sg += dg;
            sk += dg * e;
            wr(dgv + at + t * in, dg);
            wr(dgv + at + cells + t * in, dv);
            now = before;
        }
    }
    sums[m] = sg;
    sums[tokens * cells + m] = sk;
}

// ---- level trackers. v: steps x series (decibels, no gradient), kept: K trackers per series; series = batch x bands.
// g and kappa: bands x K when `fixed`, else g: steps x series x K. h: steps x series x K.
__device__ __forceinline__ float within(float e, float lo, float hi) { return fminf(hi, fmaxf(lo, e)); }
__global__ void tracks_forward(const float* g, const float* v, const float* kappa, float* h, int steps, int series, int K, int bands, int fixed, double low, double high, int young)
{
    const float lo = (float) low, hi = (float) high;
    const int m = blockIdx.x * blockDim.x + threadIdx.x;
    if (m >= series * K) return;
    const int s = m / K, p = (s % bands) * K + m % K;
    const float k = kappa[p];
    const size_t step = (size_t) series * K;
    float x = v[s];
    for (int t = 0; t < steps; ++t) {
        const float e = v[(size_t) t * series + s] - x;
        float z = logistic((fixed ? g[p] : g[t * step + m]) + k * within(e, lo, hi));
        if (t < young) z = fmaxf(z, 1.0f / (t + 1));
        x += z * e;
        h[t * step + m] = x;
    }
}

// dg: per sequence when `fixed`, else like g. dk: per sequence. dv (may be null): steps x series x K.
__global__ void tracks_backward(const float* g, const float* v, const float* kappa, const float* h, const float* dh, float* dg, float* dk, float* dv,
                                int steps, int series, int K, int bands, int fixed, double low, double high, int young)
{
    const float lo = (float) low, hi = (float) high;
    const int m = blockIdx.x * blockDim.x + threadIdx.x;
    if (m >= series * K) return;
    const int s = m / K, p = (s % bands) * K + m % K;
    const float k = kappa[p];
    const size_t step = (size_t) series * K;
    float a = 0.0f, sg = 0.0f, sk = 0.0f;
    for (int t = steps - 1; t >= 0; --t) {
        a += dh[t * step + m];
        const float vt = v[(size_t) t * series + s];
        const float e = vt - (t > 0 ? h[(t - 1) * step + m] : vt);
        float z = logistic((fixed ? g[p] : g[t * step + m]) + k * within(e, lo, hi)), w = z * (1.0f - z) * e;
        if (t < young && 1.0f / (t + 1) > z) { z = 1.0f / (t + 1); w = 0.0f; }          // the speed is not the network's here
        const float d = a * w;
        float r = a * (e > lo && e < hi ? z + k * w : z);
        a -= r;
        if (t == 0) r += a;
        sk += d * within(e, lo, hi);
        if (fixed) sg += d; else dg[t * step + m] = d;
        if (dv) dv[t * step + m] = r;
    }
    if (fixed) dg[m] = sg;
    dk[m] = sk;
}

// ---- passes over the activations. A thread handles a lane of 16 bytes (8 numbers of 16 bit): with one number per thread the card
// would mostly wait for its memory.
template <typename T> union Lane {
    uint4 raw;
    T v[16 / sizeof(T)];
    __device__ __forceinline__ Lane() {}
    __device__ __forceinline__ void load(const T* p) { raw = *(const uint4*) p; }
    __device__ __forceinline__ void store(T* p) const { *(uint4*) p = raw; }
};

// Sum over the 2^i threads that share a token.
__device__ __forceinline__ float together(float v, int threads)
{
    for (int i = threads >> 1; i > 0; i >>= 1) v += __shfl_xor_sync(0xffffffff, v, i);
    return v;
}

// Normalisation of every token to unit power, y = r x, r = (mean x^2 + eps)^-1/2. turn = 1: y is written with tokens and channels
// exchanged (for the product along the bands). F tokens per frame, C channels (a power of two).
template <typename T, int F, int C, int turn> __global__ void unit_forward(const T* x, T* y, float* r, int frames)
{
    const int n = 16 / sizeof(T), W = C / n, me = threadIdx.x;
    if (!turn) {
        const size_t lanes = (size_t) gridDim.x * blockDim.x, all = (size_t) frames * F * W;
        for (size_t i = (size_t) blockIdx.x * blockDim.x + me; i < (all + 31) / 32 * 32; i += lanes) {
            Lane<T> a;
            float s = 0.0f;
            if (i < all) {
                a.load(x + i * n);
                #pragma unroll
                for (int k = 0; k < n; ++k) { const float v = rd(a.v + k); s += v * v; }
            }
            s = 1.0f / sqrtf(together(s, W) / C + 1.0e-4f);
            if (i < all) {
                #pragma unroll
                for (int k = 0; k < n; ++k) wr(a.v + k, rd(a.v + k) * s);
                a.store(y + i * n);
                if (i % W == 0) r[i / W] = s;
            }
        }
    } else {
        __shared__ T held[turn ? F * C : 1];
        for (int f = blockIdx.x; f < frames; f += gridDim.x) {
            const size_t at = (size_t) f * F * C;
            Lane<T> a;
            float s = 0.0f;
            a.load(x + at + me * n);
            #pragma unroll
            for (int k = 0; k < n; ++k) { const float v = rd(a.v + k); s += v * v; }
            s = 1.0f / sqrtf(together(s, W) / C + 1.0e-4f);
            if (me % W == 0) r[(size_t) f * F + me / W] = s;
            #pragma unroll
            for (int k = 0; k < n; ++k) wr(held + me * n + k, rd(a.v + k) * s);
            __syncthreads();
            #pragma unroll
            for (int k = 0; k < n; ++k) { const int e = me * n + k; a.v[k] = held[(e % F) * C + e / F]; }
            a.store(y + at + me * n);
            __syncthreads();
        }
    }
}

// out = dx + r (dy - y mean(y dy)): the gradient goes straight into the stream of the residual path (out may be dx).
template <typename T, int F, int C, int turn> __global__ void unit_backward(const T* dx, const T* dy, const T* y, const float* r, T* out, int frames)
{
    const int n = 16 / sizeof(T), W = C / n, me = threadIdx.x;
    if (!turn) {
        const size_t lanes = (size_t) gridDim.x * blockDim.x, all = (size_t) frames * F * W;
        for (size_t i = (size_t) blockIdx.x * blockDim.x + me; i < (all + 31) / 32 * 32; i += lanes) {
            Lane<T> a, d, u;
            float q = 0.0f;
            if (i < all) {
                a.load(dx + i * n), d.load(dy + i * n), u.load(y + i * n);
                #pragma unroll
                for (int k = 0; k < n; ++k) q += rd(d.v + k) * rd(u.v + k);
            }
            q = together(q, W) / C;
            if (i < all) {
                const float s = r[i / W];
                #pragma unroll
                for (int k = 0; k < n; ++k) wr(a.v + k, rd(a.v + k) + s * (rd(d.v + k) - rd(u.v + k) * q));
                a.store(out + i * n);
            }
        }
    } else {
        __shared__ T hd[turn ? F * C : 1], hu[turn ? F * C : 1];
        for (int f = blockIdx.x; f < frames; f += gridDim.x) {
            const size_t at = (size_t) f * F * C;
            Lane<T> a, d, u;
            d.load(dy + at + me * n), u.load(y + at + me * n), a.load(dx + at + me * n);
            #pragma unroll
            for (int k = 0; k < n; ++k) { const int e = me * n + k, j = (e % F) * C + e / F; hd[j] = d.v[k]; hu[j] = u.v[k]; }
            __syncthreads();
            float q = 0.0f;
            #pragma unroll
            for (int k = 0; k < n; ++k) { d.v[k] = hd[me * n + k]; u.v[k] = hu[me * n + k]; q += rd(d.v + k) * rd(u.v + k); }
            q = together(q, W) / C;
            const float s = r[(size_t) f * F + me / W];
            #pragma unroll
            for (int k = 0; k < n; ++k) wr(a.v + k, rd(a.v + k) + s * (rd(d.v + k) - rd(u.v + k) * q));
            a.store(out + at + me * n);
            __syncthreads();
        }
    }
}

// back = 0: x += o with tokens and channels exchanged in o (frames x C x F); back = 1: o = x turned.
template <typename T, int F, int C, int back> __global__ void turned(T* x, T* o, int frames)
{
    __shared__ T held[F * C];
    const int n = 16 / sizeof(T), me = threadIdx.x;
    for (int f = blockIdx.x; f < frames; f += gridDim.x) {
        const size_t at = (size_t) f * F * C;
        Lane<T> a;
        a.load((back ? x : o) + at + me * n);
        #pragma unroll
        for (int k = 0; k < n; ++k) { const int e = me * n + k; held[back ? e : (e % F) * C + e / F] = a.v[k]; }
        __syncthreads();
        if (back) {
            #pragma unroll
            for (int k = 0; k < n; ++k) { const int e = me * n + k; a.v[k] = held[(e % F) * C + e / F]; }
            a.store(o + at + me * n);
        } else {
            a.load(x + at + me * n);
            #pragma unroll
            for (int k = 0; k < n; ++k) wr(a.v + k, rd(a.v + k) + rd(held + me * n + k));
            a.store(x + at + me * n);
        }
        __syncthreads();
    }
}

// h = max(0, h + b) in place, rows x width; and its gradient in place with the sums for b. The number of lanes is a multiple of the
// lanes of a row, so that a thread stays in its columns.
template <typename T> __global__ void relu_forward(T* h, const float* b, int rows, int width)
{
    const int n = 16 / sizeof(T);
    const size_t lanes = (size_t) gridDim.x * blockDim.x, all = (size_t) rows * width / n;
    size_t i = (size_t) blockIdx.x * blockDim.x + threadIdx.x;
    float add[8];
    #pragma unroll
    for (int k = 0; k < n; ++k) add[k] = b[(i * n + k) % width];
    for (; i < all; i += lanes) {
        Lane<T> a;
        a.load(h + i * n);
        #pragma unroll
        for (int k = 0; k < n; ++k) { const float v = rd(a.v + k) + add[k]; wr(a.v + k, v > 0.0f ? v : 0.0f); }
        a.store(h + i * n);
    }
}

template <typename T> __global__ void relu_backward(T* dh, const T* h, float* sums, int rows, int width)
{
    const int n = 16 / sizeof(T);
    const size_t lanes = (size_t) gridDim.x * blockDim.x, all = (size_t) rows * width / n, me = (size_t) blockIdx.x * blockDim.x + threadIdx.x;
    float s[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    for (size_t i = me; i < all; i += lanes) {
        Lane<T> a, u;
        a.load(dh + i * n), u.load(h + i * n);
        #pragma unroll
        for (int k = 0; k < n; ++k) { if (u.v[k] == 0) a.v[k] = 0; else s[k] += rd(a.v + k); }
        a.store(dh + i * n);
    }
    #pragma unroll
    for (int k = 0; k < n; ++k) sums[me * n + k] = s[k];
}
"""

_made: dict = {}


def kernel(name: str):
    if name not in _made:
        _made[name] = torch.cuda._compile_kernel(SOURCE, name)
    return _made[name]


def _t(x):
    return {torch.float16: "half_t", torch.float32: "float"}[x.dtype]


def _grid(n, block=256):
    return ((n + block - 1) // block, 1, 1), (block, 1, 1)


# ------------------------------------------------------------------------------------------------ plain counterparts
def leaky(h):
    return torch.where(h > 0, h, 0.25 * h)


def cells_plain(gv, g0, kappa):
    """The cells as an ordinary loop that autograd can follow; steps x tokens x 2 cells -> steps x tokens x cells."""
    g, v = gv.chunk(2, -1)
    h, out = v[0], []
    for t in range(gv.shape[0]):
        e = v[t] - h
        h = h + torch.sigmoid(g[t] + g0 + kappa * e) * e
        out.append(h)
    return leaky(torch.stack(out))


def tracks_plain(g, v, kappa, reach=REACH, young=0):
    """g: bands x K or steps x batch x bands x K; v: steps x batch x bands -> steps x batch x bands x K."""
    v = v[..., None]
    h, out = v[0].expand(*v.shape[1:-1], kappa.shape[-1]), []
    for t in range(v.shape[0]):
        e = v[t] - h
        z = torch.sigmoid((g if g.dim() == 2 else g[t]) + kappa * e.clamp(*reach))
        h = h + (z.clamp(min=1.0 / (t + 1)) if t < young else z) * e
        out.append(h)
    return torch.stack(out)


def unit_plain(x):
    return x * torch.rsqrt(x.pow(2).mean(-1, keepdim=True) + 1e-4)


# ------------------------------------------------------------------------------------------------ trackers as an autograd function
class _Tracks(torch.autograd.Function):
    @staticmethod
    def forward(ctx, g, v, kappa, low, high, young):
        steps, batch, bands = v.shape
        K, series, fixed = kappa.shape[-1], batch * bands, g.dim() == 2
        h = torch.empty(steps, batch, bands, K, device=v.device)
        grid, block = _grid(series * K)
        kernel("tracks_forward")(grid=grid, block=block, args=[g, v, kappa, h, steps, series, K, bands, int(fixed), float(low), float(high), int(young)])
        ctx.save_for_backward(g, v, kappa, h)
        ctx.reach = float(low), float(high), int(young)
        return h

    @staticmethod
    def backward(ctx, dh):
        g, v, kappa, h = ctx.saved_tensors
        steps, batch, bands = v.shape
        K, series, fixed = kappa.shape[-1], batch * bands, g.dim() == 2
        dh = dh.contiguous()
        dg = torch.empty((batch, bands, K) if fixed else h.shape, device=v.device)
        dk = torch.empty(batch, bands, K, device=v.device)
        want = ctx.needs_input_grad[1]
        dv = torch.empty_like(h) if want else None
        grid, block = _grid(series * K)
        kernel("tracks_backward")(grid=grid, block=block, args=[g, v, kappa, h, dh, dg, dk, dv if want else dk.new_zeros(0), steps, series, K, bands, int(fixed), *ctx.reach])
        return dg.sum(0) if fixed else dg, dv.sum(-1) if want else None, dk.sum(0), None, None, None


def tracks(g, v, kappa, reach=REACH, young=0):
    """Trackers of a level: g (fixed: bands x K, or steered: steps x batch x bands x K), v (steps x batch x bands), kappa (bands x K). reach: the
    innovation v - h that turns the speed is limited to this range (the step itself is not). young: see YOUNG."""
    if v.is_cuda and v.dtype == torch.float32:
        return _Tracks.apply(g.contiguous(), v.contiguous(), kappa.contiguous(), *reach, young)
    return tracks_plain(g, v, kappa, reach, young)


# ------------------------------------------------------------------------------------------------ passes used by the fused block
def cells_forward(gv, g0, kappa):
    """All tensors of these passes must be contiguous: the kernels see addresses, not strides."""
    steps, tokens, n = gv.shape[0], gv.shape[1], gv.shape[2] // 2
    y = torch.empty(steps, tokens, n, device=gv.device, dtype=gv.dtype)
    grid, block = _grid(tokens * n, 64)
    kernel(f"cells_forward<{_t(gv)}>")(grid=grid, block=block, args=[gv, g0, kappa, y, steps, tokens, n])
    return y


def cells_backward(gv, g0, kappa, y, dy):
    steps, tokens, n = y.shape
    dgv = torch.empty_like(gv)
    sums = torch.empty(2, tokens, n, device=gv.device)
    grid, block = _grid(tokens * n, 64)
    kernel(f"cells_backward<{_t(gv)}>")(grid=grid, block=block, args=[gv, g0, kappa, y, dy, dgv, sums, steps, tokens, n])
    s = sums.sum(1)
    return dgv, s[0], s[1]


def _lane(x):
    return 16 // x.element_size()


def _tokens(x):
    """Threads for the passes over tokens: enough to fill the card, whole warps."""
    lanes = x.numel() // _lane(x)
    return (max(1, min(240, (lanes + 255) // 256)), 1, 1), (256, 1, 1)


def _frames(x):
    """One block per frame of F x C numbers, as many at once as fit on the card."""
    return (min(x.shape[0], 360), 1, 1), (x[0].numel() // _lane(x), 1, 1)


def unit_forward(x, turn=False):
    """x: frames x F x C -> unit-power tokens (frames x C x F when turned) and the factors."""
    a, F, C = x.shape
    y = torch.empty((a, C, F) if turn else x.shape, device=x.device, dtype=x.dtype)
    r = torch.empty(a, F, device=x.device)
    grid, block = _frames(x) if turn else _tokens(x)
    kernel(f"unit_forward<{_t(x)}, {F}, {C}, {int(turn)}>")(grid=grid, block=block, args=[x, y, r, a])
    return y, r


def unit_backward(dx, dy, y, r, turn=False, out=None):
    """dx plus the gradient that reaches x through the normalisation."""
    a, F, C = dx.shape
    out = torch.empty_like(dx) if out is None else out
    grid, block = _frames(dx) if turn else _tokens(dx)
    kernel(f"unit_backward<{_t(dx)}, {F}, {C}, {int(turn)}>")(grid=grid, block=block, args=[dx, dy, y, r, out, a])
    return out


def add_turned_(x, o):
    a, F, C = x.shape
    grid, block = _frames(x)
    kernel(f"turned<{_t(x)}, {F}, {C}, 0>")(grid=grid, block=block, args=[x, o, a])


def turned(x):
    a, F, C = x.shape
    o = torch.empty(a, C, F, device=x.device, dtype=x.dtype)
    grid, block = _frames(x)
    kernel(f"turned<{_t(x)}, {F}, {C}, 1>")(grid=grid, block=block, args=[x, o, a])
    return o


def _columns(h):
    """Threads for the column-wise passes: whole rows of lanes."""
    row = h.shape[1] // _lane(h)
    assert row * _lane(h) == h.shape[1], "the width must fill whole lanes of 16 bytes"
    block = 256 // row * row
    return (max(1, min(120, (h.shape[0] * row + block - 1) // block)), 1, 1), (block, 1, 1)


def relu_forward_(h, b):
    grid, block = _columns(h)
    kernel(f"relu_forward<{_t(h)}>")(grid=grid, block=block, args=[h, b, *h.shape])
    return h


def relu_backward_(dh, h):
    grid, block = _columns(h)
    sums = torch.empty(grid[0] * block[0] * _lane(h) // h.shape[1], h.shape[1], device=h.device)
    kernel(f"relu_backward<{_t(h)}>")(grid=grid, block=block, args=[dh, h, sums, *h.shape])
    return sums.sum(0)
