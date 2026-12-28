// Private helpers shared by Delay.cpp and Reverb.cpp.
#pragma once
#include "Fx.h"
#include <bit>
#include <cstring>
#include <vector>

namespace ichor::space {

constexpr float kFlush = 1e-10f;      // -200 dBFS: anything below becomes true silence
constexpr float kInputMax = 32.f;     // +30 dBFS ceiling on what may enter a feedback path

inline float flush(float x) { return std::abs(x) < kFlush ? 0.f : x; }

// NaN -> 0, +-Inf and absurd levels -> ceiling. Written so that a NaN fails every comparison.
inline float safeIn(float x) {
    const float c = x > kInputMax ? kInputMax : (x < -kInputMax ? -kInputMax : 0.f);
    return flush(x >= -kInputMax && x <= kInputMax ? x : c);
}
// OR-accumulated bit patterns: a "was anything non-zero" test that still vectorises. Feed it flushed values only.
inline uint32_t bits(float x) { return std::bit_cast<uint32_t>(x); }
inline float finiteOrZero(float x) { return std::abs(x) <= 3.4e38f ? x : 0.f; }
// exp() for x <= 0, about 1e-6 relative. Loops over it vectorise, which the library call does not.
inline float decayExp(float x) {
    const float t = std::max(x * 1.4426950f, -120.f);
    const int i = (int) t;
    const float f = (t - (float) i) * 0.69314718f;             // -ln2 .. 0
    const float m = 1.f + f * (1.f + f * (0.5f + f * (1.f / 6 + f * (1.f / 24 + f * (1.f / 120 + f * (1.f / 720))))));
    return m * std::bit_cast<float>((i + 127) << 23);
}
inline float clampSafe(float x, float lo, float hi) { return x >= lo ? (x <= hi ? x : hi) : lo; }   // NaN -> lo

// Bilinear one-pole coefficient g/(1+g); g = tan(pi f / fs) is also the exact prewarped analogue frequency.
inline float warp(float hz, double sr) { return std::tan(kPi * std::min(hz / (float) sr, 0.49f)); }
inline float onePole(float g) { return g / (1.f + g); }

// Parameter smoothing: one-pole from call to call, a straight line inside the call. The trajectory is the same
// whatever the call sizes are, and it lands exactly on the target.
struct Glide {
    std::array<float, kCtl + 1> c {};
    void set(double sampleRate, double seconds) {
        for (int n = 0; n <= kCtl; ++n) c[(size_t) n] = (float) (1.0 - std::exp(-n / (seconds * sampleRate)));
    }
};
struct Smooth {
    float a = 0, v = 0, inc = 0;      // value at the start / end of the call, per-sample step
    void snap(float t) { a = v = t; inc = 0; }
    void step(float t, int n, const Glide& g) {
        a = v;
        v += (t - v) * g.c[(size_t) n];
        if (std::abs(t - v) <= 1e-5f) v = t;
        inc = a == v ? 0.f : (v - a) / (float) n;
    }
    float at(int i) const { return a + inc * (float) (i + 1); }
};

// Dry/wet "balance": dry is exactly 1 up to MIX 0.5, then a cosine down to 0; wet is a sine rise.
inline float dryGain(float mix) { return mix <= 0.5f ? 1.f : (mix >= 1.f ? 0.f : std::cos(kPi * (mix - 0.5f))); }
inline float wetGain(float mix) { return mix <= 0.f ? 0.f : std::sin(0.5f * kPi * mix); }

// Equally long ring buffers sharing one write position. Reads are relative to the first sample of the current call.
// clear() is O(channels): samples older than the last clear() read back as zero instead of being erased.
class RingBank {
public:
    void allocate(int channels, int minLength) {
        size = 1;
        while (size < minLength + kPad) size <<= 1;
        stride = size + kPad;
        data.assign((size_t) (channels * stride), 0.f);
        numCh = channels;
        w = 0; filled = 0;
    }
    int length() const { return size; }

    void clear() {
        filled = 0;
        // Zero what an interpolated read can touch just before the first valid sample.
        for (int ch = 0; ch < numCh; ++ch)
            for (int k = 1; k <= kGuard; ++k) poke(ch, (w - k) & (size - 1), 0.f);
    }

    // Write first, then read, when delays shorter than the call are needed.
    void write(int ch, const float* x, int n) {
        float* b = data.data() + ch * stride;
        if (w >= kPad && w + n <= size) {                      // the common case, inlined
            float* __restrict o = b + w;
            const float* __restrict s = x;
            for (int i = 0; i < n; ++i) o[i] = s[i];
            return;
        }
        const int a = std::min(n, size - w);
        std::copy(x, x + a, b + w);
        if (w < kPad) std::copy(b + w, b + std::min(kPad, w + a), b + size + w);
        if (a < n) {
            std::copy(x + a, x + n, b);
            std::copy(b, b + (n - a), b + size);
        }
    }
    void advance(int n) { w = (w + n) & (size - 1); filled = std::min(filled + n, size); }

    // out[i] = x[i - d], whole samples
    void read(int ch, int d, int n, float* out) const {
        const float* s = at(ch, w - d);
        std::copy(s, s + n, out);
        const int stale = std::min(d - filled, n);
        if (stale > 0) std::fill(out, out + stale, 0.f);
    }
    // out[i] = x[i - d] * (g0 + dg * (i + 1)); readAdd() adds the same to out.
    void readGain(int ch, int d, int n, float g0, float dg, float* __restrict out) const {
        const float* __restrict s = at(ch, w - d);
        if (dg == 0.f) for (int i = 0; i < n; ++i) out[i] = s[i] * g0;
        else for (int i = 0; i < n; ++i) out[i] = s[i] * (g0 + dg * (float) (i + 1));
        const int stale = std::min(d - filled, n);
        if (stale > 0) std::fill(out, out + stale, 0.f);
    }
    void readAdd(int ch, int d, int n, float g0, float dg, float* __restrict out) const {
        const float* __restrict s = at(ch, w - d);
        const int stale = std::max(0, std::min(d - filled, n));
        if (stale == 0) for (int i = 0; i < n; ++i) out[i] += s[i] * (g0 + dg * (float) (i + 1));
        else for (int i = stale; i < n; ++i) out[i] += s[i] * (g0 + dg * (float) (i + 1));
    }
    // out[i] = x[i - (d + slope * i)], 4-point Hermite. Needs d + slope * i >= i + 3 and |slope| <= 1.
    void readFrac(int ch, double d, float slope, int n, float* __restrict out) const {
        const int di = (int) d;
        if (std::abs(slope) > 0.03f) { readFast(ch, d - di, di, slope, n, out); zeroStale(d, n, out); return; }
        float t = 1.f - (float) (d - di);                      // position after sample (i - di - 1)
        int off = 0;                                           // extra whole samples accumulated by the slope
        const float* base = at(ch, w - di - 2);
        int i = 0;
        while (i < n) {
            while (t >= 1.f) { t -= 1.f; ++off; }
            while (t < 0.f)  { t += 1.f; --off; }
            // Run while the read point stays between the same two (moving) samples: contiguous, vectorisable.
            const float room = slope > 0 ? t / slope : (slope < 0 ? (1.f - t) / -slope : (float) n);
            const int m = std::max(1, (int) std::min((float) (n - i), std::ceil(room)));
            const float* __restrict s = base + i + off;
            float* __restrict o = out + i;
            for (int k = 0; k < m; ++k) o[k] = hermite(s + k, t - slope * (float) k);
            t -= slope * (float) m;
            i += m;
        }
        zeroStale(d, n, out);
    }
    // out[i] = x[2 i - d]: whole-sample read at double speed. The caller keeps 2 i - d inside what has been written.
    void readDouble(int ch, int d, int n, float* __restrict out) const {
        const float* __restrict s = at(ch, w - d);
        for (int i = 0; i < n; ++i) out[i] = s[2 * i];
        const int stale = std::min((d - filled + 1) / 2, n);
        if (d > filled && stale > 0) std::fill(out, out + stale, 0.f);
    }

private:
    static float hermite(const float* s, float x) {
        const float a = s[0], b = s[1], c = s[2], e = s[3];
        const float c1 = 0.5f * (c - a), c3 = 0.5f * (e - a) + 1.5f * (b - c), c2 = a - b + c1 - c3;
        return ((c3 * x + c2) * x + c1) * x + b;
    }
    // Same as readFrac for steep slopes, where the integer position moves every few samples.
    void readFast(int ch, double frac, int di, float slope, int n, float* __restrict out) const {
        const float* s = at(ch, w - di - 2);
        const float t0 = 1.f - (float) frac, step = 1.f - slope;
        float tap[kCtl][4], x[kCtl];
        for (int i = 0; i < n; ++i) {
            const float q = t0 + step * (float) i;             // >= 0
            const int k = (int) q;
            x[i] = q - (float) k;
            std::memcpy(tap[i], s + k, sizeof tap[i]);
        }
        for (int i = 0; i < n; ++i) out[i] = hermite(tap[i], x[i]);
    }
    void zeroStale(double d, int n, float* out) const {
        const int stale = std::min((int) std::ceil(d) + 2 - (filled + kGuard), n);
        if (stale > 0) std::fill(out, out + stale, 0.f);
    }
    static constexpr int kGuard = 8;
    static constexpr int kPad = 2 * kCtl + 8;                  // mirrored head, so every read is contiguous
    const float* at(int ch, int index) const { return data.data() + ch * stride + (index & (size - 1)); }
    void poke(int ch, int i, float x) {
        float* b = data.data() + ch * stride;
        b[i] = x;
        if (i < kPad) b[size + i] = x;
    }
    std::vector<float> data;
    int size = 1, stride = 1, numCh = 0, w = 0, filled = 0;
};

// Click-free whole-sample delay tap: a change of time crossfades to a second read head.
struct FadeTap {
    int cur = 0, next = 0;
    float pos = 1;                                             // 1 = not fading
    void snap(int d) { cur = next = d; pos = 1; }
    static float shape(float x) { return x * x * (3.f - 2.f * x); }
};

} // namespace ichor::space
