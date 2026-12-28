// Delay and Reverb: timing, stability, decay accuracy, density, clicks, silence, speed.
// Usage: test_spacefx [-v]      (-v prints every measurement). Define SPACEFX_NO_TIMING for sanitizer builds.
#include "dsp/fx/Fx.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <functional>
#include <new>
#include <vector>
using namespace ichor;

static long allocations = 0;
void* operator new(std::size_t n) { ++allocations; if (void* q = std::malloc(n ? n : 1)) return q; throw std::bad_alloc(); }
void operator delete(void* q) noexcept { std::free(q); }
void operator delete(void* q, std::size_t) noexcept { std::free(q); }

static int fails = 0;
static bool verbose = false;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL line %d  ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
#define NOTE(...) do { if (verbose) { std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Vec = std::vector<float>;
struct Stereo {
    Vec l, r;
    explicit Stereo(size_t n) : l(n), r(n) {}
    size_t size() const { return l.size(); }
};
using Params = std::vector<float>;
using Tweak = std::function<void(size_t, Params&, Transport&)>;     // called before every block

enum Unit { D = P::FxDelay, R = P::FxReverb };
static const char* const kDelayMode[] { "Stereo", "Ping-Pong", "Cross", "Tape" };
static const char* const kType[] { "Plate", "Hall", "Room", "Shimmer" };

static Params defaults(int unit) {
    Params p;
    for (int i = 0; i < P::kFxCounts[unit]; ++i) p.push_back(paramDef(P::fx(unit, i)).def);
    p[0] = 1;
    return p;
}
static float plain(int unit, int i, float norm) { return toPlain(P::fx(unit, i), norm); }
static std::unique_ptr<FxUnit> make(int unit, double sr) { auto u = unit == D ? makeDelay() : makeReverb(); u->prepare(sr); return u; }
static void run(FxUnit& u, Stereo& x, Params p, Transport t = {}, const Tweak& f = {}, int block = kCtl) {
    for (size_t i = 0; i < x.size(); i += (size_t) block) {
        const int n = (int) std::min((size_t) block, x.size() - i);
        if (f) f(i, p, t);
        u.process(&x.l[i], &x.r[i], n, p.data(), t);
    }
}
static double dB(double x) { return 20 * std::log10(x + 1e-30); }
static double rms(const Vec& x, size_t a, size_t b) {
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / (double) (b - a));
}
static double peak(const Vec& x, size_t a, size_t b) { double m = 0; for (size_t i = a; i < b; ++i) m = std::max(m, (double) std::abs(x[i])); return m; }
static bool finite(const Stereo& x) { for (size_t i = 0; i < x.size(); ++i) if (! std::isfinite(x.l[i]) || ! std::isfinite(x.r[i])) return false; return true; }

static Vec biquad(const Vec& x, double f, double sr, double q, bool highpass, int passes) {
    Vec y = x;
    const double w = 2 * M_PI * f / sr, al = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + al;
    const double b0 = (highpass ? (1 + c) / 2 : al) / a0, b1 = highpass ? -(1 + c) / a0 : 0, b2 = highpass ? b0 : -b0;
    for (int k = 0; k < passes; ++k) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& v : y) {
            const double o = b0 * v + b1 * x1 + b2 * x2 + 2 * c / a0 * y1 - (1 - al) / a0 * y2;
            x2 = x1; x1 = v; y2 = y1; y1 = o; v = (float) o;
        }
    }
    return y;
}
static void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1)
        for (size_t k = 0; k < len / 2; ++k) {
            const auto w = std::polar(1.0, -2 * M_PI * (double) k / (double) len);
            for (size_t i = k; i < n; i += len) { const auto u = a[i], v = a[i + len / 2] * w; a[i] = u + v; a[i + len / 2] = u - v; }
        }
}
// RT60: Schroeder integral of an octave band, line fit from -5 to -35 dB, extrapolated to 60 dB. For a 0.1 s decay the
// band holds only about 20 independent values in that range, so single readings scatter by +-20% there.
static double rt60(const Stereo& x, double f, double sr) {
    const Vec a = biquad(x.l, f, sr, 1, false, 2), b = biquad(x.r, f, sr, 1, false, 2);
    std::vector<double> e(a.size() + 1);
    for (size_t i = a.size(); i-- > 0;) e[i] = e[i + 1] + (double) a[i] * a[i] + (double) b[i] * b[i];
    double sx = 0, sy = 0, sxx = 0, sxy = 0, m = 0;
    for (size_t i = 0; i < a.size(); i += 16) {
        const double d = 10 * std::log10(e[i] / e[0] + 1e-30), t = (double) i / sr;
        if (d > -5) continue;
        if (d < -35) break;
        sx += t; sy += d; sxx += t * t; sxy += t * d; ++m;
    }
    return -60 / ((m * sxy - sx * sy) / (m * sxx - sx * sx));
}
static Stereo impulse(FxUnit& u, const Params& p, size_t n, Transport t = {}) {
    Stereo x(n);
    x.l[0] = x.r[0] = 1;
    run(u, x, p, t);
    return x;
}
static Vec noise(size_t n, float a, uint32_t seed) { Rng g; g.seed(seed); Vec v(n); for (auto& s : v) s = a * g.bi(); return v; }

// ---------------------------------------------------------------------------------------------------------------- mix
static void testMix() {
    for (int unit : { (int) D, (int) R }) for (int mode = 0; mode < 4; ++mode) {
        auto u = make(unit, 48000);
        auto p = defaults(unit);
        p[1] = 0; p[2] = (float) mode;
        Stereo x(48000);
        x.l = noise(x.size(), 0.9f, 1); x.r = noise(x.size(), 0.9f, 2);
        const Stereo in = x;
        Rng g;
        run(*u, x, p, {}, [&](size_t, Params& q, Transport&) { const int i = 3 + (int) (g.next() % (uint32_t) (q.size() - 3)); q[(size_t) i] = plain(unit, i, g.uni()); });
        CHECK(x.l == in.l && x.r == in.r, "unit %d mode %d: MIX 0 is not the identity", unit, mode);
        // Dry gain: the first sample is the dry signal alone.
        for (float m : { 0.25f, 0.5f, 0.75f, 1.f }) {
            p = defaults(unit); p[1] = m; p[2] = (float) mode;
            u->reset();
            const auto y = impulse(*u, p, 32);
            const double want = m <= 0.5f ? 1 : std::cos(M_PI * (m - 0.5));
            CHECK(std::abs(y.l[0] - want) < 1e-5, "unit %d mode %d: dry gain at %.2f is %.4f", unit, mode, m, y.l[0]);
        }
    }
}

// -------------------------------------------------------------------------------------------------------------- delay
// First sample of the first echo. (Its peak can sit a sample later: HI CUT is a one-pole at 20 kHz even when "open".)
static size_t onset(const Vec& x) {
    for (size_t i = 1; i < x.size(); ++i) if (std::abs(x[i]) > 0.05f) return i;
    return 0;
}
static Params openDelay(int mode) {
    auto p = defaults(D);
    p[P::DelMix] = 1; p[P::DelMode] = (float) mode; p[P::DelLowCut] = 20; p[P::DelHighCut] = 20000; p[P::DelFeedback] = 0;
    return p;
}
static void testTiming() {
    for (double sr : { 44100., 48000., 96000. }) {
        auto u = make(D, sr);
        for (double bpm : { 93.7, 120., 174. }) for (int div : { 6, 9, 10, 11, 12, 15, 20 }) {
            auto p = openDelay(0);
            p[P::DelDivL] = (float) div; p[P::DelDivR] = (float) (div == 20 ? 6 : div + 1);
            u->reset();
            const auto y = impulse(*u, p, (size_t) (sr * 1.5), { bpm, 0, true });
            for (int c = 0; c < 2; ++c) {
                const long want = std::lround(divisionBeats((int) p[(size_t) (P::DelDivL + c)]) * 60. / bpm * sr);
                const long got = (long) onset(c ? y.r : y.l);
                CHECK(got == want, "sync %g Hz %g bpm div %d side %d: %ld, wanted %ld", sr, bpm, div, c, got, want);
            }
        }
        for (float sec : { 0.001f, 0.0123f, 0.25f, 0.777f }) for (int mode : { 0, 2, 3 }) {
            auto p = openDelay(mode);
            p[P::DelSync] = 0; p[P::DelTimeL] = p[P::DelTimeR] = sec;
            u->reset();
            const long got = (long) onset(impulse(*u, p, (size_t) (sr * 1.5)).l), want = std::lround(sec * sr);
            const long slack = mode == 3 ? 2 + (long) (0.0006 * sr) : 0;         // tape: wow moves the head
            CHECK(std::abs(got - want) <= slack, "free %g Hz %g s mode %d: %ld, wanted %ld", sr, sec, mode, got, want);
        }
    }
    // Too long to buffer: halved until it fits in 8 s. 8/1 at 120 bpm = 16 s -> 8 s; at 50 bpm = 38.4 s -> 4.8 s.
    auto u = make(D, 48000);
    for (auto [bpm, want] : { std::pair { 120., 8. }, { 50., 4.8 }, { 240., 8. }, { 241., 32 * 60 / 241. } }) {
        auto p = openDelay(0);
        p[P::DelDivL] = 0;
        u->reset();
        const auto y = impulse(*u, p, 48000 * 9, { bpm, 0, true });
        const size_t got = onset(y.l);
        CHECK(got == (size_t) std::lround(want * 48000), "8/1 at %g bpm: %g s, wanted %g", bpm, (double) got / 48000, want);
    }
}
static void testRouting() {
    auto u = make(D, 48000);
    Transport t { 120, 0, true };
    // Ping-pong: L 1/8, R 1/16, FEED 0.5. A left-only input still starts left and alternates strictly.
    auto p = openDelay(1);
    p[P::DelDivL] = 12; p[P::DelDivR] = 15; p[P::DelFeedback] = 0.5f;
    Stereo x(96000);
    for (size_t i = 0; i < 96; ++i) x.l[i] = (float) (std::sin(2 * M_PI * 1000 * (double) i / 48000) * std::sin(M_PI * (double) i / 96));
    const Stereo ping = x;
    const double unit = rms(x.l, 0, 200);
    run(*u, x, p, t);
    size_t at = 0;
    double level = std::sqrt(0.5);
    for (int k = 0; k < 6; ++k) {
        const bool right = k & 1;
        at += right ? 6000 : 12000;
        const double on = rms(right ? x.r : x.l, at, at + 200) / unit, off = rms(right ? x.l : x.r, at, at + 200) / unit;
        CHECK(std::abs(on / level - 1) < 0.03 && off < 1e-3 * on, "ping-pong echo %d: %.4f (wanted %.4f), other side %.5f", k, on, level, off);
        level *= 0.5;
    }
    // Cross: the left echo of a left-only input re-enters on the right.
    p[P::DelMode] = 2; p[P::DelDivR] = 9;
    u->reset();
    Stereo c = ping;
    run(*u, c, p, t);
    const double direct = rms(c.l, 12000, 12200) / unit, crossed = rms(c.r, 36000, 36200) / unit;
    CHECK(std::abs(direct - 1) < 0.03 && peak(c.r, 0, 35990) < 1e-3 && std::abs(crossed - 0.5) < 0.03, "cross routing %.3f %.3f", direct, crossed);
    // WIDTH 0 is mono.
    p[P::DelWidth] = 0;
    u->reset();
    Stereo w(48000);
    w.l = noise(w.size(), 0.5f, 5);
    run(*u, w, p, t);
    CHECK(w.l == w.r, "delay width 0 is not mono");
}
static void testFeedback() {
    for (int mode = 0; mode < 4; ++mode) for (double sr : { 48000., 96000. }) {
        auto u = make(D, sr);
        auto p = defaults(D);
        p[P::DelMix] = 1; p[P::DelMode] = (float) mode; p[P::DelFeedback] = 1;
        // Bounded: 60 s of continuous loud input.
        const auto s = (size_t) sr;
        Stereo x(60 * s);
        for (size_t i = 0; i < x.size(); ++i) x.l[i] = x.r[i] = 0.8f * (float) std::sin(2 * M_PI * 440 * (double) i / sr) + 0.2f * (float) std::sin(0.05 * (double) i);
        run(*u, x, p);
        const double top = std::max(peak(x.l, 0, x.size()), peak(x.r, 0, x.size()));
        CHECK(finite(x) && top < 4.5, "%s FEED 1 peak %.2f", kDelayMode[mode], top);
        // Sustains: a 1 kHz burst near the loop's centre is still there 60 s later.
        u->reset();
        Stereo y(60 * s);
        for (size_t i = 0; i < s / 4; ++i) y.l[i] = y.r[i] = 0.5f * (float) (std::sin(2 * M_PI * 1000 * (double) i / sr) * std::sin(4 * M_PI * (double) i / sr));
        run(*u, y, p);
        const auto level = [&](size_t a) { return std::hypot(rms(y.l, a, a + 2 * s), rms(y.r, a, a + 2 * s)); };
        const double start = level(s), end = level(58 * s);
        CHECK(dB(end / start) > -6 && dB(end / start) < 6, "%s FEED 1 after 60 s: %.1f dB", kDelayMode[mode], dB(end / start));
        NOTE("  %-9s %6g Hz  FEED 1: driven peak %.2f, burst after 60 s %+.1f dB", kDelayMode[mode], sr, top, dB(end / start));
    }
}
static void testDuck() {
    auto u = make(D, 48000);
    auto p = defaults(D);
    p[P::DelMix] = 1; p[P::DelFeedback] = 0.8f; p[P::DelDivL] = p[P::DelDivR] = 15;
    double level[2][3];
    for (int k = 0; k < 2; ++k) {
        p[P::DelDuck] = (float) k;
        u->reset();
        Stereo x(96000);
        for (size_t i = 0; i < 48000; ++i) x.l[i] = x.r[i] = 0.5f * (float) std::sin(2 * M_PI * 500 * (double) i / 48000);
        run(*u, x, p);
        level[k][0] = rms(x.l, 36000, 47000); level[k][1] = rms(x.l, 50400, 51600); level[k][2] = rms(x.l, 66000, 70000);
    }
    const double under = dB(level[1][0] / level[0][0]), mid = dB(level[1][1] / level[0][1]), after = dB(level[1][2] / level[0][2]);
    CHECK(under < -18 && mid > under + 1 && mid < -2 && after > -1.5, "duck: %.1f dB under, %.1f dB at 60 ms, %.1f dB at 400 ms", under, mid, after);
    NOTE("  DUCK 1: %.1f dB under the note, %.1f dB 60 ms after it, %.1f dB 400 ms after it", under, mid, after);
}
// Tape jumps glide: the read speed stays between half and double, so a 1 kHz tone stays between 0.5 and 2 kHz.
static void testTapeGlide() {
    auto u = make(D, 48000);
    auto p = openDelay(3);
    p[P::DelDivL] = p[P::DelDivR] = 9;
    Stereo x(48000 * 6);
    for (size_t i = 0; i < x.size(); ++i) x.l[i] = x.r[i] = 0.3f * (float) std::sin(2 * M_PI * 1000 * (double) i / 48000);
    run(*u, x, p, {}, [](size_t i, Params& q, Transport&) { q[P::DelDivL] = q[P::DelDivR] = i < 96000 ? 9 : (i < 192000 ? 15 : 7); });
    double lo = 1e9, hi = 0, last = 0;
    for (size_t i = 48001; i < x.size(); ++i)
        if (x.l[i - 1] < 0 && x.l[i] >= 0) {
            const double t = (double) i - x.l[i] / (x.l[i] - x.l[i - 1]);
            if (last > 0) { lo = std::min(lo, 48000 / (t - last)); hi = std::max(hi, 48000 / (t - last)); }
            last = t;
        }
    CHECK(lo > 480 && lo < 700 && hi < 2060 && hi > 1500, "tape glide range %.0f..%.0f Hz", lo, hi);
    NOTE("  Tape time jumps on a 1 kHz tone: %.0f..%.0f Hz", lo, hi);
}

// ------------------------------------------------------------------------------------------------------------- reverb
static Params openReverb(int type) {
    auto p = defaults(R);
    p[P::RevMix] = 1; p[P::RevType] = (float) type; p[P::RevPredelay] = 0;
    return p;
}
static void testDecay() {
    double worst = 0, worstShim = 0;
    for (double sr : { 48000., 96000. }) for (int type = 0; type < 4; ++type) for (float size : { 0.f, 0.5f, 1.f }) for (float decay : { 0.1f, 0.3f, 1.f, 3.f, 10.f, 30.f }) {
        if (sr > 50000 && (size != 0.5f || decay > 3)) continue;
        auto u = make(R, sr);
        auto p = openReverb(type);
        p[P::RevSize] = size; p[P::RevDecay] = decay;
        const auto y = impulse(*u, p, (size_t) (sr * (0.3 + 1.1 * decay)));
        const double a = rt60(y, 500, sr) / decay, b = rt60(y, 1000, sr) / decay, hf = rt60(y, 7000, sr) / decay;
        const double err = std::max(std::abs(a - 1), std::abs(b - 1)), limit = type == 3 || decay < 0.2f ? 0.35 : (decay < 0.5f ? 0.2 : 0.1);
        (type == 3 ? worstShim : worst) = std::max(type == 3 ? worstShim : worst, decay < 0.5f ? 0 : err);
        CHECK(err < limit, "%s size %.1f DECAY %.1f: RT60 x%.2f (500 Hz) x%.2f (1 kHz)", kType[type], size, decay, a, b);
        CHECK(hf < 0.85 * b || type == 3 || decay < 0.5f, "%s size %.1f DECAY %.1f: DAMP has no effect (x%.2f)", kType[type], size, decay, hf);
        NOTE("  %-8s size %.1f DECAY %5.1f @%gk: RT60 x%.2f (500 Hz) x%.2f (1 kHz) x%.2f (7 kHz)", kType[type], size, decay, sr / 1000, a, b, hf);
    }
    NOTE("  worst mid-band RT60 error for DECAY >= 1 s: %.0f%% (Shimmer %.0f%%)", worst * 100, worstShim * 100);
}
// Echo density: Abel & Huang's normalised echo density, i.e. the share of samples outside one standard deviation in a
// 20 ms window divided by the Gaussian value 0.317. 1 = indistinguishable from noise.
// Ringing: the tail from 0.1 to 1.46 s, decay removed, 200 Hz..6 kHz power spectrum: K = <P^2>/<P>^2 is 2 for Gaussian
// noise and grows with isolated resonances. Flutter: largest autocorrelation of the same tail between 1 and 200 ms.
static void testDensity() {
    for (int type = 0; type < 4; ++type) for (float size : { 0.f, 0.5f, 1.f }) {
        auto u = make(R, 48000);
        auto p = openReverb(type);
        p[P::RevSize] = size; p[P::RevDecay] = 2; p[P::RevDamp] = 20000; p[P::RevLowCut] = 20;
        const auto y = impulse(*u, p, 96000);
        double dense = 1;
        for (size_t c = 480; c < 24000; c += 48) {
            const double s = rms(y.l, c - 480, c + 480);
            int out = 0;
            for (size_t i = c - 480; i < c + 480; ++i) out += std::abs(y.l[i]) > s;
            if (s > 0 && out / 960. / 0.3173 > 0.9) { dense = (double) c / 48000; break; }
        }
        constexpr size_t N = 65536, lo = 200 * N / 48000, hi = 6000 * N / 48000;
        std::vector<std::complex<double>> z(N), q(N);
        for (size_t i = 0; i < N; ++i) z[i] = y.l[4800 + i] * std::exp(6.9078 * (double) i / 96000);
        fft(z);
        double m1 = 0, m2 = 0;
        for (size_t k = lo; k < hi; ++k) { const double w = std::norm(z[k]); m1 += w; m2 += w * w; q[k] = q[N - k] = w; }
        const double K = m2 / m1 / m1 * (double) (hi - lo);
        fft(q);
        double flutter = 0;
        for (size_t k = 48; k < 9600; ++k) flutter = std::max(flutter, std::abs(q[k]) / std::abs(q[0]));
        const double limit = type == 0 ? 0.03 : (type == 2 ? 0.06 : 0.11);
        CHECK(dense < limit, "%s size %.1f: echo density 0.9 only after %.0f ms", kType[type], size, dense * 1000);
        CHECK(K < 3.4, "%s size %.1f: ringing, K = %.2f", kType[type], size, K);
        CHECK(flutter < 0.12, "%s size %.1f: flutter, autocorrelation %.3f", kType[type], size, flutter);
        NOTE("  %-8s size %.1f: dense after %3.0f ms, K %.2f (noise 2.0), max autocorrelation %.3f", kType[type], size, dense * 1000, K, flutter);
    }
}
static double correlation(const Stereo& x, size_t a, size_t b) {
    double lr = 0, ll = 0, rr = 0;
    for (size_t i = a; i < b; ++i) { lr += (double) x.l[i] * x.r[i]; ll += (double) x.l[i] * x.l[i]; rr += (double) x.r[i] * x.r[i]; }
    return lr / std::sqrt(ll * rr + 1e-60);
}
static void testWidth() {
    for (int type = 0; type < 4; ++type) {
        auto u = make(R, 48000);
        auto p = openReverb(type);
        const double wide = correlation(impulse(*u, p, 96000), 4800, 72000);
        p[P::RevWidth] = 0; u->reset();
        const auto m = impulse(*u, p, 48000);
        CHECK(std::abs(wide) < 0.15, "%s: L/R correlation of a mono input %.2f", kType[type], wide);
        CHECK(m.l == m.r, "%s: width 0 is not mono", kType[type]);
        NOTE("  %-8s L/R correlation %.3f at WIDTH 1", kType[type], wide);
    }
}
static void testLoudness() {
    double lo = 1e9, hi = -1e9, blo = 1e9, bhi = -1e9;
    for (int type = 0; type < 4; ++type) for (float size : { 0.f, 0.5f, 1.f }) for (float decay : { 0.1f, 0.5f, 2.f, 8.f, 30.f }) {
        auto u = make(R, 48000);
        auto p = openReverb(type);
        p[P::RevSize] = size; p[P::RevDecay] = decay;
        const size_t n = (size_t) (48000 * (1 + 1.5 * decay));
        Stereo x(n);
        x.l = noise(n, 0.3f, 3); x.r = noise(n, 0.3f, 4);
        const double in = rms(x.l, 0, n);
        run(*u, x, p);
        const double sustained = dB(rms(x.l, n - 24000, n) / in);
        u->reset();
        Stereo b(48000);
        b.l = noise(b.size(), 0.3f, 3); b.r = noise(b.size(), 0.3f, 4);
        std::fill(b.l.begin() + 14400, b.l.end(), 0.f); std::fill(b.r.begin() + 14400, b.r.end(), 0.f);
        run(*u, b, p);
        const double burst = dB(rms(b.l, 0, 28800) / in);
        lo = std::min(lo, sustained); hi = std::max(hi, sustained); blo = std::min(blo, burst); bhi = std::max(bhi, burst);
    }
    CHECK(hi - lo < 6 && bhi - blo < 8, "wet level spread: sustained %.1f..%.1f dB, burst %.1f..%.1f dB", lo, hi, blo, bhi);
    NOTE("  wet level over all types, SIZE, DECAY 0.1..30: held noise %.1f..%.1f dB, 0.3 s burst %.1f..%.1f dB", lo, hi, blo, bhi);
}
static void testShimmer() {
    auto u = make(R, 48000);
    auto level = [&](int type, double f) {
        auto p = openReverb(type);
        p[P::RevDecay] = 4;
        u->reset();
        Stereo x(48000 * 4);
        for (size_t i = 0; i < 48000; ++i) x.l[i] = x.r[i] = 0.3f * (float) (std::sin(2 * M_PI * 330 * (double) i / 48000) * std::sin(M_PI * (double) i / 48000));
        run(*u, x, p);
        const Vec b = biquad(x.l, f, 48000, 6, false, 2);
        return dB(rms(b, 72000, 96000));
    };
    const double base = level(3, 330), oct = level(3, 660), two = level(3, 1320), hall = level(1, 660) - level(1, 330);
    CHECK(oct - base > -12 && two - base > -20 && hall < -25, "shimmer octaves %.1f / %.1f dB re the fundamental, Hall %.1f", oct - base, two - base, hall);
    NOTE("  Shimmer, 330 Hz note, 0.5..1 s after it: +1 oct %.1f dB, +2 oct %.1f dB re the fundamental (Hall %.1f)", oct - base, two - base, hall);
    // Bounded: 60 s of full-scale input at the longest decay.
    for (double f : { 55., 440., 3000. }) {
        auto p = openReverb(3);
        p[P::RevDecay] = 30; p[P::RevDamp] = 20000; p[P::RevLowCut] = 20;
        u->reset();
        Stereo x(48000 * 60);
        for (size_t i = 0; i < x.size(); ++i) x.l[i] = x.r[i] = (float) std::sin(2 * M_PI * f * (double) i / 48000);
        run(*u, x, p);
        const double top = std::max(peak(x.l, 0, x.size()), peak(x.r, 0, x.size()));
        CHECK(top < 12, "shimmer peak %.1f at %g Hz", top, f);
        NOTE("  Shimmer DECAY 30 s driven for 60 s at %4g Hz, full scale: peak %.1f", f, top);
    }
}

// ------------------------------------------------------------------------------------------------------------- common
static void testSilence() {
    for (int unit : { (int) D, (int) R }) for (int mode = 0; mode < 4; ++mode) {
        auto u = make(unit, 48000);
        auto p = defaults(unit);
        p[1] = 1; p[2] = (float) mode;
        Stereo x(48000 * 24);
        for (size_t i = 0; i < 24000; ++i) x.l[i] = x.r[i] = 0.5f + 0.3f * (float) std::sin(0.05 * (double) i);     // with DC
        run(*u, x, p);
        double mean = 0;
        for (size_t i = 24000 + 4800; i < 72000; ++i) mean += x.l[i];
        mean /= 43200;
        CHECK(std::abs(mean) < 2e-3, "unit %d mode %d: DC in the tail %.5f", unit, mode, mean);
        size_t last = 0;
        for (size_t i = 0; i < x.size(); ++i) if (x.l[i] != 0 || x.r[i] != 0) last = i;
        CHECK(last < x.size() - 48000, "unit %d mode %d: tail never reaches true silence", unit, mode);
        NOTE("  %-9s exact zeros after %.1f s", unit == D ? kDelayMode[mode] : kType[mode], (double) last / 48000);
        // Wakes up again after the idle state.
        const auto y = impulse(*u, p, 48000);
        CHECK(rms(y.l, 0, 48000) > 1e-4, "unit %d mode %d: did not wake up", unit, mode);
        // reset() silences the tail.
        Stereo b(9600);
        b.l = noise(9600, 0.5f, 9); b.r = b.l;
        run(*u, b, p);
        u->reset();
        Stereo z(48000);
        run(*u, z, p);
        CHECK(peak(z.l, 0, 48000) == 0 && peak(z.r, 0, 48000) == 0, "unit %d mode %d: sound after reset()", unit, mode);
        // A reset unit is bit-identical to a new one.
        u->reset();
        auto v = make(unit, 48000);
        const auto a = impulse(*u, p, 24000), c = impulse(*v, p, 24000);
        CHECK(a.l == c.l && a.r == c.r, "unit %d mode %d: state survives reset()", unit, mode);
    }
}
// Clicks: a 220 Hz sine is held and one parameter jumps at 2 s. Everything above 6 kHz (4th order) in the 100 ms after the
// jump is compared with the peak of the wet signal. Shimmer legitimately has octaves up there, so what the steady sound
// holds before and long after the jump is allowed too. A hard edit of the same sine measures about -10 dB.
static double clickLevel(const Vec& x, double& steady) {
    const Vec h = biquad(biquad(x, 6000, 48000, 0.5412, true, 1), 6000, 48000, 1.3066, true, 1);
    const double sig = std::max(peak(x, 72000, 144000), 0.05);
    steady = dB(std::max(peak(h, 72000, 95900), peak(h, 110000, 144000)) / sig);
    return dB(peak(h, 95900, 100800) / sig);
}
static void testClicks() {
    double worst[2] { -999, -999 };
    for (int unit : { (int) D, (int) R }) for (int mode = 0; mode < 4; ++mode) for (int i = 1; i < P::kFxCounts[unit]; ++i) {
        const auto& def = paramDef(P::fx(unit, i));
        const bool time = unit == D && (i == P::DelTimeL || i == P::DelTimeR);
        for (int dir = 0; dir < 2; ++dir) for (int block : { 32, 1 }) {
            if (block == 1 && dir) continue;
            auto u = make(unit, 48000);
            auto p = defaults(unit);
            p[1] = 1; p[2] = (float) mode;
            if (unit == D) { p[P::DelHighCut] = 20000; if (time) p[P::DelSync] = 0; }
            Stereo x(48000 * 3);
            for (size_t k = 0; k < x.size(); ++k) x.l[k] = x.r[k] = 0.5f * (float) (std::sin(2 * M_PI * 220 * (double) k / 48000) * std::min(1., (double) k / 9600));
            const float a = dir ? def.max : def.min, b = dir ? def.min : def.max;
            Transport t;
            run(*u, x, p, t, [&](size_t k, Params& q, Transport&) { q[(size_t) i] = k < 96000 ? a : b; }, block);
            double steady;
            const double click = clickLevel(x.l, steady);
            if (steady < -60) worst[unit == R] = std::max(worst[unit == R], click);
            CHECK(click < std::max(-50., steady + 3), "%s %s: %s jump %g -> %g clicks at %.1f dB (n = %d)", unit == D ? "Delay" : "Reverb",
                  unit == D ? kDelayMode[mode] : kType[mode], def.label.c_str(), a, b, click, block);
        }
    }
    // Tempo jumps
    for (int mode = 0; mode < 4; ++mode) {
        auto u = make(D, 48000);
        auto p = openDelay(mode);
        p[P::DelFeedback] = 0.5f;
        Stereo x(48000 * 4);
        for (size_t k = 0; k < x.size(); ++k) x.l[k] = x.r[k] = 0.5f * (float) (std::sin(2 * M_PI * 220 * (double) k / 48000) * std::min(1., (double) k / 9600));
        run(*u, x, p, {}, [](size_t k, Params&, Transport& t) { t.bpm = k < 96000 ? 120 : (k < 144000 ? 87.3 : 87.3 + (double) (k - 144000) / 1000); });
        const Vec h = biquad(biquad(x.l, 6000, 48000, 0.5412, true, 1), 6000, 48000, 1.3066, true, 1);
        const double click = dB(peak(h, 95000, x.size()) / peak(x.l, 72000, x.size()));
        CHECK(click < -50, "%s: tempo change clicks at %.1f dB", kDelayMode[mode], click);
        worst[0] = std::max(worst[0], click);
    }
    NOTE("  worst parameter-jump click above 6 kHz: Delay %.1f dB, Reverb %.1f dB re the wet peak", worst[0], worst[1]);
}
static void testFuzz() {
    double top[2] {};
    for (int unit : { (int) D, (int) R }) for (double sr : { 44100., 48000., 88200., 96000., 176400., 192000. }) for (int pass = 0; pass < 3; ++pass) {
        auto u = make(unit, sr);
        auto p = defaults(unit);
        Rng g;
        g.seed((uint32_t) (sr + pass * 77 + unit));
        Transport t;
        Stereo x((size_t) (sr * 5));
        x.l = noise(x.size(), 1.f, 21); x.r = noise(x.size(), 1.f, 22);
        bool allocated = false;
        for (size_t i = 0; i < x.size();) {
            const int n = std::min((int) (1 + g.next() % kCtl), (int) (x.size() - i));
            if (pass == 0 || g.uni() < 0.02f)
                for (size_t k = 1; k < p.size(); ++k) if (g.uni() < 0.5f) { const float r = g.uni(); p[k] = plain(unit, (int) k, r < 0.25f ? 0.f : (r > 0.75f ? 1.f : g.uni())); }
            if (g.uni() < 0.01f) t.bpm = g.uni() < 0.1f ? 0 : 20 + 400 * g.uni();
            const long before = allocations;
            if (pass == 2 && g.uni() < 0.001f) u->reset();
            if (pass == 1 && i > x.size() / 4 && i < x.size() / 4 + 200) { x.l[i] = NAN; x.r[i] = i & 1 ? INFINITY : -1e30f; }
            const bool hot = pass == 1 && i > x.size() / 4 && i < x.size() / 4 + 300;
            u->process(&x.l[i], &x.r[i], n, p.data(), t);
            allocated |= allocations != before;
            if (! hot) for (int k = 0; k < n; ++k) if (std::isfinite(x.l[i + (size_t) k])) top[unit == R] = std::max(top[unit == R], (double) std::abs(x.l[i + (size_t) k]));
            i += (size_t) n;
        }
        CHECK(finite(x), "unit %d %g Hz pass %d: non-finite output", unit, sr, pass);
        CHECK(! allocated, "unit %d: allocates on the audio thread", unit);
        // Recovers: neutral settings, silence, then nothing left.
        p = defaults(unit);
        Stereo z((size_t) (sr * 30));
        run(*u, z, p);
        CHECK(finite(z) && peak(z.l, z.size() - 100, z.size()) < 1e-6, "unit %d %g Hz pass %d: did not recover", unit, sr, pass);
    }
    CHECK(top[0] < 60 && top[1] < 200, "fuzz peaks %.1f %.1f", top[0], top[1]);
    NOTE("  fuzz peak output: Delay %.1f, Reverb %.1f (after a 1e30 / Inf / NaN burst in one pass)", top[0], top[1]);
    // The result does not depend on how the host slices the audio.
    for (int unit : { (int) D, (int) R }) for (int mode = 0; mode < 4; ++mode) {
        auto p = defaults(unit);
        p[2] = (float) mode; p[1] = 1;
        auto a = make(unit, 48000), b = make(unit, 48000);
        Stereo x(48000);
        x.l = noise(4800, 0.5f, 31); x.l.resize(48000); x.r = x.l;
        Stereo y = x;
        run(*a, x, p, {}, {}, 32);
        run(*b, y, p, {}, {}, 5);
        double diff = 0;
        for (size_t i = 0; i < x.size(); ++i) diff = std::max(diff, (double) std::abs(x.l[i] - y.l[i]));
        CHECK(diff < 0.02, "unit %d mode %d: n = 5 and n = 32 differ by %.4f", unit, mode, diff);
    }
}
static void testSpeed() {
    for (int unit : { (int) D, (int) R }) for (int mode = 0; mode < 4; ++mode) for (int moving = 0; moving < 2; ++moving) {
        auto u = make(unit, 48000);
        auto p = defaults(unit);
        p[2] = (float) mode;
        if (unit == D) p[P::DelDuck] = 0.5f;
        Stereo x(48000 * 2);
        x.l = noise(x.size(), 0.1f, 1); x.r = noise(x.size(), 0.1f, 2);
        double best = 1e9;
        for (int k = 0; k < 6; ++k) {
            Stereo y = x;
            const auto t0 = std::chrono::steady_clock::now();
            run(*u, y, p, {}, [&](size_t i, Params& q, Transport&) {
                if (! moving) return;
                const float m = 0.5f + 0.5f * (float) std::sin((double) i * 1e-4);
                if (unit == R) { q[P::RevSize] = m; q[P::RevDecay] = 0.5f + 3 * m; }
                else { q[P::DelSync] = 0; q[P::DelTimeL] = 0.1f + m; q[P::DelTimeR] = 0.2f + m; q[P::DelHighCut] = 2000 + 5000 * m; }
            });
            best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / (double) x.size());
        }
#if defined(__aarch64__) && defined(__OPTIMIZE__) && ! defined(SPACEFX_NO_TIMING)
        // Budget: 25 / 90 ns. The check allows twice that so a busy machine does not fail the build.
        CHECK(best < (unit == D ? 50. : 180.), "%s mode %d%s: %.1f ns per sample", unit == D ? "Delay" : "Reverb", mode, moving ? " modulated" : "", best);
#endif
        NOTE("  %-6s %-9s %-9s %5.1f ns per stereo sample", unit == D ? "Delay" : "Reverb", unit == D ? kDelayMode[mode] : kType[mode], moving ? "modulated" : "static", best);
    }
}

int main(int argc, char** argv) {
    verbose = argc > 1 && ! std::strcmp(argv[1], "-v");
    const std::pair<const char*, void (*)()> tests[] {
        { "mix law", testMix }, { "delay timing", testTiming }, { "delay routing", testRouting }, { "delay feedback", testFeedback },
        { "delay ducking", testDuck }, { "tape glide", testTapeGlide }, { "reverb decay", testDecay }, { "reverb density", testDensity },
        { "reverb width", testWidth }, { "reverb loudness", testLoudness }, { "shimmer", testShimmer }, { "silence and reset", testSilence },
        { "clicks", testClicks }, { "fuzz", testFuzz }, { "speed", testSpeed } };
    for (const auto& [name, f] : tests) { NOTE("%s", name); f(); }
    std::printf(fails ? "%d FAILURES\n" : "spacefx: all passed\n", fails);
    return fails != 0;
}
