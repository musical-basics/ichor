// Flanger: one Hermite-interpolated line per channel, swept exponentially around DELAY, with bipolar feedback.
#include "ModFxUtil.h"

namespace ichor {
using namespace modfx;
namespace {

constexpr double kSweepOctaves = 2.0;     // DEPTH 1: a quarter to four times DELAY

class Flanger final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        for (auto& l : line) l.prepare(0.02 * std::exp2(kSweepOctaves) * sr);
        fast.set(0.005, sr); slow.set(0.015, sr); lock.set(0.008, sr);
        hp = (float) (1.0 - std::exp(-2.0 * (double) kPi * 60.0 / sr));
        reset();
    }
    void reset() override {
        for (auto& l : line) l.clear();
        low[0] = low[1] = 0;
        lfo = {};
        fresh = true;
    }
    void process(float* L, float* R, int n, const float* p, const Transport& t) override {
        sanitize(L, n); sanitize(R, n);
        const bool sync = asBool(p[P::FlaSync]);
        const int div = asInt(within(p[P::FlaDiv], 0.f, 20.f));
        const double hz = LfoClock::hz(p[P::FlaRate], sync, div, t);
        const auto ph = lfo.advance(n, sr, hz, sync, div, t, lock[n]);

        const double centre = within((double) p[P::FlaDelay], 0.0001, 0.02);
        double octaves = kSweepOctaves * within((double) p[P::FlaDepth], 0.0, 1.0);
        octaves *= tameSlope(centre * octaves * 0.6931 * 2.0 * (double) kPi * hz, 0.08);
        const double fbTarget = within((double) p[P::FlaFeedback], -0.98, 0.98);
        const double spreadTarget = 0.5 * within((double) p[P::FlaStereo], 0.0, 1.0);
        const double mixTarget = within((double) p[P::FxMix], 0.0, 1.0);
        if (fresh) {
            base.snap(centre * sr); range.snap(octaves);
            feed.v = fbTarget; spread.v = spreadTarget;
        }
        const double b0 = base.value(), r0 = range.value(), s0 = spread.v, f0 = feed.v;
        const double b1 = base.next(centre * sr, slow[n]), r1 = range.next(octaves, slow[n]);
        const double s1 = spread.next(spreadTarget, slow[n]), f1 = feed.next(fbTarget, fast[n]);
        const Ramp fb(f0, f1, n);

        alignas(16) float wet[2][kCtl];
        float* in[2] { L, R };
        for (int c = 0; c < 2; ++c) {
            auto delay = [&](double phase, double x) {
                const double o = c == 0 ? 0 : lerpD(s0, s1, x);
                const double d = lerpD(b0, b1, x) * std::exp2(lerpD(r0, r1, x) * sinCycles(phase + o));
                return within(d, 2.01, maxDelay());
            };
            if (fresh) last[c] = delay(ph.a, 0);
            const double end = delay(ph.b, 1);
            const DelayArc arc(last[c], n > 1 ? delay(ph.m, 0.5) : 0.5 * (last[c] + end), end, n);
            last[c] = end;

            auto& l = line[c];
            float lp = low[c];
            for (int i = 0; i < n; ++i) {
                float f;
                const int k = std::max(arc.at(i, f), 2);
                const float y = hermite(l.around(i, k), f);
                lp += hp * (y - lp);
                const float v = quiet(in[c][i] + softLimit(fb.at(i) * (y - lp)));
                l.put(i, &v);
                wet[c][i] = y;
            }
            flush(lp);
            low[c] = lp;
            l.advance(n);
        }
        out.aim(mixTarget, fast[n], fresh, blendGains, f1);
        out.apply(L, R, wet[0], wet[1], n);
        fresh = false;
    }

private:
    static double lerpD(double a, double b, double x) { return a + (b - a) * x; }
    double maxDelay() const { return 0.02 * 4.0 * sr; }

    double sr = 44100;
    DelayLine<1> line[2];
    float low[2] {}, hp = 0;
    double last[2] {};
    LfoClock lfo;
    Glide fast, slow, lock;
    Smooth2 base, range;
    Smooth feed, spread;
    MixStage out;
    bool fresh = true;
};

} // namespace
std::unique_ptr<FxUnit> makeFlanger() { return std::make_unique<Flanger>(); }
} // namespace ichor
