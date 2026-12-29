// Three-band EQ: low (shelf / peak / high pass), mid peak, high (shelf / peak / low pass).
//
// Each band is an analog prototype turned into a digital filter that is run as a state-variable filter, whose coefficients can be interpolated without
// instability. There are two ways of turning it. Sounds from before 1.1.3 (Patch::sound 1) keep the first: matched poles and a numerator fitted at DC, Nyquist
// and the band. It is good for boosts, but up to 22 dB off for wide, deep cuts above 5 kHz. All others use fitted(), which follows the analog curve to 0.5 dB.
#include "DriveUtil.h"
#include <complex>

namespace ichor {
namespace {
using namespace drv;

enum Kind : int { LowShelf, HighShelf, Peak, LowCut, HighCut };
bool isCut(Kind k) { return k == LowCut || k == HighCut; }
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

// The digital |H|^2 is a ratio of two quadratics in sin^2(w/2), the analog one a ratio of two quadratics in w^2. The first is fitted to the second by least squares of the
// relative error, from well below the band to 18.5 kHz. Any such ratio that stays positive is the square of exactly one minimum-phase filter.
// Worked out for our own Styx (Source/dsp/Eq.cpp, fit()) and taken over from there, without its notch and band-pass.
struct Square { double c0 = 0, c1 = 0, c2 = 0; double at(double u) const { return c0 + u * (c1 + u * c2); } };      // u = sin^2(w/2) / sin^2(band/2)
SvfMix fitted(Kind kind, double hz, double db, double q01, double sr) {
    const double pi = 3.14159265358979323846, w = 2 * pi * std::clamp(hz, 5.0, 0.47 * sr) / sr, Q = qFor(kind, q01);
    // Boost and cut are reciprocal: fit the one with the narrower poles and turn it over for the other.
    const bool cut = isCut(kind), flip = kind == Peak || kind == LowShelf ? db < 0 : kind == HighShelf && db > 0;
    const double A = std::pow(10.0, (flip ? -db : db) / 40), sq = std::sqrt(A);
    double n2 = 0, n1 = 0, n0 = 0, d1 = 1 / Q, d0 = 1;           // H(s) = (n2 s^2 + n1 s + n0) / (s^2 + d1 s + d0), s normalised to the band
    switch (kind) {
        case LowShelf:  n2 = 1; n1 = sq / Q; n0 = A; d1 = 1 / (sq * Q); d0 = 1 / A; break;
        case HighShelf: n2 = A * A; n1 = A * sq / Q; n0 = A; d1 = sq / Q; d0 = A; break;
        case Peak:      n2 = 1; n1 = A / Q; n0 = 1; d1 = 1 / (A * Q); break;
        case LowCut:    n2 = 1; break;
        case HighCut:   n0 = 1; break;
    }
    const auto analog = [&](double x) { const double x2 = x * x, re = n0 - n2 * x2, rd = d0 - x2; return (re * re + n1 * n1 * x2) / (rd * rd + d1 * d1 * x2); };
    const double sb = std::sin(0.5 * w), s = sb * sb, n = 1 / s;

    // Start: poles where impulse invariance puts them, a numerator through DC, the band and Nyquist.
    const double w0 = w * std::sqrt(d0), z = 0.5 * d1 * w, disc = w0 * w0 - z * z, r = std::exp(-z);
    const double a1 = disc >= 0 ? -2 * r * std::cos(std::sqrt(disc)) : -(std::exp(-z + std::sqrt(-disc)) + std::exp(-z - std::sqrt(-disc))), a2 = r * r;
    const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), dc = analog(0);
    Square den { 1, (A1 - A0 - 16 * a2) / A0 * s, 16 * a2 / A0 * s * s }, num { dc, 0, 0 };
    {
        const double hb = analog(1) * den.at(1), hn = analog(pi / w) * den.at(n);
        if (kind == LowCut) num.c2 = hb; else { num.c2 = ((hn - dc) / n - (hb - dc)) / (n - 1); num.c1 = hb - dc - num.c2; }
    }
    constexpr int kPoints = 18;
    double u[kPoints], h[kPoints], trust[kPoints];
    const double top = 2 * pi * std::min(0.42 * sr, 22000.0) / sr, low = std::min(w, top) / 6, ratio = std::pow(top / low, 1.0 / (kPoints - 3));
    double x = low;
    for (int i = 0; i < kPoints; ++i) {
        const double at = i == kPoints - 1 ? pi : i == kPoints - 2 ? w : x, y = std::sin(0.5 * at);
        x *= ratio;
        u[i] = y * y / s; h[i] = analog(at / w);
        trust[i] = i == kPoints - 1 ? 0.03 : w > top && i == kPoints - 2 ? 0.1 : 1.0;
        if (cut) trust[i] *= h[i] / (h[i] + 1e-4);               // what a cut has taken away 40 dB down need not be exact
        h[i] = std::max(h[i], 1e-9);
    }
    // The unknowns: one or two of the numerator (at DC it is exact), two of the denominator.
    const int nn = kind == LowCut ? 1 : 2, size = nn + 2;
    for (int round = 0, tries = 0; round < 3 && tries < 6; ++round, ++tries) {
        double M[4][4] {}, rhs[4] {}, was[4] {}, now[4] {};
        for (int i = 0; i < kPoints; ++i) {
            const double ui = u[i], v = trust[i] / (h[i] * std::max(den.at(ui), 1e-300)), want = (h[i] - dc) * v;
            double c[4]; int k = 0;
            if (nn == 2) c[k++] = ui * v;
            c[k++] = ui * ui * v; c[k++] = -h[i] * ui * v; c[k++] = -h[i] * ui * ui * v;
            for (int a = 0; a < size; ++a) { for (int b = 0; b <= a; ++b) M[a][b] += c[a] * c[b]; rhs[a] += c[a] * want; }
        }
        if (nn == 1) was[0] = num.c2; else { was[0] = num.c1; was[1] = num.c2; }
        was[nn] = den.c1; was[nn + 1] = den.c2;
        // A little pull towards what we have: some curves are of lower order (Q 0.5), and then the solution is not unique.
        for (int a = 0; a < size; ++a) { const double pull = 1e-7 * M[a][a] + 1e-300; rhs[a] += pull * was[a]; M[a][a] += pull; }
        for (int a = 0; a < size; ++a) for (int b = 0; b <= a; ++b) {                       // Cholesky
            double sum = M[a][b]; for (int c = 0; c < b; ++c) sum -= M[a][c] * M[b][c];
            M[a][b] = a == b ? std::sqrt(std::max(sum, 1e-300)) : sum / M[b][b];
        }
        for (int a = 0; a < size; ++a) { double sum = rhs[a]; for (int c = 0; c < a; ++c) sum -= M[a][c] * now[c]; now[a] = sum / M[a][a]; }
        for (int a = size - 1; a >= 0; --a) { double sum = now[a]; for (int c = a + 1; c < size; ++c) sum -= M[c][a] * now[c]; now[a] = sum / M[a][a]; }
        const Square den2 { 1, now[nn], now[nn + 1] }, num2 = nn == 1 ? Square { 0, 0, now[0] } : Square { dc, now[0], now[1] };
        const auto positive = [&](const Square& t) {             // from DC to Nyquist, or it is no filter
            const double end = t.at(n); if (! (t.c0 >= 0 && end >= 0)) return false;
            const double mean = 0.5 * (std::sqrt(t.c0) + std::sqrt(end)); return mean * mean - 0.25 * t.c2 * n * n >= 0;
        };
        if (! positive(den2) || ! (den2.at(n) > 0) || ! (nn == 1 ? now[0] > 0 : positive(num2))) { trust[kPoints - 1] *= 6; --round; continue; }
        den = den2; num = num2;
    }

    // Straight to the state-variable form: H at DC, H at Nyquist, and the middle coefficient.
    const auto middle = [&](const Square& t) { const double mean = 0.5 * (std::sqrt(std::max(0.0, t.c0)) + std::sqrt(std::max(0.0, t.at(n)))); return std::sqrt(std::max(0.0, mean * mean - 0.25 * t.c2 * n * n)); };
    double nLow = std::sqrt(std::max(0.0, num.c0)), nHigh = std::sqrt(std::max(0.0, num.at(n))), nMid = middle(num), dLow = 1, dHigh = std::sqrt(den.at(n)), dMid = middle(den);
    if (flip) { std::swap(nLow, dLow); std::swap(nHigh, dHigh); std::swap(nMid, dMid); }
    const double g = std::sqrt(dLow / dHigh), k = 2 * dMid / (dHigh * g), high = nHigh / dHigh;
    return { (float) g, (float) k, (float) high, (float) (2 * nMid / (dHigh * g) - k * high), (float) (nLow / dLow - high) };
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
class Eq final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate; clock.prepare(sr, 0.004);
        for (auto& b : bands) b.fade.prepare(sr, 0.010);
        reset();
    }
    void reset() override { mix.reset(); clearWet(); active = false; }
    void setSound(int version) override { if (const bool f = version >= 2; f != fit) { fit = f; for (auto& b : bands) for (auto& s : b.sec) s.valid = false; } }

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
    bool active = false, fit = true;

    void clearWet() {
        for (auto& b : bands) {
            b.freq.reset(); b.gain.reset(); b.q.reset(); b.fading = false;
            for (auto& s : b.sec) { s.s.reset(); s.valid = false; }
        }
    }
    void runSection(Section& s, const Band& b, bool moving, float* L, float* R, int n) {
        if (! isCut(s.kind) && ! moving && b.gain.v == 0.f) { s.s.reset(); s.valid = false; return; }     // exactly flat
        SvfMix to = s.c;
        if (moving || ! s.valid) { const double hz = fastExp2(b.freq.v); to = fit ? fitted(s.kind, hz, b.gain.v, b.q.v, sr) : toSvf(design(s.kind, hz, b.gain.v, b.q.v, sr)); }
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

EqCurve::EqCurve(const float* p, double sampleRate, int sound) : sr(sampleRate), mix(std::clamp(p[P::EqMix], 0.f, 1.f)) {
    for (int b = 0; b < 3; ++b) {
        const Kind k = kindOf(b, p);
        const double gain = std::clamp(p[kBands[b].gain], -24.f, 24.f), f = std::clamp(p[kBands[b].freq], 20.f, 20000.f), q = std::clamp(p[kBands[b].q], 0.f, 1.f);
        if (! isCut(k) && gain == 0.0) continue;
        const SvfMix c = sound >= 2 ? fitted(k, f, gain, q, sr) : toSvf(design(k, f, gain, q, sr));
        bands[count++] = { c.g, c.k, c.m0, c.m1, c.m2 };
    }
}

float EqCurve::db(float hz) const {
    const double w = 6.283185307179586 * std::clamp((double) hz, 1.0, sr * 0.4999) / sr;
    const std::complex<double> s0(0, std::tan(0.5 * w));
    std::complex<double> h = 1.0;
    for (int b = 0; b < count; ++b) { const auto& c = bands[b]; const auto s = s0 / c.g; h *= c.m0 + (c.m1 * s + c.m2) / (s * s + c.k * s + 1.0); }
    return (float) (20.0 * std::log10(std::max(1e-6, std::abs(1.0 + mix * (h - 1.0)))));
}

} // namespace ichor
