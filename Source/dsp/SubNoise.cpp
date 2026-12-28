#include "SubNoise.h"
#include <complex>

namespace ichor {

namespace {

// NaN lands on lo.
inline float bound(float v, float lo, float hi) { return ! (v > lo) ? lo : (v > hi ? hi : v); }

// floor() that vectorises on baseline SSE2; |v| must stay well inside int range.
inline float fastFloor(float v) {
    const float t = (float) (int) v;
    return t - (t > v ? 1.f : 0.f);
}

// t in cycles, -0.5..0.5. Folds to a quarter wave, then an odd polynomial (error below -130 dB).
inline float quarterFold(float t) { return std::copysign(0.25f - std::abs(std::abs(t) - 0.25f), t); }
inline float sinCycle(float t) {
    const float u = quarterFold(t), v = u * u;
    return u * (6.2831853f + v * (-41.3417022f + v * (81.6052493f + v * (-76.7058597f + v * (42.0586940f - v * 15.0946426f)))));
}

inline float gainOf(float db) { return std::exp2(db * 0.166096405f); }

// Constant power, -3 dB in the centre, never above unity.
inline void panGains(float pan, float level, float& l, float& r) {
    const float a = 0.125f * bound(pan, -1, 1);
    l = level * sinCycle(0.125f - a);
    r = level * sinCycle(0.125f + a);
}

void smoothingCoefs(std::array<float, kCtl + 1>& c, double sr) {
    for (int n = 0; n <= kCtl; ++n) c[(size_t) n] = (float) (1.0 - std::exp(-(double) n / (0.0013 * sr)));
}

constexpr float kFadeSec = 0.008f;

} // namespace

// ================================================================== Sub

// Residuals of a windowed-sinc step and ramp against the ideal ones, x in samples from the corner, x >= 0.
// The step residual is odd, the ramp residual even.
struct SubOsc::Tables {
    static constexpr int kHalf = 8, kOver = 128, kSize = kHalf * kOver;
    std::array<float, kSize + 2> step {}, ramp {};
    float quarterRise = 0;       // x where the band-limited unit step passes 0.25
    static constexpr int kResp = 128;
    std::array<float, kResp + 2> response {};    // gain of the same kernel at 0..0.5 cycles per sample

    float gainAt(float cyclesPerSample) const {
        const float x = bound(cyclesPerSample, 0, 0.5f) * (2.f * kResp);
        const int i = (int) x;
        return lerp(response[(size_t) i], response[(size_t) i + 1], x - (float) i) * bound((0.5f - cyclesPerSample) * 25.f, 0, 1);
    }

    Tables() {
        constexpr double cut = 0.45, beta = 7.0;
        auto bessel = [](double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        auto kernel = [&](double x) {
            const double w = x / kHalf, a = 2 * 3.14159265358979323846 * cut * x;
            if (std::abs(w) >= 1) return 0.0;
            return 2 * cut * (std::abs(a) < 1e-9 ? 1.0 : std::sin(a) / a) * bessel(beta * std::sqrt(1 - w * w)) / bessel(beta);
        };
        std::array<double, kSize + 1> tail {};       // integral of the kernel from x to the end (Simpson)
        const double h = 1.0 / kOver;
        for (int i = kSize - 1; i >= 0; --i)
            tail[(size_t) i] = tail[(size_t) i + 1] + h / 6 * (kernel(i * h) + 4 * kernel((i + 0.5) * h) + kernel((i + 1) * h));
        const double norm = 0.5 / tail[0];
        for (int i = 0; i <= kSize; ++i) step[(size_t) i] = (float) (-tail[(size_t) i] * norm);
        double area = 0;
        for (int i = kSize - 1; i >= 0; --i) {
            area += 0.5 * h * norm * (tail[(size_t) i] + tail[(size_t) i + 1]);
            ramp[(size_t) i] = (float) area;
        }
        for (int i = 0; i < kSize; ++i)
            if (-step[(size_t) i] < 0.25f) { quarterRise = -(float) i / kOver; break; }
        for (int f = 0; f <= kResp; ++f) {
            double sum = 0;
            for (int i = 0; i < kSize; ++i) {
                const double x = (i + 0.5) * h;
                sum += kernel(x) * std::cos(3.14159265358979323846 * f / kResp * x);
            }
            response[(size_t) f] = (float) (2 * sum * h * norm);
        }
    }
};

const SubOsc::Tables& SubOsc::tables() { static const Tables t; return t; }

void SubOsc::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 44100;
    tab = &tables();
    smoothingCoefs(coef, sr);
    fadeStep = 1.f / (kFadeSec * (float) sr);
    noteOn(nullptr);
}

// Level and pan start from p, so a caller can fade a note in by starting it at level 0. Everything else snaps to
// what the first render() is given.
void SubOsc::noteOn(const float* p) {
    phase = 0;
    fade = 1;
    fresh = true;
    if (p == nullptr) return;
    float l, r;
    panGains(p[P::SubPan], bound(p[P::SubLevel], 0, 1), l, r);
    gainL.snap(l);
    gainR.snap(r);
}

namespace {

// Adds the band-limiting residual of every corner of one kind. q is the unwrapped phase measured from the corner, so
// corners sit at integers. Comparing the same q against k here and in floor(q) keeps the two exactly in step.
template <bool Step, int Half, int Over>
void addCorners(const float* q, float dt, bool sweeping, float height, const float* table, float* out, int n) {
    const float reach = (float) Half * dt * (sweeping ? 4.f : 1.f), inv = 1.f / dt;
    const int first = (int) fastFloor(q[0] - reach) + 1, last = (int) fastFloor(q[n - 1] + reach);
    for (int k = first; k <= last; ++k) {
        const float fk = (float) k;
        int i0 = 0, i1 = n;
        if (! sweeping) {
            const float centre = bound((fk - q[0]) * inv, -1000.f, 1000.f);
            i0 = std::max(0, (int) centre - Half - 1);
            i1 = std::min(n, (int) centre + Half + 2);
        }
        for (int i = i0; i < i1; ++i) {
            const float d = q[i] - fk;
            const float x = std::min(std::abs(d) * inv, (float) Half) * (float) Over;
            const int j = (int) x;
            const float r = table[j] + (table[j + 1] - table[j]) * (x - (float) j);
            out[i] += height * (Step && d < 0 ? -r : r);
        }
    }
}

// Sum of weight[h] * w_h, where w_0 = first, w_1 = second and w_(h+1) = twist * w_h - w_(h-1).
void addHarmonics(const float* first, const float* second, const float* twist, const float* weight, int count, float* out, int n) {
    alignas(16) float a[kCtl], b[kCtl];
    for (int i = 0; i < n; ++i) { a[i] = first[i]; b[i] = second[i]; out[i] = weight[0] * a[i]; }
    for (int h = 1; h < count; ++h) {
        const float w = weight[h];
        for (int i = 0; i < n; ++i) {
            const float x = b[i], next = twist[i] * x - a[i];
            out[i] += w * x;
            a[i] = x;
            b[i] = next;
        }
    }
}

} // namespace

// Above ~1/32 cycles per sample there are at most 16 partials, so summing them is cheaper than correcting corners and
// has no aliasing at all. The partials get the corner kernel's own response, which makes the hand-over inaudible.
void SubOsc::renderPartials(int s, const float* y, float d, float* out, int n) const {
    alignas(16) float first[kCtl], second[kCtl], twist[kCtl];
    float weight[17] {};
    int count = 0;
    if (s == 2 || s == 4) {      // odd sines
        for (int h = 1; (float) h * d < 0.5f && count < 16; h += 2) {
            const float fh = (float) h, sign = s == 2 && (count & 1) ? -1.f : 1.f;
            weight[count++] = tab->gainAt(fh * d) * sign * (s == 2 ? 0.81056947f / (fh * fh) : 0.73510519f / fh);
        }
        for (int i = 0; i < n; ++i) {
            const float x = sinCycle(y[i] - fastFloor(y[i] + 0.5f)), v = x * x;
            first[i] = x;
            second[i] = x * (3.f - 4.f * v);
            twist[i] = 2.f - 4.f * v;
        }
    } else if (s == 3) {         // all sines, alternating
        for (int h = 1; (float) h * d < 0.5f && count < 16; ++h)
            weight[count++] = tab->gainAt((float) h * d) * (h & 1 ? 0.63661977f : -0.63661977f) / (float) h;
        for (int i = 0; i < n; ++i) {
            const float t = y[i] - fastFloor(y[i] + 0.5f), u = t + 0.25f;
            first[i] = sinCycle(t);
            twist[i] = 2.f * sinCycle(u - (u >= 0.5f ? 1.f : 0.f));
            second[i] = twist[i] * first[i];
        }
    } else {                     // cosines around the middle of the pulse
        static constexpr float width[8] { 0, 0.70710678f, 1, 0.70710678f, 0, -0.70710678f, -1, -0.70710678f };
        for (int h = 1; (float) h * d < 0.5f && count < 16; ++h)
            weight[count++] = tab->gainAt((float) h * d) * 0.84882636f * width[h & 7] / (float) h;
        for (int i = 0; i < n; ++i) {
            const float u = y[i] + 0.125f;
            first[i] = sinCycle(u - fastFloor(u + 0.5f));
            twist[i] = 2.f * first[i];
            second[i] = twist[i] * first[i] - 1.f;
        }
    }
    addHarmonics(first, second, twist, weight, std::max(count, 1), out, n);
}

// Every shape has an RMS of 1/sqrt(3), which puts triangle, saw and pulse at a peak of exactly 1.
void SubOsc::renderShape(int s, const float* y, float d, bool sweeping, float* out, int n) const {
    constexpr int H = Tables::kHalf, O = Tables::kOver;
    alignas(16) float q[kCtl], q2[kCtl];
    // A fundamental that nears Nyquist fades out instead of folding back.
    auto below = [d](float harmonic) { return bound((0.47f - harmonic * d) * (1.f / 0.07f), 0, 1); };
    const float top = below(1);
    if (s >= 2 && d > 1.f / 32.f) {
        renderPartials(s, y, d, out, n);
        for (int i = 0; i < n; ++i) out[i] *= top;
        return;
    }
    switch (s) {
        case 0:
            for (int i = 0; i < n; ++i) out[i] = 0.81649658f * top * sinCycle(y[i] - fastFloor(y[i] + 0.5f));
            break;
        case 1: {   // triangle with its corners rounded off: harmonics 3, 5, 7 only, as a polynomial of the sine
            const float a = 0.8133f * top, h3 = -a * 0.094f * below(3), h5 = a * 0.0215f * below(5), h7 = -a * 0.005f * below(7);
            const float c1 = a + 3 * h3 + 5 * h5 + 7 * h7, c3 = -4 * h3 - 20 * h5 - 56 * h7, c5 = 16 * h5 + 112 * h7, c7 = -64 * h7;
            for (int i = 0; i < n; ++i) {
                const float x = sinCycle(y[i] - fastFloor(y[i] + 0.5f)), v = x * x;
                out[i] = x * (c1 + v * (c3 + v * (c5 + v * c7)));
            }
            break;
        }
        case 2:
            for (int i = 0; i < n; ++i) {
                out[i] = 4.f * top * quarterFold(y[i] - fastFloor(y[i] + 0.5f));
                q[i] = y[i] - 0.25f;
                q2[i] = y[i] + 0.25f;
            }
            addCorners<false, H, O>(q, d, sweeping, -8 * d * top, tab->ramp.data(), out, n);
            addCorners<false, H, O>(q2, d, sweeping, 8 * d * top, tab->ramp.data(), out, n);
            break;
        case 3:
            for (int i = 0; i < n; ++i) {
                q[i] = y[i] - 0.5f;
                out[i] = top * (2.f * (q[i] - fastFloor(q[i])) - 1.f);
            }
            addCorners<true, H, O>(q, d, sweeping, -2 * top, tab->step.data(), out, n);
            break;
        default: {
            const bool square = s == 4;
            const float width = square ? 0.5f : 0.25f, step = top * (square ? 1.15470054f : 1.33333333f);
            for (int i = 0; i < n; ++i) {
                q[i] = y[i] - width;
                out[i] = step * (fastFloor(y[i]) - fastFloor(q[i]) - width);
            }
            addCorners<true, H, O>(y, d, sweeping, step, tab->step.data(), out, n);
            addCorners<true, H, O>(q, d, sweeping, -step, tab->step.data(), out, n);
            break;
        }
    }
}

void SubOsc::render(const float* p, float hz, float* outL, float* outR, float* mono, int n) {
    if (tab == nullptr) prepare(sr);
    const bool on = asBool(p[P::SubOn]);
    float wantL, wantR;
    panGains(p[P::SubPan], bound(p[P::SubLevel], 0, 1), wantL, wantR);
    const int wantShape = (int) (bound(p[P::SubShape], 0, 5) + 0.5f);
    const float semis = bound(p[P::SubOctave], -4, 4) * 12.f + bound(p[P::SubSemi], -12, 12);
    if (semis != transpose) { transpose = semis; transposeRatio = std::exp2(semis / 12.f); }
    const float wantDt = bound(hz / (float) sr * transposeRatio, 1e-7f, 0.5f);

    if (fresh) {
        fresh = false;
        gate.snap(on ? 1.f : 0.f);
        dt = wantDt;
        shape = wantShape;
        phase = shape == 5 ? tab->quarterRise * dt : 0;     // the only shape whose edge midpoint is not zero
    }
    const float c = coef[(size_t) n], k = 1.f / (float) n;
    const float g0 = gate.b, l0 = gainL.b, r0 = gainR.b;
    if (! on) gate.snap(0);      // off: reach silence within this block, the caller may not come back
    const float gs = ((on ? gate.step(1, c) : 0.f) - g0) * k, ls = (gainL.step(wantL, c) - l0) * k, rs = (gainR.step(wantR, c) - r0) * k;
    if (g0 == 0 && gate.b == 0) {
        for (int i = 0; i < n; ++i) outL[i] = outR[i] = mono[i] = 0;
        return;
    }
    if (fade >= 1 && wantShape != shape) { shapeFrom = shape; shape = wantShape; fade = 0; }

    const float d0 = dt, dd = (wantDt - d0) * k, mid = 0.5f * (d0 + wantDt), ph = (float) phase;
    const bool sweeping = std::abs(wantDt - d0) > 0.02f * mid;
    alignas(16) float y[kCtl], buf[kCtl];
    for (int i = 0; i < n; ++i) { const float fi = (float) i; y[i] = ph + fi * d0 + dd * 0.5f * fi * (fi + 1.f); }
    phase += (double) n * d0 + (double) dd * 0.5 * n * (n + 1.0);
    phase -= std::floor(phase + 0.5);
    dt = wantDt;

    renderShape(shape, y, mid, sweeping, buf, n);
    if (fade < 1) {
        alignas(16) float old[kCtl];
        renderShape(shapeFrom, y, mid, sweeping, old, n);
        for (int i = 0; i < n; ++i) {
            const float x = std::min(1.f, fade + (float) i * fadeStep);
            buf[i] = lerp(old[i], buf[i], x * x * (3.f - 2.f * x));
        }
        fade = std::min(1.f, fade + (float) n * fadeStep);
    }
    for (int i = 0; i < n; ++i) {
        const float t = (float) (i + 1);
        const float m = buf[i] * (g0 + gs * t);
        mono[i] = m;
        outL[i] = m * (l0 + ls * t);
        outR[i] = m * (r0 + rs * t);
    }
}

// ================================================================== Noise

namespace {

enum Noise : int { White, Pink, Brown, Blue, Violet, Vinyl, Tape, Crackle, Wind, Digital, Metallic, Ocean, kNumNoise };

// Bank poles: 8 Hz * 3^k = 8, 24, 72, 216, 648, 1944, 5832, 17496 Hz. A colour is a weighting of those low-passes plus
// some of the direct signal, so every slope is defined in Hz and independent of the sample rate.
// Pink: least-squares fits for rates below and above 60 kHz, last entry = direct signal. +/-0.2 dB from 20 Hz to 16 kHz.
constexpr float kPink[2][9] { { 8.24161f, 2.28799f, 1.36440f, 0.76073f, 0.45082f, 0.27320f, 0.15905f, 0.30992f, -0.17726f },
                              { 7.52249f, 2.68326f, 1.20696f, 0.86822f, 0.34864f, 0.35847f, 0.05166f, 0.29453f, -0.08008f } };
constexpr float kBrown[8] { 0, -1, 1, 0, 0, 0, 0, 0 };
constexpr float kTape[8]  { 0, 0, -0.05f, -0.15f, -0.45f, -0.95f, 0.60f, 1.0f };
constexpr float kCalm[8]  { 0, -0.4f, 0.4f, 0.22f, 0.06f, 0.01f, 0, 0 };
constexpr float kSurf[8]  { 0, -0.2f, 0.2f, 0.21f, 0.12f, 0.08f, 0.08f, 0.03f };

// Output gain in dB at TONE 0, 1/4, 1/2, 3/4, 1, fitted to equal K-weighted loudness (tests/test_subnoise.cpp measures it).
constexpr float kTrimDb[kNumNoise][5] {
    { -9.6f, -6.3f, -11.4f, -19.7f, -28.6f },     // White
    { -15.7f, -7.0f, -3.6f, -9.9f, -18.6f },      // Pink
    { 6.2f, 14.9f, 22.1f, 22.1f, 15.0f },         // Brown
    { -3.0f, -5.2f, -12.6f, -21.4f, -30.4f },     // Blue
    { -11.4f, -16.3f, -24.5f, -33.4f, -42.4f },   // Violet
    { -8.4f, -0.4f, 1.4f, -5.6f, -14.3f },        // Vinyl
    { -7.6f, -6.2f, -11.3f, -19.8f, -28.7f },     // Tape
    { -12.3f, -3.1f, -5.1f, -12.7f, -21.6f },     // Crackle
    { -3.1f, 0.7f, 2.5f, 0.4f, -4.1f },           // Wind
    { -6.8f, -8.9f, -10.6f, -12.0f, -12.2f },     // Digital
    { -12.7f, -6.6f, -5.6f, -10.0f, -18.0f },     // Metallic
    { -0.2f, 7.6f, 9.4f, 2.8f, -5.8f }            // Ocean
};

inline float softClip(float x) {
    x = x < -1.5f ? -1.5f : (x > 1.5f ? 1.5f : x);
    return x - (4.f / 27.f) * x * x * x;
}

inline uint32_t hash(uint32_t x) {
    x += 0x9E3779B9u;
    x = (x ^ (x >> 16)) * 0x85EBCA6Bu;
    x = (x ^ (x >> 13)) * 0xC2B2AE35u;
    return x ^ (x >> 16);
}

inline float expo(Rng& r, float perSecond) { return -std::log(1.f - r.uni() * 0.99999f) / perSecond; }

} // namespace

float NoiseOsc::Wander::step(Rng& r, float seconds) {
    t += seconds * hz;
    if (t >= 1) { t = 0; from = to; to = r.bi(); }
    return from + (to - from) * t * t * (3.f - 2.f * t);
}

void NoiseOsc::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 44100;
    const double w = 2 * 3.14159265358979323846 / sr;
    rates.sr = (float) sr;
    rates.whiteScale = (float) std::sqrt(sr / 44100.0);      // constant power per Hz at every rate
    rates.diffGain = (float) (8.0 / 7.0 / (w * 3000.0));     // unity at 3 kHz
    double hz = 8;
    for (auto& p : rates.pole) { p = (float) std::exp(-w * hz); hz *= 3; }
    // At high rates the source stops at 22.2 kHz, much as it does at 44.1k and 48k: 4th-order Butterworth, split into partial fractions.
    rates.bandLimit = sr > 60000;
    if (rates.bandLimit) {
        using C = std::complex<double>;
        const double t = std::tan(0.5 * w * 22200.0), q[2] { 0.54119610, 1.30656296 };
        double a1[2], a2[2], num = 1;
        for (int i = 0; i < 2; ++i) {
            const double a0 = 1 + t / q[i] + t * t;
            a1[i] = 2 * (t * t - 1) / a0;
            a2[i] = (1 - t / q[i] + t * t) / a0;
            num *= t * t / a0;
        }
        rates.lp.direct = (float) num;
        for (int i = 0; i < 2; ++i) {
            const C z = (-a1[i] + C(0, std::sqrt(4 * a2[i] - a1[i] * a1[i]))) / (2 * a2[i]);      // pole, as z^-1
            const C r = num * std::pow(1.0 + z, 4) / (1.0 + a1[1 - i] * z + a2[1 - i] * z * z);
            const double r1 = r.imag() / z.imag(), r0 = r.real() - r1 * z.real();
            for (int c = 0; c < 2; ++c) {
                const int j = 2 * i + c;
                rates.lp.in1[j] = (float) (r1 - a1[i] * r0);
                rates.lp.in2[j] = (float) (-a2[i] * r0);
                rates.lp.a1[j] = (float) a1[i];
                rates.lp.a2[j] = (float) a2[i];
            }
        }
    }
    const double pivot[2] { 350, 3500 };
    for (int i = 0; i < 2; ++i) { const double g = std::tan(0.5 * w * pivot[i]); rates.tiltG[i] = (float) (g / (1 + g)); }
    smoothingCoefs(rates.coef, sr);
    fadeStep = 1.f / (kFadeSec * (float) sr);
    noteOn(nullptr, 1);
}

void NoiseOsc::noteOn(const float* p, uint32_t seed) {      // level and pan start from p, see SubOsc::noteOn
    noteSeed = hash(seed);
    fade = 1;
    widthDone = -1;
    fresh = true;
    if (p == nullptr) return;
    float l, r;
    panGains(p[P::NoiPan], bound(p[P::NoiLevel], 0, 1), l, r);
    gainL.snap(l);
    gainR.snap(r);
}

void NoiseOsc::Slot::reset(int newType, uint32_t seed, const Rates& k) {
    *this = Slot {};
    type = newType;
    for (auto& l : lanes) { seed = hash(seed); l = seed ? seed : 1u; }
    rng.seed(hash(seed));
    for (auto& p : partial) p = rng.uni();
    for (auto& h : held) h = rng.uni() < 0.5f ? -1.f : 1.f;
    slow.reset(rng, type == Tape ? 7.f : 0.55f);
    gust.reset(rng, 0.8f);
    whistle.reset(rng, 1.3f);
    // Something is audible straight away even on a short note.
    for (int c = 0; c < 2; ++c) {
        waitBig[c] = rng.uni() * (type == Vinyl ? 0.12f : 0.012f) * k.sr;
        waitDust[c] = rng.uni() * 0.004f * k.sr;
    }
    turn = rng.uni();
    swellT = 0.14f + 0.14f * rng.uni();
    swellHz = 0.10f + 0.06f * rng.uni();
}

// All generators work on interleaved frames, x[2 * i] = stream a, x[2 * i + 1] = stream b: the recursive filters then
// run as two-lane vectors.
void NoiseOsc::Slot::white(const Rates& k, float* x, int n, bool bandLimit) {
    alignas(16) uint32_t s[16];
    std::copy(lanes.begin(), lanes.end(), s);
    const float scale = k.whiteScale * (1.f / 2147483648.f);
    for (int i = 0; i < n; i += 8) {      // x has room for n rounded up to 8 frames
        for (int j = 0; j < 16; ++j) {
            uint32_t v = s[j];
            v ^= v << 13; v ^= v >> 17; v ^= v << 5;
            s[j] = v;
            x[2 * i + j] = (float) (int32_t) v * scale;
        }
    }
    std::copy(s, s + 16, lanes.begin());
    if (! bandLimit) return;
    // The 4th-order low-pass runs as two second-order sections in parallel, so all four states fit one vector.
    const auto& f = k.lp;
    float s1[4], s2[4];
    for (int j = 0; j < 4; ++j) { s1[j] = lpState[0][j]; s2[j] = lpState[1][j]; }
    for (int i = 0; i < n; ++i) {
        const float in[4] { x[2 * i], x[2 * i + 1], x[2 * i], x[2 * i + 1] };
        x[2 * i] = f.direct * in[0] + (s1[0] + s1[2]);
        x[2 * i + 1] = f.direct * in[1] + (s1[1] + s1[3]);
        for (int j = 0; j < 4; ++j) {
            const float v = s1[j];
            s1[j] = (f.in1[j] * in[j] + s2[j]) - f.a1[j] * v;
            s2[j] = f.in2[j] * in[j] - f.a2[j] * v;
        }
    }
    for (int j = 0; j < 4; ++j) { lpState[0][j] = s1[j]; lpState[1][j] = s2[j]; }
}

void NoiseOsc::Slot::bank(const Rates& k, const float* gains, float direct, float* x, int n) {
    alignas(16) float s[16], p[16], o[16], g[16], t[16];
    for (int j = 0; j < 8; ++j) { p[j] = p[j + 8] = k.pole[(size_t) j]; o[j] = o[j + 8] = 1.f - p[j]; g[j] = g[j + 8] = gains[j]; }
    std::copy(poles.begin(), poles.end(), s);
    for (int i = 0; i < n; ++i) {
        const float xa = x[2 * i], xb = x[2 * i + 1];
        for (int j = 0; j < 8; ++j) { s[j] = xa * o[j] + s[j] * p[j]; t[j] = s[j] * g[j]; }
        for (int j = 8; j < 16; ++j) { s[j] = xb * o[j] + s[j] * p[j]; t[j] = s[j] * g[j]; }
        for (int j = 0; j < 4; ++j) { t[j] += t[j + 4]; t[j + 8] += t[j + 12]; }
        x[2 * i] = direct * xa + ((t[0] + t[1]) + (t[2] + t[3]));
        x[2 * i + 1] = direct * xb + ((t[8] + t[9]) + (t[10] + t[11]));
    }
    std::copy(s, s + 16, poles.begin());
}

// Al-Alaoui differentiator: +6 dB/oct almost up to Nyquist.
void NoiseOsc::Slot::differentiate(const Rates& k, float* x, int n) {
    float last[2] { diffX[0], diffX[1] }, y[2] { diffY[0], diffY[1] };
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c) {
            const float in = x[2 * i + c];
            y[c] = k.diffGain * (in - last[c]) - y[c] * (1.f / 7.f);
            last[c] = in;
            x[2 * i + c] = y[c];
        }
    for (int c = 0; c < 2; ++c) { diffX[c] = last[c]; diffY[c] = y[c]; }
}

// Starts a decaying sine (from zero, so its size does not depend on the sample rate) plus a burst of white noise.
void NoiseOsc::Slot::fire(const Rates& k, int stream, float size, float hz, float cycles, float burstSize, float burstSec) {
    const size_t j = (size_t) (stream * kTicks + nextTick[stream]);
    nextTick[stream] = (nextTick[stream] + 1) % kTicks;
    hz = std::min(hz, 15000.f);
    const float w = kTwoPi * hz / k.sr, d = std::exp(-hz / (cycles * k.sr));
    rotC[j] = d * std::cos(w);
    rotS[j] = d * std::sin(w);
    re[j] += rng.uni() < 0.5f ? -size : size;
    burst[stream] += burstSize;
    burstDecay[stream] = std::exp(-1.f / (burstSec * k.sr));
}

// Adds the tick streams of Vinyl and Crackle to x; w is the white noise their bursts are cut from.
void NoiseOsc::Slot::ticks(const Rates& k, float shift, float* x, const float* w, int n) {
    alignas(16) float r[8], m[8], c[8], s[8], t[8];
    int i = 0;
    while (i < n) {
        for (int ch = 0; ch < 2; ++ch) {
            if (waitBig[ch] < 1) {
                const float u = rng.uni(), v = rng.uni();
                if (type == Vinyl) {
                    waitBig[ch] += expo(rng, 6.f) * k.sr;
                    fire(k, ch, 0.35f + 1.1f * u * u, shift * (900.f + 2600.f * v), 0.7f, 0.5f * u, 0.0006f);
                } else {
                    waitBig[ch] += expo(rng, 42.f) * k.sr;
                    fire(k, ch, 0.30f + 1.2f * u * u, shift * 600.f * std::exp2(3.2f * v), 1.0f + 1.5f * rng.uni(),
                         0.50f + 1.5f * u * u, 0.0008f + 0.0035f * rng.uni() * u);
                }
            }
            if (waitDust[ch] < 1) {
                const float u = rng.uni(), scale = type == Vinyl ? 1.7f : 1.f;
                waitDust[ch] += expo(rng, type == Vinyl ? 30.f : 130.f) * k.sr;
                fire(k, ch, scale * (0.05f + 0.25f * u * u), shift * 2200.f * std::exp2(1.8f * rng.uni()), 0.9f, 0.15f * u, 0.0005f);
            }
        }
        const float next = std::min(std::min(waitBig[0], waitBig[1]), std::min(waitDust[0], waitDust[1]));
        const int count = std::min(n - i, std::max(1, (int) std::min(next, 1000.f)));
        for (int ch = 0; ch < 2; ++ch) { waitBig[ch] -= (float) count; waitDust[ch] -= (float) count; }

        float energy = 0;
        for (size_t j = 0; j < 8; ++j) {
            const float e = re[j] * re[j] + im[j] * im[j];
            if (e < 1e-14f) re[j] = im[j] = 0; else energy += e;
            r[j] = re[j]; m[j] = im[j]; c[j] = rotC[j]; s[j] = rotS[j];
        }
        for (float& e : burst) if (e < 1e-7f) e = 0;
        if (energy > 0) {
            for (int e = i; e < i + count; ++e) {
                for (int j = 0; j < 8; ++j) {
                    const float v = r[j] * c[j] - m[j] * s[j];
                    m[j] = r[j] * s[j] + m[j] * c[j];
                    r[j] = v;
                    t[j] = m[j];
                }
                x[2 * e] += (t[0] + t[1]) + (t[2] + t[3]);
                x[2 * e + 1] += (t[4] + t[5]) + (t[6] + t[7]);
            }
            for (size_t j = 0; j < 8; ++j) { re[j] = r[j]; im[j] = m[j]; }
        }
        if (burst[0] + burst[1] > 0) {
            float ea = burst[0], eb = burst[1];
            for (int e = i; e < i + count; ++e) {
                x[2 * e] += ea * w[2 * e]; x[2 * e + 1] += eb * w[2 * e + 1];
                ea *= burstDecay[0]; eb *= burstDecay[1];
            }
            burst[0] = ea; burst[1] = eb;
        }
        i += count;
    }
}

// Two wandering band-passes per stream: a broad body and a narrow whistle above it. Pitch and force rise together.
void NoiseOsc::Slot::wind(const Rates& k, float shift, float* x, int n) {
    const float sec = (float) n / k.sr;
    const float force = 0.65f * slow.step(rng, sec) + 0.35f * gust.step(rng, sec), howl = whistle.step(rng, sec);
    const float bodyHz = bound(430.f * shift * std::exp2(1.25f * force), 40.f, 14000.f);
    const float pipeHz = bound(bodyHz * (2.6f + 0.7f * howl), 40.f, 16000.f);
    const float level = std::exp2(1.15f * force);
    const float hz[2] { bodyHz, pipeHz }, damp[2] { 0.42f, 0.09f };
    // Band-pass noise power goes as bandwidth; divide it out so the pitch does not change the loudness.
    const float amount[2] { level * std::sqrt(damp[0] * 1000.f / bodyHz), 0.42f * level * (0.65f + 0.35f * howl) * std::sqrt(damp[1] * 1000.f / pipeHz) };
    float g1[2], g2[2], g3[2];
    for (int f = 0; f < 2; ++f) {
        const float g = std::tan(kPi * hz[f] / k.sr);
        g1[f] = 1.f / (1.f + g * (g + damp[f]));
        g2[f] = g * g1[f];
        g3[f] = g * g2[f];
    }
    alignas(16) float s1[4], s2[4], c1[4], c2[4], c3[4], w[4], in[4], v1[4];
    for (int j = 0; j < 4; ++j) {
        const int f = j >> 1;
        s1[j] = svf[j][0]; s2[j] = svf[j][1];
        c1[j] = g1[f]; c2[j] = g2[f]; c3[j] = g3[f]; w[j] = amount[f];
    }
    for (int i = 0; i < n; ++i) {
        in[0] = in[2] = x[2 * i];
        in[1] = in[3] = x[2 * i + 1];
        for (int j = 0; j < 4; ++j) {
            const float u = s1[j], z = s2[j], v3 = in[j] - z;
            v1[j] = w[j] * (c1[j] * u + c2[j] * v3);
            s1[j] = 2 * c2[j] * v3 + (2 * c1[j] - 1) * u;
            s2[j] = z + 2 * (c2[j] * u + c3[j] * v3);
        }
        x[2 * i] = v1[0] + v1[2];
        x[2 * i + 1] = v1[1] + v1[3];
    }
    for (int j = 0; j < 4; ++j) { svf[j][0] = s1[j]; svf[j][1] = s2[j]; }
}

// Random 2-bit values held at rateHz. The sample a step lands in gets the time-weighted mix of both values.
void NoiseOsc::Slot::digital(const Rates& k, float rateHz, float* x, int n) {
    const float inc = std::min(rateHz / k.sr, 0.98f), inv = 1.f / inc;
    float ph = holdPhase, ha = held[0], hb = held[1];
    for (int i = 0; i < n; ++i) {
        ph += inc;
        if (ph >= 1.f) {
            ph -= 1.f;
            const uint32_t bits = rng.next();
            const float na = (float) (bits >> 30) * (2.f / 3.f) - 1.f, nb = (float) ((bits >> 27) & 3u) * (2.f / 3.f) - 1.f;
            const float mix = std::min(1.f, ph * inv);
            x[2 * i] = ha + (na - ha) * mix;
            x[2 * i + 1] = hb + (nb - hb) * mix;
            ha = na; hb = nb;
        } else {
            x[2 * i] = ha; x[2 * i + 1] = hb;
        }
    }
    holdPhase = ph; held[0] = ha; held[1] = hb;
}

// Eight inharmonic squares per stream, mixed directly and ring-modulated in pairs. Phase jitter smears each line.
void NoiseOsc::Slot::metallic(const Rates& k, float shift, float* x, int n) {
    static constexpr float ratio[16] { 1.f, 1.4831f, 1.8003f, 2.5464f, 3.8968f, 4.7359f, 5.4083f, 2.6302f,
                                       1.0071f, 1.4712f, 1.8169f, 2.5231f, 3.8641f, 4.7802f, 5.3589f, 2.6533f };
    const float base = 261.6256f * shift / k.sr, jitter = 0.0085f * std::sqrt(44100.f / (k.sr * (float) n));
    // Edges take 45 us whatever the sample rate: that is the anti-aliasing, and it keeps the top end the same everywhere.
    const float edge = 45e-6f * k.sr;
    // A high-pass above the lowest partial removes the ring modulators' difference tones and lets the clang through.
    const float thin = bound(kTwoPi * 1.8f * base, 0.f, 0.9f);
    float la = diffX[0], lb = diffX[1];
    alignas(16) float ph[16], inc[16], steep[16], g[16], q[16];
    for (size_t j = 0; j < 16; ++j) {
        const float f = std::min(base * ratio[j], 0.45f), hz = f * k.sr;
        ph[j] = partial[j];
        inc[j] = bound(f + jitter * rng.bi(), 0.f, 0.49f);
        steep[j] = 2.f / (4.f * std::max(f, 1e-6f) * edge);
        g[j] = bound((18000.f - hz) * (1.f / 6000.f), 0, 1);
    }
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < 16; ++j) {
            float t = ph[j] + inc[j];
            t -= t >= 1.f ? 1.f : 0.f;
            ph[j] = t;
            const float tri = (1.f - 4.f * std::abs(t - 0.5f)) * steep[j];
            q[j] = g[j] * (tri < -1.f ? -1.f : (tri > 1.f ? 1.f : tri));
        }
        for (int j = 0; j < 4; ++j) {
            const float t = q[j], u = q[j + 4], v = q[j + 8], w = q[j + 12];
            q[j] = 0.10f * (t + u) + 0.18f * t * u;
            q[j + 4] = 0.10f * (v + w) + 0.18f * v * w;
        }
        const float a = (q[0] + q[1]) + (q[2] + q[3]), b = (q[4] + q[5]) + (q[6] + q[7]);
        x[2 * i] = a - la;
        x[2 * i + 1] = b - lb;
        la += thin * (a - la);
        lb += thin * (b - lb);
    }
    diffX[0] = la; diffX[1] = lb;
    std::copy(ph, ph + 16, partial.begin());
}

// Two first-order shelves in series that turn around 350 Hz and 3.5 kHz: lows * low, highs * high; exactly flat at
// amount 0. Expanded into direct + two parallel one-poles, so only the three output weights depend on the gains.
void NoiseOsc::Slot::tilt(const Rates& k, float amount, float gain, float* x, int n) {
    if (amount != tiltAmount || ! primed) {
        tiltAmount = amount;
        const float high = amount == 0 ? 1.f : gainOf(9.f * amount), diff = 1.f / high - high;
        const float g0 = k.tiltG[0], g1 = k.tiltG[1], e0 = 2 * g0 * (1 - g0), e1 = 2 * g1 * (1 - g1);
        const float cross = e0 * e1 / (2 * (g1 - g0)), once = high * diff, twice = diff * diff;
        shelf[0] = high * high + once * (g0 + g1) + twice * g0 * g1;
        shelf[1] = once * e0 + twice * (g1 * e0 + cross);
        shelf[2] = once * e1 + twice * (g0 * e1 - cross);
    }
    const float want[3] { gain * shelf[0], gain * shelf[1], gain * shelf[2] };
    if (! primed) { primed = true; for (int j = 0; j < 3; ++j) weight[j] = want[j]; }
    const float step = 1.f / (float) n;
    const float d0 = (want[0] - weight[0]) * step, d1 = (want[1] - weight[1]) * step, d2 = (want[2] - weight[2]) * step;
    const float ka = 1 - 2 * k.tiltG[0], kb = 1 - 2 * k.tiltG[1], keep[4] { ka, ka, kb, kb };
    float s[4], m0 = weight[0], m1 = weight[1], m2 = weight[2];
    for (int j = 0; j < 4; ++j) s[j] = tiltState[j];
    for (int i = 0; i < n; ++i) {
        const float in[4] { x[2 * i], x[2 * i + 1], x[2 * i], x[2 * i + 1] };
        m0 += d0; m1 += d1; m2 += d2;
        x[2 * i] = m0 * in[0] + m1 * s[0] + m2 * s[2];
        x[2 * i + 1] = m0 * in[1] + m1 * s[1] + m2 * s[3];
        for (int j = 0; j < 4; ++j) s[j] = in[j] + keep[j] * s[j];
    }
    for (int j = 0; j < 4; ++j) tiltState[j] = s[j];
    for (int j = 0; j < 3; ++j) weight[j] = want[j];
}

void NoiseOsc::Slot::render(const Rates& k, float tone, float octaves, float* x, int n) {
    // Types with a pitch or rate of their own move it; the rest get brighter up the keyboard.
    const bool pitched = type == Wind || type == Digital || type == Metallic || type == Crackle;
    const float bright = bound(pitched ? tone : tone + 0.07f * octaves, 0, 1);
    float amount = 2.f * bright - 1.f;
    const float sec = (float) n / k.sr;
    float gain = 1;

    const float* pink = kPink[k.bandLimit ? 1 : 0];
    if (type != Digital && type != Metallic)
        white(k, x, n, k.bandLimit && type != Brown && type != Wind);      // those two are dark enough already
    switch (type) {
        case White: break;
        case Pink:   bank(k, pink, pink[8], x, n); break;
        case Brown:  bank(k, kBrown, 0, x, n); break;
        case Blue:   bank(k, pink, pink[8], x, n); differentiate(k, x, n); break;
        case Violet: differentiate(k, x, n); break;
        case Vinyl: {
            alignas(16) float w[2 * kCtl];
            std::copy(x, x + 2 * n, w);
            turn += sec * 0.5556f;                              // 33 1/3 rpm
            if (turn >= 1) { turn -= 1; fire(k, 0, 0.9f, 1500.f, 0.7f, 0.4f, 0.0008f); fire(k, 1, 0.7f, 1700.f, 0.7f, 0.3f, 0.0008f); }
            const float swish = 1.f + 0.22f * sinCycle(turn - 0.5f), hiss = 0.40f * swish, rumble = 3.6f * (2.f - swish);
            const float g[8] { 0, -rumble, rumble, -0.10f * hiss, -0.35f * hiss, -0.25f * hiss, 0.70f * hiss, 0 };
            bank(k, g, 0, x, n);
            ticks(k, std::exp2(2.f * (bright - 0.5f)), x, w, n);
            break;
        }
        case Tape:
            gain = 1.f + 0.09f * slow.step(rng, sec) + 0.07f * gust.step(rng, sec);
            bank(k, kTape, 0, x, n);
            break;
        case Crackle: {
            alignas(16) float w[2 * kCtl];
            std::copy(x, x + 2 * n, w);
            std::fill(x, x + 2 * n, 0.f);
            ticks(k, std::exp2(2.f * (bright - 0.5f) + octaves), x, w, n);
            break;
        }
        case Wind:
            wind(k, std::exp2(3.f * (bright - 0.5f) + octaves), x, n);
            amount *= 0.5f;
            break;
        case Digital: {
            const float hz = bound(3200.f * std::exp2(7.f * (bright - 0.5f) + octaves), 60.f, 20000.f);
            digital(k, hz, x, n);
            amount = 0;
            break;
        }
        case Metallic:
            metallic(k, std::exp2(octaves), x, n);
            break;
        case Ocean: {
            swellT += sec * swellHz;
            if (swellT >= 1) { swellT -= 1; swellHz = 0.10f + 0.06f * rng.uni(); }
            // Climbs in the first 38% of the cycle, then drains slowly.
            const float h = swellT < 0.38f ? swellT / 0.38f : (1.f - swellT) / 0.62f;
            const float s = h * h * (3.f - 2.f * h), crash = s * std::sqrt(s);
            float g[8];
            for (int j = 0; j < 8; ++j) g[j] = kCalm[j] * (0.55f + 0.45f * s) + kSurf[j] * (0.10f + 0.90f * crash) * (j > 4 ? 0.4f + 0.6f * s : 1.f);
            bank(k, g, 0.02f * crash, x, n);
            break;
        }
        default: break;
    }
    const float at = bright * 4.f;
    const int i = std::min(3, (int) at);
    gain *= gainOf(lerp(kTrimDb[type][i], kTrimDb[type][i + 1], at - (float) i));
    tilt(k, amount, gain, x, n);
}

void NoiseOsc::render(const float* p, float hz, float* outL, float* outR, float* mono, int n) {
    if (rates.pole[0] == 0) prepare(sr);
    const bool on = asBool(p[P::NoiOn]);
    float wantL, wantR;
    panGains(p[P::NoiPan], bound(p[P::NoiLevel], 0, 1), wantL, wantR);
    const int wantType = (int) (bound(p[P::NoiType], 0, kNumNoise - 1) + 0.5f);
    const float wantTone = bound(p[P::NoiTone], 0, 1), wantWidth = bound(p[P::NoiWidth], 0, 1);
    if (hz != keyHz) { keyHz = hz; keyOct = std::log2(bound(hz, 8.f, 20000.f) * (1.f / 261.6256f)); }
    const float wantOct = bound(p[P::NoiKeytrack], 0, 1) * keyOct;

    if (fresh) {
        fresh = false;
        gate.snap(on ? 1.f : 0.f);
        toneS.snap(wantTone); octS.snap(wantOct); widthS.snap(wantWidth);
        slots[active].reset(wantType, noteSeed, rates);
    }
    const float c = rates.coef[(size_t) n], k = 1.f / (float) n;
    const float g0 = gate.b, l0 = gainL.b, r0 = gainR.b;
    if (! on) gate.snap(0);      // off: reach silence within this block, the caller may not come back
    const float gs = ((on ? gate.step(1, c) : 0.f) - g0) * k, ls = (gainL.step(wantL, c) - l0) * k, rs = (gainR.step(wantR, c) - r0) * k;
    const float tone = toneS.step(wantTone, c), octaves = octS.step(wantOct, c), width = widthS.step(wantWidth, c);
    if (g0 == 0 && gate.b == 0) {
        for (int i = 0; i < n; ++i) outL[i] = outR[i] = mono[i] = 0;
        return;
    }
    if (fade >= 1 && wantType != slots[active].type) {
        noteSeed = hash(noteSeed);
        active ^= 1;
        slots[active].reset(wantType, noteSeed, rates);
        fade = 0;
    }

    alignas(16) float x[2 * kCtl + 16];
    slots[active].render(rates, tone, octaves, x, n);
    if (fade < 1) {
        alignas(16) float old[2 * kCtl + 16];
        slots[active ^ 1].render(rates, tone, octaves, old, n);
        const float next = std::min(1.f, fade + (float) n * fadeStep);
        const float i0 = std::sin(fade * kPi * 0.5f), o0 = std::cos(fade * kPi * 0.5f);
        const float is = (std::sin(next * kPi * 0.5f) - i0) * k, os = (std::cos(next * kPi * 0.5f) - o0) * k;
        for (int i = 0; i < 2 * n; ++i) {
            const float t = (float) ((i >> 1) + 1);
            x[i] = x[i] * (i0 + is * t) + old[i] * (o0 + os * t);
        }
        fade = next;
    }

    // Left is stream a, right is a rotation from a to b: equal power at every width and the pure streams at both ends.
    float c0 = corr, d0 = decorr;
    if (width != widthDone) {
        corr = width >= 1 ? 0.f : std::cos(width * kPi * 0.5f);
        decorr = width <= 0 ? 0.f : std::sin(width * kPi * 0.5f);
        if (widthDone < 0) { c0 = corr; d0 = decorr; }
        widthDone = width;
    }
    const float cs = (corr - c0) * k, ds = (decorr - d0) * k;
    for (int i = 0; i < n; ++i) {
        const float t = (float) (i + 1), g = g0 + gs * t;
        const float a = x[2 * i], b = x[2 * i + 1];
        const float l = softClip(a) * g, r = softClip(a * (c0 + cs * t) + b * (d0 + ds * t)) * g;
        mono[i] = l;
        outL[i] = l * (l0 + ls * t);
        outR[i] = r * (r0 + rs * t);
    }
}

} // namespace ichor
