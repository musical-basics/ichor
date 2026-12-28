// Phaser: 2 to 12 first-order allpass stages around a swept centre, with bipolar feedback.
#include "ModFxUtil.h"
#include <type_traits>

namespace ichor {
using namespace modfx;
namespace {

constexpr double kSweepOctaves = 2.5;     // DEPTH 1: +-2.5 octaves
constexpr int kMaxStages = 12, kTaps = 5;
constexpr int kTapStage[kTaps] { 2, 4, 6, 8, 12 };

class Phaser final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        sr = sampleRate;
        fast.set(0.005, sr); slow.set(0.006, sr); lock.set(0.008, sr);
        hp = (float) (1.0 - std::exp(-2.0 * (double) kPi * 120.0 / sr));
        reset();
    }
    void reset() override {
        for (int s = 0; s < kMaxStages; ++s) zl[s] = zr[s] = 0;
        back[0] = back[1] = low[0] = low[1] = 0;
        lfo = {};
        fresh = true;
    }
    void process(float* L, float* R, int n, const float* p, const Transport& t) override {
        sanitize(L, n); sanitize(R, n);
        const bool sync = asBool(p[P::PhaSync]);
        const int div = asInt(within(p[P::PhaDiv], 0.f, 20.f));
        const double hz = LfoClock::hz(p[P::PhaRate], sync, div, t);
        const auto ph = lfo.advance(n, sr, hz, sync, div, t, lock[n]);

        const double centre = std::log2(within((double) p[P::PhaFreq], 20.0, 16000.0));
        const double octaves = kSweepOctaves * within((double) p[P::PhaDepth], 0.0, 1.0);
        const double fbTarget = within((double) p[P::PhaFeedback], -0.98, 0.98);
        const double spreadTarget = 0.5 * within((double) p[P::PhaStereo], 0.0, 1.0);
        const double mixTarget = within((double) p[P::FxMix], 0.0, 1.0);
        const int tap = asInt(within(p[P::PhaStages], 0.f, (float) (kTaps - 1)));
        if (fresh) {
            pitch.snap(centre); range.snap(octaves);
            feed.v = fbTarget; spread.v = spreadTarget;
            for (int k = 0; k < kTaps; ++k) weight[k].v = k == tap ? 1 : 0;
        }
        const double p0 = pitch.value(), r0 = range.value(), s0 = spread.v, f0 = feed.v;
        const double p1 = pitch.next(centre, slow[n]), r1 = range.next(octaves, slow[n]);
        const double s1 = spread.next(spreadTarget, slow[n]), f1 = feed.next(fbTarget, fast[n]);
        const Ramp fb(f0, f1, n);

        Arc coef[2];
        for (int c = 0; c < 2; ++c) {
            auto allpass = [&](double phase, double x) {
                const double o = c == 0 ? 0 : s0 + (s1 - s0) * x;
                const double f = std::exp2(p0 + (p1 - p0) * x + (r0 + (r1 - r0) * x) * sinCycles(phase + o));
                const double g = tanHalfTurns(within(f / sr, 1e-4, 0.45));
                return (g - 1.0) / (g + 1.0);
            };
            const double end = allpass(ph.b, 1);
            if (fresh) last[c] = allpass(ph.a, 0);
            coef[c] = Arc(last[c], n > 1 ? allpass(ph.m, 0.5) : 0.5 * (last[c] + end), end, n);
            last[c] = end;
        }

        // Changing STAGES crossfades between taps of one chain.
        Ramp w[kTaps];
        int stages = 0, live = 0;
        for (int k = 0; k < kTaps; ++k) {
            const double a = weight[k].v, b = weight[k].next(k == tap ? 1 : 0, fast[n]);
            w[k] = Ramp(a, b, n);
            if (a != 0 || b != 0) { stages = kTapStage[k]; ++live; }
        }
        for (int s = stages; s < kMaxStages; ++s) zl[s] = zr[s] = 0;

        alignas(16) float wet[2][kCtl];
        if (live > 1) {
            sweep(L, R, wet, n, coef, fb, [&](int i, float& x, float& y, float a, float b) {
                float sx = 0, sy = 0;
                for (int k = 0, s = 0; k < kTaps && s < stages; ++k) {
                    for (; s < kTapStage[k]; s += 2) pair(s, x, y, a, b);
                    const float q = w[k].at(i);
                    sx += q * x; sy += q * y;
                }
                x = sx; y = sy;
            });
        } else {
            auto chain = [&]<int N>(std::integral_constant<int, N>) {
                sweep(L, R, wet, n, coef, fb, [&](int, float& x, float& y, float a, float b) { for (int s = 0; s < N; s += 2) pair(s, x, y, a, b); });
            };
            switch (stages) {
                case 2:  chain(std::integral_constant<int, 2>()); break;
                case 4:  chain(std::integral_constant<int, 4>()); break;
                case 6:  chain(std::integral_constant<int, 6>()); break;
                case 8:  chain(std::integral_constant<int, 8>()); break;
                default: chain(std::integral_constant<int, 12>()); break;
            }
        }
        for (int s = 0; s < kMaxStages; ++s) { flush(zl[s]); flush(zr[s]); }
        for (int c = 0; c < 2; ++c) { flush(low[c]); flush(back[c]); }

        out.aim(mixTarget, fast[n], fresh, blendGains, f1);
        out.apply(L, R, wet[0], wet[1], n);
        fresh = false;
    }

private:
    // Two allpass stages. The pair's output is written as a^2 x + (known state), which halves the serial dependency.
    void pair(int s, float& x, float& y, float a, float b) {
        const float ml = a * zl[s] + zl[s + 1], mr = b * zr[s] + zr[s + 1];
        const float u1 = a * x + zl[s], v1 = b * y + zr[s];
        const float u2 = a * a * x + ml, v2 = b * b * y + mr;
        zl[s] = x - a * u1;      zr[s] = y - b * v1;
        zl[s + 1] = u1 - a * u2; zr[s + 1] = v1 - b * v2;
        x = u2; y = v2;
    }
    template <typename Chain>
    void sweep(const float* L, const float* R, float (&wet)[2][kCtl], int n, const Arc (&coef)[2], const Ramp& fb, Chain&& chain) {
        float bl = back[0], br = back[1], ll = low[0], lr = low[1];
        for (int i = 0; i < n; ++i) {
            float x = L[i] + bl, y = R[i] + br;
            chain(i, x, y, coef[0].at(i), coef[1].at(i));
            wet[0][i] = x; wet[1][i] = y;
            const float g = fb.at(i), dl = x - ll, dr = y - lr;
            ll += hp * dl;
            lr += hp * dr;
            bl = softLimit(g * dl);
            br = softLimit(g * dr);
        }
        back[0] = bl; back[1] = br; low[0] = ll; low[1] = lr;
    }

    double sr = 44100;
    float zl[kMaxStages] {}, zr[kMaxStages] {}, back[2] {}, low[2] {}, hp = 0;
    double last[2] {};
    LfoClock lfo;
    Glide fast, slow, lock;
    Smooth2 pitch, range;
    Smooth feed, spread, weight[kTaps];
    MixStage out;
    bool fresh = true;
};

} // namespace
std::unique_ptr<FxUnit> makePhaser() { return std::make_unique<Phaser>(); }
} // namespace ichor
