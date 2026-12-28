// Width, bass mono, pan, gain.
#include "DriveUtil.h"

namespace ichor {
namespace {
using namespace drv;

class Utility final : public FxUnit {
public:
    void prepare(double sampleRate) override { sr = sampleRate; clock.prepare(sr, 0.004); reset(); }
    void reset() override { mix.reset(); width.reset(); mono.reset(); pan.reset(); gain.reset(); hp.reset(); }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n);
        const Ramp mx = mix.next(std::clamp(p[P::UtiMix], 0.f, 1.f), decay, n);
        const Ramp wi = width.next(std::clamp(p[P::UtiWidth], 0.f, 2.f), decay, n);
        const Ramp mo = mono.next(std::log2(std::clamp(p[P::UtiBassMono], 20.f, 1000.f)), decay, n, 1e-4f);
        const Ramp pa = pan.next(std::clamp(p[P::UtiPan], -1.f, 1.f), decay, n);
        const Ramp ga = gain.next(std::clamp(p[P::UtiGain], -60.f, 24.f), decay, n, 1e-3f);
        if (mx.a <= 0.f && mix.v <= 0.f) { hp.reset(); return; }

        // Side content is changed by adding a difference, so a neutral setting adds exactly zero.
        float side[kCtl], diff[kCtl] {};
        for (int i = 0; i < n; ++i) side[i] = 0.5f * (L[i] - R[i]);
        const float amA = amount(mo.a), amB = amount(mono.v);
        const float inv = 1.f / (float) n;
        if (amA > 0.f || amB > 0.f) {
            float low[kCtl], none[kCtl] {};
            std::copy_n(side, n, low);
            const SvfMix to = lowPart(mono.v), from = mo.moving() ? lowPart(mo.a) : to;
            svfRun(hp, low, none, n, from, to, mo.moving());
            for (int i = 0; i < n; ++i) side[i] -= (diff[i] = lerp(amA, amB, (float) (i + 1) * inv) * low[i]);
        } else hp.reset();
        for (int i = 0; i < n; ++i) diff[i] = (wi.at(i) - 1.f) * side[i] - diff[i];

        const float g0 = level(ga.a), g1 = level(gain.v);
        const float lA = g0 * law(-pa.a), lB = g1 * law(-pan.v), rA = g0 * law(pa.a), rB = g1 * law(pan.v);
        for (int i = 0; i < n; ++i) {
            const float t = (float) (i + 1) * inv, m = mx.at(i);
            L[i] += m * ((L[i] + diff[i]) * (lA + (lB - lA) * t) - L[i]);
            R[i] += m * ((R[i] - diff[i]) * (rA + (rB - rA) * t) - R[i]);
        }
    }

private:
    double sr = 44100;
    SmoothClock clock;
    Smooth mix, width, mono, pan, gain;
    Svf hp;

    static float level(float db) { return fastExp2(db * (1.f / kDbPerLog2)); }
    static float law(float x) { return x == 0.f ? 1.f : 1.41421356f * std::sin(0.25f * kPi * (1.f + x)); }   // constant power, 0 dB centre
    static float amount(float log2Hz) { return std::clamp((std::exp2(log2Hz) - 20.f) * 0.2f, 0.f, 1.f); }     // off at 20 Hz, full from 25 Hz
    // in minus a Butterworth highpass, i.e. the part of the side signal to take out
    SvfMix lowPart(float log2Hz) const { const float k = 1.41421356f; return { svfG(std::exp2(log2Hz), sr), k, 0, k, 1 }; }
};

} // namespace

std::unique_ptr<FxUnit> makeUtility() { return std::make_unique<Utility>(); }

} // namespace ichor
