// Chorus: two modulated taps per channel with their LFOs in quadrature, a lowpass on the wet path and feedback.
#include "ModFxUtil.h"

namespace ichor {
using namespace modfx;
namespace {

constexpr double kMaxSwing = 0.005;       // seconds of delay modulation at DEPTH 1

class Chorus final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        for (auto& l : line) l.prepare((0.04 + kMaxSwing) * sr + kCtl);
        // Taps are read before the call's input is written, so they must stay further back than one call.
        minDelay = std::max(0.0008 * sr, (double) kCtl + 4.0);
        fast.set(0.005, sr); slow.set(0.015, sr); lock.set(0.008, sr);
        hp = (float) (1.0 - std::exp(-2.0 * (double) kPi * 60.0 / sr));
        reset();
    }
    void reset() override {
        for (auto& l : line) l.clear();
        for (auto& q : pole) q = {};
        lfo = {};
        fresh = true;
    }
    void process(float* L, float* R, int n, const float* p, const Transport& t) override {
        sanitize(L, n); sanitize(R, n);
        const bool sync = asBool(p[P::ChoSync]);
        const int div = asInt(within(p[P::ChoDiv], 0.f, 20.f));
        const double hz = LfoClock::hz(p[P::ChoRate], sync, div, t);
        const auto ph = lfo.advance(n, sr, hz, sync, div, t, lock[n]);

        const double base[2] { sr * within((double) p[P::ChoDelay1], 0.001, 0.04), sr * within((double) p[P::ChoDelay2], 0.001, 0.04) };
        double sw = kMaxSwing * within((double) p[P::ChoDepth], 0.0, 1.0);
        sw *= sr * tameSlope(sw * 2.0 * (double) kPi * hz, 0.03);
        const double fbTarget = within((double) p[P::ChoFeedback], 0.0, 0.95);
        const double mixTarget = within((double) p[P::FxMix], 0.0, 1.0);
        const double toneTarget = std::log2(within((double) p[P::ChoTone], 200.0, 20000.0));
        if (fresh) {
            centre[0].snap(base[0]); centre[1].snap(base[1]); swing.snap(sw);
            feed.v = fbTarget; cutoff.v = toneTarget;
        }
        const double b0[2] { centre[0].value(), centre[1].value() }, w0 = swing.value(), f0 = feed.v;
        const double b1[2] { centre[0].next(base[0], slow[n]), centre[1].next(base[1], slow[n]) };
        const double w1 = swing.next(sw, slow[n]), f1 = feed.next(fbTarget, fast[n]);
        const Ramp fb(f0, f1, n);
        const double g1 = tanHalfTurns(std::min(std::exp2(cutoff.next(toneTarget, fast[n])) / sr, 0.47));
        const Ramp cut(fresh ? g1 : lastG, g1, n);
        lastG = g1;

        Taps taps;
        alignas(16) float wet[2][kCtl] {};
        for (int c = 0; c < 2; ++c) {
            auto& l = line[c];
            for (int k = 0; k < 2; ++k) {
                const double offset = 0.25 * c + 0.5 * k;
                auto delay = [&](double phase, double x) {
                    const double b = b0[k] + (b1[k] - b0[k]) * x, w = w0 + (w1 - w0) * x;
                    return b + std::min(w, 0.9 * (b - minDelay)) * sinCycles(phase + offset);
                };
                double& prev = last[c][k];
                const double end = delay(ph.b, 1);
                if (fresh) prev = delay(ph.a, 0);
                const DelayArc arc(prev, n > 1 ? delay(ph.m, 0.5) : 0.5 * (prev + end), end, n);
                prev = end;
                arc.fill(taps, kCtl + 2);
                for (int i = 0; i < n; ++i) {
                    const float* q = l.around(i, taps.whole[i]);
                    wet[c][i] += taps.h0[i] * q[0] + taps.h1[i] * q[1] + taps.h2[i] * q[2] + taps.h3[i] * q[3];
                }
            }
        }

        // Both channels in one loop: the filter recursions are latency-bound and overlap this way.
        Pole a = pole[0], b = pole[1];
        for (int i = 0; i < n; ++i) {
            const float g = cut.at(i), k = g + 1.41421356f, h = 1.f / (1.f + g * k), f = 0.5f * fb.at(i);
            const float l = a.tick(wet[0][i], g, k, h), r = b.tick(wet[1][i], g, k, h);
            const float x = quiet(L[i] + softLimit(f * a.block(l, hp))), y = quiet(R[i] + softLimit(f * b.block(r, hp)));
            line[0].put(i, &x);
            line[1].put(i, &y);
            wet[0][i] = 0.70710678f * l;
            wet[1][i] = 0.70710678f * r;
        }
        for (Pole* q : { &a, &b }) { flush(q->s1); flush(q->s2); flush(q->low); }
        pole[0] = a; pole[1] = b;
        for (auto& l : line) l.advance(n);

        out.aim(mixTarget, fast[n], fresh, blendGains, f1, 0.5, 0.5);
        out.apply(L, R, wet[0], wet[1], n);
        fresh = false;
    }

private:
    struct Pole {                          // TONE: 12 dB/oct state-variable lowpass, plus the DC blocker of the loop
        float s1 = 0, s2 = 0, low = 0;
        float tick(float x, float g, float k, float h) {
            const float hi = (x - k * s1 - s2) * h, bp = g * hi + s1, y = g * bp + s2;
            s1 = g * hi + bp;
            s2 = g * bp + y;
            return y;
        }
        float block(float x, float c) { low += c * (x - low); return x - low; }
    };

    double sr = 44100, minDelay = 40, lastG = 1;
    DelayLine<1> line[2];
    Pole pole[2];
    float hp = 0;
    double last[2][2] {};
    LfoClock lfo;
    Glide fast, slow, lock;
    Smooth2 centre[2], swing;
    Smooth feed, cutoff;
    MixStage out;
    bool fresh = true;
};

} // namespace
std::unique_ptr<FxUnit> makeChorus() { return std::make_unique<Chorus>(); }
} // namespace ichor
