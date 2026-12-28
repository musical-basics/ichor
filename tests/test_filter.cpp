// StereoFilter: responses, tuning, level, stability, click and timing measurements.
//   test_filter              run everything (non-zero exit on failure)
//   test_filter <section>    one of the sections listed in main()
//   test_filter loudness     table of output level over RES, DRIVE and VAR, for tuning by hand
#include "dsp/Filter.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
using namespace ichor;

static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Buf = std::vector<float>;
static const char* nameOf(int t) { return filterNames()[(size_t) t].c_str(); }
static bool isSvf(int t) { return t <= FtPeak || t == FtMorph || t == FtDualNotch; }
static double db(double g) { return 20 * std::log10(std::max(g, 1e-12)); }
static double cents(double f, double ref) { return 1200 * std::log2(f / ref); }

static void runFilter(StereoFilter& f, Buf& L, Buf& R, const FilterParams& p, int block = kCtl) {
    for (size_t i = 0; i < L.size(); i += (size_t) block)
        f.process(&L[i], &R[i], (int) std::min((size_t) block, L.size() - i), p);
}
static Buf sine(double hz, double sr, size_t n, double amp) {
    Buf b(n);
    for (size_t i = 0; i < n; ++i) b[i] = (float) (amp * std::sin(2 * M_PI * hz * (double) i / sr));
    return b;
}
static Buf saw(double hz, double sr, size_t n, double amp) {          // band-limited, additive
    Buf b(n, 0.f);
    for (int h = 1; h * hz < 0.45 * sr; ++h) {
        std::complex<double> z = 1; const auto turn = std::polar(1.0, 2 * M_PI * h * hz / sr);
        for (size_t i = 0; i < n; ++i) { b[i] += (float) (amp * 0.6366 / h * z.imag()); z *= turn; }
    }
    return b;
}
static double magAt(const Buf& b, size_t from, double hz, double sr) {   // Hann-windowed amplitude of one frequency
    std::complex<double> a = 0, z = 1; double w = 0; const size_t n = b.size() - from;
    const auto turn = std::polar(1.0, -2 * M_PI * hz / sr);
    for (size_t i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2 * M_PI * ((double) i + 0.5) / (double) n);
        a += h * (double) b[from + i] * z; w += h; z *= turn;
    }
    return 2 * std::abs(a) / w;
}
static double rms(const Buf& b, size_t from = 0) { double s = 0; for (size_t i = from; i < b.size(); ++i) s += (double) b[i] * b[i]; return std::sqrt(s / (double) (b.size() - from)); }
static double peak(const Buf& b, size_t from = 0) { double s = 0; for (size_t i = from; i < b.size(); ++i) s = std::max(s, (double) std::fabs(b[i])); return s; }

// Small-signal gain of the real filter (power mean of both channels, like filterMagnitudeDb)
static double measureDb(const FilterParams& p, double hz, double sr, double amp = 2e-4) {
    const size_t settle = (size_t) (sr * 0.5), n = settle + (size_t) (sr * 0.25);
    Buf L = sine(hz, sr, n, amp), R = L;
    StereoFilter f; f.prepare(sr); runFilter(f, L, R, p);
    const double a = magAt(L, settle, hz, sr) / amp, b = magAt(R, settle, hz, sr) / amp;
    return 10 * std::log10(std::max(0.5 * (a * a + b * b), 1e-12));
}
static double peakNear(const Buf& b, size_t from, double guess, double sr, double span) {   // frequency of the strongest partial within +-span (ratio)
    double lo = guess / span, hi = guess * span, best = guess;
    for (int pass = 0; pass < 7; ++pass) {
        double top = -1; const double r = std::pow(hi / lo, 1.0 / 24);
        for (int i = 0; i <= 24; ++i) { const double f = lo * std::pow(r, i), m = magAt(b, from, f, sr); if (m > top) { top = m; best = f; } }
        lo = best / r; hi = best * r;
    }
    return best;
}

static void responses() {
    std::printf("\n-- linear types, RES 0, CUTOFF 1 kHz @ 192 kHz: gain at cutoff and slope per octave --\n");
    struct Row { int type; double atFc, slope; int side; } rows[] = {
        { FtLP6, -3.01, -6, 1 }, { FtLP12, -3.01, -12, 1 }, { FtLP24, -3.01, -24, 1 },
        { FtHP12, -3.01, -12, -1 }, { FtHP24, -3.01, -24, -1 }, { FtBP12, 0, -6, 1 }, { FtBP12, 0, -6, -1 }, { FtBP24, 0, -12, 1 }, { FtBP24, 0, -12, -1 },
        { FtLadder12, -6.02, -12, 1 }, { FtLadder24, -12.04, -24, 1 }, { FtGritLP, -6.02, -12, 1 }, { FtGritHP, -6.02, -12, -1 } };
    for (auto& r : rows) {
        const double sr = 192000; FilterParams p { r.type, 1000, 0, 0, 0, 1 };        // 192 kHz keeps the bilinear zero out of the slope
        const double at = measureDb(p, 1000, sr), f1 = r.side > 0 ? 4000 : 250, f2 = r.side > 0 ? 8000 : 125;
        const double slope = measureDb(p, f2, sr, 0.05) - measureDb(p, f1, sr, 0.05);
        std::printf("  %-10s at fc %7.2f dB   slope %7.2f dB/oct (%s)\n", nameOf(r.type), at, slope, r.side > 0 ? "above" : "below");
        CHECK(std::fabs(at - r.atFc) < 0.1, "%s at cutoff: %.2f, expected %.2f", nameOf(r.type), at, r.atFc);
        CHECK(std::fabs(slope - r.slope) < 0.1 * std::fabs(r.slope) + 0.3, "%s slope %.2f, expected %.1f", nameOf(r.type), slope, r.slope);
    }
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (float fc : { 100.f, 1000.f, 10000.f }) for (int t : { FtLP6, FtLP12, FtLP24, FtHP12, FtHP24 }) {
        const double at = measureDb({ t, fc, 0, 0, 0, 1 }, fc, sr);
        CHECK(std::fabs(at + 3.01) < 0.05, "%s -3 dB point at %.0f Hz / %.0f: %.2f dB", nameOf(t), (double) fc, sr, at);
    }
    CHECK(measureDb({ FtNotch, 1000, 0.3f, 0, 0, 1 }, 1000, 48000) < -60, "notch depth");
    CHECK(measureDb({ FtDualNotch, 1000, 0.3f, 0, 0.5f, 1 }, 2000, 48000) < -50 && measureDb({ FtDualNotch, 1000, 0.3f, 0, 0.5f, 1 }, 500, 48000) < -50, "dual notch positions");
}

static void magnitudeAgreement() {
    std::printf("\n-- filterMagnitudeDb vs. measured small-signal gain (random settings, points above -40 dB) --\n");
    Rng rng; rng.seed(7);
    for (int t = 0; t < kNumFilterTypes; ++t) {
        if (t == FtRingMod) continue;
        double worst = 0; int points = 0; FilterParams at; double atHz = 0;
        for (int k = 0; k < 40; ++k) {
            const double sr = k & 1 ? 44100 : 96000;
            FilterParams p { t, 60.f * std::exp2(rng.uni() * 7.5f), rng.uni() * 0.85f, k % 4 == 0 ? rng.uni() : 0.f, rng.uni(), k % 5 == 0 ? rng.uni() : 1.f };
            if (t == FtGritLP || t == FtGritHP) { p.res *= 0.7f; p.drive = 0; }                      // beyond this it oscillates and has no gain to measure
            if (t == FtDownsample) p.var = 0;                                       // bit reduction has no small-signal gain
            for (double hz : { p.cutoff * std::exp2((double) rng.bi() * 0.5), p.cutoff * std::exp2((double) rng.bi() * 3), 100.0 }) {
                if (hz > 0.4 * sr || hz < 30) continue;
                if (t == FtDownsample && hz > 0.45 * p.cutoff) continue;
                const double want = filterMagnitudeDb(p, (float) hz, sr);
                if (want < -40) continue;
                const double e = std::fabs(measureDb(p, hz, sr) - want); ++points;
                if (e > worst) { worst = e; at = p; atHz = hz; }
            }
        }
        std::printf("  %-11s worst %5.2f dB over %d points\n", nameOf(t), worst, points);
        CHECK(worst < (isSvf(t) ? 0.5 : 1.5), "%s off by %.2f dB at %.1f Hz (fc %.1f res %.2f drive %.2f var %.2f mix %.2f)", nameOf(t), worst, atHz,
              (double) at.cutoff, (double) at.res, (double) at.drive, (double) at.var, (double) at.mix);
    }
    for (int t = 0; t < kNumFilterTypes; ++t) for (float r : { 0.f, 1.f }) for (float fc : { 1.f, 20.f, 20000.f, 1e6f }) for (float v : { 0.f, 1.f }) for (float hz : { 0.f, 10.f, 1000.f, 22050.f, 1e6f })
        CHECK(std::isfinite(filterMagnitudeDb({ t, fc, r, r, v, 1 }, hz, 44100)), "%s curve not finite", nameOf(t));
}

static void oscillation() {
    std::printf("\n-- self-oscillation at RES 1 from silence: pitch error (cents), level, time to -6 dB of final --\n");
    for (int t : { FtLadder12, FtLadder24, FtDiode, FtGritLP }) {
        std::printf("  %-10s", nameOf(t));
        for (double sr : { 44100.0, 96000.0 }) for (float fc : { 110.f, 440.f, 1760.f, 7040.f }) {
            Buf L((size_t) (sr * 1.5), 0.f), R = L; StereoFilter f; f.prepare(sr); runFilter(f, L, R, { t, fc, 1, 0, 0, 1 });
            const size_t from = (size_t) sr;
            const double hz = peakNear(L, from, fc, sr, 1.12), e = cents(hz, fc), pk = peak(L, from);
            size_t on = 0; while (on < L.size() && std::fabs(L[on]) < 0.5 * pk) ++on;
            std::printf("  %+6.1fc %5.2f %3.0fms", e, pk, 1000.0 * (double) on / sr);
            CHECK(pk > 0.1 && pk < 2.5, "%s oscillation level %.3f at %.0f", nameOf(t), pk, (double) fc);
            CHECK(std::fabs(e) < (t == FtLadder12 || t == FtLadder24 ? 15 : 60), "%s oscillation %.1f cents off at %.0f Hz / %.0f", nameOf(t), e, (double) fc, sr);
        }
        std::printf("\n");
    }
    for (int t : { FtLadder12, FtLadder24 }) {                                      // and it must die away below the threshold
        Buf L(96000, 0.f), R = L; L[0] = R[0] = 1; StereoFilter f; f.prepare(48000); runFilter(f, L, R, { t, 440, 0.8f, 0, 0, 1 });
        CHECK(peak(L, 72000) < 1e-4, "%s rings forever at RES 0.8", nameOf(t));
    }
}

static void combTuning() {
    std::printf("\n-- comb tuning: ring pitch after a noise burst, RES 0.95 (cents) --\n");
    for (int t : { FtCombP, FtCombM }) for (float var : { 0.f, 0.6f }) {
        std::printf("  %-7s VAR %.1f ", nameOf(t), (double) var);
        for (double sr : { 44100.0, 48000.0, 192000.0 }) for (int note : { 28, 45, 57, 69, 84, 96, 105 }) {
            const float fc = noteToHz((float) note);
            Rng rng; Buf L((size_t) (sr * 0.8), 0.f), R;
            for (size_t i = 0; i < (size_t) (sr * 0.05); ++i) L[i] = rng.bi() * 0.5f;
            R = L; StereoFilter f; f.prepare(sr); runFilter(f, L, R, { t, fc, 0.95f, 0, var, 1 });
            const size_t from = (size_t) (sr * 0.055);
            const double e = cents(peakNear(L, from, fc, sr, 1.03), fc);
            std::printf(" %+5.2f", e);
            CHECK(std::fabs(e) < 3, "%s note %d at %.0f: %.2f cents", nameOf(t), note, sr, e);
        }
        std::printf("\n");
    }
}

static void linearity() {
    for (int t = 0; t < kNumFilterTypes; ++t) if (isSvf(t)) for (float res : { 0.f, 0.5f, 0.9f }) for (float var : { 0.f, 0.7f }) {
        Buf a = saw(110, 48000, 9600, 0.25), b = a, r1, r2; for (auto& x : b) x *= 0.5f;
        r1 = a; r2 = b; StereoFilter f, g; f.prepare(48000); g.prepare(48000);
        runFilter(f, a, r1, { t, 880, res, 0, var, 1 }); runFilter(g, b, r2, { t, 880, res, 0, var, 1 });
        double e = 0; for (size_t i = 0; i < a.size(); ++i) e = std::max(e, (double) std::fabs(a[i] - 2 * b[i]));
        CHECK(e == 0, "%s not exactly linear at DRIVE 0 (res %.1f): %g", nameOf(t), (double) res, e);
    }
}

static void identityAndInvariance() {
    Rng rng; Buf in(4800); for (auto& x : in) x = rng.bi();
    double worst = 0;
    for (int t = 0; t < kNumFilterTypes; ++t) {
        for (float drive : { 0.f, 0.7f }) {
            Buf L = in, R = in; StereoFilter f; f.prepare(48000);
            for (size_t i = 0; i < L.size(); i += 32) f.process(&L[i], &R[i], 32, { t, 20.f * std::exp2(rng.uni() * 10), rng.uni(), drive, rng.uni(), 0 });
            CHECK(L == in && R == in, "%s MIX 0 is not the input", nameOf(t));
        }
        for (float res : { 0.2f, 1.f }) for (float drive : { 0.f, 0.6f }) {
            const FilterParams p { t, 700, res, drive, 0.4f, 0.8f };
            Buf a = in, b = in; for (auto& x : a) x *= 0.5f; b = a; Buf ar = a, br = b;
            StereoFilter f, g; f.prepare(48000); g.prepare(48000); runFilter(f, a, ar, p, 32);
            for (size_t i = 0; i < b.size();) { const int n = (int) std::min(b.size() - i, (size_t) (1 + rng.next() % 32)); g.process(&b[i], &br[i], n, p); i += (size_t) n; }
            double e = 0; for (size_t i = 0; i < a.size(); ++i) e = std::max({ e, (double) std::fabs(a[i] - b[i]), (double) std::fabs(ar[i] - br[i]) });
            worst = std::max(worst, e);
            CHECK(e < 1e-6, "%s depends on block size: %g", nameOf(t), e);
        }
    }
    std::printf("\nMIX 0 bit-identical for all types; block-size invariance worst difference %g\n", worst);
}

static void levels() {
    std::printf("\n-- peak output for full-scale input, worst of all cutoffs, VAR 0 and 1 (input peak 1.0) --\n");
    for (int t = 0; t < kNumFilterTypes; ++t) {
        double worst[2][2] {};
        for (int k = 0; k < 2; ++k) for (int dr = 0; dr < 2; ++dr) for (float fc : { 55.f, 110.f, 440.f, 1500.f, 6000.f, 20000.f }) for (float var : { 0.f, 1.f }) {
            Buf L = k ? sine(std::min(fc, 15000.f), 48000, 24000, 1) : saw(110, 48000, 24000, 1), R = L;
            const double top = peak(L); for (auto& x : L) x = (float) (x / top); R = L;
            StereoFilter f; f.prepare(48000); runFilter(f, L, R, { t, fc, 1, (float) dr, var, 1 });
            worst[k][dr] = std::max({ worst[k][dr], peak(L), peak(R) });
        }
        std::printf("  %-11s saw %5.2f   sine at cutoff %5.2f   | DRIVE 1: %5.2f %5.2f\n", nameOf(t), worst[0][0], worst[1][0], worst[0][1], worst[1][1]);
        CHECK(std::max({ worst[0][0], worst[1][0], worst[0][1], worst[1][1] }) < 8, "%s too loud", nameOf(t));
    }
}

static void loudnessTable() {
    std::printf("\n-- RMS re input (dB), saw 110 Hz amplitude 0.5, cutoff 880 (vowels 1000) --\n%-12s", "type");
    for (const char* h : { "R0", "R.25", "R.5", "R.75", "R1", "|D.25", "D.5", "D1", "|R.7D1", "R1D1", "|V1R0", "V1R1" }) std::printf("%8s", h);
    std::printf("\n");
    const Buf in = saw(110, 48000, 48000, 0.5);
    for (int t = 0; t < kNumFilterTypes; ++t) {
        std::printf("%-12s", nameOf(t));
        const float set[][3] { { 0, 0, 0 }, { .25f, 0, 0 }, { .5f, 0, 0 }, { .75f, 0, 0 }, { 1, 0, 0 }, { .3f, .25f, 0 }, { .3f, .5f, 0 }, { .3f, 1, 0 }, { .7f, 1, 0 }, { 1, 1, 0 }, { 0, 0, 1 }, { 1, 0, 1 } };
        for (auto& s : set) {
            Buf L = in, R = in; StereoFilter f; f.prepare(48000); runFilter(f, L, R, { t, t == FtVowel || t == FtTalkbox ? 1000.f : 880.f, s[0], s[1], s[2], 1 });
            std::printf("%8.1f", db(std::sqrt(0.5 * (std::pow(rms(L, 9600), 2) + std::pow(rms(R, 9600), 2))) / rms(in, 9600)));
        }
        std::printf("\n");
    }
}

static void fuzz() {
    std::printf("\n-- stability: random parameter jumps, n in 1..32, RES biased to 1 --\n  peak output per type:");
    Rng rng; rng.seed(99);
    for (int t = 0; t < kNumFilterTypes; ++t) {
        double top = 0;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (int mode = 0; mode < 4; ++mode) {
            StereoFilter f; f.prepare(sr); double phase = 0;
            FilterParams p { t, 1000, 1, 0, 0, 1 };
            for (int call = 0; call < 6000; ++call) {
                const int n = 1 + (int) (rng.next() % 32);
                if (mode == 0) p.cutoff = rng.uni() < 0.5f ? 20.f : 20000.f;                                          // the brutal square LFO, RES 1
                else if (mode == 1 || rng.uni() < 0.1f)
                    p = { t, 20.f * std::exp2(rng.uni() * 10), std::min(1.f, rng.uni() * 1.5f), rng.uni() < 0.5f ? 0.f : rng.uni(), rng.uni(), 1 };
                if (mode == 3) p.type = rng.uni() < 0.02f ? (int) (rng.next() % kNumFilterTypes) : p.type;
                float L[kCtl], R[kCtl];
                for (int i = 0; i < n; ++i) { phase += 0.0023; phase -= std::floor(phase); L[i] = (float) phase * 2 - 1; R[i] = mode == 2 ? rng.bi() : -L[i]; }
                f.process(L, R, n, p);
                for (int i = 0; i < n; ++i) { if (! std::isfinite(L[i]) || ! std::isfinite(R[i])) { CHECK(false, "%s NaN at %.0f mode %d", nameOf(t), sr, mode); call = 6000; break; }
                    if (mode != 3) top = std::max({ top, (double) std::fabs(L[i]), (double) std::fabs(R[i]) });
                    CHECK(std::fabs(L[i]) < 40 && std::fabs(R[i]) < 40, "%s blew up: %g (sr %.0f mode %d)", nameOf(t), (double) L[i], sr, mode); if (fails > 20) return; }
            }
        }
        std::printf(" %s %.1f,", nameOf(t), top);
        CHECK(top < 12, "%s peak %.1f under modulation", nameOf(t), top);
    }
    std::printf("\n");
    // garbage in: must recover to a sane output, and silence must decay to exact zero or a clean oscillation
    for (int t = 0; t < kNumFilterTypes; ++t) for (float junk : { 1e30f, NAN, INFINITY, -INFINITY, 500.f }) {
        StereoFilter f; f.prepare(48000); float L[kCtl], R[kCtl]; double last = 0;
        for (int call = 0; call < 6000; ++call) {
            for (int i = 0; i < kCtl; ++i) { L[i] = call == 5 ? junk : 0; R[i] = call == 5 ? -junk : 0; }
            f.process(L, R, kCtl, { t, 500, 0.6f, 0.3f, 0.5f, 1 });
            last = 0; for (int i = 0; i < kCtl; ++i) { CHECK(std::isfinite(L[i]) && std::isfinite(R[i]), "%s non-finite after junk", nameOf(t)); last = std::max(last, (double) std::fabs(L[i])); }
            if (fails > 20) return;
        }
        CHECK(last < 0.01, "%s did not recover from %g: %g", nameOf(t), (double) junk, last);
    }
    // parameters outside their range, NaN included
    for (int t : { -3, 0, 10, 16, 99 }) { StereoFilter f; f.prepare(44100); float L[kCtl] { 1 }, R[kCtl] { 1 };
        for (float v : { NAN, -5.f, 9.f, 1e9f }) { f.process(L, R, kCtl, { t, v, v, v, v, v }); for (float x : L) CHECK(std::isfinite(x), "bad parameter %g", (double) v); } }
}

// Energy above 6 kHz that a parameter event adds to a low sine: a click is broadband.
static double splash(const std::function<void(StereoFilter&, float*, float*, int)>& go) {
    const double sr = 48000; const size_t n = 9600; Buf L = sine(100, sr, n, 0.5), R = L;
    StereoFilter f; f.prepare(sr);
    for (size_t i = 0; i < n; i += 32) go(f, &L[i], &R[i], (int) i);
    double worst = 0, a = 0, b = 0, c = 0, d = 0;                                   // 4-pole high-pass
    for (size_t i = 0; i < n; ++i) { const double g = 0.55; double x = L[i]; for (double* s : { &a, &b, &c, &d }) { *s += g * (x - *s); x -= *s; } if (i > 2400) worst = std::max(worst, std::fabs(x)); }
    return worst;
}
static void clicks() {
    std::printf("\n-- clicks: broadband residue (dBFS) when switching type in a 100 Hz sine; a hard cut of that sine is %.1f --\n  worst per source type:", 
                db(splash([](StereoFilter&, float* L, float*, int i) { if (i >= 4896) std::fill_n(L, 32, 0.f); })));
    for (int a = 0; a < kNumFilterTypes; ++a) {
        double worst = -200; int to = 0;
        if (a == FtDownsample) continue;                                            // steps are its sound
        for (int b = 0; b < kNumFilterTypes; ++b) {
            if (b == FtDownsample) continue;
            const double s = db(splash([&](StereoFilter& f, float* L, float* R, int i) { f.process(L, R, 32, { i < 4896 ? a : b, 1000, 0.3f, 0, 0, 1 }); }));
            if (s > worst) { worst = s; to = b; }
        }
        std::printf(" %s %.0f,", nameOf(a), worst);
        CHECK(worst < -48, "click %s -> %s: %.1f dBFS", nameOf(a), nameOf(to), worst);
    }
    std::printf("\n  knob jumps every 1024 samples, RES/VAR/DRIVE/MIX 0 <-> 1 and CUTOFF 300 <-> 3000:");
    for (int t = 0; t < kNumFilterTypes; ++t) {
        if (t == FtDownsample || t == FtRingMod) continue;
        double worst = -200;
        for (int knob = 0; knob < 5; ++knob) {
            auto s = db(splash([&](StereoFilter& f, float* L, float* R, int i) { FilterParams p { t, 300, 0.2f, 0, 0, 1 }; const float v = (i / 1024) & 1 ? 1.f : 0.f; (knob == 0 ? p.res : knob == 1 ? p.var : knob == 2 ? p.drive : knob == 3 ? p.mix : p.cutoff) = knob == 4 ? 300 + 2700 * v : v; f.process(L, R, 32, p); }));
            worst = std::max(worst, s);
        }
        std::printf(" %s %.0f,", nameOf(t), worst);
        CHECK(worst < -45, "%s knob jump clicks: %.1f dBFS", nameOf(t), worst);
    }
    std::printf("\n");
}

static void timing() {
    std::printf("\n-- ns per stereo sample, n = 32 @ 48 kHz (best of 7) --\n  %-11s %8s %10s %12s\n", "type", "static", "cutoff mod", "drive + mod");
    Buf in = saw(110, 48000, 4096, 0.5);
    for (int t = 0; t < kNumFilterTypes; ++t) {
        double res[3];
        for (int mode = 0; mode < 3; ++mode) {
            double best = 1e9; StereoFilter f; f.prepare(48000); Buf L = in, R = in; int k = 0;
            for (int rep = 0; rep < 7; ++rep) {
                const auto t0 = std::chrono::steady_clock::now();
                for (int loop = 0; loop < 40; ++loop) for (size_t i = 0; i < 4096; i += 32) {
                    float l[32], r[32]; std::memcpy(l, &in[i], sizeof l); std::memcpy(r, &in[i], sizeof r);
                    f.process(l, r, 32, { t, mode ? 500.f + 10.f * (float) (++k & 63) : 800.f, 0.6f, mode == 2 ? 0.5f : 0.f, 0.f, 1 });
                    L[i] += l[3] + r[7];
                }
                best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / (40 * 4096));
            }
            res[mode] = best;
        }
        std::printf("  %-11s %8.2f %10.2f %12.2f\n", nameOf(t), res[0], res[1], res[2]);
        CHECK(res[1] < 60, "%s is slow: %.1f ns", nameOf(t), res[1]);                // generous: only catches accidents on a busy machine
    }
}

int main(int argc, char** argv) {
    const std::pair<const char*, void (*)()> parts[] = { { "responses", responses }, { "curve", magnitudeAgreement }, { "oscillation", oscillation }, { "comb", combTuning },
        { "linearity", linearity }, { "identity", identityAndInvariance }, { "levels", levels }, { "fuzz", fuzz }, { "clicks", clicks }, { "timing", timing } };
    const std::string want = argc > 1 ? argv[1] : "";
    if (want == "loudness") { loudnessTable(); return 0; }
    for (auto& [name, run] : parts) if (want.empty() || want == name) run();
    std::printf("\nfilter: %d failures\n", fails);
    return fails != 0;
}
