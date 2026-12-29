// Disperser: measures flatness, group delay against the analogue formula, energy, level under fast sweeps, clicks, the
// alignment of dry and wet, sample-rate independence, tails, allocation and cost.
#include "dsp/fx/Fx.h"
#include <atomic>
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <string>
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
using Spectrum = std::vector<std::complex<double>>;
struct Stereo { Vec l, r; };
struct Set { float freq = 150, amount = 0.3f, pinch = 0.3f, mix = 1; };
using Edit = std::function<void(size_t, Set&)>;

static void run(FxUnit& fx, Stereo& s, Set p, int block = kCtl, const Edit& edit = {}) {
    Rng rng; rng.seed(5); const Transport t;
    for (size_t i = 0; i < s.l.size();) {
        const int n = (int) std::min(s.l.size() - i, (size_t) (block > 0 ? block : 1 + (int) (rng.next() % (uint32_t) kCtl)));
        if (edit) edit(i, p);
        const float v[P::kDisCount] { 1, p.mix, p.freq, p.amount, p.pinch };
        fx.process(&s.l[i], &s.r[i], n, v, t);
        i += (size_t) n;
    }
}
static Stereo render(Stereo s, Set p, double sr, int block = kCtl, const Edit& edit = {}) { auto fx = makeDisperser(); fx->prepare(sr); run(*fx, s, p, block, edit); return s; }
static Vec renderMono(const Vec& x, Set p, double sr, int block = kCtl, const Edit& edit = {}) { return render({ x, x }, p, sr, block, edit).l; }

static double db(double x) { return 20 * std::log10(std::max(x, 1e-15)); }
static double rms(const Vec& v, size_t a = 0, size_t b = SIZE_MAX) { b = std::min(b, v.size()); double e = 0; for (size_t i = a; i < b; ++i) e += (double) v[i] * v[i]; return std::sqrt(e / (double) std::max<size_t>(1, b - a)); }
static Vec sine(double hz, double sr, size_t n, float amp = 0.5f) { Vec v(n); for (size_t i = 0; i < n; ++i) v[i] = amp * (float) std::sin(2 * PI * std::fmod(hz * (double) i / sr, 1.0)); return v; }
static Vec saw(double hz, double sr, size_t n, double top = 16000) {
    std::vector<double> v(n);
    for (int h = 1; h * hz < std::min(top, sr * 0.45); ++h) {
        const std::complex<double> turn = std::polar(1.0, 2 * PI * h * hz / sr); std::complex<double> z = std::polar(0.35 / h, 0.0);
        for (size_t i = 0; i < n; ++i) { v[i] += z.imag(); z *= turn; }
    }
    return Vec(v.begin(), v.end());
}
static void fft(Spectrum& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        Spectrum w(len / 2); for (size_t k = 0; k < len / 2; ++k) w[k] = std::polar(1.0, -2 * PI * (double) k / (double) len);
        for (size_t i = 0; i < n; i += len) for (size_t k = 0; k < len / 2; ++k) { const auto u = a[i + k], x = a[i + k + len / 2] * w[k]; a[i + k] = u + x; a[i + k + len / 2] = u - x; }
    }
}
static Vec impulse(Set p, double sr, size_t n) { Vec x(n); x[0] = 1; return renderMono(x, p, sr); }

// The definition the unit is measured against: 128 * AMOUNT^2 analogue all-pass sections, rounded, with Q = 0.35 * 2^(4.5 PINCH).
static double sections(float amount) { return std::floor(128.0 * amount * amount + 0.5); }
static float amountFor(double count) { return (float) std::sqrt(count / 128); }
static double sectionDelay(double f, double f0, double q) { const double w = 2 * PI * f, w0 = 2 * PI * f0, b = w0 / q; return 2 * b * (w0 * w0 + w * w) / ((w0 * w0 - w * w) * (w0 * w0 - w * w) + b * b * w * w); }
static double theory(double f, const Set& p) { return sections(p.amount) * sectionDelay(f, p.freq, 0.35 * std::exp2(4.5 * p.pinch)); }
static double phase(double f, const Set& p) { const double r = f / p.freq, q = 0.35 * std::exp2(4.5 * p.pinch); return -sections(p.amount) * 2 * std::atan2(r / q, 1 - r * r); }
struct Response { Spectrum h, d; double sr; size_t n; double delay(double f) const { const auto k = (size_t) std::lround(f * (double) n / sr); return (d[k] / h[k]).real() / sr; } double at(size_t k) const { return (double) k * sr / (double) n; } };
static Response respond(const Set& p, double sr, size_t n) {
    const Vec y = impulse(p, sr, n); Response r { Spectrum(n), Spectrum(n), sr, n };
    for (size_t i = 0; i < n; ++i) { r.h[i] = y[i]; r.d[i] = (double) i * y[i]; }
    fft(r.h); fft(r.d); return r;
}
static double clickLevel(const Vec& v, double sr, double cut, size_t from) {        // loudest millisecond above `cut`
    std::vector<double> x(v.begin(), v.end()); const double g = std::tan(PI * cut / sr);
    for (double q : { 0.5098, 0.6013, 0.9, 2.5629 }) {
        double s1 = 0, s2 = 0; const double k = 1 / q, h = 1 / (1 + g * (g + k));
        for (auto& y : x) { const double hp = (y - (g + k) * s1 - s2) * h, bp = g * hp + s1, lp = g * bp + s2; s1 = g * hp + bp; s2 = g * bp + lp; y = hp; }
    }
    const size_t w = (size_t) (sr * 0.001); double top = 0;
    for (size_t i = from; i + w < x.size(); i += w) { double e = 0; for (size_t k = 0; k < w; ++k) e += x[i + k] * x[i + k]; top = std::max(top, std::sqrt(e / (double) w)); }
    return db(top);
}

// ---------------------------------------------------------------------------------------------------------------
static void testFlatAndDelay() {
    std::printf("Magnitude and group delay (FREQ / sections / PINCH: measured delay in ms, analogue formula in brackets)\n");
    const Set sets[] { {}, { 150, amountFor(5), 0.3f }, { 150, amountFor(64), 0.3f }, { 150, 1, 0.3f }, { 60, amountFor(20), 0 }, { 172, amountFor(8), 0.8f }, { 1000, 1, 0.5f }, { 3000, amountFor(32), 1 }, { 8000, 0.7f, 0.6f }, { 20, amountFor(3), 0.3f } };
    double flat = 0, off = 0;
    for (const auto& p : sets) {
        std::printf("  %5.0f Hz / %3.0f / %.1f ", p.freq, sections(p.amount), p.pinch);
        double worst = 0;
        for (double sr : kRates) {
            const Response r = respond(p, sr, (size_t) 1 << (sr < 50000 ? 18 : (sr < 100000 ? 19 : 20)));
            double dev = 0; for (size_t k = 1; r.at(k) < 0.45 * sr; ++k) if (r.at(k) >= 20) dev = std::max(dev, std::abs(db(std::abs(r.h[k]))));
            flat = std::max(flat, dev); CHECK(dev < 0.1, "not flat at %.0f: %.3f dB", sr, dev);
            const double at = p.freq, got = r.delay(at); std::printf(" %.3f", got * 1000);
            for (double f : { at / 3, at * 0.8, at, at * 1.5 }) if (f > 15) {
                const double want = theory((double) std::lround(f * (double) r.n / sr) * sr / (double) r.n, p), err = std::abs(r.delay(f) / want - 1); worst = std::max(worst, err);
                if (p.freq <= 3000) CHECK(err < 0.05, "delay at %.0f Hz, rate %.0f: %.3f ms, formula %.3f ms", f, sr, r.delay(f) * 1000, want * 1000);
            }
            const double err = std::abs(got / theory((double) std::lround(at * (double) r.n / sr) * sr / (double) r.n, p) - 1); off = std::max(off, err);
            CHECK(err < 0.01, "delay at FREQ, rate %.0f: %.3f ms", sr, got * 1000);
        }
        std::printf("  (%.3f)  worst error around FREQ %.1f %%\n", theory(p.freq, p) * 1000, worst * 100);
    }
    std::printf("  largest deviation from flat %.4f dB, largest delay error at FREQ %.2f %%\n", flat, off * 100);
}

static void testEnergy() {
    // Fixed FREQ, PINCH thrown about: the output may never have given out more energy than has gone in, not even for a moment.
    const double sr = 48000; double worst = -1e9, kept = 1e9; Rng r;
    for (uint32_t seed = 1; seed <= 6; ++seed) {
        r.seed(seed); Vec x(96000); for (size_t i = 0; i < 48000; ++i) x[i] = r.bi();
        const Set p { 40.f * std::exp2(r.uni() * 6), 0.2f + 0.8f * r.uni(), 0.5f };
        const Vec y = renderMono(x, p, sr, -1, [&](size_t, Set& q) { if (r.uni() < 0.1f) q.pinch = r.uni(); });
        double in = 0, all = 0; for (size_t i = 0; i < x.size(); ++i) { in += (double) x[i] * x[i]; all += (double) y[i] * y[i]; if (i > 200) worst = std::max(worst, 10 * std::log10(all / in)); }
        Vec z(480000); std::copy(x.begin(), x.begin() + 48000, z.begin()); const Vec still = renderMono(z, { p.freq, 0.6f, 0.3f }, sr);
        kept = std::min(kept, db(rms(still) / rms(z)));
    }
    std::printf("Energy: running output never above input: %+.4f dB. At rest all of it comes back out: %+.4f dB\n", worst, kept);
    CHECK(worst < 1e-3, "energy gain %.4f dB", worst); CHECK(kept > -0.01, "energy lost at rest");
}

static float lfo(size_t i, double sr, double hz, int shape) { const double x = std::fmod(hz * (double) i / sr, 1.0); return (float) (shape == 0 ? 0.5 - 0.5 * std::cos(2 * PI * x) : (shape == 1 ? x : (x < 0.5 ? 1.0 : 0.0))); }

static void testSweeps() {
    std::printf("43 Hz saw, LFO 1/32 at 150 bpm (20 Hz): level of single cycles against the input, peak against the input's\n");
    const double sr = 48000; const size_t cycle = 1116; const Vec x = saw(sr / (double) cycle, sr, 96000); double inPeak = 0; for (float v : x) inPeak = std::max(inPeak, (double) std::abs(v));
    struct Row { const char* name; Edit edit; double most, least, peak; };
    static const char* shapes[] { "sine", "ramp", "steps" };
    for (int shape = 0; shape < 3; ++shape) {
        const Row rows[] {
            { "FREQ 40..1280", [&](size_t i, Set& p) { p.freq = 40 * std::exp2(5 * lfo(i, sr, 20, shape)); }, 7, -10, 9 },
            { "FREQ 40..1280, 32 sect.", [&](size_t i, Set& p) { p.amount = 0.5f; p.freq = 40 * std::exp2(5 * lfo(i, sr, 20, shape)); }, 8, -10, 9 },
            { "FREQ down, 128 sect.", [&](size_t i, Set& p) { p.amount = 1; p.freq = 40 * std::exp2(5 * (1 - lfo(i, sr, 20, shape))); }, 8.5, -12, 9 },
            { "AMOUNT 0..0.7", [&](size_t i, Set& p) { p.amount = 0.7f * lfo(i, sr, 20, shape); }, 1.5, -4, 9 },
            { "AMOUNT 0.1..0.35", [&](size_t i, Set& p) { p.amount = 0.1f + 0.25f * lfo(i, sr, 20, shape); }, 5, -8.5, 9 },
            { "PINCH 0..1", [&](size_t i, Set& p) { p.pinch = lfo(i, sr, 20, shape); }, 3, -6, 7 },
            { "all three", [&](size_t i, Set& p) { p.freq = 40 * std::exp2(5 * lfo(i, sr, 20, shape)); p.amount = 0.7f * lfo(i, sr, 7, shape); p.pinch = lfo(i, sr, 13, shape); }, 8, -13, 13 } };
        for (const auto& row : rows) {
            const Vec y = renderMono(x, {}, sr, kCtl, row.edit); double top = -99, low = 99, peak = 0;
            for (size_t i = 24000; i + cycle < y.size(); i += 93) { const double e = db(rms(y, i, i + cycle) / rms(x, i, i + cycle)); top = std::max(top, e); low = std::min(low, e); }
            for (size_t i = 24000; i < y.size(); ++i) peak = std::max(peak, (double) std::abs(y[i]));
            std::printf("  %-5s %-24s cycles %+5.1f .. %+5.1f dB, mean %+5.1f, peak %+5.1f dB\n", shapes[shape], row.name, low, top, db(rms(y, 24000) / rms(x, 24000)), db(peak / inPeak));
            CHECK(top < row.most && low > row.least, "%s: level leaves its range", row.name); CHECK(db(peak / inPeak) < row.peak, "%s: peak", row.name);
        }
    }
}

static void testSlowSweep() {
    // AMOUNT in slow motion: how far a steady tone drops, over one of its cycles, while sections are crossed one by one.
    const double sr = 48000; std::printf("Slow AMOUNT sweep, 20 sections per second, lowest cycle of a tone:");
    for (double hz : { 60.0, 100.0, 150.0, 300.0 }) {
        const Vec x = sine(hz, sr, 192000), y = renderMono(x, {}, sr, kCtl, [&](size_t i, Set& p) { p.amount = amountFor(10 + 20 * (double) i / sr); });
        const size_t w = (size_t) (sr / hz); double low = 99, top = -99; for (size_t i = 24000; i + w < y.size(); i += 64) { const double e = db(rms(y, i, i + w) / rms(x, i, i + w)); low = std::min(low, e); top = std::max(top, e); }
        std::printf("  %.0f Hz %+.1f dB", hz, low); CHECK(low > -6 && top < 1.5, "tone level jumps while AMOUNT moves (%.1f .. %.1f dB)", low, top);
    }
    std::printf("\n");
}

static void testClicks() {
    std::printf("Clicks: loudest millisecond above 5 kHz from a pure tone at -9 dB\n");
    const double sr = 48000; const size_t n = 192000;
    struct Row { const char* name; double tone; Set p; Edit edit; double limit; };
    auto jump = [](size_t i) { return ((i / 9600) & 1) != 0; };
    const Row rows[] {
        { "AMOUNT 0 to 1 in 4 s (128 crossings)", 100, {}, [&](size_t i, Set& p) { p.amount = (float) i / 192000; }, -75 },
        { "the same, tone at FREQ", 150, {}, [&](size_t i, Set& p) { p.amount = (float) i / 192000; }, -75 },
        { "the same, PINCH 1", 150, { 150, 0, 1 }, [&](size_t i, Set& p) { p.amount = (float) i / 192000; }, -75 },
        { "AMOUNT to and fro over one crossing", 150, {}, [&](size_t i, Set& p) { p.amount = amountFor(12.5 + 0.8 * lfo(i, sr, 20, 0) - 0.4); }, -75 },
        { "AMOUNT LFO 20 Hz", 150, {}, [&](size_t i, Set& p) { p.amount = lfo(i, sr, 20, 0); }, -50 },
        { "FREQ LFO 20 Hz, 5 octaves", 100, {}, [&](size_t i, Set& p) { p.freq = 40 * std::exp2(5 * lfo(i, sr, 20, 0)); }, -80 },
        { "AMOUNT jumps 0 / 1", 100, {}, [&](size_t i, Set& p) { p.amount = jump(i) ? 1.f : 0.f; }, -50 },
        { "PINCH jumps 0 / 1", 100, {}, [&](size_t i, Set& p) { p.pinch = jump(i) ? 1.f : 0.f; }, -50 },
        { "FREQ jumps 60 / 960", 100, {}, [&](size_t i, Set& p) { p.freq = jump(i) ? 960.f : 60.f; }, -50 },
        { "MIX jumps 0 / 1", 100, {}, [&](size_t i, Set& p) { p.mix = jump(i) ? 1.f : 0.f; }, -50 } };
    for (const auto& r : rows) {
        const double c = clickLevel(renderMono(sine(r.tone, sr, n), r.p, sr, kCtl, r.edit), sr, 5000, 4800);
        std::printf("  %-38s %.1f dB\n", r.name, c); CHECK(c < r.limit, "%s clicks", r.name);
    }
}

static void testMix() {
    const double sr = 48000; Rng r; r.seed(3); Vec a(48000), b(48000); for (float& v : a) v = r.bi(); for (float& v : b) v = r.bi();
    const auto o = render({ a, b }, { 150, 1, 1, 0 }, sr, -1, [&](size_t, Set& p) { p.freq = 20 * std::exp2(10 * r.uni()); p.amount = r.uni(); p.pinch = r.uni(); });
    CHECK(o.l == a && o.r == b, "MIX 0 is not bit-identical");
    const auto z = render({ a, b }, { 150, 0, 0.3f, 1 }, sr); CHECK(z.l == a && z.r == b, "AMOUNT 0 is not transparent");
    std::printf("MIX 0.5: notches\n");
    for (int n : { 1, 5, 8, 16 }) for (double rate : { 44100.0, 192000.0 }) {
        const Set p { 150, amountFor(n), 0.3f, 0.5f }; const Response h = respond(p, rate, (size_t) 1 << (rate < 50000 ? 18 : 20));
        int count = 0; std::string where; double top = -99, high = 0, wrong = 0;
        for (size_t k = 2; h.at(k) < 20000; ++k) {
            const double m = std::abs(h.h[k]); top = std::max(top, db(m)); if (h.at(k) > 15000) high = std::max(high, std::abs(db(m)));
            if (h.at(k) >= 20 && h.at(k) < 5000 && rate > 100000) wrong = std::max(wrong, std::abs(m - std::abs(0.5 + 0.5 * std::polar(1.0, phase(h.at(k), p)))));
            if (m < std::abs(h.h[k - 1]) && m <= std::abs(h.h[k + 1]) && db(m) < -20) { ++count; if (count <= 16) where += " " + std::to_string((int) std::lround(h.at(k))); }
        }
        if (rate < 50000) std::printf("  %2d sections: %d notches at%s Hz, loudest point %+.2f dB, 15 to 20 kHz within %.3f dB of dry\n", n, count, where.c_str(), top, high);
        CHECK(count == n, "%d sections give %d notches at %.0f", n, count, rate); CHECK(high < 0.2 && top < 0.01 && wrong < 0.01, "dry and wet are not aligned (%.2f dB, %.3f from the formula)", high, wrong);
    }
    const Vec x = saw(43, sr, 96000); std::printf("  43 Hz saw, level over MIX 0.25 / 0.5 / 0.75 / 1:");
    for (float m : { 0.25f, 0.5f, 0.75f, 1.f }) { const double e = db(rms(renderMono(x, { 150, 0.3f, 0.3f, m }, sr), 48000) / rms(x, 48000)); std::printf(" %+.1f", e); CHECK(e < 0.1 && e > -4, "level over MIX"); }
    std::printf(" dB\n");
}

static void testRates() {
    // The same moving patch at 48 kHz and at 192 kHz, compared at the moments both have in common. Parameters change at the same times.
    const Vec x1 = saw(43, 48000, 48000, 3000), x4 = saw(43, 192000, 192000, 3000);
    auto move = [](double t, Set& p) { p.freq = (float) (80 * std::exp2(3 * (0.5 - 0.5 * std::cos(2 * PI * 5 * t)))); p.amount = (float) (0.3 + 0.2 * std::sin(2 * PI * 3 * t)); };
    const Vec y1 = renderMono(x1, {}, 48000, 8, [&](size_t i, Set& p) { move((double) i / 48000, p); }), y4 = renderMono(x4, {}, 192000, 32, [&](size_t i, Set& p) { move((double) i / 192000, p); });
    Vec d(y1.size()); for (size_t i = 0; i < d.size(); ++i) d[i] = y1[i] - y4[i * 4];
    const double e = db(rms(d) / rms(y1)); std::printf("Same moving patch at 48 and 192 kHz differs by %.1f dB\n", e); CHECK(e < -30, "sound depends on the sample rate");
    const Vec x = saw(43, 48000, 48000); std::printf("Call size 1 and random against 32:");
    const Vec whole = renderMono(x, {}, 48000);
    for (int block : { 1, -1 }) { const Vec y = renderMono(x, {}, 48000, block); Vec q(y.size()); for (size_t i = 0; i < q.size(); ++i) q[i] = y[i] - whole[i]; const double c = db(rms(q) / rms(y)); std::printf(" %.0f dB", c); CHECK(c < -100, "depends on the call size"); }
    // The same with everything moving. Parameters change every 32 samples in all renders, only the calls are cut differently.
    const Edit busy = [](size_t i, Set& p) { const double t = (double) (i / 32) * 32 / 48000; p.freq = (float) (80 * std::exp2(3 * (0.5 - 0.5 * std::cos(2 * PI * 9 * t)))); p.amount = (float) (0.3 + 0.2 * std::sin(2 * PI * 7 * t)); p.pinch = (float) (0.4 + 0.2 * std::sin(2 * PI * 5 * t)); };
    const Vec moving = renderMono(x, {}, 48000, 32, busy);
    for (int block : { 1, 8 }) { const Vec y = renderMono(x, {}, 48000, block, busy); Vec q(y.size()); for (size_t i = 0; i < q.size(); ++i) q[i] = y[i] - moving[i]; const double c = db(rms(q) / rms(y)); std::printf("  moving, size %d: %.0f dB", block, c); CHECK(c < -60, "a moving sound depends on the call size"); }
    std::printf("\n");
}

static void testStability() {
    double top = 0; bool ok = true, mono = true; long made = 0;
    for (double sr : kRates) for (uint32_t seed = 1; seed <= 10; ++seed) {
        Rng r; r.seed(seed * 911u); auto fx = makeDisperser(); fx->prepare(sr); float v[P::kDisCount] { 1, 1, 150, 0.3f, 0.3f }, L[kCtl], R[kCtl]; const Transport t;
        auto pick = [&](int k) { const float u = r.uni(); return toPlain(P::fx(P::FxDisp, k), u < 0.2f ? 0.f : (u > 0.8f ? 1.f : r.uni())); };
        pick(P::DisFreq); const long before = allocations;       // the parameter table allocates once, on first use
        for (int b = 0; b < 8000; ++b) {
            const int n = 1 + (int) (r.next() % (uint32_t) kCtl); const bool same = seed & 1; const int kind = (b / 700) % 4;
            if (r.uni() < 0.3f) { const int k = 1 + (int) (r.next() % 4u); v[k] = pick(k); }
            for (int i = 0; i < n; ++i) { L[i] = kind == 0 ? 1.f : (kind == 1 ? 0.f : r.bi()); R[i] = same ? L[i] : r.bi(); }
            fx->process(L, R, n, v, t);
            for (int i = 0; i < n; ++i) { ok &= std::isfinite(L[i]) && std::isfinite(R[i]); top = std::max({ top, (double) std::abs(L[i]), (double) std::abs(R[i]) }); if (same) mono &= L[i] == R[i]; }
        }
        for (float bad : { NAN, INFINITY, -1e30f, 3e7f }) { for (int i = 0; i < 32; ++i) { L[i] = bad; R[i] = -bad; } v[P::FxMix] = 1; fx->process(L, R, 32, v, t); for (int i = 0; i < 32; ++i) ok &= std::isfinite(L[i]) && std::isfinite(R[i]); }
        v[P::DisFreq] = 100; v[P::DisAmount] = 0.6f; v[P::DisPinch] = 0.5f; float tail = 0;
        for (int b = 0; b < (int) (sr * 20 / 32); ++b) { for (int i = 0; i < 32; ++i) L[i] = R[i] = 0; fx->process(L, R, 32, v, t); if (b > (int) (sr * 19 / 32)) for (int i = 0; i < 32; ++i) tail = std::max({ tail, std::abs(L[i]), std::abs(R[i]) }); }
        CHECK(tail == 0, "does not come to rest at %.0f (%g)", sr, tail); made += allocations - before;
    }
    std::printf("Fuzz: finite %s, peak %.1f for inputs within +-1, mono stays mono %s, allocations while processing %ld\n", ok ? "yes" : "NO", top, mono ? "yes" : "NO", made);
    CHECK(ok, "not finite"); CHECK(top < 12, "peak"); CHECK(mono, "mono input gives a stereo output"); CHECK(made == 0, "allocates");

    const double sr = 48000; const Set p { 150, 1, 1 }; Vec zero(48000); const Vec q = renderMono(zero, p, sr); CHECK(rms(q) == 0, "silence does not stay silent");
    auto fx = makeDisperser(); fx->prepare(sr); Rng r; Stereo loud { Vec(48000), Vec(48000) }, quiet { zero, zero }; for (float& s : loud.l) s = r.bi(); loud.r = loud.l;
    run(*fx, loud, p); fx->reset(); run(*fx, quiet, p); CHECK(rms(quiet.l) == 0 && rms(quiet.r) == 0, "reset leaves a tail");
    std::printf("Tail after a one-second 43 Hz saw, until -80 dB:");
    for (const Set& s : { Set {}, Set { 150, amountFor(8), 0.8f }, Set { 150, amountFor(8), 0.3f }, Set { 150, 1, 0.3f }, Set { 60, 0.5f, 0.3f }, Set { 150, 1, 1 } }) {
        Vec x = saw(43, sr, 48000); x.resize(960000); const Vec y = renderMono(x, s, sr); size_t end = 0; for (size_t i = 0; i < y.size(); ++i) if (std::abs(y[i]) > 1e-4f) end = i;
        std::printf("  %.0f Hz/%.0f/%.1f %.2f s", s.freq, sections(s.amount), s.pinch, (double) (end - std::min<size_t>(end, 48000)) / sr); CHECK(end < 900000, "tail does not end");
    }
    std::printf("\n");
}

static void testTiming(bool strict) {
    std::printf("Cost at 48 kHz stereo, n = 32, ns per sample (%% of one core), still / everything moving\n ");
    double full = 0, half = 0;
    for (double n : { 0.0, 12.0, 32.0, 64.0, 128.0 }) {
        double cost[2];
        for (int moving = 0; moving < 2; ++moving) {
            auto fx = makeDisperser(); fx->prepare(48000); Stereo s { saw(43, 48000, 48000), Vec(48000) }; s.r = s.l; run(*fx, s, { 150, amountFor(n), 0.3f }); cost[moving] = 1e9;
            for (int rep = 0; rep < 8; ++rep) {
                const auto a = std::chrono::steady_clock::now();
                for (size_t i = 0; i < 48000; i += 32) { const float w = moving && (i & 32) ? 0.8f : 1.f, v[P::kDisCount] { 1, 0.7f * w, 150 * w, amountFor(n) * (moving ? 0.9f + 0.1f * w : 1), 0.3f * w }; fx->process(&s.l[i], &s.r[i], 32, v, {}); }
                cost[moving] = std::min(cost[moving], std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count() / 48000);
            }
        }
        std::printf("  %.0f sections %.0f / %.0f (%.2f %%)", n, cost[0], cost[1], cost[0] * 48000 / 1e7);
        CHECK(cost[0] * 48000 / 1e7 < (strict ? 1.5 : 6), "too slow"); if (n == 128) full = cost[0]; if (n == 64) half = cost[0];
    }
    std::printf("\n"); if (strict) CHECK(half < 0.75 * full, "cost does not follow AMOUNT");
}

int main(int argc, char** argv) {
    testFlatAndDelay(); testEnergy(); testSweeps(); testSlowSweep(); testClicks(); testMix(); testRates(); testStability();
    testTiming(argc > 1 && std::string(argv[1]) == "--strict-timing");        // default only catches gross regressions
    std::printf(fails ? "%d FAILURES\n" : "test_disperser: all passed\n", fails);
    return fails ? 1 : 0;
}
