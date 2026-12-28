// Single-sideband frequency shifter (allpass Hilbert pair) and ring modulator with a feedback loop.
#include "ModFxUtil.h"

namespace ichor {
using namespace modfx;
namespace {

constexpr int kSections = 7;              // per path

// Elliptic half-band design (Valenzuela & Constantinides): allpass coefficients for a transition band of
// `width` (fraction of the sample rate). Rotated by a quarter of the sample rate, the two branches become a 90 degree pair.
void designHalfband(double* coef, int count, double width) {
    const double pi = 3.14159265358979323846;
    double k = std::tan((1.0 - 2.0 * width) * pi / 4.0);
    k *= k;
    const double root = std::pow(1.0 - k * k, 0.25), e = 0.5 * (1.0 - root) / (1.0 + root), e4 = e * e * e * e;
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    const int order = 2 * count + 1;
    for (int c = 1; c <= count; ++c) {
        double num = 0, den = 0.5;
        for (int i = 0; i < 40; ++i) num += (i & 1 ? -1 : 1) * std::pow(q, i * (i + 1)) * std::sin((2 * i + 1) * c * pi / order);
        for (int i = 1; i < 40; ++i) den += (i & 1 ? -1 : 1) * std::pow(q, i * i) * std::cos(2 * i * c * pi / order);
        const double ww = std::pow(std::pow(q, 0.25) * num / den, 2);
        const double x = std::sqrt((1.0 - ww * k) * (1.0 - ww / k)) / (1.0 + ww);
        coef[c - 1] = (1.0 - x) / (1.0 + x);
    }
}

class Shifter final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        double c[2 * kSections];
        designHalfband(c, 2 * kSections, 2.0 * 25.0 / sr);         // quadrature from 25 Hz up
        for (int s = 0; s < kSections; ++s)
            for (int ch = 0; ch < 2; ++ch) {
                coef[s][2 * ch] = (float) c[2 * s];
                coef[s][2 * ch + 1] = (float) c[2 * s + 1];
            }
        for (int s = 0; s < kSections; ++s)
            for (int k = 0; k < 4; ++k) gain[s][k] = coef[s][k] * (s ? gain[s - 1][k] : 1.f);
        fast.set(0.005, sr);
        hp = (float) (1.0 - std::exp(-2.0 * (double) kPi * 60.0 / sr));
        damp = (float) (1.0 - std::exp(-2.0 * (double) kPi * std::min(12000.0, 0.4 * sr) / sr));
        reset();
    }
    void reset() override {
        for (auto& a : hist) for (auto& b : a) for (float& x : b) x = 0;
        for (int c = 0; c < 2; ++c) low[c] = top[c] = odd[c] = back[c] = 0, phase[c] = 0;
        parity = 0;
        fresh = true;
    }
    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        sanitize(L, n); sanitize(R, n);
        const bool ring = asBool(p[P::ShiMode]);
        const double hz = within((double) p[P::ShiFreq], -2000.0, 2000.0);
        const double spread = within((double) p[P::ShiStereo], 0.0, 1.0);
        const double fbTarget = within((double) p[P::ShiFeedback], 0.0, 0.95);
        const double mixTarget = within((double) p[P::FxMix], 0.0, 1.0);
        // Freq Shift: STEREO turns the right shift from +FREQ to -FREQ. Ring Mod cannot tell the sign of its carrier,
        // so there STEREO moves the right carrier into quadrature instead.
        const double goal[2] { hz, ring ? hz : hz * (1.0 - 2.0 * spread) }, turnTarget = ring ? 0.25 * spread : 0.0;
        if (fresh) {
            shift[0].v = goal[0]; shift[1].v = goal[1]; turn.v = turnTarget;
            feed.v = fbTarget; kind.v = ring ? 1 : 0;
        }
        const double f0 = feed.v, k0 = kind.v, t0 = turn.v;
        const double f1 = feed.next(fbTarget, fast[n]);
        const Ramp fb(f0, f1, n), morph(k0, kind.next(ring ? 1 : 0, fast[n]), n);
        const double t1 = turn.next(turnTarget, fast[n]);

        alignas(16) float cs[2][kCtl], sn[2][kCtl], wet[2][kCtl];
        for (int c = 0; c < 2; ++c) {
            const double h0 = shift[c].v, h1 = shift[c].next(goal[c], fast[n]);
            double travel = 0.5 * (h0 + h1) * n / sr;
            if (h0 == 0 && h1 == 0) travel = -(phase[c] - std::floor(phase[c] + 0.5)) * fast[n];   // rest at 0, not mid-cycle
            const double a = phase[c] + (c ? t0 : 0), b = phase[c] + travel + (c ? t1 : 0);
            const Arc arc(a + 2, 0.5 * (a + b) - 0.125 * (h1 - h0) * n / sr + 2, b + 2, n);     // + 2 keeps it positive
            phase[c] = wrap01(phase[c] + travel);
            for (int i = 0; i < n; ++i) {
                const float x = arc.at(i);
                sn[c][i] = sinCycles(x);
                cs[c][i] = sinCycles(x + 0.25f);
            }
        }

        // The feedback loop is a single sample long: its resonances then line up with the bands reinforced by the dry/wet
        // mix at every frequency, which is what makes the barber pole deep. To keep that affordable, everything that does
        // not depend on the newest input is computed first (the sections run at z^2, so that is nearly all of it) and the
        // output is written as slope * input + rest.
        const float* gn = gain[kSections - 1];
        for (int i = 0; i < n; ++i) {
            auto& h = hist[parity];
            parity ^= 1;
            float known[kSections][4], acc[4] {};
            for (int s = 0; s < kSections; ++s)
                for (int k = 0; k < 4; ++k) {
                    acc[k] = coef[s][k] * (acc[k] + h[s + 1][k]) - h[s][k];
                    known[s][k] = acc[k];
                }
            const float m = morph.at(i), makeup = 1.f + 0.41421356f * m, f = fb.at(i);     // ring mod make-up is outside the loop
            float x[4];
            for (int c = 0; c < 2; ++c) {
                const float co = cs[c][i], keep = (1.f - m) * co, prev = odd[c];
                const float q = gn[2 * c + 1] * prev + acc[2 * c + 1];
                const float slope = gn[2 * c] * keep + m * co, rest = acc[2 * c] * keep - q * (1.f - m) * sn[c][i];
                const float held = top[c] - damp * (low[c] + top[c]);
                const float in = (c ? R : L)[i] + f * back[c];
                const float y = slope * in + rest;
                top[c] = held + damp * y;
                low[c] += hp * (y - low[c]);
                back[c] = softLimit(top[c]);
                wet[c][i] = y * makeup;
                x[2 * c] = in;
                x[2 * c + 1] = prev;
                odd[c] = in;
            }
            for (int k = 0; k < 4; ++k) h[0][k] = x[k];
            for (int s = 0; s < kSections; ++s)
                for (int k = 0; k < 4; ++k) h[s + 1][k] = gain[s][k] * x[k] + known[s][k];
        }
        for (auto& a : hist) for (auto& b : a) for (float& x : b) flush(x);
        for (int c = 0; c < 2; ++c) { flush(low[c]); flush(top[c]); flush(odd[c]); flush(back[c]); }

        out.aim(mixTarget, fast[n], fresh, powerGains, f1, 1.0, 0.5);
        out.apply(L, R, wet[0], wet[1], n);
        fresh = false;
    }

private:
    double sr = 44100, phase[2] {};
    float coef[kSections][4] {}, gain[kSections][4] {}, hist[2][kSections + 1][4] {}, odd[2] {}, back[2] {}, low[2] {}, top[2] {}, hp = 0, damp = 1;
    int parity = 0;
    Glide fast;
    Smooth shift[2], turn, feed, kind;
    MixStage out;
    bool fresh = true;
};

} // namespace
std::unique_ptr<FxUnit> makeShifter() { return std::make_unique<Shifter>(); }
} // namespace ichor
