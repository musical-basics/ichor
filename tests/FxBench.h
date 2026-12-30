// Shared by the tests of the Mouth and the Grinder: signals, spectra, loudness, clicks, allocation counting.
#pragma once
#include "dsp/fx/Fx.h"
#include <atomic>
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <vector>
using namespace ichor;

static std::atomic<long> allocations { 0 };
void* operator new(std::size_t n) { ++allocations; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("  FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const double PI = 3.14159265358979323846;
static const double kRates[] { 44100, 48000, 96000, 192000 };
using Vec = std::vector<float>;
struct Stereo { Vec l, r; };
using Values = std::vector<float>;                                   // PLAIN values of one unit
using Edit = std::function<void(size_t, Values&, Transport&)>;       // sample, values, transport

static Values defaults(int unit) { Values v; for (int i = 0; i < P::kFxCounts[unit]; ++i) v.push_back(paramDef(P::fx(unit, i)).def); v[P::FxOn] = 1; return v; }
static void run(FxUnit& fx, Stereo& s, Values p, int block = kCtl, const Edit& edit = {}) {
    Rng rng; rng.seed(5); Transport t;
    for (size_t i = 0; i < s.l.size();) {
        const int n = (int) std::min(s.l.size() - i, (size_t) (block > 0 ? block : 1 + (int) (rng.next() % (uint32_t) kCtl)));
        if (edit) edit(i, p, t);
        fx.process(&s.l[i], &s.r[i], n, p.data(), t);
        i += (size_t) n;
    }
}
static double db(double x) { return 20 * std::log10(std::max(x, 1e-15)); }
static double rms(const Vec& v, size_t a = 0, size_t b = SIZE_MAX) { b = std::min(b, v.size()); double e = 0; for (size_t i = a; i < b; ++i) e += (double) v[i] * v[i]; return std::sqrt(e / (double) std::max<size_t>(1, b - a)); }
static double peak(const Vec& v, size_t a = 0) { double m = 0; for (size_t i = a; i < v.size(); ++i) m = std::max(m, (double) std::abs(v[i])); return m; }
static Vec saw(double hz, double sr, size_t n, float amp = 0.35f, double top = 16000) {
    std::vector<double> v(n);
    for (int h = 1; h * hz < std::min(top, sr * 0.45); ++h) {
        const std::complex<double> turn = std::polar(1.0, 2 * PI * h * hz / sr); std::complex<double> z = std::polar((double) amp / h, 0.0);
        for (size_t i = 0; i < n; ++i) { v[i] += z.imag(); z *= turn; }
    }
    return Vec(v.begin(), v.end());
}
static Vec sine(double hz, double sr, size_t n, float amp = 0.5f) { Vec v(n); for (size_t i = 0; i < n; ++i) v[i] = amp * (float) std::sin(2 * PI * std::fmod(hz * (double) i / sr, 1.0)); return v; }
static double part(const Vec& v, double hz, double sr, size_t a, size_t n) {        // amplitude of one partial, Hann window
    std::complex<double> s = 0; for (size_t i = 0; i < n; ++i) s += (double) v[a + i] * (1 - std::cos(2 * PI * (double) i / (double) n)) * std::polar(1.0, -2 * PI * hz * (double) i / sr);
    return 2 * std::abs(s) / (double) n;
}
// Loudness with the K curve of BS.1770, LUFS of two equal channels.
static double loudness(const Vec& v, double sr, size_t from) {
    auto biquad = [](std::vector<double>& x, double b0, double b1, double b2, double a1, double a2) { double p = 0, q = 0; for (auto& y : x) { const double in = y; y = b0 * in + p; p = b1 * in - a1 * y + q; q = b2 * in - a2 * y; } };
    std::vector<double> x(v.begin(), v.end());
    { const double f = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196, k = std::tan(PI * f / sr), vh = std::pow(10, g / 20), vb = std::pow(vh, 0.4996667741545416), a0 = 1 + k / q + k * k;
      biquad(x, (vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0); }
    { const double f = 38.13547087602444, q = 0.5003270373238773, k = std::tan(PI * f / sr), a0 = 1 + k / q + k * k; biquad(x, 1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0); }
    double e = 0; for (size_t i = from; i < x.size(); ++i) e += x[i] * x[i];
    return -0.691 + 10 * std::log10(2 * e / (double) (x.size() - from) + 1e-20);
}
// Loudest millisecond above `cut` Hz, dBFS.
static double clickLevel(const Vec& v, double sr, double cut, size_t from) {
    std::vector<double> x(v.begin(), v.end()); const double g = std::tan(PI * cut / sr);
    for (double q : { 0.5098, 0.6013, 0.9, 2.5629 }) {
        double s1 = 0, s2 = 0; const double k = 1 / q, h = 1 / (1 + g * (g + k));
        for (auto& y : x) { const double hp = (y - (g + k) * s1 - s2) * h, bp = g * hp + s1, lp = g * bp + s2; s1 = g * hp + bp; s2 = g * bp + lp; y = hp; }
    }
    const size_t w = (size_t) (sr * 0.001); double top = 0;
    for (size_t i = from; i + w < x.size(); i += w) { double e = 0; for (size_t k = 0; k < w; ++k) e += x[i + k] * x[i + k]; top = std::max(top, std::sqrt(e / (double) w)); }
    return db(top);
}
// Noise, silence, huge and broken input under parameters that jump about: nothing but finite numbers, no allocation, and the same for every block size.
static void abuse(const std::function<std::unique_ptr<FxUnit>()>& make, int unit, double limit) {
    for (double sr : kRates) {
        auto fx = make(); fx->prepare(sr); Rng r; r.seed(77); double top = 0; bool finite = true;
        const long before = allocations.load();
        for (int b = 0; b < 9000; ++b) {
            float L[kCtl], R[kCtl], v[64]; const int n = 1 + (int) (r.next() % (uint32_t) kCtl); Transport t; t.ppq = b * 0.01; t.playing = b % 3 == 0; t.hits.fill(b / 40); t.sinceHit = (b % 40) * 0.02;
            const bool wild = b % 1500 > 1400;         // what rings on after these is not counted
            for (int i = 0; i < n; ++i) { L[i] = r.bi() * (wild ? 1e6f : 0.7f); R[i] = b % 700 < 200 ? 0.f : r.bi() * 0.7f; }
            if (wild && b % 7 == 0) { L[0] = NAN; R[n - 1] = INFINITY; }
            for (int i = 0; i < P::kFxCounts[unit]; ++i) { const float u = r.uni(); v[i] = toPlain(P::fx(unit, i), u < 0.2f ? 0.f : (u > 0.8f ? 1.f : r.uni())); }
            v[0] = 1;
            fx->process(L, R, n, v, t);
            for (int i = 0; i < n; ++i) { finite &= std::isfinite(L[i]) && std::isfinite(R[i]); if (b % 1500 > 100 && ! wild) top = std::max({ top, (double) std::abs(L[i]), (double) std::abs(R[i]) }); }
        }
        CHECK(finite, "not finite at %.0f", sr); CHECK(top < limit, "peak %.1f at %.0f", top, sr); CHECK(allocations.load() == before, "%ld allocations", allocations.load() - before);
        std::printf("  %6.0f Hz: 9000 random blocks, largest value %.1f\n", sr, top);
    }
}
static double cost(const std::function<std::unique_ptr<FxUnit>()>& make, const Values& p) {        // % of one core at 48 kHz
    auto fx = make(); fx->prepare(48000); Stereo s; s.l = saw(87.3, 48000, 480000); s.r = s.l;
    const auto a = std::chrono::steady_clock::now(); run(*fx, s, p); return 100 * std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count() / 10;
}
