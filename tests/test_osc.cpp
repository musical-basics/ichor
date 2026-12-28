// Wavetable oscillator: pitch, aliasing, warps, unison, stereo, continuity, speed.
#include "dsp/WavetableOsc.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
using namespace ichor;

static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Buf = std::vector<float>;
using Cx = std::complex<double>;

static void fft(std::vector<Cx>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        std::vector<Cx> w(len / 2);
        for (size_t k = 0; k < len / 2; ++k) w[k] = std::polar(1.0, -2 * M_PI * (double) k / (double) len);
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) { const Cx u = a[i + k], v = a[i + k + len / 2] * w[k]; a[i + k] = u + v; a[i + k + len / 2] = u - v; }
    }
}
// Amplitude per bin through a Kaiser window (side lobes below -140 dB, main lobe +/-6 bins)
static constexpr int kLobe = 6;
static std::vector<double> spectrum(const Buf& x, size_t from, size_t n) {
    static std::vector<double> win;
    if (win.size() != n) {
        auto bessel = [](double v) { double t = 1, r = 1; for (int k = 1; k < 60; ++k) { t *= v * v / (4.0 * k * k); r += t; } return r; };
        win.resize(n); double sum = 0;
        for (size_t i = 0; i < n; ++i) { const double u = 2 * ((double) i + 0.5) / (double) n - 1; sum += win[i] = bessel(16 * std::sqrt(1 - u * u)); }
        for (auto& w : win) w /= sum;
    }
    std::vector<Cx> a(n);
    for (size_t i = 0; i < n; ++i) a[i] = (double) x[from + i] * win[i];
    fft(a);
    std::vector<double> m(n / 2);
    for (size_t i = 0; i < n / 2; ++i) m[i] = std::abs(a[i]) * 2;
    return m;
}
static double rms(const Buf& x, size_t from = 0) { double s = 0; for (size_t i = from; i < x.size(); ++i) s += (double) x[i] * x[i]; return std::sqrt(s / (double) (x.size() - from)); }
static double db(double g) { return 20 * std::log10(std::max(g, 1e-15)); }

struct Rig {
    std::vector<float> p = std::vector<float>(P::kOscCount);
    double sr = 48000;
    float hz = 220;
    const Wavetable* table = nullptr;
    uint32_t seed = 1;
    Buf L, R, M, bus;                                   // bus: modulator, silent when empty
    std::vector<int> sizes { 32 };
    bool selfFeed = false;
    std::function<void(int, Rig&)> perCall;             // (samples rendered so far, rig)

    Rig() { for (int i = 0; i < P::kOscCount; ++i) p[(size_t) i] = paramDef(P::osc(0, i)).def; p[P::OscPhaseRand] = 0; p[P::OscPhase] = 0; p[P::OscLevel] = 1; }
    float& operator[](int i) { return p[(size_t) i]; }
    void warp(int slot, int mode, float amt) { p[slot ? P::OscWarp2 : P::OscWarp1] = (float) mode; p[slot ? P::OscWarp2Amt : P::OscWarp1Amt] = amt; }
    Rig& run(int total) {
        WavetableOsc o; o.prepare(sr); o.noteOn(p.data(), seed);
        L.assign((size_t) total, 0); R = M = L;
        float b[kCtl] {}, self[kCtl] {}, l[kCtl + 1], r[kCtl + 1], m[kCtl + 1];
        for (int at = 0, k = 0; at < total; ++k) {
            const int n = std::min(sizes[(size_t) k % sizes.size()], total - at);
            if (perCall) perCall(at, *this);
            if (! bus.empty()) for (int i = 0; i < n; ++i) b[i] = bus[(size_t) (at + i) % bus.size()];
            const float* s = selfFeed ? self : b;
            l[n] = r[n] = m[n] = 1234.f;
            o.render(p.data(), hz, { { s, s, s }, s, s }, *table, l, r, m, n);
            CHECK(l[n] == 1234.f && r[n] == 1234.f && m[n] == 1234.f, "wrote past n");
            for (int i = 0; i < n; ++i) { L[(size_t) (at + i)] = l[i]; R[(size_t) (at + i)] = r[i]; M[(size_t) (at + i)] = self[i] = m[i]; }
            at += n;
        }
        return *this;
    }
};
static bool finite(const Buf& x, float lim = 100) { for (float v : x) if (! (std::abs(v) < lim)) return false; return true; }

static const Wavetable *saw, *sine, *rich;             // rich: many frames
static constexpr int N = 1 << 15;

// A frequency near hz whose folded harmonics all land well between the real ones
static float binHz(float hz, double sr, int& bin) {
    bin = std::max(2 * kLobe + 4, (int) std::lround(hz * N / sr));
    for (;; ++bin) { const double off = (double) (N % bin) / bin; if (off > 0.2 && off < 0.42) return (float) (bin * sr / N); }
}

struct Alias { double worst, total, audible; };         // dB: strongest spur / all spurs / spurs below 18 kHz, relative to the signal
static Alias aliasIn(const Buf& x, int bin, double sr) {
    const auto s = spectrum(x, x.size() - N, N);
    double sig = 0, bad = 0, low = 0, worst = 0;
    for (int i = kLobe; i < N / 2; ++i) {
        const double e = s[(size_t) i] * s[(size_t) i];
        const int off = std::min(i % bin, bin - i % bin);
        if (off <= kLobe) sig += e;
        else { bad += e; worst = std::max(worst, s[(size_t) i]); if (i * sr / N < 18000) low += e; }
    }
    return { db(worst / std::sqrt(sig)), db(std::sqrt(bad / sig)), db(std::sqrt(low / sig)) };
}
static Alias aliasOf(Rig& g, float hz) {
    int bin; g.hz = binHz(hz, g.sr, bin);
    g.run(N + 4096);
    return aliasIn(g.M, bin, g.sr);
}

// Mean frequency from the phase advance of the fundamental between two windows far apart
static double measureHz(const Buf& x, double sr, double about) {
    const size_t win = (size_t) (0.25 * sr);
    auto phaseAt = [&](size_t from) {
        const size_t n = win; Cx s = 0;
        for (size_t i = 0; i < n; ++i) s += (0.5 - 0.5 * std::cos(2 * M_PI * ((double) i + 0.5) / (double) n)) * (double) x[from + i] * std::polar(1.0, -2 * M_PI * about * (double) (from + i) / sr);
        return std::arg(s);
    };
    const size_t gap = x.size() - win;
    double d = phaseAt(gap) - phaseAt(0); d -= 2 * M_PI * std::round(d / (2 * M_PI));
    return about + d / (2 * M_PI) * sr / (double) gap;
}

static void pitch() {
    double worst = 0;
    for (double sr : { 44100., 48000., 96000., 192000. })
        for (float note : { 24.f, 45.3f, 60.f, 84.f, 108.f })
            for (int c = 0; c < 3; ++c) {
                Rig g; g.sr = sr; g.table = sine; g.hz = noteToHz(note);
                double want = g.hz;
                if (c == 1) { g[P::OscOctave] = -1; g[P::OscSemi] = 7; g[P::OscFine] = -31; want *= std::exp2((-12 + 7 - 0.31) / 12); }
                if (c == 2) { g[P::OscKeytrack] = 0; want = 261.6255653; }
                worst = std::max(worst, std::abs(1200 * std::log2(measureHz(g.run((int) sr).M, sr, want) / want)));
            }
    std::printf("pitch: worst error %.5f cents\n", worst);
    CHECK(worst < 0.1, "pitch %f", worst);
}

static void aliasing() {
    for (double sr : { 44100., 48000., 96000., 192000. }) {
        Rig g; g.sr = sr; g.table = saw;
        const Alias a = aliasOf(g, 2093);
        double worst = -200, worstNote = 0;
        for (float note = 24; note <= 115; note += 1.7f) { const double w = aliasOf(g, noteToHz(note)).total; if (w > worst) { worst = w; worstNote = note; } }
        std::printf("alias, saw %6.0f Hz: C7 strongest spur %.1f dB, sum %.1f dB; worst note %.0f sum %.1f dB\n", sr, a.worst, a.total, worstNote, worst);
        CHECK(a.worst < -80 && a.total < -80, "C7 alias at %.0f", sr);
        CHECK(worst < -80, "alias at note %.0f", worstNote);
    }
    // A slow glide across mip boundaries must not step in level or brightness
    Rig g; g.table = saw;
    g.perCall = [](int at, Rig& q) { q.hz = 1000.f * std::exp2((float) at / 96000.f); };
    g.run(96000 * 2);
    double jump = 0, prev = 0;
    for (size_t i = 0; i + 960 <= g.M.size(); i += 960) {
        double e = 0;
        for (size_t k = 1; k < 960; ++k) { const double d = g.M[i + k] - g.M[i + k - 1]; e += d * d; }     // brightness-weighted
        if (i) jump = std::max(jump, std::abs(10 * std::log10(e / prev)));
        prev = e;
    }
    std::printf("glide 1-4 kHz: largest brightness change per 20 ms %.2f dB\n", jump);
    CHECK(jump < 0.6, "mip step in glide: %f dB", jump);
}

static bool phaseWarp(int m) { return m >= WarpSync && m <= WarpSineRemap && m != WarpQuantize; }
static bool bipolar(int m) { return m == WarpBendPM || m == WarpAsymPM; }

static Buf sineBus(double hz, double sr, size_t n = 1 << 18) { Buf b(n); for (size_t i = 0; i < n; ++i) b[i] = (float) std::sin(2 * M_PI * hz * (double) i / sr); return b; }

static void warps() {
    std::printf("warp           change@0.5 @1   level@0.5     @1.0      alias below 18 kHz, C3 / C5 / C7 at 0.45\n");
    for (int m = 1; m < kNumWarps; ++m) {
        const char* name = warpNames()[(size_t) m].c_str();
        for (int slot = 0; slot < 2; ++slot) {
            // resting amount is bit-exact neutral
            Rig dry; dry.table = rich; dry[P::OscPos] = 0.37f; dry[P::OscUnison] = 5; dry.bus = sineBus(300, 48000, 4096);
            Rig wet = dry; wet.warp(slot, m, bipolar(m) ? 0.5f : 0.f);
            dry.run(8192); wet.run(8192);
            CHECK(dry.L == wet.L && dry.M == wet.M, "%s slot %d not neutral at rest", name, slot + 1);
            // and there is no jump just above it
            wet.warp(slot, m, bipolar(m) ? 0.50005f : 0.0001f); wet.run(8192);
            Buf diff(8192); for (size_t i = 0; i < 8192; ++i) diff[i] = wet.M[i] - dry.M[i];
            CHECK(rms(diff) < 0.05 * rms(dry.M), "%s slot %d jumps when leaving rest: %.1f dB", name, slot + 1, db(rms(diff) / rms(dry.M)));
        }
        // spectrum change against the plain table
        double change[2] {}, level[2] {};
        {
            int bin; Rig g; g.table = saw; g.hz = binHz(131, 48000, bin); g.bus = sineBus(g.hz * 1.5, 48000);
            const auto plain = spectrum(g.run(N + 4096).M, 4096, N);
            const double ref = rms(g.M);
            for (int k = 0; k < 2; ++k) {
                g.warp(0, m, k ? 1.f : (bipolar(m) ? 0.75f : 0.5f));
                level[k] = db(rms(g.run(N + 4096).M) / ref);
                const auto sp = spectrum(g.M, 4096, N);
                double e = 0, r = 0;
                for (size_t i = 0; i < sp.size(); ++i) { e += (sp[i] - plain[i]) * (sp[i] - plain[i]); r += plain[i] * plain[i]; }
                change[k] = std::sqrt(e / r);
            }
        }
        CHECK(change[0] > 0.05 && change[1] > 0.15, "%s barely changes the spectrum (%f, %f)", name, change[0], change[1]);
        CHECK(level[0] > -14 && level[0] < 7 && level[1] > -20 && level[1] < 7, "%s level %f %f", name, level[0], level[1]);
        double alias[3] {};
        int k = 0;
        for (float hz : { 131.f, 523.f, 2093.f }) {
            Rig g; g.table = saw; int bin; const float f = binHz(hz, 48000, bin);
            g.warp(0, m, bipolar(m) ? 0.72f : 0.45f);
            g.perCall = [f](int at, Rig& q) { q.bus.resize(32); for (int i = 0; i < 32; ++i) q.bus[(size_t) ((at + i) % 32)] = (float) std::sin(2 * M_PI * f * (at + i) / 48000); };
            alias[k++] = aliasOf(g, hz).audible;
        }
        std::printf("%-14s %6.2f %5.2f   %7.1f %7.1f dB   ", name, change[0], change[1], level[0], level[1]);
        if (m == WarpFmNoise) std::printf("(noise)\n"); else std::printf("%6.1f %6.1f %6.1f dB\n", alias[0], alias[1], alias[2]);
        if (phaseWarp(m)) CHECK(alias[0] < -60 && alias[1] < -45 && alias[2] < -40, "%s aliases", name);
        if (m >= WarpFmA && m <= WarpFmSub) CHECK(alias[0] < -60 && alias[1] < -45, "%s aliases", name);
    }
}

// FM, AM and RM by another oscillator playing the same saw
static void sawModulators() {
    for (int m : { (int) WarpFmA, (int) WarpAmA, (int) WarpRmA }) {
        double r[2] {};
        for (int k = 0; k < 2; ++k) {
            const float hz = k ? 523.f : 131.f;
            int bin; Rig mod; mod.table = saw; mod.hz = binHz(hz, 48000, bin); mod[P::OscPhase] = 77; mod.run(N + 4096);
            Rig g; g.table = saw; g.bus = mod.M; g.warp(0, m, 0.5f);
            r[k] = aliasOf(g, hz).audible;
        }
        std::printf("%s from a saw at 0.5: alias %.1f dB at C3, %.1f dB at C5\n", warpNames()[(size_t) m].c_str(), r[0], r[1]);
        CHECK(r[0] < (m == WarpFmA ? -28 : -75) && r[1] < (m == WarpFmA ? -24 : -60), "%s with a saw modulator aliases", warpNames()[(size_t) m].c_str());
    }
}

static void extremes() {
    // Every mode pair at hostile settings, with everything jumping between calls
    Rng rng; rng.seed(99);
    int renders = 0;
    for (double sr : { 44100., 192000. })
        for (int a = 0; a < kNumWarps; ++a)
            for (int b = 0; b < kNumWarps; ++b) {
                Rig g; g.sr = sr; g.table = (a + b) & 1 ? rich : saw; g.sizes = { 32, 1, 7, 32, 3, 20 };
                g.bus = sineBus(1234, sr, 4096); for (auto& v : g.bus) v *= 1.4f;
                g.seed = rng.next();
                g.perCall = [&](int, Rig& q) {
                    q.warp(0, a, rng.next() & 1 ? 1.f : rng.uni()); q.warp(1, b, rng.next() & 1 ? 1.f : rng.uni());
                    q[P::OscPos] = rng.next() & 1 ? 1.f : rng.uni(); q[P::OscUnison] = (float) (1 + rng.next() % 16); q[P::OscDetune] = rng.uni();
                    q[P::OscLevel] = rng.uni(); q[P::OscPan] = rng.bi(); q[P::OscOctave] = (float) (int) (rng.next() % 9) - 4;
                    q.hz = noteToHz(rng.uni() * 135);
                };
                g.run(900); ++renders;
                CHECK(finite(g.L, 8) && finite(g.R, 8) && finite(g.M, 8), "%s + %s not bounded", warpNames()[(size_t) a].c_str(), warpNames()[(size_t) b].c_str());
            }
    // Broken inputs must neither escape nor stick
    Rig g; g.table = saw; g.warp(0, WarpFmA, 0.5f); g.warp(1, WarpRmA, 1);
    g.perCall = [](int at, Rig& q) {
        const bool bad = at < 640; const int k = (at / 32) % 5;
        q.bus.assign(32, bad && k == 0 ? NAN : (bad && k == 1 ? 1e30f : 0.5f));
        q.hz = bad && k == 2 ? NAN : (bad && k == 3 ? 1e12f : 220.f);
        q[P::OscPos] = bad && k == 4 ? NAN : 0.f;
    };
    g.run(8192);
    CHECK(finite(g.M, 8) && rms(g.M, 4096) > 0.05, "did not recover from bad input");
    // Feedback: the oscillator modulating itself
    for (int m = WarpFmA; m < kNumWarps; ++m)
        for (float uni : { 1.f, 16.f }) {
            Rig f; f.table = saw; f.hz = 55; f.selfFeed = true; f[P::OscUnison] = uni; f[P::OscDetune] = 0.03f; f.warp(0, m, 1); f.warp(1, m, 1);
            f.run(96000);
            CHECK(finite(f.M, 12), "%s feedback runs away", warpNames()[(size_t) m].c_str());
        }
    std::printf("extremes: %d mode pairs bounded, feedback bounded\n", renders);
}

static double meanRms(Rig& g, int seeds, int len) {
    double e = 0;
    for (int i = 0; i < seeds; ++i) { g.seed = (uint32_t) i * 7919u + 3; g.run(len); const double l = rms(g.L), r = rms(g.R); e += l * l + r * r; }
    return db(std::sqrt(e / seeds));
}

static void unison() {
    double lo = 1e9, hi = -1e9;
    std::printf("unison level (RAND 1):");
    for (int n : { 1, 2, 3, 4, 5, 7, 8, 12, 16 }) {
        Rig g; g.table = saw; g[P::OscPhaseRand] = 1; g[P::OscUnison] = (float) n; g[P::OscDetune] = 0.25f; g[P::OscBlend] = 0.75f; g[P::OscWidth] = 1;
        const double l = meanRms(g, 24, 24000); lo = std::min(lo, l); hi = std::max(hi, l);
        std::printf(" %d:%.1f", n, l);
    }
    std::printf(" dB, spread %.2f dB\n", hi - lo);
    CHECK(hi - lo < 1.0, "unison count changes the level by %f dB", hi - lo);
    // identical copies must not add up either
    Rig one; one.table = saw; one.run(24000);
    Rig many = one; many[P::OscUnison] = 16; many[P::OscDetune] = 0; many.run(24000);
    CHECK(std::abs(db(rms(many.M) / rms(one.M))) < 0.1, "undetuned unison level %f dB", db(rms(many.M) / rms(one.M)));
    // blend and width keep the level
    for (int id : { (int) P::OscBlend, (int) P::OscWidth, (int) P::OscPan })
        for (float v : { 0.f, 0.5f, 1.f }) {
            Rig g; g.table = saw; g[P::OscPhaseRand] = 1; g[P::OscUnison] = 7; g[P::OscDetune] = 0.25f; g[(int) id] = v;
            CHECK(std::abs(meanRms(g, 24, 24000) - lo) < 1.5, "param %d = %.1f moves the level to %.1f dB", id, v, meanRms(g, 24, 24000));
        }
    // outer voices sit one semitone out at full detune
    Rig d; d.table = sine; d.hz = 440; d[P::OscUnison] = 2; d[P::OscDetune] = 1; d[P::OscWidth] = 1; d.run(48000);
    const double cl = 1200 * std::log2(measureHz(d.L, 48000, 415.3) / 440), cr = 1200 * std::log2(measureHz(d.R, 48000, 466.2) / 440);
    std::printf("full detune, 2 voices: %.1f / %.1f cents\n", cl, cr);
    CHECK(std::abs(cl + 100) < 5 && std::abs(cr - 100) < 5, "detune range");
}

static void stereo() {
    auto corr = [](const Rig& g) { double lr = 0, ll = 0, rr = 0; for (size_t i = 0; i < g.L.size(); ++i) { lr += (double) g.L[i] * g.R[i]; ll += (double) g.L[i] * g.L[i]; rr += (double) g.R[i] * g.R[i]; } return lr / std::sqrt(ll * rr); };
    Rig g; g.table = saw; g[P::OscPhaseRand] = 1; g[P::OscUnison] = 8; g[P::OscDetune] = 0.3f;
    g[P::OscWidth] = 0; g.run(48000);
    double worst = 0; for (size_t i = 0; i < g.L.size(); ++i) worst = std::max(worst, (double) std::abs(g.L[i] - g.R[i]));
    CHECK(worst < 1e-5, "width 0 is not mono");
    const double narrow = corr(g);
    g[P::OscWidth] = 1; g.run(96000);
    const double wideC = corr(g), balance = db(rms(g.L) / rms(g.R));
    std::printf("stereo: correlation %.3f at WIDTH 0, %.3f at WIDTH 1; balance %.2f dB\n", narrow, wideC, balance);
    CHECK(wideC < 0.6, "width 1 too narrow: %f", wideC); CHECK(std::abs(balance) < 2.5, "lopsided: %f dB", balance);
    for (float pan : { -1.f, 1.f }) {
        g[P::OscPan] = pan; g.run(9600);
        CHECK(rms(pan < 0 ? g.R : g.L) < 1e-5 && rms(pan < 0 ? g.L : g.R) > 0.2, "hard pan");
    }
    Rig c; c.table = saw; c.run(4800);
    CHECK(std::abs(rms(c.L) / rms(c.M) - std::sqrt(0.5)) < 1e-3, "centre is -3 dB per side");
}

static void continuity() {
    // call sizes must not matter for a static patch
    double worst = 0; const char* worstName = "";
    for (int m = 0; m < kNumWarps; ++m) {
        Rig a; a.table = rich; a[P::OscPos] = 0.4f; a[P::OscUnison] = 3; a.hz = 333; a.bus = sineBus(200, 48000, 48000);
        a.warp(0, m, 0.6f); a.warp(1, (m * 7 + 3) % kNumWarps, 0.35f);
        Rig b = a; b.sizes = { 1, 32, 5, 17, 2, 3, 31, 8, 4 };
        a.run(24000); b.run(24000);
        CHECK(rms(a.L) > 0.01, "%s is silent", warpNames()[(size_t) m].c_str());
        for (size_t i = 0; i < a.L.size(); ++i) { const double d = std::abs(a.L[i] - b.L[i]); if (d > worst) { worst = d; worstName = warpNames()[(size_t) m].c_str(); } }
    }
    std::printf("call-size invariance: worst sample difference %.1e (%s)\n", worst, worstName);
    CHECK(worst < 2e-3, "output depends on call size: %f", worst);

    // identical attacks with RAND 0, different ones with RAND 1, repeatable per seed
    Rig a; a.table = saw; a[P::OscUnison] = 7; a[P::OscPhase] = 90; a.seed = 5; a.run(4096);
    Rig b = a; b.seed = 1234567; b.run(4096); CHECK(a.L == b.L && a.R == b.R, "RAND 0 attacks differ");
    b[P::OscPhaseRand] = 1; b.run(4096); Rig c = b; c.run(4096); CHECK(b.L == c.L, "same seed differs");
    c.seed = 1234568; c.run(4096); CHECK(b.L != c.L, "RAND 1 attacks identical");

    // parameter jumps: no sample-to-sample step beyond what the signal does by itself plus the one-call ramp
    auto maxStep = [](const Buf& x, size_t from, size_t to) { double d = 0; for (size_t i = from + 1; i < to; ++i) d = std::max(d, (double) std::abs(x[i] - x[i - 1])); return d; };
    struct Jump { int id; float a, b; };
    for (const Jump j : { Jump { P::OscLevel, 0, 1 }, { P::OscLevel, 1, 0 }, { P::OscPan, -1, 1 }, { P::OscPos, 0, 1 }, { P::OscPos, 1, 0 }, { P::OscUnison, 1, 16 }, { P::OscUnison, 16, 1 },
                          { P::OscBlend, 0, 1 }, { P::OscWidth, 0, 1 }, { P::OscDetune, 0, 1 }, { P::OscOctave, -2, 1 }, { P::OscOctave, 1, -2 }, { P::OscKeytrack, 1, 0 },
                          { P::OscFine, -100, 100 }, { P::OscSemi, -12, 12 } }) {
        Rig g; g.table = sine; g.hz = 110; g[P::OscUnison] = 3; g[P::OscPos] = 0;
        g.perCall = [j](int at, Rig& q) { q[j.id] = at < 6400 ? j.a : j.b; };
        g.run(12800);
        const double calm = std::max(maxStep(g.L, 0, 6400), maxStep(g.L, 6500, 12800)), at = maxStep(g.L, 6390, 6500);
        CHECK(at < calm + 0.075, "%s %g -> %g clicks: step %.3f, normally %.3f", paramDef(P::osc(0, j.id)).id.c_str(), j.a, j.b, at, calm);
    }
    double worstMode = 0;
    for (int m = 0; m < kNumWarps; ++m)
        for (int to = 0; to < kNumWarps; ++to) {
            Rig g; g.table = sine; g.hz = 97; g[P::OscPos] = 0; g.bus = sineBus(97, 48000, 48000);
            g.perCall = [m, to](int at, Rig& q) { q.warp(0, at < 6400 ? m : to, 0.3f); };
            g.run(12800);
            const double calm = std::max(maxStep(g.M, 0, 6400), maxStep(g.M, 6500, 12800)), at = maxStep(g.M, 6390, 6500);
            worstMode = std::max(worstMode, at - calm);
            CHECK(at < calm + 0.06, "%s -> %s clicks: step %.3f, normally %.3f", warpNames()[(size_t) m].c_str(), warpNames()[(size_t) to].c_str(), at, calm);
        }
    {
        Rig g; g.table = sine; g.hz = 97; const Wavetable* other = rich;
        g.perCall = [other](int at, Rig& q) { if (at >= 6400) q.table = other; };
        g.run(12800);
        CHECK(maxStep(g.M, 6390, 6420) < 0.3, "table change clicks: %f", maxStep(g.M, 6390, 6420));
    }
    // smooth modulation at control rate against the same modulation applied every sample: what is left is zipper noise
    double zipper = -200; std::string zipperName;
    auto compare = [&](const std::string& name, float limit, const std::function<void(double, Rig&)>& set) {
        Rig x; x.table = rich; x.hz = 110; x.bus = sineBus(110, 48000, 4800);
        x.perCall = [&set, &x](int at, Rig& q) { set((at + x.sizes[0]) / 48000.0, q); };
        set(0, x);
        Rig y = x; y.sizes = { 1 };
        y.perCall = [&set](int at, Rig& q) { set((at + 1) / 48000.0, q); };
        x.run(48000); y.run(48000);
        Buf diff(48000); for (size_t i = 0; i < diff.size(); ++i) diff[i] = x.L[i] - y.L[i];
        const double z = db(rms(diff) / rms(y.L));
        if (z > zipper) { zipper = z; zipperName = name; }
        CHECK(z < limit, "%s zippers: %.1f dB", name.c_str(), z);
    };
    compare("level", -50, [](double t, Rig& q) { q[P::OscLevel] = (float) (0.5 + 0.4 * std::sin(2 * M_PI * 6 * t)); });
    compare("pan", -45, [](double t, Rig& q) { q[P::OscPan] = (float) std::sin(2 * M_PI * 6 * t); });
    compare("pos", -45, [](double t, Rig& q) { q[P::OscPos] = (float) (0.5 + 0.4 * std::sin(2 * M_PI * 6 * t)); });
    compare("vibrato", -35, [](double t, Rig& q) { q[P::OscFine] = (float) (50 * std::sin(2 * M_PI * 6 * t)); });
    for (int m : { (int) WarpSync, (int) WarpBendP, (int) WarpAsymP, (int) WarpPWM, (int) WarpMirror, (int) WarpFold, (int) WarpSineRemap, (int) WarpFmA, (int) WarpRmA })
        compare(warpNames()[(size_t) m], -28, [m](double t, Rig& q) { q.warp(0, m, (float) (0.4 + 0.2 * std::sin(2 * M_PI * 3 * t))); });
    std::printf("mode changes: largest extra step %.3f; zipper worst %.1f dB (%s)\n", worstMode, zipper, zipperName.c_str());

    Rig quiet; quiet.table = saw; quiet[P::OscLevel] = 0; quiet[P::OscUnison] = 4; quiet.run(4800);
    CHECK(rms(quiet.L) == 0 && rms(quiet.R) == 0 && rms(quiet.M) > 0.2, "level 0 must silence L/R but not mono");
}

static void speed() {
    auto time = [&](int uni, float hz, int m1, int m2 = WarpOff) {
        Rig g; g[P::OscUnison] = (float) uni; g[P::OscPos] = 0.43f; g[P::OscDetune] = 0.25f; g[P::OscPhaseRand] = 1; g.warp(0, m1, 0.4f); g.warp(1, m2, 0.4f);
        WavetableOsc o; o.prepare(48000); o.noteOn(g.p.data(), 1);
        float l[kCtl], r[kCtl], m[kCtl], bus[kCtl]; for (int i = 0; i < kCtl; ++i) bus[i] = std::sin((float) i * 0.2f);
        const FmBuses fm { { bus, bus, bus }, bus, bus };
        double best = 1e9; float keep = 0;
        for (int rep = 0; rep < 12; ++rep) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int k = 0; k < 1500; ++k) { o.render(g.p.data(), hz, fm, *rich, l, r, m, kCtl); keep += l[1]; }
            best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count());
        }
        CHECK(std::isfinite(keep), "speed");
        return best / 1500 / kCtl / uni;
    };
    const double plain = time(16, 220, WarpOff);
    std::printf("ns per sample per voice, 16 voices at 220 Hz: no warp %.2f (1 voice %.2f)\n ", plain, time(1, 220, WarpOff));
    for (int m = 1; m < kNumWarps; ++m) std::printf(" %s %.1f", warpNames()[(size_t) m].c_str(), time(16, 220, m));
    std::printf("\n  Bend + & FM A %.1f, Sync & PWM %.1f, Sync at 1500 Hz %.1f\n", time(16, 220, WarpBendP, WarpFmA), time(16, 220, WarpSync, WarpPWM), time(16, 1500, WarpSync));
#ifdef NDEBUG
    CHECK(plain < 8, "far too slow: %f", plain);
#endif
}

int main() {
    auto& bank = WavetableBank::instance();
    auto named = [&](const char* n) { for (size_t i = 0; i < wavetableNames().size(); ++i) if (wavetableNames()[i] == n) return bank.ensure((int) i); return bank.ensure(0); };
    saw = named("Analog Saw"); sine = named("Sine to Saw"); rich = named("Growl 1");
    pitch(); aliasing(); warps(); sawModulators(); extremes(); unison(); stereo(); continuity(); speed();
    std::printf("%d failures\n", fails);
    return fails != 0;
}
