// Private helpers for the modulation effects (Hyper, Flanger, Phaser, Chorus, Tremolo, Shifter).
#pragma once
#include "Fx.h"
#include <bit>
#include <vector>

namespace ichor::modfx {

// Clamp that also turns NaN into the lower bound.
inline float  within(float v, float lo, float hi)    { return v >= lo ? (v > hi ? hi : v) : lo; }
inline double within(double v, double lo, double hi) { return v >= lo ? (v > hi ? hi : v) : lo; }

// sin(pi/2 * t) for |t| <= 1, error below 1e-7
template <typename T> inline T sinQuarter(T t) {
    const T u = t * t;
    return t * (T(1.5707963267949) + u * (T(-0.6459640975062) + u * (T(0.0796926262462) + u * (T(-0.0046817541353)
           + u * (T(0.0001604411848) + u * T(-0.0000035988432))))));
}
// Sine of a phase in cycles, phase >= -0.25. Truncation instead of floor keeps it vectorisable on plain SSE2.
template <typename T> inline T sinCycles(T phase) {
    const T x = phase + T(0.25);
    const T u = x - (T) (int32_t) x - T(0.5);
    return sinQuarter(T(1) - T(4) * (u < 0 ? -u : u));
}
// tan(pi * x) for 0 <= x < 0.5
inline double tanHalfTurns(double x) { return sinCycles(0.5 * x) / sinCycles(0.5 * x + 0.25); }
inline double wrap01(double x) { return x - std::floor(x); }

// Non-finite samples become 0 and absurd levels are clamped, so one bad block cannot poison a feedback loop.
inline void sanitize(float* x, int n) {
    uint32_t top = 0;
    for (int i = 0; i < n; ++i) {
        const uint32_t b = std::bit_cast<uint32_t>(x[i]) & 0x7fffffffu;
        top = b > top ? b : top;
    }
    if (top <= std::bit_cast<uint32_t>(1e8f)) return;
    for (int i = 0; i < n; ++i) x[i] = std::isfinite(x[i]) ? std::clamp(x[i], -1e8f, 1e8f) : 0.f;
}

// Feedback limiter: transparent at synth levels, never exceeds +-2.
inline float softLimit(float x) {
    const float c = std::min(std::max(x, -3.f), 3.f);
    return c - c * c * c * (1.f / 27.f);
}
// Rounds anything far below audibility to exactly zero, so tails never reach the denormal range.
inline float quiet(float x) { return (x + 1e-18f) - 1e-18f; }
inline void flush(float& x) { if (std::abs(x) < 1e-18f) x = 0; }

// One-pole coefficient for every possible call length, so smoothing time does not depend on n.
struct Glide {
    std::array<double, kCtl + 1> k {};
    void set(double seconds, double sr) { for (int n = 0; n <= kCtl; ++n) k[(size_t) n] = 1.0 - std::exp(-n / (seconds * sr)); }
    double operator[](int n) const { return k[(size_t) n]; }
};
struct Smooth {
    double v = 0;
    double next(double target, double k) {
        v += (target - v) * k;
        if (std::abs(target - v) <= 1e-6 * (std::abs(target) + 1.0)) v = target;
        return v;
    }
};
// Two poles: the value starts moving with zero slope, so a jump in delay time does not even step the pitch.
struct Smooth2 {
    Smooth a, b;
    void snap(double x) { a.v = b.v = x; }
    double next(double target, double k) { return b.next(a.next(target, k), k); }
    double value() const { return b.v; }
};

// Linear ramp across one call: at(i) reaches `to` exactly at the last sample.
struct Ramp {
    float from = 0, step = 0;
    Ramp() = default;
    Ramp(double a, double b, int n) : from((float) a), step((float) ((b - a) / n)) {}
    float at(int i) const { return from + step * (float) (i + 1); }
};
// Parabola through the values at the start, middle and end of one call. Follows an LFO closely enough that no
// control-rate sidebands appear.
struct Arc {
    float c0 = 0, c1 = 0, c2 = 0;
    Arc() = default;
    Arc(double a, double m, double b, int n) {
        const double q = 2.0 * (a + b - 2.0 * m), r = 1.0 / n;
        c0 = (float) a; c1 = (float) ((b - a - q) * r); c2 = (float) (q * r * r);
    }
    float at(int i) const { const float x = (float) (i + 1); return c0 + x * (c1 + x * c2); }
};

struct Gains { double dry = 1, wet = 0; };
// Between a linear and an equal-power crossfade: at MIX 0.5 -0.75 dB for unrelated and +2.25 dB for identical signals.
inline Gains blendGains(double m) {
    if (m <= 0) return { 1, 0 };
    if (m >= 1) return { 0, 1 };
    const double c = std::cos(m * 0.5 * (double) kPi), s = std::sin(m * 0.5 * (double) kPi);
    return { std::sqrt(std::sqrt((1 - m) * c) * c), std::sqrt(std::sqrt(m * s) * s) };
}
inline Gains powerGains(double m) {
    if (m <= 0) return { 1, 0 };
    if (m >= 1) return { 0, 1 };
    return { std::cos(m * 0.5 * (double) kPi), std::sin(m * 0.5 * (double) kPi) };
}

// Dry/wet output stage. Gains are exactly {1, 0} at MIX 0, which makes the unit bit-transparent there.
class MixStage {
public:
    // `law` is blendGains or powerGains. The wet gain is scaled by (1 - share * feedback^2)^exponent, which holds the
    // loudness as a feedback loop gets more resonant.
    void aim(double mixTarget, double k, bool jump, Gains (*law)(double), double feedback = 0, double share = 1, double exponent = 0.33) {
        if (jump) mix.v = mixTarget;
        const double m = mix.next(mixTarget, k);
        if (jump || m != seenMix) { seenMix = m; base = law(m); }
        if (jump || feedback != seenFeedback) { seenFeedback = feedback; trim = std::pow(1.0 - share * feedback * feedback, exponent); }
        target = { base.dry, base.wet * trim };
        if (jump) now = target;
    }
    double value() const { return mix.v; }
    void apply(float* L, float* R, const float* wetL, const float* wetR, int n) {
        const Ramp d(now.dry, target.dry, n), w(now.wet, target.wet, n);
        now = target;
        for (int i = 0; i < n; ++i) {
            const float gd = d.at(i), gw = w.at(i);
            L[i] = gd * L[i] + gw * wetL[i];
            R[i] = gd * R[i] + gw * wetR[i];
        }
    }

private:
    Smooth mix;
    Gains now, base, target;
    double trim = 1, seenMix = -1, seenFeedback = -2;
};

// LFO position in cycles (modulo `period`). Free-running, or locked to the host position when synced and playing.
struct LfoClock {
    double pos = 0;
    bool primed = false;
    struct Span { double a, m, b, hz; };       // start, middle, end of this call; b >= a

    static double hz(float rate, bool sync, int div, const Transport& t) {
        if (! sync) return within((double) rate, 0.001, 100.0);
        return within(t.bpm, 1.0, 2000.0) / 60.0 / (double) divisionBeats(div);
    }
    // glide 0..1: how much of a jump in host position is absorbed in this call. 1 follows the host at once.
    Span advance(int n, double sr, double freq, bool sync, int div, const Transport& t, double glide, double period = 1.0) {
        double start = pos, slip = 0;
        if (sync && t.playing && std::isfinite(t.ppq)) {
            const double cycles = t.ppq / (double) divisionBeats(div);
            const double host = cycles - period * std::floor(cycles / period);
            if (primed && glide < 1) {
                slip = (pos - host) / period;
                slip = (slip - std::floor(slip + 0.5)) * period;
                if (std::abs(slip) < 1e-6) slip = 0;
            }
            start = host + slip;
        }
        primed = true;
        const double inc = freq * n / sr, end = start + inc - slip * glide;
        Span s { start, 0.5 * (start + end), end, freq };
        const double lift = period * std::ceil(std::max(0.0, -std::min(start, end)) / period);   // keep phases >= 0
        s.a += lift; s.m += lift; s.b += lift;
        pos = s.b - period * std::floor(s.b / period);
        return s;
    }
};

// 4-point cubic Hermite, f runs from q[1] to q[2].
inline float hermite(const float* q, float f) {
    const float c1 = 0.5f * (q[2] - q[0]);
    const float c2 = q[0] - 2.5f * q[1] + 2.f * q[2] - 0.5f * q[3];
    const float c3 = 0.5f * (q[3] - q[0]) + 1.5f * (q[1] - q[2]);
    return ((c3 * f + c2) * f + c1) * f + q[1];
}
// The same interpolator as four weights per sample, for reading a whole call at once.
struct Taps {
    alignas(16) int whole[kCtl];
    alignas(16) float h0[kCtl], h1[kCtl], h2[kCtl], h3[kCtl];
};

// Power-of-two ring with a mirrored tail, so interpolation can read 4 frames without wrapping.
template <int Ch> class DelayLine {
public:
    void prepare(double maxSamples) {
        int size = 256;
        while (size < (int) maxSamples + kCtl + 8) size *= 2;
        mask = size - 1;
        buf.assign((size_t) (size + kGuard) * Ch, 0.f);
        w = 0;
    }
    void clear() { std::fill(buf.begin(), buf.end(), 0.f); w = 0; }
    float* data() { return buf.data(); }

    // Write one frame `ahead` samples after the current position.
    void put(int ahead, const float* frame) {
        const int j = (w + ahead) & mask;
        float* b = buf.data();
        for (int c = 0; c < Ch; ++c) b[j * Ch + c] = frame[c];
        if (j < kGuard) for (int c = 0; c < Ch; ++c) b[(j + mask + 1) * Ch + c] = frame[c];
    }
    void advance(int n) { w = (w + n) & mask; }

    // Start of the 4 frames around a delay of whole + frac samples, seen from sample `ahead`. The newest frame used is
    // whole - 1 samples old.
    const float* around(int ahead, int whole) const { return buf.data() + ((w + ahead - whole - 2) & mask) * Ch; }

private:
    static constexpr int kGuard = 4;
    std::vector<float> buf;
    int mask = 0, w = 0;
};

// Delay trajectory for one call, split into a whole part and a small float remainder to keep sub-sample precision.
struct DelayArc {
    int base = 0;
    Arc arc;
    DelayArc() = default;
    DelayArc(double a, double m, double b, int n) {
        base = (int) std::min(a, std::min(m, b)) - 1;      // remainder stays positive
        arc = Arc(a - base, m - base, b - base, n);
    }
    // Returns the whole delay; f is ready for hermite().
    int at(int i, float& f) const {
        const float r = arc.at(i);
        const int k = (int) r;
        f = 1.f - (r - (float) k);
        return base + k;
    }
    // Fixed length so that the compiler unrolls it completely; entries past n are simply unused.
    void fill(Taps& t, int least) const {
        const float a = arc.c0, b = arc.c1, c = arc.c2;
        for (int i = 0; i < kCtl; ++i) {
            const float x = (float) (i + 1), r = a + x * (b + x * c);
            const int k = (int) r, d = base + k;
            const float f = 1.f - (r - (float) k), h3 = 0.5f * f * f * (f - 1.f), h0 = f * (f * (1.f - 0.5f * f) - 0.5f);
            const float h1 = 1.f + f * f * (1.5f * f - 2.5f);
            t.whole[i] = d > least ? d : least;
            t.h0[i] = h0; t.h1[i] = h1; t.h2[i] = 1.f - h0 - h1 - h3; t.h3[i] = h3;
        }
    }
};

// Keeps peak pitch deviation reasonable: scales a modulation whose delay slope would be `slope` (seconds per second).
inline double tameSlope(double slope, double limit) { const double r = slope / limit; return 1.0 / std::sqrt(1.0 + r * r); }

} // namespace ichor::modfx
