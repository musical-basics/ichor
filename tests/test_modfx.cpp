// Modulation effects: measures transparency, spectra, LFO timing, smoothness, loudness, stability and cost.
#include "dsp/fx/Fx.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("  FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const double PI = 3.14159265358979323846;
using Vec = std::vector<float>;
struct Stereo { Vec l, r; };
struct UnitInfo { int id; const char* name; std::unique_ptr<FxUnit> (*make)(); };
static const UnitInfo kUnits[] { { P::FxHyper, "hyper", makeHyper }, { P::FxFlanger, "flanger", makeFlanger }, { P::FxPhaser, "phaser", makePhaser },
                                 { P::FxChorus, "chorus", makeChorus }, { P::FxTrem, "trem", makeTremolo }, { P::FxShift, "shift", makeShifter } };
static const UnitInfo& unit(int id) { for (auto& u : kUnits) if (u.id == id) return u; return kUnits[0]; }
static const double kRates[] { 44100, 48000, 96000, 192000 };

struct Params {
    Vec v = Vec((size_t) kNumParams);
    int u;
    explicit Params(int unit_) : u(unit_) { for (int i = 0; i < kNumParams; ++i) v[(size_t) i] = paramDef(i).def; }
    float& operator[](int p) { return v[(size_t) P::fx(u, p)]; }
    Params& set(int p, float x) { (*this)[p] = x; return *this; }
    const float* data() const { return &v[(size_t) P::fx(u, 0)]; }
    int count() const { return P::kFxCounts[u]; }
};

// Runs a unit over a signal. `edit` may change parameters before each call; `block` < 0 picks random sizes.
static void run(FxUnit& fx, Stereo& s, Params& p, double sr, Transport t = {}, int block = kCtl,
                const std::function<void(size_t, Params&)>& edit = {}) {
    Rng rng; rng.seed(77);
    for (size_t i = 0; i < s.l.size();) {
        const int want = block > 0 ? block : 1 + (int) (rng.next() % (uint32_t) kCtl);
        const int n = (int) std::min((size_t) want, s.l.size() - i);
        if (edit) edit(i, p);
        fx.process(&s.l[i], &s.r[i], n, p.data(), t);
        i += (size_t) n;
        if (t.playing) t.ppq += n * t.bpm / 60.0 / sr;
    }
}
static Stereo process(int id, Stereo s, Params p, double sr, Transport t = {}, int block = kCtl,
                      const std::function<void(size_t, Params&)>& edit = {}) {
    auto fx = unit(id).make(); fx->prepare(sr);
    run(*fx, s, p, sr, t, block, edit);
    return s;
}

static Vec sine(double hz, double sr, size_t n, float amp = 0.5f) { Vec v(n); for (size_t i = 0; i < n; ++i) v[i] = amp * (float) std::sin(2 * PI * std::fmod(hz * (double) i / sr, 1.0)); return v; }
static Vec noise(size_t n, uint32_t seed, float amp = 0.3f) { Rng r; r.seed(seed); Vec v(n); for (auto& x : v) x = amp * r.bi(); return v; }
static Vec chord(double sr, size_t n) {      // band-limited saw chord with a bass note
    Vec v(n);
    for (double f : { 55.0, 220.0, 277.18, 329.63 })
        for (int h = 1; h * f < std::min(16000.0, sr * 0.45); ++h)
            for (size_t i = 0; i < n; ++i) v[i] += (float) (0.12 / h * std::sin(2 * PI * std::fmod(h * f * (double) i / sr + 0.13 * h, 1.0)));
    return v;
}
static double rms(const Vec& v, size_t a = 0, size_t b = SIZE_MAX) { b = std::min(b, v.size()); double e = 0; for (size_t i = a; i < b; ++i) e += (double) v[i] * v[i]; return std::sqrt(e / (double) std::max<size_t>(1, b - a)); }
static double db(double x) { return 20 * std::log10(std::max(x, 1e-12)); }

static void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        std::vector<std::complex<double>> w(len / 2);
        for (size_t k = 0; k < len / 2; ++k) w[k] = std::polar(1.0, -2 * PI * (double) k / (double) len);
        for (size_t i = 0; i < n; i += len) for (size_t k = 0; k < len / 2; ++k) { const auto u = a[i + k], x = a[i + k + len / 2] * w[k]; a[i + k] = u + x; a[i + k + len / 2] = u - x; }
    }
}
// Amplitude of one frequency, Blackman-Harris window (sidelobes below -92 dB).
static double toneAt(const Vec& v, double hz, double sr, size_t from) {
    std::complex<double> acc = 0; double sum = 0; const size_t n = v.size() - from;
    for (size_t i = 0; i < n; ++i) {
        const double x = 2 * PI * (double) i / (double) (n - 1), w = 0.35875 - 0.48829 * std::cos(x) + 0.14128 * std::cos(2 * x) - 0.01168 * std::cos(3 * x);
        acc += w * v[from + i] * std::polar(1.0, -2 * PI * std::fmod(hz * (double) i / sr, 1.0)); sum += w;
    }
    return 2 * std::abs(acc) / sum;
}
// Fundamental period of a slowly varying curve, in samples: mean spacing of interpolated upward mean-crossings.
static double period(const Vec& v, size_t from) {
    double mean = 0; for (size_t i = from; i < v.size(); ++i) mean += v[i];
    mean /= (double) (v.size() - from);
    double first = -1, last = -1; int count = 0; bool armed = false; double lo = 1e30, hi = -1e30;
    for (size_t i = from; i < v.size(); ++i) { lo = std::min(lo, (double) v[i]); hi = std::max(hi, (double) v[i]); }
    for (size_t i = from + 1; i < v.size(); ++i) {
        if (v[i] < mean - 0.2 * (hi - lo) * 0.5) armed = true;
        if (armed && v[i - 1] < mean && v[i] >= mean) {
            const double x = (double) i - 1 + (mean - v[i - 1]) / (v[i] - v[i - 1]);
            if (first < 0) first = x; else ++count;
            last = x; armed = false;
        }
    }
    return count > 0 ? (last - first) / count : 0;
}
// Highest short-time level (1 ms windows) above ~cut Hz, via a steep 8-pole highpass. Clicks show up here.
static double clickLevel(const Vec& v, double sr, double cut, size_t from) {
    std::vector<double> x(v.begin(), v.end());
    const double g = std::tan(PI * cut / sr);
    for (double q : { 0.5098, 0.6013, 0.9, 2.5629 }) {
        double s1 = 0, s2 = 0; const double k = 1 / q, h = 1 / (1 + g * (g + k));
        for (auto& y : x) { const double hp = (y - (g + k) * s1 - s2) * h, bp = g * hp + s1, lp = g * bp + s2; s1 = g * hp + bp; s2 = g * bp + lp; y = hp; }
    }
    const size_t w = (size_t) (sr * 0.001); double top = 0;
    for (size_t i = from; i + w < x.size(); i += w) { double e = 0; for (size_t k = 0; k < w; ++k) e += x[i + k] * x[i + k]; top = std::max(top, std::sqrt(e / (double) w)); }
    return db(top);
}
static float randomPlain(int index, Rng& r) { const float x = r.uni(); return toPlain(index, x < 0.15f ? 0.f : (x > 0.85f ? 1.f : r.uni())); }

// ---------------------------------------------------------------------------------------------------------------
static void testIdentity() {
    std::printf("MIX 0 identity\n");
    for (auto& u : kUnits) for (double sr : kRates) for (int trial = 0; trial < 6; ++trial) {
        Rng r; r.seed(100u + (uint32_t) trial);
        Params p(u.id); Transport t; t.playing = trial & 1; t.ppq = 3.7;
        const Stereo in { noise(12000, 1), noise(12000, 2) };
        const auto out = process(u.id, in, p, sr, t, -1, [&](size_t, Params& q) {
            if (r.uni() < 0.1f) for (int k = 2; k < q.count(); ++k) q[k] = randomPlain(P::fx(u.id, k), r);
            q[P::FxMix] = 0; });
        CHECK(out.l == in.l && out.r == in.r, "%s at %.0f is not bit-identical", u.name, sr);
        // Turning MIX down on a running unit must also end exactly at the input.
        const auto back = process(u.id, in, Params(u.id), sr, {}, kCtl, [&](size_t i, Params& q) { q[P::FxMix] = i < 1000 ? 1.f : 0.f; });
        const size_t settled = 1000 + (size_t) (sr * 0.1);
        if (sr < 100000) { bool same = true; for (size_t i = settled; i < 12000; ++i) same &= back.l[i] == in.l[i] && back.r[i] == in.r[i]; CHECK(same, "%s does not return to identity", u.name); }
    }
}

static void testShifter() {
    std::printf("Frequency shifter\n");
    for (double sr : kRates) {
        double worst = 0, worstLevel = 0, worst40 = 0; double at = 0;
        const size_t n = (size_t) (sr * 1.5), from = (size_t) (sr * 0.5);
        for (double f : { 30.0, 45.0, 80.0, 200.0, 1000.0, 5000.0, 12000.0, 18000.0 }) for (double s : { 137.0, -13.0 }) {
            Params p(P::FxShift); p.set(P::FxMix, 1).set(P::ShiFreq, (float) s);
            const auto out = process(P::FxShift, { sine(f, sr, n), sine(f, sr, n) }, p, sr);
            const double want = db(toneAt(out.l, f + s, sr, from) / 0.5), image = db(toneAt(out.l, std::abs(f - s), sr, from) / 0.5), leak = db(toneAt(out.l, f, sr, from) / 0.5);
            const double rej = std::max(image, leak) - want;
            if (f < 40) worst40 = std::min(worst40, 0.0) + 0 * rej, worst40 = worst40 == 0 ? rej : std::max(worst40, rej);
            else if (worst == 0 || rej > worst) { worst = rej; at = f; }
            worstLevel = std::max(worstLevel, std::abs(want));
        }
        std::printf("  %6.0f Hz: image+carrier %.1f dB (worst 45 Hz..18 kHz, at %.0f Hz), %.1f dB at 30 Hz, level error %.3f dB\n", sr, worst, at, worst40, worstLevel);
        CHECK(worst < -60, "sideband rejection"); CHECK(worstLevel < 0.1, "shifted level");
    }
    // accuracy: unwrap the phase of the output against the expected frequency
    const double sr = 48000; double worst = 0;
    for (double s : { -2000.0, -5.0, 0.1, 5.0, 333.3, 2000.0 }) {
        Params p(P::FxShift); p.set(P::FxMix, 1).set(P::ShiFreq, (float) s).set(P::ShiStereo, 1);
        const auto out = process(P::FxShift, { sine(3000, sr, 96000), sine(3000, sr, 96000) }, p, sr);
        for (int c = 0; c < 2; ++c) {
            const double f = 3000 + (c ? -s : s); const Vec& v = c ? out.r : out.l;
            std::complex<double> a = 0, b = 0;
            for (size_t i = 0; i < 24000; ++i) { const auto w = std::polar(0.5 - 0.5 * std::cos(2 * PI * (double) i / 24000), -2 * PI * std::fmod(f * (double) i / sr, 1.0)); a += w * (double) v[24000 + i]; b += w * (double) v[72000 + i]; }
            const double drift = std::arg(b / a * std::polar(1.0, -2 * PI * std::fmod(f * 1.0, 1.0)));
            worst = std::max(worst, std::abs(drift / (2 * PI)));
        }
    }
    std::printf("  frequency error %.6f Hz (both channels, STEREO 1 = opposite shifts)\n", worst);
    CHECK(worst < 0.001, "shift accuracy");
    Params p(P::FxShift); p.set(P::FxMix, 1).set(P::ShiMode, 1).set(P::ShiFreq, 300);
    const auto rm = process(P::FxShift, { sine(1000, sr, 96000), sine(1000, sr, 96000) }, p, sr);
    const double lo = db(toneAt(rm.l, 700, sr, 24000) / 0.5), hi = db(toneAt(rm.l, 1300, sr, 24000) / 0.5), car = db(toneAt(rm.l, 1000, sr, 24000) / 0.5);
    std::printf("  ring mod sidebands %.2f / %.2f dB, input leak %.0f dB\n", lo, hi, car);
    CHECK(std::abs(lo - hi) < 0.05 && car < -80, "ring mod");
    // barber pole: resonances must travel one way, upwards for positive FREQ. Compare when two nearby tones peak.
    for (float hz : { 1.f, -1.f }) {
        double when[2];
        for (int k = 0; k < 2; ++k) {
            Params b(P::FxShift); b.set(P::ShiFreq, hz).set(P::ShiFeedback, 0.7f);
            const auto v = process(P::FxShift, { sine(1000 + 100 * k, sr, 96000), sine(1000 + 100 * k, sr, 96000) }, b, sr);
            double best = 0; when[k] = 0; for (size_t i = 48000; i < 96000; i += 480) { const double e = rms(v.l, i, i + 480); if (e > best) { best = e; when[k] = (double) (i - 48000) / 48000; } }
        }
        double lag = when[1] - when[0]; lag -= std::floor(lag + 0.5);
        CHECK(lag * hz > 0.005, "barber pole travels the wrong way (%+.0f Hz, lag %.3f)", hz, lag);
    }
    for (float hz : { 1.f, -1.f }) {
        Params q(P::FxShift); q.set(P::ShiFreq, hz).set(P::ShiFeedback, 0.7f);
        const auto o = process(P::FxShift, { sine(1000, sr, 480000), sine(1000, sr, 480000) }, q, sr);
        double top = 0, low = 1e9; for (size_t i = 96000; i + 480 < o.l.size(); i += 480) { const double e = rms(o.l, i, i + 480); top = std::max(top, e); low = std::min(low, e); }
        std::printf("  barber pole %+.0f Hz, FEED 0.7: a steady 1 kHz tone moves over %.1f dB\n", hz, db(top / low));
        CHECK(db(top / low) > 6, "barber pole depth");
    }
}

static void testPhaserNotches() {
    std::printf("Phaser notches (FREQ 1 kHz, DEPTH 0, MIX 0.5)\n");
    const double sr = 48000; const int expect[] { 1, 2, 3, 4, 6 };
    for (int s = 0; s < 5; ++s) for (float fb : { 0.f, 0.7f }) {
        Params p(P::FxPhaser); p.set(P::PhaDepth, 0).set(P::PhaFreq, 1000).set(P::PhaFeedback, fb).set(P::PhaStages, (float) s);
        const size_t n = 65536; Vec x(n); x[0] = 0.25f;
        const auto out = process(P::FxPhaser, { x, x }, p, sr);
        std::vector<std::complex<double>> a(n); for (size_t i = 0; i < n; ++i) a[i] = out.l[i] / 0.25;
        fft(a);
        int count = 0; std::string where;
        for (size_t k = 20; k + 1 < n / 2; ++k) if (std::abs(a[k]) < std::abs(a[k - 1]) && std::abs(a[k]) <= std::abs(a[k + 1]) && db(std::abs(a[k])) < (fb > 0 ? -3 : -25)) { ++count; where += " " + std::to_string((int) ((double) k * sr / (double) n)); }
        std::printf("  %2s stages, FEED %.1f: %d notches at%s Hz\n", phaserStageNames()[(size_t) s].c_str(), fb, count, where.c_str());
        CHECK(count == expect[s], "expected %d notches", expect[s]);
    }
}

// Slow control curve that reveals each unit's LFO. A ramp input turns a delay into a readable offset.
static Vec lfoCurve(int id, Params p, double sr, double seconds, Transport t, int channel = 0) {
    const size_t n = (size_t) (sr * seconds); Vec x(n), y(n);
    p[P::FxMix] = 1;
    if (id == P::FxTrem) { std::fill(x.begin(), x.end(), 1.f); const auto o = process(id, { x, x }, p, sr, t); return channel ? o.r : o.l; }
    if (id == P::FxPhaser) {        // phase of a tone at the centre frequency
        p[P::PhaFeedback] = 0; p[P::PhaStages] = 0;
        const auto o = process(id, { sine(1000, sr, n), sine(1000, sr, n) }, p, sr, t);
        const Vec& s = channel ? o.r : o.l; std::complex<double> z = 0; double prev = 0, turn = 0;
        for (size_t i = 0; i < n; ++i) { z += 0.01 * ((double) s[i] * std::polar(1.0, -2 * PI * std::fmod(1000.0 * (double) i / sr, 1.0)) - z); double a = std::arg(z); while (a + turn - prev > PI) turn -= 2 * PI; while (a + turn - prev < -PI) turn += 2 * PI; prev = a + turn; y[i] = (float) prev; }
        return y;
    }
    for (size_t i = 0; i < n; ++i) x[i] = (float) ((double) i / sr);
    if (id == P::FxFlanger) p[P::FlaFeedback] = 0;
    double gain = 1;
    if (id == P::FxChorus) { p[P::ChoFeedback] = 0; p[P::ChoDelay2] = 0.001f; gain = std::sqrt(2.0); }
    const auto o = process(id, { x, x }, p, sr, t);
    for (size_t i = 0; i < n; ++i) y[i] = (float) ((double) i / sr - (channel ? o.r : o.l)[i] / gain);
    return y;
}

static void testLfo() {
    std::printf("LFO rates (measured / expected Hz)\n");
    const double sr = 48000;
    struct Row { int id, rate, sync, div; };
    const Row rows[] { { P::FxFlanger, P::FlaRate, P::FlaSync, P::FlaDiv }, { P::FxPhaser, P::PhaRate, P::PhaSync, P::PhaDiv },
                       { P::FxChorus, P::ChoRate, P::ChoSync, P::ChoDiv }, { P::FxTrem, P::TreRate, P::TreSync, P::TreDiv } };
    for (auto& r : rows) {
        std::printf("  %-8s", unit(r.id).name);
        for (float hz : { 0.5f, 3.f, 17.f }) {
            Params p(r.id); p.set(r.rate, hz).set(r.sync, 0);
            const double got = sr / period(lfoCurve(r.id, p, sr, 9, {}), 24000);
            std::printf("  free %.4f/%.1f", got, hz); CHECK(std::abs(got / hz - 1) < 0.002, "%s free rate", unit(r.id).name);
        }
        for (int div : { 5, 9, 13 }) for (bool playing : { true, false }) {
            Params p(r.id); p.set(r.sync, 1).set(r.div, (float) div);
            Transport t; t.bpm = 133; t.playing = playing; t.ppq = 11.3;
            const double want = 133.0 / 60 / divisionBeats(div), got = sr / period(lfoCurve(r.id, p, sr, 9, t), 24000);
            if (playing) std::printf("  %s %.4f/%.4f", divisionNames()[(size_t) div].c_str(), got, want);
            CHECK(std::abs(got / want - 1) < 0.002, "%s synced rate", unit(r.id).name);
        }
        std::printf("\n");
        // STEREO / quadrature really offsets the right channel, and the phase is tied to ppq
        Params p(r.id); p.set(r.sync, 1).set(r.div, 9);
        Transport a; a.playing = true; a.ppq = 4; Transport b = a; b.ppq = 68;
        auto fx = unit(r.id).make(); fx->prepare(sr);
        Stereo junk { noise(30000, 5), noise(30000, 6) }, one { chord(sr, 96000), noise(96000, 7) }, two = one;
        Params q = p; run(*fx, one, q, sr, a); fx->reset(); run(*fx, junk, q, sr); fx->reset(); Stereo same = two; run(*fx, same, q, sr, a); fx->reset(); run(*fx, two, q, sr, b);
        CHECK(one.l == same.l && one.r == same.r, "%s: a repeated bounce differs", unit(r.id).name);
        double diff = 0; for (size_t i = 0; i < one.l.size(); ++i) diff = std::max({ diff, (double) std::abs(one.l[i] - two.l[i]), (double) std::abs(one.r[i] - two.r[i]) });
        CHECK(diff < 1e-5, "%s: same bar position gives different audio (%g)", unit(r.id).name, diff);
        // Without a reset, the LFO must lock on within a short glide.
        const Vec ref = lfoCurve(r.id, p, sr, 3, a);
        auto fy = unit(r.id).make(); fy->prepare(sr);
        Params w = p; w[P::FxMix] = 1; if (r.id == P::FxFlanger) w[P::FlaFeedback] = 0; if (r.id == P::FxChorus) { w[P::ChoFeedback] = 0; w[P::ChoDelay2] = 0.001f; }
        if (r.id != P::FxPhaser) {
            Stereo pre { Vec(20011, 0.f), Vec(20011, 0.f) }; run(*fy, pre, w, sr);
            Stereo s; for (size_t i = 0; i < ref.size(); ++i) s.l.push_back(r.id == P::FxTrem ? 1.f : (float) ((double) i / sr)); s.r = s.l;
            run(*fy, s, w, sr, a); double e = 0, span = 0;
            for (size_t i = 12000; i < ref.size(); ++i) { const double y = r.id == P::FxTrem ? s.l[i] : (double) i / sr - s.l[i] / (r.id == P::FxChorus ? std::sqrt(2.0) : 1.0); e = std::max(e, std::abs(y - ref[i])); span = std::max(span, std::abs((double) ref[i] - ref[12000])); }
            CHECK(e < 0.01 * span, "%s: not locked to the host after 250 ms (%.4f of the sweep)", unit(r.id).name, e / span);
        }
    }
    {   // Hyper runs voices at slightly different rates: check a single voice
        Params p(P::FxHyper); p.set(P::HypVoices, 1).set(P::HypRate, 2).set(P::HypDetune, 1);
        const Vec d = lfoCurve(P::FxHyper, p, sr, 9, {}); const double got = sr / period(d, 24000);
        double steep = 0; for (size_t i = 24000; i + 480 < d.size(); ++i) steep = std::max(steep, std::abs((double) d[i + 480] - d[i]) / 480 * sr);
        std::printf("  hyper     free %.4f/2.0, peak detune %.1f cents at DETUNE 1\n", got, 1200 * std::log2(1 + steep));
        CHECK(std::abs(got / 2 - 1) < 0.002, "hyper rate");
    }
    for (float rate : { 0.2f, 0.8f, 3.f }) {
        std::printf("  hyper peak detune at RATE %.1f, DETUNE 0.1 / 0.3 / 0.6 / 1:", rate);
        for (float amount : { 0.1f, 0.3f, 0.6f, 1.f }) { Params p(P::FxHyper); p.set(P::HypVoices, 1).set(P::HypRate, rate).set(P::HypDetune, amount); const Vec d = lfoCurve(P::FxHyper, p, sr, 6, {}); double steep = 0; for (size_t i = 24000; i + 480 < d.size(); ++i) steep = std::max(steep, std::abs((double) d[i + 480] - d[i]) / 480 * sr); std::printf(" %.1f", 1200 * std::log2(1 + steep)); }
        std::printf(" cents\n");
    }
    {   // Doppler reach of the default sounds, useful for the docs
        for (int id : { P::FxFlanger, P::FxChorus }) { const Vec d = lfoCurve(id, Params(id), sr, 12, {}); const auto [a, b] = std::minmax_element(d.begin() + 24000, d.end()); std::printf("  %s default sweep %.2f .. %.2f ms\n", unit(id).name, id == P::FxChorus ? *a * 2000 - 1 : *a * 1000, id == P::FxChorus ? *b * 2000 - 1 : *b * 1000); }
    }
}

static void testTremolo() {
    std::printf("Tremolo / pan / gate\n");
    const double sr = 48000; Transport t; t.playing = true; t.bpm = 120;
    Params p(P::FxTrem); p.set(P::TreDepth, 1).set(P::TreMode, 1).set(P::TreShape, 0.3f);
    const Vec l = lfoCurve(P::FxTrem, p, sr, 2, t, 0), r = lfoCurve(P::FxTrem, p, sr, 2, t, 1);
    double lo = 9, hi = 0, side = 0; for (size_t i = 0; i < l.size(); ++i) { const double e = 0.5 * (l[i] * l[i] + r[i] * r[i]); lo = std::min(lo, e); hi = std::max(hi, e); side = std::max(side, (double) l[i]); }
    std::printf("  auto-pan power ripple %.3f dB, peak channel gain %.2f dB\n", 10 * std::log10(hi / lo), db(side));
    CHECK(10 * std::log10(hi / lo) < 0.2, "equal power");
    p.set(P::TreMode, 0).set(P::TreShape, 1).set(P::TreRate, 1).set(P::TreSync, 0);
    const Vec sq = lfoCurve(P::FxTrem, p, sr, 2, {});
    size_t a = 0; while (a < sq.size() && ! (sq[a] < 0.9f)) ++a; size_t b = a; while (b < sq.size() && sq[b] > 0.1f) ++b;
    int open = 0; for (size_t i = 0; i < 48000; ++i) open += sq[i] > 0.5f;
    std::printf("  square: 90-10 %% edge %.2f ms, duty %.3f\n", (double) (b - a) * 1000 / sr, open / 48000.0);
    CHECK((double) (b - a) / sr > 0.001 && (double) (b - a) / sr < 0.006 && std::abs(open / 48000.0 - 0.5) < 0.01, "square shape");
    // Gate: 1/16 steps at 120 bpm are 6000 samples. Start in the middle of the bar to prove the lock.
    for (int k = 0; k < 6; ++k) {
        Params g(P::FxTrem); g.set(P::TreMode, 2).set(P::TreDiv, 15).set(P::TreDepth, 1).set(P::TreShape, (float) k / 5);
        t.ppq = 9; const Vec c = lfoCurve(P::FxTrem, g, sr, 4, t); std::string s;
        double steep = 0; for (size_t i = 48; i < c.size(); ++i) steep = std::max(steep, (double) std::abs(c[i] - c[i - 48]));
        for (int step = 0; step < 16; ++step) { const float v = c[(size_t) ((step + 12) % 16 * 6000 + 2000)]; s += v > 0.9f ? 'X' : (v > 0.3f ? 'o' : '.'); }
        std::printf("  gate SHAPE %.1f  %s  fastest edge %.2f per ms\n", k / 5.0, s.c_str(), steep);
        static const char* want[] { "XXXXXXXXXXXXXXXX", ".XXX.XXX.XXX.XXX", "X.XXX.XXX.XXX.XX", "X.XX.XX.X.XX.XX.", "X..X..X.X..X..X.", "Xo.Xo.Xo.XoX.XoX" };
        CHECK(s == want[k], "gate pattern %d", k); CHECK(steep < 0.6, "gate edge too hard");
    }
    Params g(P::FxTrem); g.set(P::TreMode, 2).set(P::TreDiv, 15).set(P::TreDepth, 1).set(P::TreShape, 0.6f).set(P::TreStereo, 1);
    const Vec gl = lfoCurve(P::FxTrem, g, sr, 4, t, 0), gr = lfoCurve(P::FxTrem, g, sr, 4, t, 1); double e = 0;
    for (size_t i = 0; i < gl.size(); ++i) e = std::max(e, (double) std::abs(gl[i] + gr[i] - 1));
    CHECK(e < 1e-3, "gate STEREO 1 is not complementary (%g)", e);
}

static void testUnity() {        // settings that should do nothing, at MIX 1
    for (int mode = 0; mode < 3; ++mode) { Params p(P::FxTrem); p.set(P::TreMode, (float) mode).set(P::TreDepth, 0); const Stereo in { noise(9600, 1), noise(9600, 2) }; const auto o = process(P::FxTrem, in, p, 48000); CHECK(o.l == in.l && o.r == in.r, "tremolo DEPTH 0 is not transparent"); }
}

static void testSweeps() {
    std::printf("Delay / frequency sweeps, modulated every 32 samples (energy above 6 kHz from a 300 Hz tone)\n");
    const double sr = 48000; const size_t n = 96000;
    struct Row { int id, param; float lo, hi; double hz; const char* name; };
    const Row rows[] { { P::FxFlanger, P::FlaDelay, 0.0005f, 0.015f, 1, "flanger DELAY" }, { P::FxChorus, P::ChoDelay1, 0.002f, 0.035f, 1, "chorus DELAY 1" },
                       { P::FxPhaser, P::PhaFreq, 100, 8000, 2, "phaser FREQ" }, { P::FxHyper, P::HypDimSize, 0, 1, 2, "hyper DIM SIZE" }, { P::FxHyper, P::HypDetune, 0, 1, 2, "hyper DETUNE" },
                       { P::FxShift, P::ShiFreq, -500, 500, 2, "shifter FREQ" } };
    for (auto& r : rows) {
        Params p(r.id); if (r.id == P::FxHyper) p[P::HypDimMix] = 1; if (r.id == P::FxShift) p[P::FxMix] = 1;
        const auto o = process(r.id, { sine(300, sr, n), sine(300, sr, n) }, p, sr, {}, kCtl, [&](size_t i, Params& q) {
            const double x = 0.5 - 0.5 * std::cos(2 * PI * r.hz * (double) i / sr); q[r.param] = (float) (r.lo * std::pow(r.hi / std::max(r.lo, 1e-9f), r.lo > 0 ? x : 0)); if (r.lo <= 0) q[r.param] = (float) (r.lo + (r.hi - r.lo) * x); });
        const double c = std::max(clickLevel(o.l, sr, 6000, 9600), clickLevel(o.r, sr, 6000, 9600));
        std::printf("  %-16s %.1f dB\n", r.name, c); CHECK(c < -70, "%s sweep is rough", r.name);
    }
}

static void testLoudness() {
    std::printf("Level relative to dry over MIX 0.25 / 0.5 / 0.75 / 1 (worst channel deviation)\n");
    const double sr = 48000; const size_t n = 48000 * 6;
    const Vec c = chord(sr, n); Vec pink = noise(n, 9), pinkR = noise(n, 10);
    for (Vec* v : { &pink, &pinkR }) { float a = 0; for (float& x : *v) { a += 0.05f * (x - a); x = 0.4f * x + 2 * a; } }
    struct Row { const char* name; int id; std::vector<std::pair<int, float>> set; double limit; };
    const Row rows[] {
        { "hyper default", P::FxHyper, {}, 2 }, { "hyper 1 voice", P::FxHyper, { { P::HypVoices, 1 } }, 2 }, { "hyper 8 wide + dim", P::FxHyper, { { P::HypVoices, 8 }, { P::HypDetune, 1 }, { P::HypDimMix, 1 } }, 3 },
        { "flanger default", P::FxFlanger, {}, 2 }, { "flanger +0.9", P::FxFlanger, { { P::FlaFeedback, .9f } }, 3 }, { "flanger -0.9", P::FxFlanger, { { P::FlaFeedback, -.9f } }, 3 }, { "flanger +0.98", P::FxFlanger, { { P::FlaFeedback, .98f } }, 5 },
        { "phaser default", P::FxPhaser, {}, 2 }, { "phaser +0.9", P::FxPhaser, { { P::PhaFeedback, .9f } }, 4 }, { "phaser -0.9", P::FxPhaser, { { P::PhaFeedback, -.9f } }, 4 }, { "phaser 12 +0.98", P::FxPhaser, { { P::PhaFeedback, .98f }, { P::PhaStages, 4 } }, 5 },
        { "chorus default", P::FxChorus, {}, 2.5 }, { "chorus FEED 0.9", P::FxChorus, { { P::ChoFeedback, .9f } }, 3 }, { "shifter default", P::FxShift, {}, 2 }, { "shifter FEED 0.9", P::FxShift, { { P::ShiFeedback, .9f } }, 4 }, { "ring mod 300", P::FxShift, { { P::ShiMode, 1 }, { P::ShiFreq, 300 } }, 2 }, { "ring mod FEED 0.9", P::FxShift, { { P::ShiMode, 1 }, { P::ShiFreq, 300 }, { P::ShiFeedback, .9f } }, 4 } };
    for (auto& r : rows) {
        std::printf("  %-20s", r.name); double worst = 0;
        for (bool useChord : { true, false }) {
            std::printf(useChord ? " chord" : " | noise");
            for (float m : { 0.25f, 0.5f, 0.75f, 1.f }) {
                Params p(r.id); for (auto [k, v] : r.set) p[k] = v; p[P::FxMix] = m;
                const Stereo in = useChord ? Stereo { c, c } : Stereo { pink, pinkR };
                const auto o = process(r.id, in, p, sr);
                const double a = db(rms(o.l, 48000) / rms(in.l, 48000)), b = db(rms(o.r, 48000) / rms(in.r, 48000)), d = std::abs(a) > std::abs(b) ? a : b;
                std::printf(" %+5.1f", d); worst = std::max(worst, std::abs(d));
            }
        }
        std::printf("\n"); CHECK(worst <= r.limit, "%s level change %.1f dB", r.name, worst);
    }
}

static void testJumps() {
    std::printf("Parameter jumps min <-> max every 0.25 s on a 200 Hz tone: peak 1 ms level above 5 kHz (dB, tone is -9)\n");
    const double sr = 48000; const size_t n = 96000;
    for (auto& u : kUnits) {
        std::printf("  %-8s", u.name);
        for (int mode = 0; mode < (u.id == P::FxTrem ? 3 : (u.id == P::FxShift ? 2 : 1)); ++mode)
            for (int k = 1; k < P::kFxCounts[u.id]; ++k) {
                const int idx = P::fx(u.id, k); const auto& d = paramDef(idx);
                Params p(u.id); if (u.id == P::FxHyper) p[P::HypDimMix] = 0.7f; if (u.id == P::FxTrem) { p[P::TreMode] = (float) mode; p[P::TreSync] = 0; p[P::TreRate] = 2; } if (u.id == P::FxShift) p[P::ShiMode] = (float) mode;
                Params lowP = p, highP = p; lowP[k] = d.min; highP[k] = d.max;
                // reference: the louder of the two settled sounds
                auto level = [&](const Stereo& s) { return std::max(clickLevel(s.l, sr, 5000, 9600), clickLevel(s.r, sr, 5000, 9600)); };
                const Stereo in { sine(200, sr, n), sine(200, sr, n) };
                const double still = std::max(level(process(u.id, in, lowP, sr)), level(process(u.id, in, highP, sr)));
                const double jump = level(process(u.id, in, p, sr, {}, kCtl, [&](size_t i, Params& q) { q[k] = (i / 12000) & 1 ? d.max : d.min; }));
                std::printf(" %s %.0f", d.label.c_str(), jump);
                CHECK(jump < std::max(-50.0, still + 3), "%s %s clicks: %.1f dB, settled %.1f dB", u.name, d.id.c_str(), jump, still);
            }
        std::printf("\n");
    }
    // Host position jumps (loop points, start/stop)
    std::printf("  host jumps");
    for (auto& u : kUnits) if (u.id != P::FxHyper && u.id != P::FxShift) {
        Params p(u.id); p[u.id == P::FxTrem ? (int) P::TreSync : (int) P::FlaSync] = 1;      // same slot in flanger, phaser and chorus
        auto fx = u.make(); fx->prepare(sr); Stereo s { sine(200, sr, n), sine(200, sr, n) }; Transport t; Rng r;
        for (size_t i = 0; i < n; i += 32) { if (i % 9600 == 0) { t.playing = r.uni() > 0.3f; t.ppq = r.uni() * 50 - 4; } fx->process(&s.l[i], &s.r[i], 32, p.data(), t); t.ppq += 32 * 2.0 / sr; }
        const double c = std::max(clickLevel(s.l, sr, 5000, 4800), clickLevel(s.r, sr, 5000, 4800));
        std::printf("  %s %.0f", u.name, c); CHECK(c < -50, "%s host jump clicks", u.name);
    }
    std::printf("\n");
}

static void testMonoCompat() {
    const double sr = 48000; const Stereo in { chord(sr, 48000), noise(48000, 3) };
    Params p(P::FxHyper); p.set(P::HypDimSize, 0.6f); const auto a = process(P::FxHyper, in, p, sr); p[P::HypDimMix] = 1; const auto b = process(P::FxHyper, in, p, sr);
    double e = 0, w = 0; for (size_t i = 0; i < in.l.size(); ++i) { e = std::max(e, (double) std::abs(a.l[i] + a.r[i] - b.l[i] - b.r[i])); w = std::max(w, (double) std::abs(a.l[i] - b.l[i])); }
    // Hyper itself: level of the mono sum against the stereo channels
    Params q(P::FxHyper); q.set(P::HypVoices, 8).set(P::FxMix, 1); const Vec c = chord(sr, 192000); const auto h = process(P::FxHyper, { c, c }, q, sr);
    Vec mono(h.l.size()); double cross = 0, ll = 0, rr = 0; for (size_t i = 24000; i < mono.size(); ++i) { mono[i] = 0.5f * (h.l[i] + h.r[i]); cross += (double) h.l[i] * h.r[i]; ll += (double) h.l[i] * h.l[i]; rr += (double) h.r[i] * h.r[i]; }
    std::printf("Dimension: mono sum changes by %.0f dB, side added %.1f dB. Hyper 8 voices: L/R correlation %.2f, mono sum %.1f dB\n", db(e), db(w), cross / std::sqrt(ll * rr), db(rms(mono, 24000) / rms(h.l, 24000)));
    CHECK(db(e) < -115 && db(w) > -20, "dimension mono compatibility"); CHECK(db(rms(mono, 24000) / rms(h.l, 24000)) > -4, "hyper mono sum");
    // Dimension must not lean to one side, whatever the pitch
    double lean = 0, widest = 0;
    for (const double rate : { 44100., 96000. }) for (const double hz : { 41.2, 65.4, 110.0, 261.6, 392.0, 523.3, 1046.5, 2093.0 }) {
        const Vec x = sine(hz, rate, (size_t) rate * 2); Params d(P::FxHyper); d.set(P::HypVoices, 1).set(P::HypDetune, 0).set(P::HypDimMix, 1);
        const auto y = process(P::FxHyper, { x, x }, d, rate); const size_t from = (size_t) (rate * 0.7); Vec s(x.size()); for (size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * (y.l[i] - y.r[i]);
        lean = std::max(lean, std::abs(db(rms(y.l, from) / rms(y.r, from)))); widest = std::max(widest, rms(s, from) / rms(x, from));
    }
    std::printf("Dimension on sines: worst L/R difference %.2f dB, side up to %.1f dB\n", lean, db(widest));
    CHECK(lean < 0.3, "dimension leans %.2f dB", lean); CHECK(db(widest) > -10, "dimension lost its width");
}

static void testFuzz() {
    std::printf("Fuzz\n");
    for (auto& u : kUnits) {
        double top = 0; bool ok = true;
        for (double sr : kRates) for (uint32_t seed = 1; seed <= 12; ++seed) {
            Rng r; r.seed(seed * 7919u); auto fx = u.make(); fx->prepare(sr); Params p(u.id); Transport t;
            float L[kCtl], R[kCtl];
            for (int block = 0; block < 6000; ++block) {
                const int n = 1 + (int) (r.next() % (uint32_t) kCtl);
                if (r.uni() < 0.3f) { const int k = 1 + (int) (r.next() % (uint32_t) (p.count() - 1)); p[k] = randomPlain(P::fx(u.id, k), r); }
                if (r.uni() < 0.02f) { t.playing = ! t.playing; t.bpm = 20 + 400 * r.uni(); t.ppq = r.uni() * 5000 - 100; }
                const int kind = (block / 500) % 4;
                for (int i = 0; i < n; ++i) { L[i] = kind == 0 ? 0.f : (kind == 1 ? 1.f : r.bi()); R[i] = kind == 2 ? -L[i] : r.bi(); }
                fx->process(L, R, n, p.data(), t); t.ppq += n * t.bpm / 60 / sr;
                for (int i = 0; i < n; ++i) { ok &= std::isfinite(L[i]) && std::isfinite(R[i]); top = std::max({ top, (double) std::abs(L[i]), (double) std::abs(R[i]) }); }
            }
            // poison, then it must recover to a silent, finite state
            for (float bad : { NAN, INFINITY, -1e30f, 3e7f }) { for (int i = 0; i < 32; ++i) { L[i] = bad; R[i] = -bad; } fx->process(L, R, 32, p.data(), t); for (int i = 0; i < 32; ++i) ok &= std::isfinite(L[i]) && std::isfinite(R[i]); }
            float tail = 0; const int blocks = (int) (sr * 12 / 32);
            for (int b = 0; b < blocks; ++b) { for (int i = 0; i < 32; ++i) L[i] = R[i] = 0; fx->process(L, R, 32, p.data(), t); if (b > blocks - 100) for (int i = 0; i < 32; ++i) { ok &= std::isfinite(L[i]); tail = std::max({ tail, std::abs(L[i]), std::abs(R[i]) }); } }
            CHECK(tail < 1e-3f, "%s at %.0f does not recover (tail %g)", u.name, sr, tail);
        }
        std::printf("  %-8s finite %s, peak %.1f for inputs within +-1\n", u.name, ok ? "yes" : "NO", top);
        CHECK(ok, "%s output not finite", u.name); CHECK(top < 12, "%s peak", u.name);
    }
}

static void testFeedbackAndReset() {
    std::printf("Feedback at maximum: peak with a full-scale DC / 100 Hz square input, time to -80 dB after it stops\n");
    const double sr = 48000;
    struct Row { int id, fb; float value; };
    for (auto& r : { Row { P::FxFlanger, P::FlaFeedback, .98f }, Row { P::FxFlanger, P::FlaFeedback, -.98f }, Row { P::FxPhaser, P::PhaFeedback, .98f }, Row { P::FxPhaser, P::PhaFeedback, -.98f }, Row { P::FxChorus, P::ChoFeedback, .95f }, Row { P::FxShift, P::ShiFeedback, .95f } }) {
        Params p(r.id); p.set(r.fb, r.value).set(P::FxMix, 1); Stereo dc { Vec(480000, 1.f), Vec(480000, 1.f) }, sq = dc;
        for (size_t i = 0; i < 480000; ++i) { if (i >= 96000) dc.l[i] = dc.r[i] = 0; sq.l[i] = sq.r[i] = i < 96000 ? ((i / 240) & 1 ? 1.f : -1.f) : 0.f; }
        dc = process(r.id, dc, p, sr); sq = process(r.id, sq, p, sr);
        double a = 0, b = 0, mean = 0; size_t end = 0; for (size_t i = 0; i < 480000; ++i) { a = std::max(a, (double) std::abs(dc.l[i])); b = std::max(b, (double) std::abs(sq.l[i])); if (std::abs(sq.l[i]) > 1e-4f) end = i; if (i >= 48000 && i < 96000) mean += dc.l[i] / 48000; }
        std::printf("  %-8s %+.2f  DC in: peak %.2f settles %.2f   square: peak %.2f   tail %.2f s\n", unit(r.id).name, r.value, a, mean, b, (double) (end - std::min<size_t>(end, 96000)) / sr);
        CHECK(a < 4 && b < 6, "feedback not bounded"); CHECK(std::abs(mean) < 1.5, "DC builds up"); CHECK(end < 470000, "tail does not die");
    }
    for (auto& u : kUnits) {
        auto fx = u.make(); fx->prepare(sr); Params p(u.id); p[P::FxMix] = 1;
        if (u.id == P::FxChorus) p[P::ChoFeedback] = .95f; if (u.id == P::FxShift) p[P::ShiFeedback] = .95f; if (u.id == P::FxFlanger || u.id == P::FxPhaser) p[P::FlaFeedback] = .98f;
        Stereo loud { noise(48000, 1, 1.f), noise(48000, 2, 1.f) }, quiet { Vec(48000), Vec(48000) }; run(*fx, loud, p, sr); fx->reset(); run(*fx, quiet, p, sr);
        CHECK(rms(quiet.l) == 0 && rms(quiet.r) == 0, "%s reset leaves a tail", u.name);
    }
}

static void testBlockSizes() {
    std::printf("Call size: n = 1 or random against n = 32 (difference, dB)\n ");
    const double sr = 44100;
    for (auto& u : kUnits) {
        Params p(u.id); if (u.id == P::FxTrem) p[P::TreSync] = 0; const Stereo in { chord(sr, 44100), chord(sr, 44100) }; const auto a = process(u.id, in, p, sr);
        for (int block : { 1, -1 }) { const auto b = process(u.id, in, p, sr, {}, block); Vec d(a.l.size()); for (size_t i = 0; i < d.size(); ++i) d[i] = a.l[i] - b.l[i]; std::printf(" %s %.0f", u.name, db(rms(d) / rms(a.l))); CHECK(db(rms(d) / rms(a.l)) < -60, "%s depends on the call size", u.name); }
    }
    std::printf("\n");
}

static void testTiming(bool strict) {
    std::printf("Cost in ns per stereo sample, n = 32, everything modulated (48 kHz | 192 kHz | decaying silence, FTZ off)\n");
    struct Row { const char* name; int id; std::vector<std::pair<int, float>> set; double limit; };
    const Row rows[] { { "hyper 4 voices", P::FxHyper, { { P::HypVoices, 4 }, { P::HypDimMix, 1 } }, 25 }, { "hyper 8 voices", P::FxHyper, { { P::HypVoices, 8 }, { P::HypDimMix, 1 } }, 45 }, { "flanger", P::FxFlanger, { { P::FlaFeedback, .9f } }, 25 },
        { "phaser 6", P::FxPhaser, { { P::PhaStages, 2 }, { P::PhaFeedback, .9f } }, 25 }, { "phaser 12", P::FxPhaser, { { P::PhaStages, 4 }, { P::PhaFeedback, .9f } }, 25 }, { "chorus", P::FxChorus, { { P::ChoFeedback, .9f } }, 25 }, { "tremolo", P::FxTrem, { { P::TreShape, .5f } }, 25 },
        { "auto-pan", P::FxTrem, { { P::TreMode, 1 } }, 25 }, { "trance gate", P::FxTrem, { { P::TreMode, 2 } }, 25 }, { "freq shift", P::FxShift, { { P::ShiFeedback, .9f } }, 25 }, { "ring mod", P::FxShift, { { P::ShiMode, 1 } }, 25 } };
    for (auto& r : rows) {
        std::printf("  %-15s", r.name);
        for (int pass = 0; pass < 3; ++pass) {
            const double sr = pass == 1 ? 192000 : 48000; auto fx = unit(r.id).make(); fx->prepare(sr); Params p(r.id); for (auto [k, v] : r.set) p[k] = v;
            Stereo s { noise(48000, 1), noise(48000, 2) }; double best = 1e9; run(*fx, s, p, sr);
            for (int rep = 0; rep < 8; ++rep) {
                if (pass == 2) { std::fill(s.l.begin(), s.l.end(), 0.f); std::fill(s.r.begin(), s.r.end(), 0.f); } else { s.l = noise(48000, 3); s.r = s.l; }
                Transport t; const float m0 = p[P::FxMix]; const auto a = std::chrono::steady_clock::now();
                for (size_t i = 0; i < 48000; i += 32) { p[P::FxMix] = m0 * (i & 32 ? 0.9f : 1.f); fx->process(&s.l[i], &s.r[i], 32, p.data(), t); }
                p[P::FxMix] = m0; best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count() / 48000);
            }
            std::printf(" %6.1f", best); CHECK(best < r.limit * (strict ? 1 : 3), "%s too slow", r.name);
        }
        std::printf("\n");
    }
}

int main(int argc, char** argv) {
    testIdentity(); testShifter(); testPhaserNotches(); testLfo(); testTremolo(); testUnity(); testSweeps(); testLoudness();
    testJumps(); testMonoCompat(); testFeedbackAndReset(); testBlockSizes(); testFuzz();
    testTiming(argc > 1 && std::string(argv[1]) == "--strict-timing");      // default only catches gross regressions
    std::printf(fails ? "%d FAILURES\n" : "test_modfx: all passed\n", fails);
    return fails ? 1 : 0;
}
