// Three-band EQ: low (shelf / peak / high pass), mid peak, high (shelf / peak / low pass).
//
// Each band is an analog prototype turned into a biquad with matched poles and a numerator fitted to the analog magnitude at
// DC, Nyquist and the band frequency, so bells and shelves keep their shape up to 20 kHz at 44.1 kHz. The biquad is then run
// as a state-variable filter, whose coefficients can be interpolated without instability.
#include "DriveUtil.h"
#include <complex>

namespace ichor {
namespace {
using namespace drv;

enum Kind : int { LowShelf, HighShelf, Peak, LowCut, HighCut };
struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

double logQ(double q, double a, double b, double c) { return fastExp2((float) (1.44269504 * (a + q * (b + q * c)))); }
double qFor(Kind kind, double q) {
    switch (kind) {
        case Peak:   return logQ(q, -1.204, 2.557, 1.132);        // 0.3 .. 1 at 40 % .. 12
        case LowCut: case HighCut: return logQ(q, -0.916, 0.374, 2.621);   // 0.4 .. 0.707 at 40 % .. 8
        default:     return logQ(q, -1.050, 1.7585, 0);           // 0.35 .. 0.707 at 40 % .. 2
    }
}

Biquad design(Kind kind, double hz, double db, double q01, double sr) {
    // Boost and cut of a shelf are reciprocal. Fit the one whose poles lie below the band frequency, away from Nyquist, and
    // turn it upside down for the other (the fitted numerator is minimum phase, so that is stable).
    if ((kind == HighShelf && db > 0) || (kind == LowShelf && db < 0)) {
        const Biquad f = design(kind, hz, -db, q01, sr);
        return { 1 / f.b0, f.a1 / f.b0, f.a2 / f.b0, f.b1 / f.b0, f.b2 / f.b0 };
    }
    const double pi = 3.14159265358979323846;
    const double w = 2 * pi * std::clamp(hz, 10.0, 0.47 * sr) / sr, Q = qFor(kind, q01), A = fastExp2((float) db * (0.5f / kDbPerLog2));

    // H(s) = (n2 s^2 + n1 s + n0) / (s^2 + d1 s + d0), s normalised to the band frequency
    double n2 = 0, n1 = 0, n0 = 0, d1 = 1 / Q, d0 = 1;
    const double sq = std::sqrt(A);
    switch (kind) {
        case LowShelf:  n2 = 1; n1 = sq / Q; n0 = A; d1 = 1 / (sq * Q); d0 = 1 / A; break;
        case HighShelf: n2 = A * A; n1 = A * sq / Q; n0 = A; d1 = sq / Q; d0 = A; break;
        case Peak:      n2 = 1; n1 = A / Q; n0 = 1; d1 = 1 / (A * Q); break;
        case LowCut:    n2 = 1; break;
        case HighCut:   n0 = 1; break;
    }

    // matched poles
    const double w0 = w * std::sqrt(d0), z = 0.5 * d1 * w, disc = w0 * w0 - z * z, r = std::exp(-z);
    Biquad f;
    f.a1 = disc >= 0 ? -2 * r * std::cos(std::sqrt(disc))
                      : -(std::exp(-z + std::sqrt(-disc)) + std::exp(-z - std::sqrt(-disc)));
    f.a2 = r * r;

    const double sumA = 1 + f.a1 + f.a2, altA = 1 - f.a1 + f.a2;
    const double A0 = sumA * sumA, A1 = altA * altA, A2 = -4 * f.a2;
    auto phi1 = [](double x) { const double s = std::sin(x * 0.5); return s * s; };
    auto den = [&](double p1) { const double p0 = 1 - p1; return A0 * p0 + A1 * p1 + A2 * 4 * p0 * p1; };
    auto analog = [&](double x) {                            // |H|^2 at x = omega / band omega
        const double x2 = x * x, re = n0 - n2 * x2, rd = d0 - x2;
        return (re * re + n1 * n1 * x2) / (rd * rd + d1 * d1 * x2);
    };

    if (kind == LowCut) {
        const double p1 = phi1(w);
        f.b0 = std::sqrt(den(p1)) * Q / (4 * p1); f.b1 = -2 * f.b0; f.b2 = f.b0;
        return f;
    }
    const double B0 = analog(0) * A0, B1 = analog(pi / w) * A1;
    const double p1 = phi1(w), p0 = 1 - p1;
    const double r0 = std::sqrt(B0), r1 = std::sqrt(B1), W = 0.5 * (r0 + r1);
    double B2 = (analog(1) * den(p1) - B0 * p0 - B1 * p1) / (4 * p0 * p1);
    if (W * W + B2 < 1e-12 * W * W) B2 = -0.999 * W * W;     // no real fit (extreme settings at Nyquist): keep the zeros inside
    f.b0 = 0.5 * (W + std::sqrt(W * W + B2));
    f.b1 = 0.5 * (r0 - r1);
    f.b2 = -B2 / (4 * f.b0);
    return f;
}

SvfMix toSvf(const Biquad& f) {
    const double D = 4 / (1 - f.a1 + f.a2);
    const double g = std::sqrt(std::max(1e-18, (1 + f.a1 + f.a2) * D * 0.25)), gk = (1 - f.a2) * D * 0.5;
    const double m0 = D * (f.b0 + f.b2 - f.b1) * 0.25, k = gk / g;                      // weights of the high, band, low outputs
    const double m1 = D * (f.b0 - f.b2) / (2 * g), m2 = D * (f.b0 + f.b1 + f.b2) / (4 * g * g);
    return { (float) g, (float) k, (float) m0, (float) (m1 - k * m0), (float) (m2 - m0) };
}

struct BandDef { int type, freq, gain, q; };
constexpr BandDef kBands[3] { { P::EqLowType, P::EqLowFreq, P::EqLowGain, P::EqLowQ },
                              { -1, P::EqMidFreq, P::EqMidGain, P::EqMidQ },
                              { P::EqHighType, P::EqHighFreq, P::EqHighGain, P::EqHighQ } };
Kind kindOf(int band, const float* p) {
    if (band == 1) return Peak;
    const int t = std::clamp(asInt(p[kBands[band].type]), 0, 2);
    if (t == 1) return Peak;
    return band == 0 ? (t == 0 ? LowShelf : LowCut) : (t == 0 ? HighShelf : HighCut);
}
bool isCut(Kind k) { return k == LowCut || k == HighCut; }

class Eq final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate; clock.prepare(sr, 0.004);
        for (auto& b : bands) b.fade.prepare(sr, 0.010);
        reset();
    }
    void reset() override { mix.reset(); clearWet(); active = false; }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n);
        const Ramp mx = mix.next(std::clamp(p[P::EqMix], 0.f, 1.f), decay, n);
        if (mx.a <= 0.f && mix.v <= 0.f) { if (active) { clearWet(); active = false; } return; }
        active = true;

        float wL[kCtl], wR[kCtl];
        std::copy_n(L, n, wL); std::copy_n(R, n, wR);
        for (int b = 0; b < 3; ++b) runBand(b, p, decay, wL, wR, n);
        if (mx.a >= 1.f && mix.v >= 1.f) { std::copy_n(wL, n, L); std::copy_n(wR, n, R); return; }
        for (int i = 0; i < n; ++i) { const float m = mx.at(i); L[i] += m * (wL[i] - L[i]); R[i] += m * (wR[i] - R[i]); }
    }

private:
    struct Section { Kind kind = Peak; Svf s; SvfMix c {}; bool valid = false; };
    struct Band {
        Smooth freq, gain, q;
        Fade fade;
        Section sec[2];
        int cur = 0;
        bool fading = false;
    };
    double sr = 44100;
    SmoothClock clock;
    Smooth mix;
    Band bands[3];
    bool active = false;

    void clearWet() {
        for (auto& b : bands) {
            b.freq.reset(); b.gain.reset(); b.q.reset(); b.fading = false;
            for (auto& s : b.sec) { s.s.reset(); s.valid = false; }
        }
    }
    void runSection(Section& s, const Band& b, bool moving, float* L, float* R, int n) {
        if (! isCut(s.kind) && ! moving && b.gain.v == 0.f) { s.s.reset(); s.valid = false; return; }     // exactly flat
        SvfMix to = s.c;
        if (moving || ! s.valid) to = toSvf(design(s.kind, fastExp2(b.freq.v), b.gain.v, b.q.v, sr));
        svfRun(s.s, L, R, n, s.valid ? s.c : to, to, s.valid && moving);
        s.c = to; s.valid = true;
    }
    void runBand(int index, const float* p, float decay, float* L, float* R, int n) {
        Band& b = bands[index];
        const BandDef& d = kBands[index];
        const Kind want = kindOf(index, p);
        const bool first = ! b.freq.primed;
        const Ramp fr = b.freq.next(fastLog2(std::clamp(p[d.freq], 20.f, 20000.f)), decay, n, 1e-4f);
        const Ramp ga = b.gain.next(std::clamp(p[d.gain], -24.f, 24.f), decay, n, 1e-3f);
        const Ramp qr = b.q.next(std::clamp(p[d.q], 0.f, 1.f), decay, n, 1e-4f);
        const bool moving = fr.moving() || ga.moving() || qr.moving();

        if (first) b.sec[b.cur].kind = want;
        else if (! b.fading && want != b.sec[b.cur].kind) {
            Section& s = b.sec[1 - b.cur];
            s.kind = want; s.s.reset(); s.valid = false;
            b.fading = true; b.fade.v = 0; b.fade.primed = true;
        }
        if (! b.fading) { runSection(b.sec[b.cur], b, moving, L, R, n); return; }

        float tL[kCtl], tR[kCtl];
        std::copy_n(L, n, tL); std::copy_n(R, n, tR);
        const Ramp f = b.fade.next(true, n);
        runSection(b.sec[b.cur], b, moving, L, R, n);
        runSection(b.sec[1 - b.cur], b, moving, tL, tR, n);
        for (int i = 0; i < n; ++i) { const float t = f.at(i), g = t * t * (3.f - 2.f * t); L[i] += g * (tL[i] - L[i]); R[i] += g * (tR[i] - R[i]); }
        if (b.fade.v >= 1.f) { b.cur = 1 - b.cur; b.fading = false; }
    }
};

} // namespace

std::unique_ptr<FxUnit> makeEq() { return std::make_unique<Eq>(); }

// Includes MIX, because a partial dry blend changes the curve.
float eqMagnitudeDb(const float* p, float hz, double sampleRate) {
    const double w = 6.283185307179586 * std::clamp((double) hz, 1.0, sampleRate * 0.5) / sampleRate;
    const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
    std::complex<double> h = 1.0;
    for (int b = 0; b < 3; ++b) {
        const Kind k = kindOf(b, p);
        const double gain = std::clamp(p[kBands[b].gain], -24.f, 24.f);
        if (! isCut(k) && gain == 0.0) continue;
        const Biquad f = design(k, std::clamp(p[kBands[b].freq], 20.f, 20000.f), gain, std::clamp(p[kBands[b].q], 0.f, 1.f), sampleRate);
        h *= (f.b0 + f.b1 * z1 + f.b2 * z2) / (1.0 + f.a1 * z1 + f.a2 * z2);
    }
    const double m = std::clamp(p[P::EqMix], 0.f, 1.f);
    return (float) (20.0 * std::log10(std::max(1e-6, std::abs(1.0 + m * (h - 1.0)))));
}

} // namespace ichor
