// FX rack front end for StereoFilter.
#include "DriveUtil.h"
#include "../Filter.h"

namespace ichor {
namespace {
using namespace drv;

class FxFilterUnit final : public FxUnit {
public:
    void prepare(double sampleRate) override {
        filter.prepare(sampleRate);
        clock.prepare(sampleRate, 0.0015); engage.prepare(sampleRate, 0.004);
        reset();
    }
    void reset() override { mix.reset(); engage.reset(); clearWet(); active = false; }

    void process(float* L, float* R, int n, const float* p, const Transport&) override {
        if (n <= 0) return;
        sanitize(L, n); sanitize(R, n);
        const float decay = clock(n);
        const Ramp mx = mix.next(std::clamp(p[P::FfMix], 0.f, 1.f), decay, n);
        const Ramp en = engage.next(mx.a > 0.f || mix.v > 0.f, n);
        if (en.a <= 0.f && engage.v <= 0.f) { if (active) { clearWet(); active = false; } return; }
        active = true;

        cutoff.next(std::log2(std::clamp(p[P::FfCutoff], 20.f, 20000.f)), decay, n, 1e-4f);
        res.next(std::clamp(p[P::FfRes], 0.f, 1.f), decay, n);
        drive.next(std::clamp(p[P::FfDrive], 0.f, 1.f), decay, n);
        var.next(std::clamp(p[P::FfVar], 0.f, 1.f), decay, n);
        if (cutoff.v != lastCutoff) { lastCutoff = cutoff.v; hz = std::exp2(cutoff.v); }

        // The filter does its own dry/wet so that whatever internal delay it has stays aligned.
        const FilterParams fp { std::clamp(asInt(p[P::FfType]), 0, kNumFilterTypes - 1), hz, res.v, drive.v, var.v, mix.v };
        float wL[kCtl], wR[kCtl];
        std::copy_n(L, n, wL); std::copy_n(R, n, wR);
        filter.process(wL, wR, n, fp);
        sanitize(wL, n); sanitize(wR, n);
        if (en.a >= 1.f && engage.v >= 1.f) { std::copy_n(wL, n, L); std::copy_n(wR, n, R); }
        else for (int i = 0; i < n; ++i) { const float g = en.at(i); L[i] += g * (wL[i] - L[i]); R[i] += g * (wR[i] - R[i]); }
    }

private:
    StereoFilter filter;
    SmoothClock clock;
    Smooth mix, cutoff, res, drive, var;
    Fade engage;
    float lastCutoff = -1, hz = 20000;
    bool active = false;
    void clearWet() { filter.reset(); cutoff.reset(); res.reset(); drive.reset(); var.reset(); }
};

} // namespace

std::unique_ptr<FxUnit> makeFxFilter() { return std::make_unique<FxFilterUnit>(); }

} // namespace ichor
