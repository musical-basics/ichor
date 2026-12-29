// Distortion, Bitcrusher, Compressor, EQ, FX Filter, Utility: measured behaviour.
#include "dsp/fx/Fx.h"
#include <bit>
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
using namespace ichor;

static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL line %d  ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Vec = std::vector<float>;
struct Stereo { Vec l, r; explicit Stereo(size_t n = 0) : l(n), r(n) {} size_t size() const { return l.size(); } };
constexpr double kPiD = 3.14159265358979323846;
static const Transport kT {};

struct UnitInfo { int id; const char* name; };
static const UnitInfo kUnits[] { { P::FxDist, "Distortion" }, { P::FxCrush, "Bitcrusher" }, { P::FxComp, "Compressor" },
                                 { P::FxEq, "EQ" }, { P::FxFilter, "FX Filter" }, { P::FxUtil, "Utility" } };
static std::unique_ptr<FxUnit> make(int id) {
    switch (id) {
        case P::FxDist: return makeDistortion();   case P::FxCrush: return makeCrusher();   case P::FxComp: return makeCompressor();
        case P::FxEq: return makeEq();             case P::FxFilter: return makeFxFilter(); default: return makeUtility();
    }
}
static Vec defaults(int id) {
    Vec p((size_t) P::kFxCounts[id]);
    for (size_t i = 0; i < p.size(); ++i) p[i] = paramDef(P::fx(id, (int) i)).def;
    p[P::FxOn] = 1;
    return p;
}
static Vec with(int id, std::initializer_list<std::pair<int, float>> kv) { Vec p = defaults(id); for (auto [k, v] : kv) p[(size_t) k] = v; return p; }

struct Runner {
    std::unique_ptr<FxUnit> u;
    Runner(int id, double sr) : u(make(id)) { u->prepare(sr); u->reset(); }
    // sizes cycle through irregular call lengths when mixed is set
    Stereo operator()(const Stereo& in, const Vec& p, bool mixed = false) { return run(in, [&](size_t) { return p.data(); }, mixed); }
    Stereo run(const Stereo& in, const std::function<const float*(size_t)>& params, bool mixed = false) {
        Stereo o = in;
        static const int sizes[] { 32, 1, 7, 32, 16, 3, 26 };
        size_t pos = 0; int k = 0;
        while (pos < o.size()) {
            const int n = (int) std::min(o.size() - pos, (size_t) (mixed ? sizes[k++ % 7] : kCtl));
            u->process(o.l.data() + pos, o.r.data() + pos, n, params(pos), kT);
            pos += (size_t) n;
        }
        return o;
    }
};

static Stereo sine(double sr, double hz, double amp, size_t n) {
    Stereo s(n);
    for (size_t i = 0; i < n; ++i) s.l[i] = s.r[i] = (float) (amp * std::sin(2 * kPiD * hz * (double) i / sr));
    return s;
}
static Stereo saw(double sr, std::initializer_list<double> notes, double amp, size_t n) {
    Stereo s(n);
    for (double hz : notes) for (int h = 1; h * hz < std::min(18000.0, sr * 0.45); ++h)
        for (size_t i = 0; i < n; ++i) s.l[i] += (float) (amp * 0.55 / h * std::sin(h * (2 * kPiD * hz * (double) i / sr + 0.7 * hz)));
    s.r = s.l;
    return s;
}
static Stereo noise(size_t n, float amp, uint32_t seed = 5) {
    Stereo s(n); Rng r; r.seed(seed);
    for (size_t i = 0; i < n; ++i) { s.l[i] = amp * r.bi(); s.r[i] = amp * r.bi(); }
    return s;
}
static std::vector<std::complex<double>> fft(const float* x, size_t n) {
    std::vector<std::complex<double>> a(n);
    for (size_t i = 0, j = 0; i < n; ++i) { a[j] = x[i]; size_t m = n >> 1; for (; m && (j & m); m >>= 1) j ^= m; j |= m; }
    for (size_t len = 2; len <= n; len <<= 1)
        for (size_t k = 0; k < len / 2; ++k) {
            const auto w = std::polar(1.0, -2 * kPiD * (double) k / (double) len);
            for (size_t i = k; i < n; i += len) { const auto t = w * a[i + len / 2]; a[i + len / 2] = a[i] - t; a[i] += t; }
        }
    return a;
}
static double db(double r) { return 20 * std::log10(std::max(r, 1e-12)); }
static double rms(const Vec& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt(s / (double) (b - a)); }
// BS.1770 K-weighted level, coefficients for 48 kHz
static double loudness(const Vec& v, size_t a) {
    const double c[2][5] { { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 },
                           { 1, -2, 1, -1.99004745483398, 0.99007225036621 } };
    double z[2][2] {}, s = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        double x = v[i];
        for (int k = 0; k < 2; ++k) {
            const double y = c[k][0] * x + z[k][0];
            z[k][0] = c[k][1] * x - c[k][3] * y + z[k][1]; z[k][1] = c[k][2] * x - c[k][4] * y; x = y;
        }
        if (i >= a) s += x * x;
    }
    return 10 * std::log10(std::max(1e-12, s / (double) (v.size() - a)));
}
static double toneLevel(const Vec& v, double hz, double sr, size_t a, size_t b) {
    std::complex<double> s = 0; double w = 0;
    for (size_t i = a; i < b; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2 * kPiD * (double) (i - a) / (double) (b - a));
        s += h * (double) v[i] * std::polar(1.0, -2 * kPiD * hz * (double) i / sr); w += h;
    }
    return 2 * std::abs(s) / w;
}
// Magnitude response from an impulse small enough to stay linear, after the unit has settled
static std::vector<double> response(int id, const Vec& p, double sr, size_t n = 32768, float amp = 0.01f, int sound = kSound) {
    Runner r(id, sr); r.u->setSound(sound);
    r(Stereo(4800), p);
    Stereo in(n); in.l[0] = in.r[0] = amp;
    const auto f = fft(r(in, p).l.data(), n);
    std::vector<double> m(n / 2);
    for (size_t i = 0; i < m.size(); ++i) m[i] = db(std::abs(f[i]) / amp);
    return m;
}

static float randomPlain(int id, int k, Rng& r) {
    const float u = r.uni();
    return toPlain(P::fx(id, k), u < 0.15f ? 0.f : (u > 0.85f ? 1.f : r.uni()));
}

// ---------------------------------------------------------------- common rules
static void testIdentity() {
    Rng r; r.seed(77);
    for (const auto& u : kUnits) for (double sr : { 44100.0, 192000.0 }) for (int k = 0; k < 40; ++k) {
        Vec p = defaults(u.id);
        for (size_t i = 1; i < p.size(); ++i) p[i] = randomPlain(u.id, (int) i, r);
        p[P::FxMix] = 0;
        const Stereo in = noise(2048, 0.8f, (uint32_t) k + 1);
        Runner run(u.id, sr);
        const Stereo a = run(in, p, true);
        CHECK(a.l == in.l && a.r == in.r, "%s MIX 0 from reset", u.name);
        Vec q = p; q[P::FxMix] = 1;
        run(in, q);
        run(Stereo((size_t) (sr * 0.1)), p);              // MIX falls back to 0
        const Stereo b = run(in, p, true);
        CHECK(b.l == in.l && b.r == in.r, "%s MIX 0 after use", u.name);
    }
    const Stereo in = noise(8192, 0.8f);
    auto same = [&](int id, const Vec& p, const char* what) { Runner run(id, 48000); const Stereo o = run(in, p, true); CHECK(o.l == in.l && o.r == in.r, "%s not transparent", what); };
    same(P::FxEq, defaults(P::FxEq), "EQ at 0 dB");
    same(P::FxEq, with(P::FxEq, { { P::EqLowType, 1 }, { P::EqHighType, 1 }, { P::EqMidFreq, 9000 }, { P::EqMidQ, 1 } }), "EQ peaks at 0 dB");
    same(P::FxUtil, defaults(P::FxUtil), "Utility default");
    same(P::FxComp, with(P::FxComp, { { P::CompRatio, 1 }, { P::CompThresh, -60 } }), "Compressor 1:1");
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
        Runner run(P::FxCrush, sr);
        const Stereo o = run(in, with(P::FxCrush, { { P::CruBits, 16 }, { P::CruRate, 48000 }, { P::CruTone, 20000 } }), true);
        double e = 0; for (size_t i = 0; i < in.size(); ++i) e = std::max(e, (double) std::abs(o.l[i] - in.l[i]));
        CHECK(e <= 1.01 / 65536.0, "crusher open error %g at %g", e, sr);
    }
    std::printf("identity: MIX 0 bit-exact for all units; EQ 0 dB / Utility / Comp 1:1 bit-exact\n");
}

// ---------------------------------------------------------------- distortion
static Vec dist(int mode, float drive, float bias = 0) { return with(P::FxDist, { { P::DistMode, (float) mode }, { P::DistDrive, drive }, { P::DistBias, bias } }); }

struct Spectrum { std::vector<double> h; double alias = 0, worst = 0, total = 0, dc = 0; };
// Bin-exact sine: everything that is not a harmonic is aliasing (or modulation) and falls between the harmonics.
static Spectrum analyse(const Vec& p, double sr, double hz, double amp, double top = 20000) {
    const size_t n = 32768, warm = (size_t) sr;
    size_t bin = (size_t) std::lround(hz * (double) n / sr) | 1;
    Runner run(P::FxDist, sr);
    const Stereo o = run(sine(sr, (double) bin * sr / (double) n, amp, warm + n), p);
    const auto f = fft(o.l.data() + warm, n);
    Spectrum s; s.dc = std::abs(f[0]) / (double) n;
    const size_t end = (size_t) std::min((double) n / 2 - 1, top * (double) n / sr);
    double good = 0, bad = 0;
    for (size_t i = 3; i <= end; ++i) {
        const double pw = std::norm(f[i]) * 4 / ((double) n * (double) n), a = std::sqrt(pw);
        if (i % bin == 0) { good += pw; s.h.push_back(a); } else { bad += pw; s.worst = std::max(s.worst, a); }
    }
    s.total = std::sqrt(good); s.alias = std::sqrt(bad);
    return s;
}

static void testAlias() {
    std::printf("\nalias, 5 kHz sine at 0.5, everything non-harmonic below 20 kHz (dB re output: sum / worst line)\n%-12s", "mode");
    for (const char* h : { "44.1k d=.5", "44.1k d=1", "48k d=1", "96k d=1", "192k d=1" }) std::printf("%16s", h);
    std::printf("\n");
    for (int m = 0; m < 14; ++m) {
        std::printf("%-12s", distModeNames()[(size_t) m].c_str());
        const std::pair<double, float> runs[] { { 44100, 0.5f }, { 44100, 1.f }, { 48000, 1.f }, { 96000, 1.f }, { 192000, 1.f } };
        for (auto [sr, d] : runs) {
            const auto s = analyse(dist(m, d), sr, 5000, 0.5);
            const double a = db(s.alias / s.total);
            std::printf("   %6.1f /%6.1f", a, db(s.worst / s.total));
            CHECK(a < -40, "%s alias %.1f dB at %g drive %.1f", distModeNames()[(size_t) m].c_str(), a, sr, (double) d);
        }
        std::printf("\n");
    }
    double good = 0, bad = 0;                                 // what no anti-aliasing would give
    { const size_t n = 32768, bin = 3715; Vec x(n); for (size_t i = 0; i < n; ++i) x[i] = (float) std::clamp(63.0 * std::sin(2 * kPiD * (double) (bin * i % n) / (double) n), -1.0, 1.0);
      const auto f = fft(x.data(), n); for (size_t i = 3; i < 14860; ++i) (i % bin == 0 ? good : bad) += std::norm(f[i]); }
    std::printf("%-12s%16s   %6.1f  (reference: same clip without anti-aliasing)\n", "naive", "", 10 * std::log10(bad / good));
}

static void testLoudness() {
    const double sr = 48000; const size_t n = 48000;
    struct Src { const char* name; Stereo s; };
    std::vector<Src> srcs;
    srcs.push_back({ "saw 110 Hz -8", saw(sr, { 110 }, 0.4, n) });
    srcs.push_back({ "chord -4", saw(sr, { 130.8, 155.6, 196.0, 233.1 }, 0.25, n) });
    srcs.push_back({ "sine 220 -8", sine(sr, 220, 0.4, n) });
    srcs.push_back({ "saw 110 Hz -20", saw(sr, { 110 }, 0.1, n) });
    Stereo spiky(n);                                          // one-sided formant pulses: the worst case for offsets
    for (size_t i = 0; i < n; ++i) { const double t = std::fmod((double) i / sr, 1 / 110.0) * 1000; spiky.l[i] = (float) (0.5 * std::exp(-t * 1.5) * std::cos(4 * t) - 0.013); }
    spiky.r = spiky.l;
    srcs.push_back({ "one-sided pulses", spiky });
    std::printf("\nloudness change against the dry signal (K-weighted dB) at DRIVE 0 / .25 / .5 / .75 / 1\n%-12s", "mode");
    for (const auto& s : srcs) std::printf(" | %-29s", s.name);
    std::printf("\n");
    for (int m = 0; m < 14; ++m) {
        std::printf("%-12s", distModeNames()[(size_t) m].c_str());
        for (size_t k = 0; k < srcs.size(); ++k) {
            std::printf(" |");
            const double ref = loudness(srcs[k].s.l, n / 2);
            for (float d : { 0.f, .25f, .5f, .75f, 1.f }) {
                Runner run(P::FxDist, sr);
                const double g = loudness(run(srcs[k].s, dist(m, d)).l, n / 2) - ref;
                std::printf("%6.1f", g);
                CHECK(std::abs(g) < (k == 3 ? 14 : (k == 4 ? 12 : 6)), "%s loudness %+.1f dB at drive %.2f on %s", distModeNames()[(size_t) m].c_str(), g, (double) d, srcs[k].name);
            }
        }
        std::printf("\n");
    }
}

static void testSignatures() {
    std::printf("\nharmonics of a 220 Hz sine at 0.4, DRIVE 0.6 (dB re total), and nearest other mode\n");
    // Distance = RMS level difference over the harmonics (of a 220 Hz and a 1.5 kHz sine) that at least one of the two modes has
    std::vector<std::vector<double>> sig(14);
    for (int m = 0; m < 14; ++m) {
        for (double hz : { 220.0, 1500.0 }) {
            const auto s = analyse(dist(m, 0.6f), 48000, hz, 0.4, 16000);
            for (size_t i = 0; i < 10; ++i) sig[(size_t) m].push_back(i < s.h.size() ? std::max(-60.0, db(s.h[i] / s.total)) : -60.0);
        }
    }
    for (int m = 0; m < 14; ++m) {
        double best = 1e9; int who = 0;
        for (int k = 0; k < 14; ++k) if (k != m) {
            double e = 0; int used = 0;
            for (size_t i = 0; i < 20; ++i) { const double a = sig[(size_t) m][i], b = sig[(size_t) k][i]; if (std::max(a, b) > -59) { e += (a - b) * (a - b); ++used; } }
            e = std::sqrt(e / used); if (e < best) { best = e; who = k; }
        }
        std::printf("%-12s", distModeNames()[(size_t) m].c_str());
        for (size_t i = 0; i < 10; ++i) std::printf("%6.0f", sig[(size_t) m][i]);
        std::printf("   nearest %-12s %.1f dB rms\n", distModeNames()[(size_t) who].c_str(), best);
        CHECK(best > 3.0, "%s too close to %s", distModeNames()[(size_t) m].c_str(), distModeNames()[(size_t) who].c_str());
    }
}

static void testDistortionMisc() {
    double worstDc = 0;
    for (int m = 0; m < 14; ++m) for (float b : { -1.f, 0.f, 0.5f, 1.f }) for (float d : { 0.1f, 0.6f, 1.f }) {
        const auto s = analyse(dist(m, d, b), 48000, 220, 0.4);
        const double a = db(s.dc / std::max(s.total, 1e-6)); worstDc = std::max(worstDc == 0 ? -200 : worstDc, a);
        CHECK(a < -40, "%s DC %.1f dB bias %.1f drive %.1f", distModeNames()[(size_t) m].c_str(), a, (double) b, (double) d);
    }
    std::printf("\nworst DC with BIAS: %.1f dB re signal\n", worstDc);

    // BIAS must add even harmonics to every symmetric mode
    for (int m : { 1, 2, 3, 4, 5, 6, 7, 10, 12 }) {
        const auto a = analyse(dist(m, 0.5f), 48000, 220, 0.4), b = analyse(dist(m, 0.5f, 0.6f), 48000, 220, 0.4);
        CHECK(db(b.h[1] / b.total) > db(a.h[1] / a.total) + 15, "%s bias adds only %.1f -> %.1f dB of 2nd", distModeNames()[(size_t) m].c_str(), db(a.h[1] / a.total), db(b.h[1] / b.total));
    }

    // Partial MIX must not comb: clean settings, half mix, and the wet path alone
    for (double sr : { 44100.0, 96000.0 }) for (float mix : { 0.5f, 1.f }) {
        const auto r = response(P::FxDist, with(P::FxDist, { { P::DistMode, 1 }, { P::DistDrive, 0 }, { P::DistMix, mix } }), sr, 32768, 0.001f);
        const double ref = r[(size_t) (1000 * 32768 / sr)]; double lo = 0, hi = 0;
        for (size_t i = (size_t) (100 * 32768 / sr); i < (size_t) (19000 * 32768 / sr); ++i) { lo = std::min(lo, r[i] - ref); hi = std::max(hi, r[i] - ref); }
        std::printf("clean response 100 Hz-19 kHz at %g, MIX %.1f: %+.2f / %+.2f dB\n", sr, (double) mix, lo, hi);
        CHECK(hi - lo < 1.0, "comb at partial mix");
    }
    // Low-frequency group delay from the phase of a 1 kHz tone
    for (double sr : { 44100.0, 96000.0, 192000.0 }) {
        Runner run(P::FxDist, sr); const size_t n = 32768;
        Stereo in(n); in.l[0] = in.r[0] = 0.001f;
        const auto f = fft(run(in, dist(1, 0)).l.data(), n);
        const size_t k = (size_t) (1000 * (double) n / sr);
        const double gd = -std::arg(f[k + 8] / f[k - 8]) / (2 * kPiD * 16 / (double) n);
        std::printf("group delay at 1 kHz, %g Hz: %.2f samples\n", sr, gd);
        CHECK(gd < 6, "group delay %.2f", gd);
    }
    // Filter: Post LP / HP, and Pre changes what is distorted
    const Vec lp = with(P::FxDist, { { P::DistMode, 1 }, { P::DistDrive, 0 }, { P::DistFilt, 2 }, { P::DistFreq, 1000 }, { P::DistMorph, 0 }, { P::DistQ, 0.1f } });
    Vec hp = lp, bp = lp, pre = lp; hp[P::DistMorph] = 1; bp[P::DistMorph] = 0.5f; pre[P::DistFilt] = 1;
    const auto at = [](const std::vector<double>& r, double hz) { return r[(size_t) (hz * 32768 / 48000)]; };
    const auto rl = response(P::FxDist, lp, 48000, 32768, 0.001f), rh = response(P::FxDist, hp, 48000, 32768, 0.001f), rb = response(P::FxDist, bp, 48000, 32768, 0.001f), rp = response(P::FxDist, pre, 48000, 32768, 0.001f);
    CHECK(at(rl, 8000) < at(rl, 100) - 30 && at(rh, 100) < at(rh, 8000) - 30, "post filter slopes");
    CHECK(at(rb, 1000) > at(rb, 100) + 12 && at(rb, 1000) > at(rb, 10000) + 12, "bandpass");
    CHECK(std::abs(at(rp, 8000) - at(rl, 8000)) < 0.5, "pre and post match while linear");
}

// ---------------------------------------------------------------- crusher
static void testCrusher() {
    const double sr = 48000;
    auto levels = [&](float bits) {
        Runner run(P::FxCrush, sr);
        const Stereo o = run(sine(sr, 97, 0.999, 48000), with(P::FxCrush, { { P::CruBits, bits }, { P::CruRate, 48000 }, { P::CruTone, 20000 } }));
        Vec v(o.l.begin() + 4800, o.l.end()); std::sort(v.begin(), v.end());
        int c = 1; for (size_t i = 1; i < v.size(); ++i) c += v[i] - v[i - 1] > 1e-4f;
        return c;
    };
    std::printf("\ncrusher: distinct output levels of a full-scale sine at 8 / 6.5 / 6 / 5 bits: %d %d %d %d\n", levels(8), levels(6.5f), levels(6), levels(5));
    CHECK(std::abs(levels(8) - 257) <= 2 && std::abs(levels(6) - 65) <= 2 && levels(6.5f) > levels(6) && levels(6.5f) < levels(8), "quantiser levels");
    { Runner run(P::FxCrush, sr); const Stereo in = sine(sr, 220, 0.1, 24000);
      const Stereo o = run(in, with(P::FxCrush, { { P::CruBits, 1 } })); CHECK(rms(o.l, 4800, 24000) > 0.05, "1 bit must not be silent on quiet input"); }
    { Runner run(P::FxCrush, sr); const Stereo o = run(Stereo(4800), with(P::FxCrush, { { P::CruBits, 1 }, { P::CruJitter, 1 } })); CHECK(rms(o.l, 0, 4800) == 0, "silence in, silence out"); }

    // 1 kHz at RATE 6 kHz: images at 5 and 7 kHz, nothing at unrelated frequencies until JITTER is up
    auto probe = [&](float jitter) {
        Runner run(P::FxCrush, sr); const Stereo o = run(sine(sr, 1000, 0.5, 96000), with(P::FxCrush, { { P::CruBits, 16 }, { P::CruRate, 5900 }, { P::CruTone, 20000 }, { P::CruJitter, jitter } }));
        const double f = toneLevel(o.l, 1000, sr, 48000, 96000), img = toneLevel(o.l, 4900, sr, 48000, 96000);
        double other = 0; for (double hz = 330; hz < 20000; hz += 773) other = std::max(other, toneLevel(o.l, hz, sr, 48000, 96000));
        double ms = 0; for (size_t i = 48000; i < 96000; ++i) { const double d = o.l[i] - o.r[i]; ms += d * d; }
        std::printf("RATE 5.9k on 1 kHz, JITTER %.1f: image at 4.9 kHz %.1f dB, unrelated lines %.1f dB, L-R %.1f dB\n", (double) jitter, db(img / f), db(other / f), db(std::sqrt(ms / 48000) / f));
        return std::array<double, 2> { db(img / f), db(other / f) };
    };
    const auto clean = probe(0), rough = probe(0.8f);
    CHECK(clean[0] > -20 && clean[0] < -8, "image level %.1f", clean[0]);
    CHECK(clean[1] < -50, "timing noise %.1f", clean[1]);
    CHECK(rough[1] > clean[1] + 10, "jitter should spread energy");
    const auto r = response(P::FxCrush, with(P::FxCrush, { { P::CruBits, 16 }, { P::CruRate, 48000 }, { P::CruTone, 2000 } }), sr, 32768, 0.9f);
    const size_t k = 32768 / 48;
    CHECK(std::abs(r[2 * k] + 3) < 0.6 && r[8 * k] < -22, "tone lowpass %.1f %.1f", r[2 * k], r[8 * k]);
}

// ---------------------------------------------------------------- compressor
static double steadyGain(const Vec& p, double hz, double inDb, double sr = 48000) {
    Runner run(P::FxComp, sr); const size_t n = (size_t) (sr * 1.5);
    const Stereo o = run(sine(sr, hz, std::pow(10, inDb / 20), n), p);
    return db(toneLevel(o.l, hz, sr, n / 2, n)) - inDb;
}
static void testCompressor() {
    std::printf("\ncompressor static curve, THRESH -24, 1 kHz sine (peak in -> out dB, error against the ideal knee)\n");
    for (float ratio : { 2.f, 4.f, 50.f }) {
        std::printf("%4.0f:1 ", (double) ratio);
        const Vec p = with(P::FxComp, { { P::CompThresh, -24 }, { P::CompRatio, ratio }, { P::CompRelease, 0.3f } });
        for (double in : { -48., -30., -24., -20., -12., -6., 0. }) {
            const double x = in + 24, k = 6, ideal = -(1 - 1 / ratio) * (x <= -k / 2 ? 0 : (x >= k / 2 ? x : (x + k / 2) * (x + k / 2) / (2 * k)));
            const double g = steadyGain(p, 1000, in);
            std::printf(" %5.0f->%6.2f (%+.2f)", in, in + g, g - ideal);
            CHECK(std::abs(g - ideal) < 0.3, "static curve in %.0f got %.2f want %.2f", in, g, ideal);
        }
        std::printf("\n");
    }
    // Timing: a step in level, gain read from out / in at the crests
    std::printf("timing (time to 63 %% of the gain change, ms):");
    for (auto [atk, rel] : { std::pair<float, float> { 0.001f, 0.05f }, { 0.01f, 0.1f }, { 0.1f, 0.5f } }) {
        const double sr = 48000; const size_t up = 24000, down = up + 96000, end = down + 144000;
        Stereo in(end);
        for (size_t i = 0; i < end; ++i) in.l[i] = in.r[i] = (i >= up && i < down ? 0.5f : 0.05f) * (i & 1 ? -1.f : 1.f);
        Runner run(P::FxComp, sr);
        const Stereo o = run(in, with(P::FxComp, { { P::CompThresh, -20 }, { P::CompRatio, 10 }, { P::CompAttack, atk }, { P::CompRelease, rel } }));
        auto g = [&](size_t i) { return db(std::abs(o.l[i] / in.l[i])); };
        const double hot = g(down - 1), idle = g(up - 1);
        size_t a = up; while (g(a) > idle + 0.632 * (hot - idle)) ++a;
        size_t b = down; while (g(b) < hot + 0.632 * (idle - hot)) ++b;
        const double ta = (double) (a - up) / sr * 1000, tr = (double) (b - down) / sr * 1000;
        std::printf("  ATK %g -> %.2f, REL %g -> %.1f", (double) atk * 1000, ta, (double) rel * 1000, tr);
        CHECK(std::abs(ta / (atk * 1000) - 1) < 0.1, "attack %.2f", ta);
        CHECK(tr / (rel * 1000) > 0.9 && tr / (rel * 1000) < 1.35, "release %.2f", tr);
    }
    std::printf("\n");
    { Stereo in = sine(48000, 1000, 0.8, 48000); for (float& v : in.r) v *= 0.1f;      // stereo link
      Runner run(P::FxComp, 48000); const Stereo o = run(in, defaults(P::FxComp));
      CHECK(std::abs(db(rms(o.l, 24000, 48000) / rms(o.r, 24000, 48000)) - 20) < 0.01, "stereo link"); }

    // Multiband
    for (double sr : { 44100.0, 192000.0 }) for (float mix : { 1.f, 0.5f }) {
        const auto r = response(P::FxComp, with(P::FxComp, { { P::CompMulti, 1 }, { P::CompRatio, 1 }, { P::CompMix, mix } }), sr, 65536, 0.5f);
        double lo = 0, hi = 0;
        for (size_t i = (size_t) (20 * 65536 / sr); i < (size_t) (20000 * 65536 / sr); ++i) { lo = std::min(lo, r[i]); hi = std::max(hi, r[i]); }
        std::printf("multiband idle sum at %g, MIX %.1f: %+.3f / %+.3f dB\n", sr, (double) mix, lo, hi);
        CHECK(hi < 0.05 && lo > -0.05, "multiband sum not flat");
    }
    { Vec p = with(P::FxComp, { { P::CompMulti, 1 }, { P::CompRatio, 1 }, { P::CompLow, 6 }, { P::CompMid, -6 }, { P::CompHigh, 12 } });
      const auto r = response(P::FxComp, p, 48000, 65536, 0.1f); const auto at = [&](double hz) { return r[(size_t) (hz * 65536 / 48000)]; };
      std::printf("band gains +6 / -6 / +12 read: %.2f (30 Hz) %.2f (600 Hz) %.2f (12 kHz)\n", at(30), at(600), at(12000));
      CHECK(std::abs(at(30) - 6) < 0.3 && std::abs(at(600) + 6) < 0.3 && std::abs(at(12000) - 12) < 0.3, "band gains"); }
    std::printf("multiband gain (dB) by sine level     -80   -60   -50   -40   -30   -20   -10     0\n");
    for (auto [t, ra] : { std::pair<float, float> { -18, 4 }, { -36, 4 }, { -18, 1.5f }, { -60, 50 }, { 0, 4 } })
        for (double hz : { 50.0, 600.0, 8000.0 }) {
            std::printf("  THRESH %3.0f RATIO %4.1f  %5.0f Hz  ", (double) t, (double) ra, hz);
            const Vec p = with(P::FxComp, { { P::CompMulti, 1 }, { P::CompThresh, t }, { P::CompRatio, ra } });
            double prev = 1e9, quiet = 0, loud = 0;
            for (double in : { -80., -60., -50., -40., -30., -20., -10., 0. }) {
                const double g = steadyGain(p, hz, in);
                std::printf("%6.1f", g);
                if (in == -50) quiet = g;
                if (in == 0) loud = g;
                if (in >= -40) { CHECK(g <= prev + 0.2, "multiband gain must fall with level"); }
                prev = g;
            }
            std::printf("\n");
            if (t < -10 && ra > 3) CHECK(quiet > loud + 15, "multiband must lift quiet and hold loud: %.1f vs %.1f", quiet, loud);
        }
    for (float level : { 0.1f, 0.2f, 0.3f }) {
      const Stereo in = saw(48000, { 110, 164.8, 220 }, level, 96000);
      Runner run(P::FxComp, 48000); const Stereo o = run(in, with(P::FxComp, { { P::CompMulti, 1 } }));
      float pk = 0; for (float v : in.l) pk = std::max(pk, std::abs(v));
      const double g = loudness(o.l, 48000) - loudness(in.l, 48000);
      std::printf("multiband default on a saw chord peaking at %.1f dBFS: %+.1f dB loudness\n", db(pk), g); CHECK(g > -2 && g < 12, "multiband level %.1f", g); }
    { // a note after silence must not blast
      Stereo in(96000); const Stereo s = saw(48000, { 110 }, 0.4, 48000); std::copy(s.l.begin(), s.l.end(), in.l.begin() + 48000); in.r = in.l;
      Runner run(P::FxComp, 48000); const Stereo o = run(in, with(P::FxComp, { { P::CompMulti, 1 }, { P::CompThresh, -40 }, { P::CompRatio, 20 }, { P::CompAttack, 0.05f } }));
      float pi = 0, po = 0; for (size_t i = 48000; i < 52800; ++i) { pi = std::max(pi, std::abs(in.l[i])); po = std::max(po, std::abs(o.l[i])); }
      std::printf("multiband onset peak after silence: %+.1f dB re input\n", db(po / pi)); CHECK(po < pi * 3.2f, "onset burst"); }
}

// ---------------------------------------------------------------- EQ
static void testEq() {
    constexpr size_t kN = 1 << 19;                   // long enough for a 20 Hz bell at full Q to ring out
    double worst = 0; Rng r; r.seed(9); int count = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (int k = 0; k < 60; ++k) {
        Vec p = defaults(P::FxEq);
        for (size_t i = 2; i < p.size(); ++i) p[i] = randomPlain(P::FxEq, (int) i, r);
        if (k % 4 == 0) p[P::EqMix] = r.uni();
        const int sound = k % 3 == 1 ? 1 : 2;          // the drawn curve is the sounding one, for old sounds too
        const auto m = response(P::FxEq, p, sr, kN, 1.f, sound);
        for (double hz = 25; hz < std::min(20000.0, sr * 0.49); hz *= 1.07) {
            const size_t i = (size_t) std::lround(hz * (double) kN / sr);
            const float want = eqMagnitudeDb(p.data(), (float) ((double) i * sr / (double) kN), sr, sound);
            if (want < -70) continue;
            const double e = std::abs(m[i] - (double) want); ++count;
            if (e > worst) worst = e;
            CHECK(e < 0.5, "EQ response %.2f vs %.2f at %.0f Hz", m[i], (double) want, hz);
        }
    }
    std::printf("\nEQ measured vs eqMagnitudeDb: worst %.3f dB over %d points\n", worst, count);

    // Against the analog bell: H = (s^2 + sA/Q + 1) / (s^2 + s/(AQ) + 1), Q = 1 at 40 %
    std::printf("EQ vs analog at 44.1 kHz, +12 dB (largest error up to 20 kHz):");
    for (double f0 : { 100.0, 1000.0, 5000.0, 10000.0, 16000.0 }) {
        const Vec p = with(P::FxEq, { { P::EqMidFreq, (float) f0 }, { P::EqMidGain, 12 } });
        double bell = 0, shelf = 0;
        const double A = std::pow(10, 12 / 40.0);
        const Vec hs = with(P::FxEq, { { P::EqHighFreq, (float) f0 }, { P::EqHighGain, 12 } });
        for (double hz = 20; hz < 20000; hz *= 1.05) {
            const double x = hz / f0, Q = 1.0, Qs = 0.7071;
            const std::complex<double> s(0, x);
            const double b = db(std::abs((s * s + s * A / Q + 1.0) / (s * s + s / (A * Q) + 1.0)));
            const double h = db(std::abs(A * (A * s * s + std::sqrt(A) / Qs * s + 1.0) / (s * s + std::sqrt(A) / Qs * s + A)));
            bell = std::max(bell, std::abs(b - (double) eqMagnitudeDb(p.data(), (float) hz, 44100)));
            shelf = std::max(shelf, std::abs(h - (double) eqMagnitudeDb(hs.data(), (float) hz, 44100)));
        }
        std::printf("  %.0f Hz bell %.2f shelf %.2f", f0, bell, shelf);
        CHECK(bell < 1.5 && shelf < 1.5, "EQ cramped at %.0f: %.2f %.2f", f0, bell, shelf);
    }
    std::printf("\n");
    // All bands, boosts and cuts, narrow and wide, against the analog curves they stand for. Before 1.1.3 wide, deep cuts were up to 22 dB off (Patch::sound 1).
    double now = 0, before = 0;
    const auto shape = [](double q, double a, double b, double c) { return std::exp(a + q * (b + q * c)); };
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (float gain : { -24.f, -12.f, -3.f, 3.f, 12.f, 24.f }) for (float q : { 0.f, 0.2f, 0.4f, 0.7f, 1.f }) for (float f0 : { 60.f, 1000.f, 3000.f, 5000.f, 8000.f, 12000.f, 16000.f, 20000.f }) {
        const Vec bell = with(P::FxEq, { { P::EqMidFreq, f0 }, { P::EqMidGain, gain }, { P::EqMidQ, q } }), high = with(P::FxEq, { { P::EqHighFreq, f0 }, { P::EqHighGain, gain }, { P::EqHighQ, q } }),
                  low = with(P::FxEq, { { P::EqLowFreq, f0 }, { P::EqLowGain, gain }, { P::EqLowQ, q } });
        const EqCurve b(bell.data(), sr), b1(bell.data(), sr, 1), h(high.data(), sr), l(low.data(), sr);
        const double A = std::pow(10, gain / 40.0), Q = shape(q, -1.204, 2.557, 1.132), Qs = shape(q, -1.050, 1.7585, 0), sq = std::sqrt(A);
        for (double hz = 20; hz < 18500; hz *= 1.06) {
            const std::complex<double> s(0, hz / f0), ss = s * s; const float at = (float) hz;
            const double wb = db(std::abs((ss + s * A / Q + 1.0) / (ss + s / (A * Q) + 1.0))), wh = db(std::abs(A * (A * ss + sq / Qs * s + 1.0) / (ss + sq / Qs * s + A))), wl = db(std::abs(A * (ss + sq / Qs * s + A) / (A * ss + sq / Qs * s + 1.0)));
            const double e = std::max({ std::abs(b.db(at) - wb), std::abs(h.db(at) - wh), std::abs(l.db(at) - wl) }); before = std::max(before, std::abs(b1.db(at) - wb));
            now = std::max(now, e); CHECK(e < 1.0, "EQ %.2f dB off at %.0f Hz (band %.0f Hz, %+.0f dB, Q %.1f, %.0f)", e, hz, (double) f0, (double) gain, (double) q, sr);
        }
    }
    double pass = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (float q : { 0.f, 0.2f, 0.4f, 0.7f, 1.f }) for (float f0 : { 30.f, 200.f, 1000.f, 3000.f, 5000.f, 8000.f, 12000.f, 16000.f, 20000.f }) {
        const Vec lo = with(P::FxEq, { { P::EqLowType, 2 }, { P::EqLowFreq, f0 }, { P::EqLowQ, q } }), hi = with(P::FxEq, { { P::EqHighType, 2 }, { P::EqHighFreq, f0 }, { P::EqHighQ, q } });
        const EqCurve l(lo.data(), sr), h(hi.data(), sr); const double Q = shape(q, -0.916, 0.374, 2.621);
        for (double hz = 20; hz < 18500; hz *= 1.06) {
            const std::complex<double> s(0, hz / f0), den = s * s + s / Q + 1.0; const double wl = db(std::abs(s * s / den)), wh = db(std::abs(1.0 / den));
            if (wl > -36) pass = std::max(pass, std::abs(l.db((float) hz) - wl));
            if (wh > -36) pass = std::max(pass, std::abs(h.db((float) hz) - wh));
        }
    }
    std::printf("EQ vs analog, high and low pass down to -36 dB: largest error %.2f dB\n", pass); CHECK(pass < 1.2, "pass filters %.2f dB off", pass);
    std::printf("EQ vs analog, all bands up to 18.5 kHz: largest error %.2f dB, before 1.1.3 %.1f dB\n", now, before); CHECK(before > 15, "the old equalizer is no longer the old one");
    const Vec cuts = with(P::FxEq, { { P::EqLowType, 2 }, { P::EqLowFreq, 200 }, { P::EqHighType, 2 }, { P::EqHighFreq, 5000 } });
    CHECK(std::abs(eqMagnitudeDb(cuts.data(), 200, 48000) + 3) < 0.3 && std::abs(eqMagnitudeDb(cuts.data(), 5000, 48000) + 3) < 0.4, "cut corners");
    CHECK(eqMagnitudeDb(cuts.data(), 50, 48000) < -22 && eqMagnitudeDb(cuts.data(), 20000, 48000) < -20, "cut slopes");
}

// ---------------------------------------------------------------- filter + utility
static void testFilterAndUtility() {
    const auto r = response(P::FxFilter, with(P::FxFilter, { { P::FfCutoff, 1000 }, { P::FfRes, 0 } }), 48000);
    const auto at = [&](double hz) { return r[(size_t) (hz * 32768 / 48000)]; };
    std::printf("\nFX filter LP 24 at 1 kHz: %.1f dB at 100 Hz, %.1f dB at 4 kHz\n", at(100), at(4000));
    CHECK(std::abs(at(100)) < 1 && at(4000) < -35, "FX filter lowpass");

    const double sr = 48000; const size_t n = 48000;
    Stereo in(n); const Stereo lo = sine(sr, 50, 0.4, n), hi = sine(sr, 2000, 0.3, n);
    for (size_t i = 0; i < n; ++i) { in.l[i] = lo.l[i] + hi.l[i]; in.r[i] = -in.l[i] + 0.1f; }
    auto side = [&](const Vec& p, double hz) { Runner run(P::FxUtil, sr); Stereo o = run(in, p); for (size_t i = 0; i < n; ++i) o.l[i] = 0.5f * (o.l[i] - o.r[i]); return toneLevel(o.l, hz, sr, n / 2, n); };
    const double lowRef = side(defaults(P::FxUtil), 50), highRef = side(defaults(P::FxUtil), 2000);
    const Vec bm = with(P::FxUtil, { { P::UtiBassMono, 200 } });
    std::printf("utility BASS MONO 200: side at 50 Hz %.1f dB, at 2 kHz %.2f dB\n", db(side(bm, 50) / lowRef), db(side(bm, 2000) / highRef));
    CHECK(db(side(bm, 50) / lowRef) < -20 && std::abs(db(side(bm, 2000) / highRef)) < 0.1, "bass mono");
    CHECK(side(with(P::FxUtil, { { P::UtiWidth, 0 } }), 2000) < 1e-6, "width 0");
    CHECK(std::abs(side(with(P::FxUtil, { { P::UtiWidth, 2 } }), 2000) / highRef - 2) < 0.001, "width 2");
    const Stereo m = sine(sr, 1000, 0.5, 9600);
    for (float pan : { -1.f, -0.5f, 0.5f, 1.f }) {
        Runner run(P::FxUtil, sr); const Stereo o = run(m, with(P::FxUtil, { { P::UtiPan, pan } }));
        const double l = rms(o.l, 4800, 9600), q = rms(o.r, 4800, 9600), ref = rms(m.l, 4800, 9600);
        CHECK(std::abs((l * l + q * q) / (2 * ref * ref) - 1) < 0.001, "pan power"); CHECK((pan < 0) == (l > q), "pan side");
        if (pan == 1.f) CHECK(l < 1e-6, "hard pan leaks %g", l);
    }
    { Runner run(P::FxUtil, sr); const Stereo o = run(m, with(P::FxUtil, { { P::UtiGain, -12 } })); CHECK(std::abs(db(rms(o.l, 4800, 9600) / rms(m.l, 4800, 9600)) + 12) < 0.01, "gain"); }
}

// ---------------------------------------------------------------- clicks
// A click is energy above 10 kHz that neither steady state has. Smooth programme (a 100 Hz sine) makes it stand out.
static double burstLevel(Vec h, double sr, size_t sw) {
    const size_t n = h.size();
    for (int k = 0; k < 4; ++k) {                              // four one-pole highpasses at 10 kHz
        const double c = std::exp(-2 * kPiD * 10000 / sr); double x1 = 0, y1 = 0;
        for (float& v : h) { const double y = 0.5 * (1 + c) * (v - x1) + c * y1; x1 = v; y1 = y; v = (float) y; }
    }
    auto peak = [&](size_t s, size_t e) { double m = 0; for (size_t i = s; i < e; ++i) m = std::max(m, (double) std::abs(h[i])); return m; };
    const double steady = std::max(peak(12000, sw - 10), peak(n - 9600, n)), burst = peak(sw - 10, sw + 9600);
    return db((std::max(0.0, burst - steady) + 1e-9) / 0.4);
}
static double clickLevel(int id, const Vec& a, const Vec& b, double sr = 48000) {
    const size_t n = 48000, sw = 24000;
    Runner run(id, sr);
    const Stereo o = run.run(sine(sr, 100, 0.4, n), [&](size_t pos) { return pos >= sw ? b.data() : a.data(); });
    return burstLevel(o.l, sr, sw);
}
static void testClicks() {
    std::printf("\nclicks: excess >10 kHz burst re signal, worst case\n");
    double w = -200; int wa = 0, wb = 0;
    for (int a = 0; a < 14; ++a) for (int b = 0; b < 14; ++b) if (a != b) { const double c = clickLevel(P::FxDist, dist(a, 0.5f), dist(b, 0.5f)); if (c > w) { w = c; wa = a; wb = b; } }
    std::printf("  distortion mode switch     %.1f dB (%s -> %s)\n", w, distModeNames()[(size_t) wa].c_str(), distModeNames()[(size_t) wb].c_str());
    CHECK(w < -45, "mode switch click");
    { // the detector itself: the same change without any fade, as two spliced steady states
      Runner ra(P::FxDist, 48000), rb(P::FxDist, 48000); const Stereo in = sine(48000, 100, 0.4, 48000);
      const Stereo x = ra(in, dist(1, .5f)), y = rb(in, dist(8, .5f)); double worst = 0;
      for (size_t at = 24000; at < 24480; at += 48) worst = std::max(worst, (double) std::abs(x.l[at] - y.l[at]));
      Runner u(P::FxUtil, 48000); Stereo z = x; for (size_t i = 24100; i < z.size(); ++i) z.l[i] = y.l[i];
      const double c = burstLevel(z.l, 48000, 24100); std::printf("  (reference: hard splice    %.1f dB, step %.2f)\n", c, worst); CHECK(c > -36, "click detector is blind"); }
    auto jump = [&](const char* what, int id, const Vec& a, const Vec& b, double limit = -50) {
        const double c = std::max(clickLevel(id, a, b), clickLevel(id, b, a));
        std::printf("  %-26s %.1f dB\n", what, c); CHECK(c < limit, "%s clicks: %.1f dB", what, c);
    };
    const int D = P::FxDist, C = P::FxComp, E_ = P::FxEq, U = P::FxUtil;
    jump("dist MIX 0 <-> 1", D, with(D, { { P::DistMode, 1 }, { P::DistMix, 0 } }), with(D, { { P::DistMode, 1 } }));
    jump("dist DRIVE 0 <-> 0.6", D, dist(1, 0), dist(1, 0.6f));
    jump("dist BIAS -1 <-> 1", D, dist(1, .3f, -1), dist(1, .3f, 1));
    jump("dist OUT -24 <-> 12", D, with(D, { { P::DistMode, 1 }, { P::DistOut, -24 } }), with(D, { { P::DistMode, 1 }, { P::DistOut, 12 } }), -45);
    jump("dist FILTER Off <-> Post", D, dist(1, .2f), with(D, { { P::DistMode, 1 }, { P::DistDrive, .2f }, { P::DistFilt, 2 }, { P::DistMorph, 1 } }));
    jump("dist filter FREQ jump", D, with(D, { { P::DistMode, 1 }, { P::DistFilt, 2 }, { P::DistFreq, 30 } }), with(D, { { P::DistMode, 1 }, { P::DistFilt, 2 }, { P::DistFreq, 9000 } }));
    jump("comp MULTI", C, with(C, { { P::CompMulti, 0 } }), with(C, { { P::CompMulti, 1 } }));
    jump("comp THRESH / RATIO", C, with(C, { { P::CompThresh, 0 }, { P::CompRatio, 1 } }), with(C, { { P::CompThresh, -60 }, { P::CompRatio, 50 } }));
    jump("comp GAIN -12 <-> 30", C, with(C, { { P::CompGain, -12 } }), with(C, { { P::CompGain, 30 } }), -30);
    jump("eq low type HP <-> Peak", E_, with(E_, { { P::EqLowType, 2 }, { P::EqLowGain, 12 } }), with(E_, { { P::EqLowType, 1 }, { P::EqLowGain, 12 } }));
    jump("eq gain -24 <-> 24", E_, with(E_, { { P::EqLowGain, -24 } }), with(E_, { { P::EqLowGain, 24 } }), -30);
    jump("eq freq 20 <-> 20k", E_, with(E_, { { P::EqMidGain, 12 }, { P::EqMidFreq, 20 } }), with(E_, { { P::EqMidGain, 12 }, { P::EqMidFreq, 20000 } }));
    jump("util PAN -1 <-> 1", U, with(U, { { P::UtiPan, -1 } }), with(U, { { P::UtiPan, 1 } }));
    jump("util BASS MONO", U, with(U, { { P::UtiBassMono, 20 }, { P::UtiWidth, 2 } }), with(U, { { P::UtiBassMono, 1000 }, { P::UtiWidth, 0 } }));
    // An 8 Hz LFO writing every parameter once per 32 samples: control-rate steps would show as a 1.5 kHz comb
    for (auto [id, k, lo, hi] : { std::array<float, 4> { (float) D, P::DistDrive, 0.f, .5f }, { (float) D, P::DistOut, -24, 6 }, { (float) D, P::DistBias, -.8f, .8f }, { (float) C, P::CompGain, -12, 12 },
                                  { (float) E_, P::EqLowGain, -18, 18 }, { (float) U, P::UtiGain, -24, 6 }, { (float) U, P::UtiPan, -1, 1 } }) {
        Vec p = defaults((int) id); if ((int) id == D) p[P::DistMode] = 1;
        Runner run((int) id, 48000);
        const Stereo o = run.run(sine(48000, 100, 0.2, 96000), [&](size_t pos) { p[(size_t) k] = lo + (hi - lo) * (float) (0.5 - 0.5 * std::cos(2 * kPiD * 8 * (double) pos / 48000)); return p.data(); });
        double z = 0; for (double hz : { 1400., 1500., 1600., 2900., 3000., 3100. }) z = std::max(z, toneLevel(o.l, hz, 48000, 48000, 96000));
        const double rel = db(z / toneLevel(o.l, 100, 48000, 48000, 96000));
        std::printf("  8 Hz LFO on %-24s %.1f dB zipper\n", paramDef(P::fx((int) id, (int) k)).id.c_str(), rel); CHECK(rel < -60, "zipper noise %.1f", rel);
    }
    jump("fx filter MIX", P::FxFilter, with(P::FxFilter, { { P::FfMix, 0 } }), with(P::FxFilter, { { P::FfMix, 1 }, { P::FfCutoff, 300 } }));
}

// ---------------------------------------------------------------- robustness
static void testFuzz() {
    size_t calls = 0;
    for (const auto& u : kUnits) for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
        auto fx = make(u.id); fx->prepare(sr); fx->reset();
        Rng r; r.seed((uint32_t) (u.id * 131 + (int) (sr / 100)));
        Vec p = defaults(u.id); double ph = 0; bool bad = false;
        for (int k = 0; k < 12000; ++k) {
            for (size_t i = 1; i < p.size(); ++i) if (r.uni() < 0.15f) p[i] = randomPlain(u.id, (int) i, r);
            const int n = 1 + (int) (r.next() % kCtl), kind = (k / 40) % 8;
            float L[kCtl], R[kCtl];
            for (int i = 0; i < n; ++i) {
                ph += 0.01 + 0.0001 * (k % 700); ph -= std::floor(ph);
                L[i] = kind == 0 ? 0.f : (kind == 1 ? r.bi() : (kind == 6 ? 1e30f * r.bi() : (kind == 7 && i == 3 ? NAN : (float) std::sin(2 * kPiD * ph))));
                R[i] = kind == 7 && i == 5 ? INFINITY : (kind == 2 ? 1e-30f * r.bi() : L[i] * 0.7f);
            }
            fx->process(L, R, n, p.data(), kT); ++calls;
            for (int i = 0; i < n; ++i) for (float v : { L[i], R[i] }) {
                if (! std::isfinite(v)) bad = true;
            }
        }
        CHECK(! bad, "%s non-finite output at %g", u.name, sr);
        // recovery after abuse: silence decays to true silence, then the unit sounds like a fresh one
        const Vec q = defaults(u.id); Runner a(u.id, sr); a.u = std::move(fx);
        const Stereo tail = a(Stereo((size_t) (sr * 3)), q);
        float last = 0; for (size_t i = tail.size() - 1000; i < tail.size(); ++i) last = std::max({ last, std::abs(tail.l[i]), std::abs(tail.r[i]) });
        CHECK(last < 1e-7f, "%s does not settle to silence (%g) at %g", u.name, (double) last, sr);
        size_t denormal = 0; for (float v : tail.l) denormal += v != 0.f && std::abs(v) < 1.2e-38f;
        CHECK(denormal < 200, "%s puts out %zu denormals", u.name, denormal);
        Runner b(u.id, sr); b(Stereo((size_t) (sr * 3)), q);
        const Stereo s = saw(sr, { 110 }, 0.4, (size_t) (sr * 0.5)), oa = a(s, q), ob = b(s, q);
        const double d = db(rms(oa.l, oa.size() / 2, oa.size()) / rms(ob.l, ob.size() / 2, ob.size()));
        CHECK(std::abs(d) < 0.3, "%s does not recover: %+.2f dB at %g", u.name, d, sr);
    }
    std::printf("\nfuzz: %zu calls over all params at 44.1-192 kHz, n 1..32, NaN / Inf / 1e30 input: finite, recovers\n", calls);

    std::printf("loudest output for 0 dBFS programme, any settings:");
    for (const auto& u : kUnits) {
        auto fx = make(u.id); fx->prepare(48000); fx->reset();
        Rng r; r.seed(4242); Vec p = defaults(u.id); double ph = 0; float pk = 0;
        for (int k = 0; k < 60000; ++k) {
            for (size_t i = 1; i < p.size(); ++i) if (r.uni() < 0.05f) p[i] = randomPlain(u.id, (int) i, r);
            float L[kCtl], R[kCtl];
            for (int i = 0; i < kCtl; ++i) { ph += 0.002 + 0.00005 * (k / 60 % 400); ph -= std::floor(ph); L[i] = (float) (2 * ph - 1); R[i] = -0.8f * L[i]; }
            fx->process(L, R, kCtl, p.data(), kT);
            for (float v : L) pk = std::max(pk, std::abs(v));
        }
        std::printf("  %s %+.0f", u.name, db(pk));
        CHECK(pk < 1e4, "%s runs away: %g", u.name, (double) pk);
    }
    std::printf(" dBFS\n");

    // The result must not depend on how the host slices its blocks. Each unit gets static, busy settings.
    double worst = -300; const char* who = "";
    for (const auto& u : kUnits) {
        Vec p = defaults(u.id);
        if (u.id == P::FxEq) { p[P::EqLowGain] = 9; p[P::EqHighGain] = -9; }
        if (u.id == P::FxComp) p[P::CompMulti] = 1;
        if (u.id == P::FxFilter) p[P::FfCutoff] = 900;
        const Stereo in = saw(48000, { 110 }, 0.4, 24000);
        Runner a(u.id, 48000), b(u.id, 48000);
        const Stereo x = a(in, p), y = b(in, p, true);
        double e = 0; for (size_t i = 0; i < in.size(); ++i) e = std::max(e, (double) std::abs(x.l[i] - y.l[i]));
        if (db(e) > worst) { worst = db(e); who = u.name; }
        CHECK(e < 1e-3, "%s depends on block slicing: %.1f dB", u.name, db(e));
    }
    std::printf("block slicing difference: worst %.1f dB (%s)\n", worst, who);
}

static void testTiming() {
    { const auto t0 = std::chrono::steady_clock::now(); auto a = makeDistortion(); a->prepare(48000); const auto t1 = std::chrono::steady_clock::now(); a->prepare(48000);
      std::printf("\nDistortion::prepare: %.1f ms first in the process, %.2f ms after\n", std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count()); }
    std::printf("\nns per stereo sample (static params / all params moving)\n");
    struct Row { const char* name; int id; Vec p; double budget; double sr; };
    std::vector<Row> rows;
    for (int m = 0; m < 14; ++m) rows.push_back({ distModeNames()[(size_t) m].c_str(), P::FxDist, dist(m, 0.6f), 90, 48000 });
    rows.push_back({ "Tube + Pre filter", P::FxDist, with(P::FxDist, { { P::DistFilt, 1 } }), 120, 48000 });
    rows.push_back({ "Hard Clip 96k", P::FxDist, dist(2, 0.6f), 90, 96000 });
    rows.push_back({ "Hard Clip 192k", P::FxDist, dist(2, 0.6f), 90, 192000 });
    rows.push_back({ "Bitcrusher", P::FxCrush, defaults(P::FxCrush), 25, 48000 });
    rows.push_back({ "Compressor", P::FxComp, defaults(P::FxComp), 25, 48000 });
    rows.push_back({ "Comp multiband", P::FxComp, with(P::FxComp, { { P::CompMulti, 1 } }), 60, 48000 });
    rows.push_back({ "EQ 3 bands", P::FxEq, with(P::FxEq, { { P::EqLowGain, 6 }, { P::EqMidGain, -6 }, { P::EqHighGain, 6 } }), 25, 48000 });
    rows.push_back({ "FX Filter LP 24", P::FxFilter, with(P::FxFilter, { { P::FfCutoff, 1000 } }), 25, 48000 });
    rows.push_back({ "Utility", P::FxUtil, with(P::FxUtil, { { P::UtiWidth, 1.3f }, { P::UtiBassMono, 120 }, { P::UtiGain, 1 } }), 25, 48000 });
    const char* dc = std::getenv("ICHOR_TIMING_SLACK"); const double slack = dc ? std::atof(dc) : 3.0;
    for (const auto& row : rows) {
        double best[2] { 1e9, 1e9 };
        const Stereo in = saw(row.sr, { 110 }, 0.4, 9600);
        for (int moving = 0; moving < 2; ++moving) {
            Vec q = row.p;
            for (size_t i = 1; i < q.size(); ++i) {
                const auto& d = paramDef(P::fx(row.id, (int) i));
                if (! d.stepped()) q[i] = toPlain(P::fx(row.id, (int) i), std::clamp(toNorm(P::fx(row.id, (int) i), q[i]) + (i & 1 ? 0.05f : -0.05f), 0.02f, 0.98f));
            }
            Runner run(row.id, row.sr);
            for (int k = 0; k < 12; ++k) {
                const auto t0 = std::chrono::steady_clock::now();
                const Stereo o = run.run(in, [&](size_t pos) { return moving && ((pos / 32) & 1) ? q.data() : row.p.data(); });
                const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / (double) in.size();
                if (o.l[100] < 100) best[moving] = std::min(best[moving], ns);
            }
        }
        std::printf("  %-20s %6.1f / %6.1f   (budget %.0f)\n", row.name, best[0], best[1], row.budget);
        CHECK(best[0] < row.budget * slack, "%s too slow: %.1f ns", row.name, best[0]);
    }
    // Decay into silence must not get slower (denormals)
    for (const auto& u : kUnits) {
        Runner run(u.id, 48000); Vec p = defaults(u.id);
        if (u.id == P::FxEq) p[P::EqLowGain] = 6;
        if (u.id == P::FxComp) p[P::CompMulti] = 1;
        if (u.id == P::FxFilter) p[P::FfCutoff] = 500;
        double busy = 1e9, quiet = 0; const Stereo loud = noise(4800, 0.3f), none(4800);
        std::array<double, 40> window; window.fill(1e9);            // per window the best of 5 tails, then the worst window
        for (int rep = 0; rep < 5; ++rep) {
            run(saw(48000, { 110 }, 0.4, 4800), p);
            for (double& w : window) { const auto t0 = std::chrono::steady_clock::now(); run(none, p); w = std::min(w, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count()); }
        }
        for (double w : window) quiet = std::max(quiet, w);
        for (int k = 0; k < 10; ++k) { const auto t0 = std::chrono::steady_clock::now(); run(loud, p); busy = std::min(busy, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count()); }
        std::printf("  %-20s %6.1f ns slowest 100 ms of a tail, %.1f ns busy\n", u.name, quiet / 4800, busy / 4800);
        CHECK(quiet < busy * 2.5, "%s slows down in silence: %.1f vs %.1f ns", u.name, quiet / 4800, busy / 4800);
    }
}

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    const std::pair<const char*, void (*)()> tests[] { { "identity", testIdentity }, { "alias", testAlias }, { "loudness", testLoudness }, { "signatures", testSignatures },
        { "misc", testDistortionMisc }, { "crusher", testCrusher }, { "comp", testCompressor }, { "eq", testEq }, { "util", testFilterAndUtility },
        { "clicks", testClicks }, { "fuzz", testFuzz }, { "timing", testTiming } };
    for (const auto& [name, fn] : tests) if (only.empty() || only == name) fn();
    std::printf("\n%d failures\n", fails);
    return fails ? 1 : 0;
}
