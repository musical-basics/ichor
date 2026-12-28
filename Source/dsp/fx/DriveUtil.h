// Private helpers for the drive / dynamics / tone FX group.
#pragma once
#include "Fx.h"
#include <bit>

namespace ichor::drv {

constexpr float kDbPerLog2 = 6.02059991f;

// Compiler-provided portable vector (SSE2 / NEON), for recursions that loop vectorisation cannot help with.
using V4 = float __attribute__((vector_size(16)));
inline V4 splat(float v) { return V4 { v, v, v, v }; }

// Exact at 0 (returns 1), relative error < 2e-7 elsewhere. Branch-free so loops vectorise.
inline float fastExp2(float x) {
    x = x < -120.f ? -120.f : (x > 120.f ? 120.f : x);
    const int i = (int) (x + (x < 0.f ? -0.5f : 0.5f));
    const float f = x - (float) i;
    const float p = 1.f + f * (0.693147181f + f * (0.240226507f + f * (0.0555041087f + f * (0.00961812911f
                  + f * (0.00133335581f + f * 0.000154035304f)))));
    return p * std::bit_cast<float>((i + 127) << 23);
}
// Exact at 1 (returns 0). x must be a positive normal number.
inline float fastLog2(float x) {
    const int32_t b = std::bit_cast<int32_t>(x);
    const int32_t e = (b - 0x3f3504f3) >> 23;
    const float m = std::bit_cast<float>(b - e * (1 << 23));
    const float t = (m - 1.f) / (m + 1.f), t2 = t * t;
    return (float) e + t * (2.88539008f + t2 * (0.961796694f + t2 * (0.577078016f + t2 * 0.412198583f)));
}
// sin(2*pi*c), |error| < 5e-6. |c| must stay below 2^24.
inline float sinCycles(float c) {
    c -= (float) (int) (c + (c < 0.f ? -0.5f : 0.5f));
    const float a = std::abs(c);
    const float q = 0.25f - std::abs(a - 0.25f);
    const float w = q * kTwoPi, w2 = w * w;
    const float s = w * (1.f + w2 * (-0.166666667f + w2 * (0.00833333333f + w2 * (-0.000198412698f + w2 * 2.75573192e-6f))));
    return c < 0.f ? -s : s;
}

// Non-finite becomes 0, everything is bounded to +40 dBFS. Bit test so it survives fast-math builds.
inline void sanitize(float* x, int n) {
    for (int i = 0; i < n; ++i) {
        const uint32_t e = std::bit_cast<uint32_t>(x[i]) & 0x7f800000u;
        const float v = e == 0x7f800000u ? 0.f : x[i];
        x[i] = v < -100.f ? -100.f : (v > 100.f ? 100.f : v);
    }
}
template <class T> inline void flush(T& s) { if (std::abs(s) < (T) 1e-15) s = 0; }
inline void flush(V4& s) { for (int l = 0; l < 4; ++l) if (std::abs(s[l]) < 1e-15f) s[l] = 0; }

// value at sample i (0-based) of a call is a + d * (i + 1)
struct Ramp {
    float a = 0, d = 0;
    float at(int i) const { return a + d * (float) (i + 1); }
    bool moving() const { return d != 0.f; }
};
inline Ramp rampTo(float from, float to, int n) { return { from, from == to ? 0.f : (to - from) / (float) n }; }

// One-pole towards the target, linear inside a call: same time constant for every call size.
struct Smooth {
    float v = 0;
    bool primed = false;
    void reset() { primed = false; }
    Ramp next(float target, float decay, int n, float eps = 1e-5f) {
        if (! primed) { primed = true; v = target; return { v, 0 }; }
        if (v == target) return { v, 0 };
        const float from = v;
        v = target + (v - target) * decay;
        if (std::abs(v - target) < eps) v = target;
        return rampTo(from, v, n);
    }
};
struct SmoothClock {
    float rate = 0, decay = 0;
    int lastN = 0;
    void prepare(double sampleRate, double seconds) { rate = (float) (-1.0 / (seconds * sampleRate)); lastN = 0; }
    float operator()(int n) { if (n != lastN) { lastN = n; decay = std::exp(rate * (float) n); } return decay; }
};

// Linear 0..1 switch fade.
struct Fade {
    float v = 0, inc = 0;
    bool primed = false;
    void prepare(double sampleRate, double seconds) { inc = (float) (1.0 / (seconds * sampleRate)); }
    void reset() { primed = false; }
    Ramp next(bool on, int n) {
        const float t = on ? 1.f : 0.f;
        if (! primed) { primed = true; v = t; return { v, 0 }; }
        if (v == t) return { v, 0 };
        const float from = v, step = inc * (float) n;
        v = on ? std::min(1.f, v + step) : std::max(0.f, v - step);
        return rampTo(from, v, n);
    }
};

// Trapezoidal state-variable filter, stereo, coefficients given as g = tan(pi f / fs) and k = 1 / Q.
struct Svf {
    float s1[2] {}, s2[2] {};
    void reset() { *this = {}; }
    void flushState() { for (int c = 0; c < 2; ++c) { flush(s1[c]); flush(s2[c]); } }
};
// out = m0 * in + m1 * v1 + m2 * v2 per sample, with v1 / v2 the band / low outputs. Mix weights and g, k ramp. n <= 128.
struct SvfMix { float g, k, m0, m1, m2; };
inline void svfRun(Svf& s, float* L, float* R, int n, SvfMix from, SvfMix to, bool moving) {
    float s1l = s.s1[0], s1r = s.s1[1], s2l = s.s2[0], s2r = s.s2[1];
    auto tick = [&](int i, float a1, float a2, float a3, float m0, float m1, float m2) {
        const float xl = L[i], xr = R[i];
        const float v3l = xl - s2l, v3r = xr - s2r;
        const float v1l = a1 * s1l + a2 * v3l, v1r = a1 * s1r + a2 * v3r;
        const float v2l = s2l + a2 * s1l + a3 * v3l, v2r = s2r + a2 * s1r + a3 * v3r;
        s1l = 2.f * v1l - s1l; s1r = 2.f * v1r - s1r;
        s2l = 2.f * v2l - s2l; s2r = 2.f * v2r - s2r;
        L[i] = m0 * xl + m1 * v1l + m2 * v2l;
        R[i] = m0 * xr + m1 * v1r + m2 * v2r;
    };
    if (moving) {
        const float inv = 1.f / (float) n, d0 = to.m0 - from.m0, d1 = to.m1 - from.m1, d2 = to.m2 - from.m2;
        float gs[128], as[128];                       // separate loop so the division vectorises
        for (int i = 0; i < n; ++i) {
            const float t = (float) (i + 1) * inv, g = lerp(from.g, to.g, t), k = lerp(from.k, to.k, t);
            gs[i] = g; as[i] = 1.f / (1.f + g * (g + k));
        }
        for (int i = 0; i < n; ++i) {
            const float t = (float) (i + 1) * inv, a2 = gs[i] * as[i];
            tick(i, as[i], a2, gs[i] * a2, from.m0 + d0 * t, from.m1 + d1 * t, from.m2 + d2 * t);
        }
    } else {
        const float a1 = 1.f / (1.f + to.g * (to.g + to.k)), a2 = to.g * a1, a3 = to.g * a2;
        for (int i = 0; i < n; ++i) tick(i, a1, a2, a3, to.m0, to.m1, to.m2);
    }
    s.s1[0] = s1l; s.s1[1] = s1r; s.s2[0] = s2l; s.s2[1] = s2r;
    s.flushState();
}

inline float svfG(double hz, double sampleRate) {
    return (float) std::tan(3.14159265358979 * std::clamp(hz, 1.0, sampleRate * 0.49) / sampleRate);
}

// ---- 2x polyphase IIR halfband (two allpass chains, elliptic, near minimum delay) ----
// N coefficients, even ones in branch 0 and odd ones in branch 1. Lanes are { L0, L1, R0, R1 }.
template <int N> struct Halfband {
    static constexpr int kStages = N / 2;
    V4 c[kStages] {};
    V4 z[kStages + 1] {};       // z[s] = previous input of stage s = previous output of stage s - 1
    void reset() { for (V4& v : z) v = V4 {}; }

    // passEdge: end of the passband as a fraction of the HIGH sample rate (< 0.25)
    void design(double passEdge) {
        const double pi = 3.14159265358979323846;
        const double k = std::pow(std::tan(passEdge * pi), 2.0), kk = std::pow(1 - k * k, 0.25);
        const double e = 0.5 * (1 - kk) / (1 + kk), e4 = e * e * e * e;
        const double q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4)));
        const int order = 2 * N + 1;
        for (int i = 0; i < N; ++i) {
            double num = 0, den = 0.5;
            for (int j = 0, sg = 1; j < 24; ++j, sg = -sg) num += sg * std::pow(q, j * (j + 1)) * std::sin((2 * j + 1) * (i + 1) * pi / order);
            for (int j = 1, sg = -1; j < 24; ++j, sg = -sg) den += sg * std::pow(q, j * j) * std::cos(2 * j * (i + 1) * pi / order);
            const double w = num * std::pow(q, 0.25) / den, w2 = w * w;
            const double x = std::sqrt(std::max(0.0, (1 - w2 * k) * (1 - w2 / k))) / (1 + w2);
            c[i / 2][i & 1] = c[i / 2][2 + (i & 1)] = (float) ((1 - x) / (1 + x));
        }
    }
    void up(const float* L, const float* R, float* oL, float* oR, int n) {
        V4 t[kStages + 1];
        for (int s = 0; s <= kStages; ++s) t[s] = z[s];
        for (int i = 0; i < n; ++i) {
            const V4 v = tick(t, V4 { L[i], L[i], R[i], R[i] });
            oL[2 * i] = v[0]; oL[2 * i + 1] = v[1];
            oR[2 * i] = v[2]; oR[2 * i + 1] = v[3];
        }
        store(t);
    }
    // n = number of OUTPUT samples, may run in place
    void down(const float* L, const float* R, float* oL, float* oR, int n) {
        V4 t[kStages + 1];
        for (int s = 0; s <= kStages; ++s) t[s] = z[s];
        for (int i = 0; i < n; ++i) {
            const V4 v = tick(t, V4 { L[2 * i + 1], L[2 * i], R[2 * i + 1], R[2 * i] });
            oL[i] = 0.5f * (v[0] + v[1]);
            oR[i] = 0.5f * (v[2] + v[3]);
        }
        store(t);
    }

private:
    V4 tick(V4* t, V4 v) const {
        for (int s = 0; s < kStages; ++s) { const V4 y = t[s] + c[s] * (v - t[s + 1]); t[s] = v; v = y; }
        t[kStages] = v;
        return v;
    }
    void store(const V4* t) { for (int s = 0; s <= kStages; ++s) { z[s] = t[s]; flush(z[s]); } }
};

// ---- closed-form segment means: mean of f over [b, a], the first-order antiderivative form of a shaper ----
// Written so that nothing cancels when a ~ b, which is what makes float precision enough.
constexpr float kTiny = 1e-20f;
inline float meanAbs(float a, float b) {
    const float s = std::abs(a) + std::abs(b);
    return a * b >= 0.f ? 0.5f * std::abs(a + b) : 0.5f * (a * a + b * b) / (s + kTiny);
}
inline float meanSign(float a, float b) { return (a + b) / (std::abs(a) + std::abs(b) + kTiny); }
inline float meanClip(float a, float b, float lo, float hi) {          // clamp(x, lo, hi), lo <= hi
    return 0.5f * (meanAbs(a - lo, b - lo) - meanAbs(a - hi, b - hi) + lo + hi);
}
inline float meanSoft(float a, float b) {                              // x / sqrt(1 + x^2)
    return (a + b) / (std::sqrt(1.f + a * a) + std::sqrt(1.f + b * b));
}
inline float meanRoot(float a, float b) {                              // sign(x) * (sqrt(1 + 2|x|) - 1)
    const float p = std::abs(a), q = std::abs(b);
    const float u = std::sqrt(1.f + 2.f * p), v = std::sqrt(1.f + 2.f * q);
    const float same = (2.f / 3.f) * (u * u + u * v + v * v) / (u + v) - 1.f;
    const float up = 2.f * p / (u + 1.f), vq = 2.f * q / (v + 1.f);
    const float opp = (up * up * (2.f * u + 1.f) - vq * vq * (2.f * v + 1.f)) / (6.f * (p + q) + kTiny);
    return a * b >= 0.f ? (a + b >= 0.f ? same : -same) : (a > 0.f ? opp : -opp);
}
inline float meanSin(float a, float b) {                               // sin(2 pi x)
    const float d = 0.5f * (a - b);
    const bool small = std::abs(d) < 1e-4f;
    return sinCycles(0.5f * (a + b)) * (small ? 1.f : sinCycles(d) / (small ? 1.f : kTwoPi * d));
}
inline float triInt(float x) {                                         // integral of the triangle fold, period 4
    const float p = std::abs(x - 4.f * (float) (int) (x * 0.25f + (x < 0.f ? -0.5f : 0.5f)));
    const float r = 2.f - p;
    return p <= 1.f ? 0.5f * p * p : 1.f - 0.5f * r * r;
}
inline float triAt(float x) {
    const float p = x - 4.f * (float) (int) (x * 0.25f + (x < 0.f ? -0.5f : 0.5f));
    return p > 1.f ? 2.f - p : (p < -1.f ? -2.f - p : p);
}
inline float meanTri(float a, float b) {
    const float d = a - b;
    const bool small = std::abs(d) < 0.01f;
    return small ? triAt(0.5f * (a + b)) : (triInt(a) - triInt(b)) / (small ? 1.f : d);
}

} // namespace ichor::drv
