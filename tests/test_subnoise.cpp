// Sub oscillator and noise colours: pitch, aliasing, slopes, loudness, stereo, clicks, extremes.
#include "dsp/SubNoise.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <functional>
#include <vector>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Vec = std::vector<float>;
struct Stereo { Vec L, R, M; };
static const double kRates[] { 44100, 48000, 96000, 192000 };
static const double kPiD = 3.14159265358979323846;

static double dB(double power) { return 10 * std::log10(std::max(power, 1e-30)); }
static double power(const Vec& v) { double s = 0; for (float x : v) s += (double) x * x; return s / (double) v.size(); }
static double peak(const Vec& v) { double m = 0; for (float x : v) m = std::max(m, (double) std::abs(x)); return m; }
static double jump(const Vec& v, size_t a, size_t b) { double m = 0; for (size_t i = std::max<size_t>(a, 1); i < b; ++i) m = std::max(m, (double) std::abs(v[i] - v[i - 1])); return m; }

static void fft(std::vector<std::complex<double>>& x) {
    const size_t n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j |= b; if (i < j) std::swap(x[i], x[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> step = std::polar(1.0, -2 * kPiD / (double) len);
        for (size_t i = 0; i < n; i += len) { std::complex<double> w = 1; for (size_t k = 0; k < len / 2; ++k, w *= step) { const auto u = x[i + k], v = x[i + k + len / 2] * w; x[i + k] = u + v; x[i + k + len / 2] = u - v; } }
    }
}
// Averaged power spectrum with a 4-term Blackman-Harris window (-92 dB side lobes).
static std::vector<double> spectrum(const Vec& v, size_t size) {
    std::vector<double> out(size / 2);
    int frames = 0;
    for (size_t at = 0; at + size <= v.size(); at += size / 2, ++frames) {
        std::vector<std::complex<double>> x(size);
        for (size_t i = 0; i < size; ++i) {
            const double a = 2 * kPiD * (double) i / (double) size;
            x[i] = v[at + i] * (0.35875 - 0.48829 * std::cos(a) + 0.14128 * std::cos(2 * a) - 0.01168 * std::cos(3 * a));
        }
        fft(x);
        for (size_t i = 0; i < size / 2; ++i) out[i] += std::norm(x[i]);
    }
    for (auto& p : out) p /= frames;
    return out;
}
static double band(const std::vector<double>& s, double sr, double lo, double hi) {      // mean density
    const double bin = sr / 2 / (double) s.size();
    double sum = 0; int n = 0;
    for (size_t i = (size_t) std::ceil(lo / bin); i < s.size() && (double) i * bin < hi; ++i, ++n) sum += s[i];
    return sum / std::max(n, 1);
}
static double slope(const std::vector<double>& s, double sr, double lo, double hi) {     // dB per octave over third-octaves
    double sx = 0, sy = 0, sxx = 0, sxy = 0; int n = 0;
    for (double f = lo; f * 1.26 <= hi * 1.001; f *= 1.26, ++n) { const double x = std::log2(f), y = dB(band(s, sr, f, f * 1.26)); sx += x; sy += y; sxx += x * x; sxy += x * y; }
    return (n * sxy - sx * sy) / (n * sxx - sx * sx);
}
static double centroid(const std::vector<double>& s, double sr) {   // log-frequency centre of the audible power
    const double bin = sr / 2 / (double) s.size();
    double a = 0, b = 0;
    for (size_t i = (size_t) (20 / bin) + 1; i < s.size() && (double) i * bin < 20000; ++i) { a += s[i] * std::log2((double) i * bin); b += s[i]; }
    return std::exp2(a / b);
}
// ITU-R BS.1770 K-weighted mean power.
static double loudness(const Vec& v, double sr) {
    double c[2][5];
    { const double q = 0.7071752369554196, k = std::tan(kPiD * 1681.974450955533 / sr), vh = std::pow(10, 3.999843853973347 / 20), vb = std::pow(vh, 0.4996667741545416), a0 = 1 + k / q + k * k;
      const double t[5] { (vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 }; std::copy(t, t + 5, c[0]); }
    { const double q = 0.5003270373238773, k = std::tan(kPiD * 38.13547087602444 / sr), a0 = 1 + k / q + k * k;
      const double t[5] { 1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 }; std::copy(t, t + 5, c[1]); }
    double z[2][2] {}, sum = 0;
    for (float in : v) {
        double x = in;
        for (int i = 0; i < 2; ++i) { const double y = c[i][0] * x + z[i][0]; z[i][0] = c[i][1] * x - c[i][3] * y + z[i][1]; z[i][1] = c[i][2] * x - c[i][4] * y; x = y; }
        sum += x * x;
    }
    return dB(sum / (double) v.size());
}
// Peak above a steep 6 kHz high-pass: a click in a low sine shows up here and nothing else does.
static double clickPeak(const Vec& v, double sr) {       // skips the onset
    Vec y(v.begin() + (long) (0.03 * sr), v.end());
    for (int pass = 0; pass < 3; ++pass) {
        const double k = std::tan(kPiD * 6000 / sr), a0 = 1 + k * 1.41421356 + k * k;
        const double b0 = 1 / a0, a1 = 2 * (k * k - 1) / a0, a2 = (1 - k * 1.41421356 + k * k) / a0;
        double s1 = 0, s2 = 0;
        if (pass == 0) for (size_t i = 0; i < 480; ++i) y[i] *= (float) (0.5 - 0.5 * std::cos(kPiD * (double) i / 480));
        for (float& x : y) { const double in = x, o = b0 * in + s1; s1 = -2 * b0 * in - a1 * o + s2; s2 = b0 * in - a2 * o; x = (float) o; }
    }
    return 20 * std::log10(std::max(peak(y), 1e-9));
}

struct SubPatch { float v[P::kSubCount] { 1, 0, 0, 0, 1, 0, 0 }; float hz = 55; };
struct NoisePatch { float v[P::kNoiseCount] { 1, 0, 1, 0, 0.5f, 0, 0, 0 }; float hz = 261.6256f; };

template <class Osc, class Pt>
static Stereo run(Osc& o, Pt p, double sr, double sec, const std::function<void(Pt&, int)>& change = {}, int block = kCtl) {
    const int total = (int) (sr * sec);
    Stereo s { Vec((size_t) total), Vec((size_t) total), Vec((size_t) total) };
    for (int i = 0; i < total;) {
        const int n = std::min(block, total - i);
        if (change) change(p, i);
        o.render(p.v, p.hz, &s.L[(size_t) i], &s.R[(size_t) i], &s.M[(size_t) i], n);
        i += n;
    }
    return s;
}
static Stereo sub(SubPatch p, double sr, double sec, const std::function<void(SubPatch&, int)>& change = {}, int block = kCtl) {
    SubOsc o; o.prepare(sr); o.noteOn(p.v);
    return run<SubOsc, SubPatch>(o, p, sr, sec, change, block);
}
static Stereo noise(NoisePatch p, double sr, double sec, uint32_t seed = 1, const std::function<void(NoisePatch&, int)>& change = {}, int block = kCtl) {
    NoiseOsc o; o.prepare(sr); o.noteOn(p.v, seed);
    return run<NoiseOsc, NoisePatch>(o, p, sr, sec, change, block);
}
static NoisePatch colour(int type, float tone = 0.5f, float width = 0, float key = 0, float hz = 261.6256f) {
    NoisePatch p; p.v[P::NoiType] = (float) type; p.v[P::NoiTone] = tone; p.v[P::NoiWidth] = width; p.v[P::NoiKeytrack] = key; p.hz = hz; return p;
}
static const char* noiseName(int t) { return noiseNames()[(size_t) t].c_str(); }
static const char* subName(int s) { return subShapeNames()[(size_t) s].c_str(); }

// ------------------------------------------------------------------ sub

static void subPitch() {
    double worst = 0;
    for (double sr : kRates) for (int s = 0; s < 6; ++s)
        for (auto [hz, oct, semi] : { std::tuple { 27.5f, 0, 0 }, { 110.f, -1, 0 }, { 440.f, -1, 7 }, { 261.63f, 2, -5 } }) {
            SubPatch p; p.hz = hz; p.v[P::SubShape] = (float) s; p.v[P::SubOctave] = (float) oct; p.v[P::SubSemi] = (float) semi;
            const auto x = sub(p, sr, 4).M;
            const double want = hz * std::exp2(oct + semi / 12.0);
            // rising zero crossings, interpolated, first to last
            double first = -1, last = 0; int count = 0;
            for (size_t i = 1; i < x.size(); ++i) if (x[i - 1] < 0 && x[i] >= 0) { last = (double) i - x[i] / (double) (x[i] - x[i - 1]); if (first < 0) first = last; else ++count; }
            const double cents = 1200 * std::log2(count * sr / (last - first) / want);
            worst = std::max(worst, std::abs(cents));
            CHECK(std::abs(cents) < 0.5, "%s %.0f Hz at %.0f: %.3f cents", subName(s), want, sr, cents);
        }
    std::printf("sub pitch: worst error %.4f cents\n", worst);
}

static void subLevels() {
    std::printf("sub level at 55 Hz (RMS dB / peak):");
    for (int s = 0; s < 6; ++s) for (double sr : kRates) {
        SubPatch p; p.v[P::SubShape] = (float) s;
        const auto x = sub(p, sr, 2);
        const double r = dB(power(x.M));
        double dc = 0; for (float v : x.M) dc += v;
        CHECK(std::abs(r + 4.77) < 0.15, "%s rms %.2f dB at %.0f", subName(s), r, sr);
        CHECK(std::abs(dc / (double) x.M.size()) < 2e-3, "%s DC %.4f", subName(s), dc / (double) x.M.size());
        CHECK(std::abs(dB(power(x.L)) - r + 3.01) < 0.05 && x.L == x.R, "%s centre pan", subName(s));
        if (sr == 48000) std::printf("  %s %.2f/%.2f", subName(s), r, peak(x.M));
    }
    SubPatch p; p.v[P::SubPan] = 1;
    const auto x = sub(p, 48000, 1);
    CHECK(peak(x.L) < 1e-5 && std::abs(dB(power(x.R) / power(x.M))) < 0.01, "hard right");
    std::printf("\n");
}

static void subAlias() {
    // Largest component that is not a harmonic, relative to the fundamental: below 16 kHz / anywhere.
    std::printf("sub alias at 44.1k, dBc (<16k / all):\n");
    for (float hz : { 233.f, 1307.f, 1481.f, 3733.f, 8372.f, 13290.f }) {
        std::printf("  %7.0f Hz", hz);
        for (int s = 0; s < 6; ++s) {
            SubPatch p; p.hz = hz / 16; p.v[P::SubOctave] = 4; p.v[P::SubShape] = (float) s;
            const size_t size = 32768;
            const auto sp = spectrum(sub(p, 44100, 3).M, size);
            const double bin = 44100.0 / (double) size;
            double fund = 0, low = 0, all = 0;
            for (size_t i = 8; i < sp.size(); ++i) {
                const double f = (double) i * bin, h = std::round(f / hz);
                if (std::abs(f - hz) < 6 * bin) fund = std::max(fund, sp[i]);
                if (h >= 1 && std::abs(f - h * hz) < 6 * bin) continue;
                all = std::max(all, sp[i]);
                if (f < 16000) low = std::max(low, sp[i]);
            }
            std::printf("  %s %.0f/%.0f", subName(s), dB(low / fund), dB(all / fund));
            CHECK(dB(low / fund) < -68, "%s at %.0f Hz aliases %.1f dBc", subName(s), hz, dB(low / fund));
            CHECK(dB(all / fund) < -30, "%s at %.0f Hz aliases %.1f dBc near Nyquist", subName(s), hz, dB(all / fund));
        }
        std::printf("\n");
    }
    for (double sr : kRates) for (int s = 0; s < 6; ++s) {
        SubPatch p; p.hz = 12543.85f; p.v[P::SubOctave] = 4; p.v[P::SubSemi] = 12; p.v[P::SubShape] = (float) s;
        CHECK(peak(sub(p, sr, 0.1).M) < 1e-6, "%s above Nyquist must be silent", subName(s));
    }
    // Both renderers must agree where they meet (1/32 cycle per sample).
    for (int s = 2; s < 6; ++s) {
        SubPatch p; p.hz = 44100.f / 32 * 0.999995f; p.v[P::SubShape] = (float) s;
        const auto a = sub(p, 44100, 0.02).M; p.hz *= 1.00001f; const auto b = sub(p, 44100, 0.02).M;
        double e = 0; for (size_t i = 0; i < 200; ++i) e = std::max(e, (double) std::abs(a[i] - b[i]));
        CHECK(e < 0.02, "%s renderer hand-over differs by %.4f", subName(s), e);
    }
}

static void subAttack() {
    double worstFirst = 0;
    for (double sr : kRates) for (int s = 0; s < 6; ++s) {
        SubPatch p; p.v[P::SubShape] = (float) s;
        const Stereo clean = sub(p, sr, 0.05);
        SubOsc o; o.prepare(sr); o.noteOn(p.v);
        for (int k = 0; k < 5; ++k) {
            SubPatch q = p; q.hz = 90.f + 17.f * (float) k; q.v[P::SubShape] = (float) ((s + k) % 6); q.v[P::SubLevel] = 0.3f; q.v[P::SubPan] = -0.5f;
            run<SubOsc, SubPatch>(o, q, sr, 0.0137 * (k + 1));
            o.noteOn(p.v);
            const Stereo again = run<SubOsc, SubPatch>(o, p, sr, 0.05);
            CHECK(again.L == clean.L && again.R == clean.R && again.M == clean.M, "%s attack differs between notes", subName(s));
        }
        worstFirst = std::max(worstFirst, (double) std::abs(clean.M[0]));
        CHECK(std::abs(clean.M[0]) < 0.01 && clean.M[4] > 0, "%s starts at %.4f, then %.4f", subName(s), clean.M[0], clean.M[4]);
        const auto fine = sub(p, sr, 0.05, {}, 1).M;
        double e = 0; for (size_t i = 0; i < fine.size(); ++i) e = std::max(e, (double) std::abs(fine[i] - clean.M[i]));
        CHECK(e < 2e-3, "%s depends on block size by %.5f", subName(s), e);
    }
    std::printf("sub attack: bit-identical across notes, worst first sample %.5f\n", worstFirst);
}

static void subClicks() {
    const double sr = 48000;
    SubPatch sine; sine.hz = 60;
    double worst = -200;
    for (int block : { 1, 7, 32 }) {
        auto every = [&](std::function<void(SubPatch&, bool)> f) {
            return std::function<void(SubPatch&, int)>([=](SubPatch& p, int i) { f(p, ((i / 3360) & 1) != 0); });
        };
        const std::pair<const char*, std::function<void(SubPatch&, int)>> cases[] {
            { "level", every([](SubPatch& p, bool b) { p.v[P::SubLevel] = b ? 0.f : 1.f; }) },
            { "pan", every([](SubPatch& p, bool b) { p.v[P::SubPan] = b ? -1.f : 1.f; }) },
            { "shape", every([](SubPatch& p, bool b) { p.v[P::SubShape] = b ? 1.f : 0.f; }) },
        };
        for (const auto& [name, f] : cases) {
            const auto x = sub(sine, sr, 1, f, block);
            const double c = std::max(clickPeak(x.L, sr), clickPeak(x.M, sr));
            worst = std::max(worst, c);
            CHECK(c < -60, "sub %s jump clicks: %.1f dB above 6 kHz, block %d", name, c, block);
        }
    }
    {   // The voice's way of toggling: start at level 0, and one last block with ON = 0.
        SubPatch p; p.hz = 60; p.v[P::SubLevel] = 0;
        SubOsc o; o.prepare(sr); o.noteOn(p.v); p.v[P::SubLevel] = 1;
        for (int s = 4; s < 6; ++s) {
            p.v[P::SubShape] = (float) s; SubPatch q = p; q.v[P::SubLevel] = 0; o.noteOn(q.v);
            const auto in = run<SubOsc, SubPatch>(o, p, sr, 0.05);
            CHECK(peak(Vec(in.L.begin(), in.L.begin() + 16)) < 0.08 && peak(in.L) > 0.4, "%s fade-in starts at %.3f", subName(s), peak(Vec(in.L.begin(), in.L.begin() + 16)));
        }
        p.v[P::SubShape] = 0; o.noteOn(p.v);
        run<SubOsc, SubPatch>(o, p, sr, 0.0541);      // a crest of the sine
        p.v[P::SubOn] = 0;
        const auto out = run<SubOsc, SubPatch>(o, p, sr, 32 / sr);
        CHECK(std::abs(out.L[31]) < 1e-6 && std::abs(out.M[31]) < 1e-6 && out.M[0] > 0.7 && jump(out.M, 0, 32) < 0.03, "switching off must reach silence in one block");
    }
    // Between any two shapes no step may exceed what the shapes themselves contain.
    for (int a = 0; a < 6; ++a) for (int b = 0; b < 6; ++b) for (int at = 4800; at < 5600; at += 97) {
        SubPatch p; p.hz = 60; p.v[P::SubShape] = (float) a;
        const auto x = sub(p, sr, 0.2, [=](SubPatch& q, int i) { q.v[P::SubShape] = (float) (i < at ? a : b); }).M;
        const double steady = std::max(jump(x, 1000, 4700), jump(x, 6400, x.size()));
        CHECK(jump(x, 4700, 6400) < steady * 1.05 + 0.002, "%s -> %s jumps %.3f (steady %.3f)", subName(a), subName(b), jump(x, 4700, 6400), steady);
    }
    auto hard = sub(sine, sr, 1).L;
    for (size_t i = 0; i < hard.size(); ++i) if ((i / 3360) & 1) hard[i] = 0;
    std::printf("sub clicks: worst residue above 6 kHz %.1f dB re full scale (same switching without smoothing: %.1f dB)\n", worst, clickPeak(hard, sr));
}

// ------------------------------------------------------------------ noise

static void noiseSlopes() {
    const double want[5] { 0, -3.01, -6.02, 3.01, 6.02 };
    std::printf("slopes, dB/oct 150 Hz - 12 kHz (44.1 / 48 / 96 / 192k):\n");
    for (int t = 0; t < 5; ++t) {
        std::printf("  %-7s", noiseName(t));
        for (double sr : kRates) {
            const auto s = spectrum(noise(colour(t), sr, 20).M, sr > 60000 ? 16384 : 8192);
            const double k = slope(s, sr, 150, 12000);
            std::printf(" %6.2f", k);
            CHECK(std::abs(k - want[t]) < 0.3, "%s slope %.2f at %.0f", noiseName(t), k, sr);
            for (double f = 200; f < 9000; f *= 2) {     // and straight, not just right on average
                const double local = dB(band(s, sr, f * 0.9, f * 1.1) / band(s, sr, 900, 1100)) - want[t] * std::log2(f / 1000);
                CHECK(std::abs(local) < 1.2, "%s is %.2f dB off its line at %.0f Hz, %.0f", noiseName(t), local, f, sr);
            }
        }
        std::printf("\n");
    }
}

static double longTerm(int t, float tone, double sr, double* top = nullptr) {
    const bool slow = t == 5 || t >= 7;
    const int notes = slow ? 5 : 2;
    double sum = 0;
    for (int i = 0; i < notes; ++i) {
        const auto x = noise(colour(t, tone), sr, slow ? 40 : 8, (uint32_t) (100 + i)).M;
        sum += std::pow(10, loudness(x, sr) / 10) / notes;
        if (top) *top = std::max(*top, peak(x));
    }
    return dB(sum);
}

static void noiseLoudness() {
    std::printf("loudness at LEVEL 1, dB K-weighted (44.1 / 48 / 96 / 192k), peak; then TONE 0, 1/8 .. 1 at 48k:\n");
    for (int t = 0; t < 12; ++t) {
        const double want = t == 5 ? -15 : (t == 7 ? -18 : -12);      // sparse ticks peak long before they reach the others' average
        double top = 0;
        const double ref = longTerm(t, 0.5f, 48000);
        std::printf("  %-10s", noiseName(t));
        for (double sr : kRates) {
            const double l = longTerm(t, 0.5f, sr, &top);
            std::printf(" %6.1f", l);
            CHECK(std::abs(l - want) < 1.2, "%s is %.1f dB at %.0f", noiseName(t), l, sr);
            CHECK(std::abs(l - ref) < 1.2, "%s loudness moves %.1f dB between 48k and %.0f", noiseName(t), l - ref, sr);
        }
        std::printf("  %4.2f |", top);
        for (int i = 0; i <= 8; ++i) {
            const double l = longTerm(t, (float) i / 8, 48000, &top);
            std::printf(" %5.1f", l);
            CHECK(std::abs(l - want) < 2.6, "%s at TONE %.3f is %.1f dB", noiseName(t), i / 8.0, l);
        }
        std::printf("\n");
        CHECK(top <= 1.001, "%s peaks at %.3f", noiseName(t), top);
    }
}

static void noiseWidth() {
    std::printf("L/R correlation at WIDTH 0 / 0.5 / 1, loudness change 0 -> 1 (L, R):\n");
    for (int t = 0; t < 12; ++t) {
        double corr[3] {}, level[3][2] {};
        for (int w = 0; w < 3; ++w) {
            double lr = 0, ll = 0, rr = 0;
            for (uint32_t seed = 1; seed <= 4; ++seed) {
                const auto x = noise(colour(t, 0.5f, (float) w * 0.5f), 48000, 30, seed);
                for (size_t i = 0; i < x.L.size(); ++i) { lr += (double) x.L[i] * x.R[i]; ll += (double) x.L[i] * x.L[i]; rr += (double) x.R[i] * x.R[i]; }
                if (w == 0) CHECK(x.L == x.R, "%s is not mono at width 0", noiseName(t));
            }
            corr[w] = lr / std::sqrt(ll * rr); level[w][0] = dB(ll); level[w][1] = dB(rr);
        }
        std::printf("  %-10s %.3f  %.3f  %+.3f   %+.2f %+.2f dB\n", noiseName(t), corr[0], corr[1], corr[2], level[2][0] - level[0][0], level[2][1] - level[0][1]);
        CHECK(corr[0] > 0.9999 && std::abs(corr[1] - 0.707) < 0.06 && std::abs(corr[2]) < 0.04, "%s width", noiseName(t));
        CHECK(std::abs(level[2][0] - level[0][0]) < 0.8 && std::abs(level[2][1] - level[0][1]) < 0.8, "%s loudness changes with width", noiseName(t));
    }
}

static void noiseCharacter() {
    const double sr = 48000;
    auto spec = [&](NoisePatch p) { return spectrum(noise(p, sr, 20, 3).M, 8192); };
    auto over = [&](const std::vector<double>& s, double a, double b, double c, double d) { return dB(band(s, sr, a, b) / band(s, sr, c, d)); };

    for (int t = 0; t < 12; ++t) {
        const double dark = centroid(spec(colour(t, 0)), sr), mid = centroid(spec(colour(t)), sr), bright = centroid(spec(colour(t, 1)), sr);
        const double key0 = centroid(spec(colour(t, 0.5f, 0, 0, 2093)), sr), key1 = centroid(spec(colour(t, 0.5f, 0, 1, 1046.5f)), sr);
        std::printf("  %-10s centre of power: TONE 0 %5.0f Hz, 1/2 %5.0f, 1 %5.0f; KEY 1 two octaves up %5.0f\n", noiseName(t), dark, mid, bright, key1);
        CHECK(dark * 1.3 < mid && mid * (t == 3 || t == 4 ? 1.02 : 1.15) < bright, "%s TONE range %.0f %.0f %.0f", noiseName(t), dark, mid, bright);
        CHECK(std::abs(key0 / mid - 1) < 0.05, "%s follows pitch with KEY 0", noiseName(t));
        CHECK(key1 > mid * 1.01, "%s ignores KEY", noiseName(t));
        const auto a = noise(colour(t), sr, 0.2, 10), b = noise(colour(t), sr, 0.2, 11), c = noise(colour(t), sr, 0.2, 10);
        CHECK(a.M == c.M && a.M != b.M, "%s seed", noiseName(t));
        double same = 0; for (size_t i = 0; i < a.M.size(); ++i) same += (double) a.M[i] * b.M[i];
        CHECK(std::abs(same / (double) a.M.size()) / std::sqrt(power(a.M) * power(b.M)) < 0.35, "%s notes are correlated", noiseName(t));
        for (uint32_t seed = 1; seed < 40; ++seed)
            CHECK(dB(power(noise(colour(t), sr, 0.1, seed).M)) > -50, "%s seed %u is silent for the first 100 ms", noiseName(t), seed);
    }

    auto quietShare = [](const Vec& x, float below) { int n = 0; for (float v : x) n += std::abs(v) < below; return (double) n / (double) x.size(); };
    auto crest = [](const Vec& x) { return dB(peak(x) * peak(x) / power(x)); };
    const auto crackle = noise(colour(7), sr, 20).M, vinyl = noise(colour(5), sr, 20).M;
    std::printf("  Crackle: crest %.1f dB, %.0f%% of samples below -40 dBFS\n", crest(crackle), 100 * quietShare(crackle, 0.01f));
    CHECK(crest(crackle) > 17 && quietShare(crackle, 0.01f) > 0.5, "crackle is not sparse");
    std::vector<double> sizes;       // peak of each 20 ms window that contains a tick
    for (size_t i = 0; i + 960 < crackle.size(); i += 960) { const double k = peak(Vec(crackle.begin() + (long) i, crackle.begin() + (long) i + 960)); if (k > 0.01) sizes.push_back(k); }
    std::sort(sizes.begin(), sizes.end());
    CHECK(20 * std::log10(sizes[sizes.size() * 9 / 10] / sizes[sizes.size() / 10]) > 12, "crackle sizes hardly vary");

    const auto vs = spectrum(vinyl, 8192);
    std::printf("  Vinyl: crest %.1f dB, rumble %.1f dB over 300 Hz, hiss %.1f dB over 15 kHz\n", crest(vinyl), over(vs, 25, 70, 250, 350), over(vs, 2000, 6000, 14000, 20000));
    CHECK(crest(vinyl) > 14 && over(vs, 25, 70, 250, 350) > 8 && over(vs, 2000, 6000, 14000, 20000) > 3, "vinyl");
    const auto ts = spec(colour(6));
    std::printf("  Tape Hiss: 3-8 kHz is %.1f dB over 200 Hz and %.1f dB over 18 kHz\n", over(ts, 3000, 8000, 150, 250), over(ts, 3000, 8000, 17000, 20000));
    CHECK(over(ts, 3000, 8000, 150, 250) > 8 && over(ts, 3000, 8000, 17000, 20000) > 1, "tape hiss");

    auto windows = [&](int t, double sec, bool hz) {
        const auto x = noise(colour(t), sr, 60, 5).M; std::vector<double> v; const size_t w = (size_t) (sec * sr);
        for (size_t i = 0; i + w <= x.size(); i += w) { const Vec part(x.begin() + (long) i, x.begin() + (long) (i + w)); v.push_back(hz ? centroid(spectrum(part, 4096), sr) : dB(power(part))); }
        return v; };
    auto range = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return std::pair { v[v.size() / 20], v[v.size() * 19 / 20] }; };
    const auto windHz = range(windows(8, 0.25, true)), whiteHz = range(windows(0, 0.25, true)), sea = range(windows(11, 0.25, false));
    std::printf("  Wind: resonance wanders %.0f - %.0f Hz. Ocean: swells by %.1f dB\n", windHz.first, windHz.second, sea.second - sea.first);
    CHECK(windHz.second > 1.7 * windHz.first && whiteHz.second < 1.1 * whiteHz.first, "wind does not wander");
    CHECK(sea.second - sea.first > 8, "ocean does not swell");
    { auto v = windows(11, 0.25, false); const auto r = range(v); const double middle = 0.5 * (r.first + r.second); int up = 0; bool high = v[0] > middle;
      for (double x : v) { if (! high && x > middle + 1) { high = true; ++up; } else if (high && x < middle - 1) high = false; }
      std::printf("  Ocean: %d waves in a minute\n", up); CHECK(up >= 5 && up <= 10, "ocean has %d waves a minute", up); }

    auto digitalRate = [&](NoisePatch p) { const auto x = noise(p, sr, 5).M; int n = 0; for (size_t i = 2; i < x.size(); ++i) n += std::abs(x[i] - x[i - 1]) > 1e-3f && std::abs(x[i - 1] - x[i - 2]) <= 1e-3f; return n / 5.0 / 0.75; };
    const double r0 = digitalRate(colour(9, 0.25f)), r1 = digitalRate(colour(9, 0.25f, 0, 1, 523.25f)), rd = digitalRate(colour(9, 0));
    std::printf("  Digital: steps per second %.0f at TONE 0, %.0f at 1/4, %.0f one octave up with KEY 1\n", rd, r0, r1);
    CHECK(std::abs(r1 / r0 - 2) < 0.15 && r0 / rd > 2.5, "digital rate");
    // Metallic partials sit at fixed inharmonic multiples of the note.
    for (float hz : { 261.6256f, 392.f, 523.25f }) {
        const auto s = spectrum(noise(colour(10, 0.5f, 0, 1, hz), sr, 20).M, 16384);
        for (double ratio : { 1.0, 1.4831, 1.8003, 2.5464 }) {
            const double f = ratio * hz, line = dB(band(s, sr, f - 6, f + 6) / band(s, sr, f * 0.86, f * 0.92));
            CHECK(line > 6, "metallic partial %.4f x %.0f Hz only %.1f dB up", ratio, hz, line);
        }
    }
}

static void noiseClicks() {
    // Brown has almost nothing above 6 kHz, so a click has nowhere to hide.
    const double sr = 48000;
    const NoisePatch brown = colour(2, 0, 1);
    auto residue = [&](const Stereo& x) { return std::max(clickPeak(x.L, sr), clickPeak(x.R, sr)); };
    const double base = residue(noise(brown, sr, 2)), brighter = residue(noise(colour(2, 0.3f, 1), sr, 2));
    double worst = -100;
    for (int block : { 1, 7, 32 })
        for (int which : { (int) P::NoiLevel, (int) P::NoiPan, (int) P::NoiWidth, (int) P::NoiTone, (int) P::NoiKeytrack }) {
            const auto x = noise(brown, sr, 2, 1, [=](NoisePatch& p, int i) {
                const bool b = ((i / 3360) & 1) != 0;
                p.v[which] = which == P::NoiPan ? (b ? -1.f : 1.f) : (which == P::NoiTone ? (b ? 0.f : 0.3f) : (b ? 0.f : 1.f)); }, block);
            const double c = residue(x), steady = which == P::NoiTone ? brighter : base;
            worst = std::max(worst, c - steady);
            CHECK(c < steady + 4, "noise param %d clicks: %.1f dB vs %.1f steady, block %d", which, c, steady, block);
        }
    for (int t = 0; t < 12; ++t) {
        NoisePatch p = colour(t), quiet = p; quiet.v[P::NoiLevel] = 0;
        NoiseOsc o; o.prepare(sr); o.noteOn(quiet.v, 4);
        const auto in = run<NoiseOsc, NoisePatch>(o, p, sr, 0.5);
        CHECK(peak(Vec(in.L.begin(), in.L.begin() + 16)) < 0.03 && peak(in.L) > 0.1, "%s fade-in", noiseName(t));
        p.v[P::NoiOn] = 0;
        const auto out = run<NoiseOsc, NoisePatch>(o, p, sr, 32 / sr), after = run<NoiseOsc, NoisePatch>(o, p, sr, 0.01);
        CHECK(std::abs(out.L[31]) < 1e-6 && std::abs(out.R[31]) < 1e-6 && peak(after.L) + peak(after.M) == 0, "%s must be silent one block after OFF", noiseName(t));
    }
    for (int a = 0; a < 12; ++a) for (int b = 0; b < 12; ++b) if (a != b) {
        const auto x = noise(colour(a), sr, 0.6, 7, [=](NoisePatch& p, int i) { p.v[P::NoiType] = (float) (i < 14400 ? a : b); }).M;
        const double steady = std::max(jump(x, 500, 14300), jump(x, 15000, x.size()));
        CHECK(jump(x, 14300, 15000) < 1.35 * steady + 0.01, "%s -> %s jumps %.3f (steady %.3f)", noiseName(a), noiseName(b), jump(x, 14300, 15000), steady);
    }
    std::printf("noise clicks: residue above 6 kHz %.1f dB steady, parameter jumps add at most %.1f dB\n", base, worst);
}

// ------------------------------------------------------------------ both

static void extremes() {
    Rng r; r.seed(5);
    const float weird[] { 0.f, -5.f, 1e-20f, 8.f, 20.f, 20000.f, 2e5f, 1e30f, INFINITY, NAN };
    for (double sr : kRates) {
        SubOsc s; s.prepare(sr); NoiseOsc n; n.prepare(sr);
        float sp[P::kSubCount], np[P::kNoiseCount], L[kCtl + 1], R[kCtl + 1], M[kCtl + 1];
        for (int i = 0; i < 60000; ++i) {
            if (i % 3 == 0) {
                for (int k = 0; k < P::kSubCount; ++k) { const auto& d = paramDef(P::sub(k)); const float u = r.uni(); sp[k] = u < 0.3f ? d.min : (u > 0.7f ? d.max : toPlain(P::sub(k), r.uni())); }
                for (int k = 0; k < P::kNoiseCount; ++k) { const auto& d = paramDef(P::noise(k)); const float u = r.uni(); np[k] = u < 0.3f ? d.min : (u > 0.7f ? d.max : toPlain(P::noise(k), r.uni())); }
                sp[P::SubOn] = np[P::NoiOn] = r.uni() < 0.9f;
            }
            if (i % 11 == 0) { s.noteOn(sp); n.noteOn(np, r.next()); }
            const float hz = r.uni() < 0.2f ? weird[r.next() % 10] : 20.f * std::exp2(10.f * r.uni());
            const int len = 1 + (int) (r.next() % kCtl);
            for (int which = 0; which < 2; ++which) {
                L[len] = R[len] = M[len] = 123.f;
                if (which) n.render(np, hz, L, R, M, len); else s.render(sp, hz, L, R, M, len);
                bool ok = L[len] == 123.f && R[len] == 123.f && M[len] == 123.f;
                for (int k = 0; k < len; ++k) ok = ok && std::abs(L[k]) < (which ? 1.001f : 1.5f) && std::abs(R[k]) < (which ? 1.001f : 1.5f) && std::abs(M[k]) < (which ? 1.001f : 1.5f);
                if (! ok) { CHECK(false, "%s out of range at %.0f, hz %g, shape/type %.0f", which ? "noise" : "sub", sr, hz, which ? np[P::NoiType] : sp[P::SubShape]); return; }
            }
        }
    }
    std::printf("extremes: finite and bounded over 240000 random blocks\n");
}

static void speed() {      // informational: depends on the machine and its load
    float L[kCtl], R[kCtl], M[kCtl], sink = 0;
    auto time = [&](auto&& f) { double best = 1e9; for (int k = 0; k < 8; ++k) { const auto t = std::chrono::steady_clock::now(); for (int i = 0; i < 6000; ++i) { f(); sink += L[5]; }
        best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t).count() / (6000 * kCtl)); } return best; };
    std::printf("speed, ns/sample, 48k and 192k\n ");
    for (int s = 0; s < 6; ++s) for (double sr : { 48000., 192000. }) {
        double worst = 0;
        for (float hz : { 55.f, 440.f, 1400.f, 6000.f }) { SubPatch p; p.v[P::SubShape] = (float) s; SubOsc o; o.prepare(sr); o.noteOn(p.v); worst = std::max(worst, time([&] { o.render(p.v, hz, L, R, M, kCtl); })); }
        if (sr == 48000) std::printf(" %s %.1f", subName(s), worst); else std::printf("/%.1f", worst);
    }
    std::printf("\n ");
    for (int t = 0; t < 12; ++t) {
        std::printf(" %s", noiseName(t));
        for (double sr : { 48000., 192000. }) { const auto p = colour(t, 0.8f, 1, 0.5f, 440); NoiseOsc o; o.prepare(sr); o.noteOn(p.v, 1); const double v = time([&] { o.render(p.v, 440, L, R, M, kCtl); }); std::printf(sr == 48000 ? " %.1f" : "/%.1f", v); }
    }
    std::printf("\n");
    if (sink == 12345.f) std::printf("!");
}

int main() {
    subPitch(); subLevels(); subAlias(); subAttack(); subClicks();
    noiseSlopes(); noiseLoudness(); noiseWidth(); noiseCharacter(); noiseClicks();
    extremes(); speed();
    std::printf("%d failures\n", fails);
    return fails != 0;
}
