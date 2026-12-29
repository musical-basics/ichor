// Disperser: up to 128 second-order all-pass sections at one frequency. The spectrum stays, the timing of the tones around
// and below FREQ does not: every cycle and every onset turns into a chirp.
//
// Each section is a trapezoidal state-variable filter with states a, b and y = x - 2 sqrt(k) * band, k = 1/Q, the input
// scaled by sqrt(k). For every sample, whatever the coefficients did since the last one,
//     a'^2 + b'^2 - a^2 - b^2 = g * (x^2 - y^2),   g = tan(pi * f / sr).
// All sections share g, so the sum telescopes along the chain: up to any moment sum(g * y^2) <= sum(g * x^2), however FREQ
// and PINCH move. The chain cannot pump itself up, and at a fixed FREQ no section ever gives out more energy than went in.
//
// AMOUNT does not add and remove sections, it moves the place where the chain is read. All places carry the signal at the
// same level. Sections that start empty would swallow the bass on every upward swing of an LFO.
#include "ModFxUtil.h"

namespace ichor {
using namespace modfx;
namespace {

constexpr int kSections = 128;
constexpr double kLowQ = 0.35, kPinchOctaves = 4.5;       // PINCH 0..1: Q 0.35 to 7.9
constexpr double kPerSecond = 2000;                       // how fast the reading place may travel, in sections
constexpr double kKeepSeconds = 2;                        // sections stay filled this long after AMOUNT has left them
constexpr int kAhead = 2;                                 // sections kept filled beyond AMOUNT
constexpr int kReads = 8;                                 // places read in one call, more than kPerSecond can reach

Gains linearGains(double m) { return { 1 - m, m }; }      // tones far from FREQ stay in phase, so this keeps their level

// Two equal smoothing poles, solved exactly for a target that moves in a straight line. The phase of a long chain reacts to
// a fraction of a millisecond, so the path must not depend on how the host cuts its buffers.
struct Glider {
    double a = 0, b = 0;
    void snap(double x) { a = b = x; }
    void move(double from, double to, double samples, double lag) {
        if (samples <= 0 || (from == to && a == to && b == to)) return;
        const double z = samples / lag, fade = std::exp(-z), behind = lag * (to - from) / samples;
        const double da = a - from + behind, db = b - from + 2.0 * behind;
        a = to - behind + da * fade;
        b = to - 2.0 * behind + (db + da * z) * fade;
        if (from == to && std::abs(a - to) < 1e-6 && std::abs(b - to) < 1e-6) a = b = to;
    }
};

class Disperser final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        fast.set(0.005, sr); quick = 0.001 * sr; easy = 0.002 * sr;
        reset();
    }
    void reset() override {
        for (auto& s : state) s = {};
        filled = 0;
        fresh = true;
    }
    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        sanitize(L, n); sanitize(R, n);
        const double pitchTo = std::log2(within((double) p[P::DisFreq], 20.0, 20000.0));
        const double amount = within((double) p[P::DisAmount], 0.0, 1.0);
        const double pinchTo = kPinchOctaves * within((double) p[P::DisPinch], 0.0, 1.0);
        const double mixTo = within((double) p[P::FxMix], 0.0, 1.0);
        const double placeTo = std::floor(kSections * amount * amount + 0.5);      // rests at whole sections only: exactly flat
        if (fresh) { pitch.snap(pitchTo); pinch.snap(pinchTo); place.snap(placeTo); target = placeTo; }

        // Every smoothed value at the start, the middle and the end of the call.
        Point point[3];
        double where[3];
        for (int h = 0; h < 3; ++h) {
            if (h > 0) {
                pitch.move(pitchTo, pitchTo, 0.5 * n, quick);
                pinch.move(pinchTo, pinchTo, 0.5 * n, easy);
                travel(placeTo, 0.5 * n);
            }
            point[h] = at(pitch.b, pinch.b);
            where[h] = place.b;
        }
        const double r0 = where[0], r1 = where[2];
        const Curve gc(point[0].g, point[1].g, point[2].g, n), kc(point[0].k, point[1].k, point[2].k, n), rc(r0, where[1], r1, n);
        Coef coef[kCtl];
        double x[kCtl][2];
        for (int i = 0; i < n; ++i) {
            coef[i] = Coef(gc.at(i), kc.at(i));
            x[i][0] = std::clamp((double) L[i], -1000.0, 1000.0);       // keeps the ring after an absurd input short
            x[i][1] = std::clamp((double) R[i], -1000.0, 1000.0);
        }

        const int want = std::min(kSections, (int) std::max(placeTo, std::ceil(std::max(r0, r1))) + kAhead);
        if (want >= filled) { filled = want; keep = kKeepSeconds; }
        else if ((keep -= n / sr) <= 0) {
            for (int s = want; s < filled; ++s) state[s] = {};           // nobody listens there, so this is silent
            filled = want; keep = kKeepSeconds;
        }

        const int first = (int) std::min(r0, r1), last = std::min((int) std::ceil(std::max(r0, r1)), first + kReads - 1);
        double read[kReads][kCtl][2];
        for (int i = 0; i < n; ++i) chain(x[i], 0, first, coef[i]);
        std::copy(&x[0][0], &x[0][0] + 2 * n, &read[0][0][0]);
        for (int s = first; s < last; ++s) {
            for (int i = 0; i < n; ++i) single(x[i], state[s], coef[i]);
            std::copy(&x[0][0], &x[0][0] + 2 * n, &read[s + 1 - first][0][0]);
        }
        for (int i = 0; i < n; ++i) chain(x[i], last, filled, coef[i]);

        float wet[2][kCtl];
        for (int i = 0; i < n; ++i) {
            const double r = std::max(0.0, rc.at(i) - first);
            const int s = std::min((int) r, last - first), t = std::min(s + 1, last - first);
            const double f = r - s, w = f * f * (3 - 2 * f);
            for (int c = 0; c < 2; ++c) wet[c][i] = quiet((float) (read[s][i][c] + w * (read[t][i][c] - read[s][i][c])));
        }
        for (int s = 0; s < filled; ++s)
            for (int c = 0; c < 2; ++c) {
                state[s].a[c] = std::abs(state[s].a[c]) < 1e-14 ? 0.0 : state[s].a[c];
                state[s].b[c] = std::abs(state[s].b[c]) < 1e-14 ? 0.0 : state[s].b[c];
            }
        out.aim(mixTo, fast[n], fresh, linearGains);
        out.apply(L, R, wet[0], wet[1], n);
        fresh = false;
    }

private:
    struct State { double a[2] {}, b[2] {}; };
    struct Point { double g = 0, k = 1; };
    // Parabola through three points in double precision (a section at 20 Hz and 192 kHz has g = 0.0003), kept inside
    // their range: after a jump of many octaves it would otherwise dip below zero.
    struct Curve {
        double c0, c1, c2, lo, hi;
        Curve(double a, double m, double b, int n) : lo(std::min(a, std::min(m, b))), hi(std::max(a, std::max(m, b))) {
            const double q = 2.0 * (a + b - 2.0 * m), r = 1.0 / n;
            c0 = a; c1 = (b - a - q) * r; c2 = q * r * r;
        }
        double at(int i) const { const double x = i + 1; return std::min(hi, std::max(lo, c0 + x * (c1 + x * c2))); }
    };
    struct Coef {
        double g = 0, h = 0, in = 0, out = 0, thru = 1, twice = 0;
        Coef() = default;
        Coef(double g_, double k) : g(g_), h(1.0 / (1.0 + g_ * (g_ + k))) {
            const double r = std::sqrt(k);
            in = h * g * r; out = 2.0 * h * r; thru = 1.0 - 2.0 * h * g * k; twice = 2.0 * g;
        }
    };

    // Moves the reading place towards `goal` at no more than kPerSecond.
    void travel(double goal, double samples) {
        const double speed = kPerSecond / sr, way = goal - target, moving = std::min(samples, std::abs(way) / speed);
        const double next = moving < samples ? goal : target + std::copysign(speed * moving, way);
        place.move(target, next, moving, easy);
        place.move(next, next, samples - moving, easy);
        target = next;
    }
    Point at(double logHz, double octaves) const {
        const double x = std::min(std::exp2(logHz) / sr, 0.47), w = 2.0 * (double) kPi * x;
        // The bilinear transform squeezes the bandwidth near the top. Undone here, for the same delay at FREQ at any rate.
        return { tanHalfTurns(x), w / (std::sin(w) * kLowQ * std::exp2(octaves)) };
    }
    static void single(double* x, State& s, const Coef& q) {
        for (int c = 0; c < 2; ++c) {
            const double t = s.a[c] - q.g * s.b[c], v = q.in * x[c] + q.h * t;
            x[c] = q.thru * x[c] - q.out * t;
            s.a[c] = 2.0 * v - s.a[c];
            s.b[c] += q.twice * v;
        }
    }
    // Sections from..to-1, two per step. The output of a pair is thru^2 * x + (known from the states), which halves the time
    // the processor waits for the previous section. Local copies, so that the compiler knows nothing overlaps.
    void chain(double* io, int from, int to, const Coef& q) {
        const double g = q.g, h = q.h, in = q.in, out_ = q.out, thru = q.thru, twice = q.twice, both = thru * thru;
        double x[2] { io[0], io[1] };
        int s = from;
        for (; s + 1 < to; s += 2) {
            const State u = state[s], w = state[s + 1];
            State uu, ww;
            for (int c = 0; c < 2; ++c) {
                const double t1 = u.a[c] - g * u.b[c], t2 = w.a[c] - g * w.b[c];
                const double e1 = out_ * t1, e2 = thru * e1 + out_ * t2;
                const double mid = thru * x[c] - e1;
                const double v1 = in * x[c] + h * t1, v2 = in * mid + h * t2;
                x[c] = both * x[c] - e2;
                uu.a[c] = 2.0 * v1 - u.a[c];   ww.a[c] = 2.0 * v2 - w.a[c];
                uu.b[c] = u.b[c] + twice * v1; ww.b[c] = w.b[c] + twice * v2;
            }
            state[s] = uu; state[s + 1] = ww;
        }
        io[0] = x[0]; io[1] = x[1];
        if (s < to) single(io, state[s], q);
    }

    double sr = 44100, target = 0, keep = 0;
    State state[kSections];
    int filled = 0;
    double quick = 44, easy = 88;                         // smoothing times in samples
    Glide fast;
    Glider pitch, pinch, place;
    MixStage out;
    bool fresh = true;
};

} // namespace
std::unique_ptr<FxUnit> makeDisperser() { return std::make_unique<Disperser>(); }
} // namespace ichor
