#include "FxChain.h"

namespace ichor {

std::unique_ptr<FxUnit> makeFx(int unit) {
    switch (P::fxKind(unit)) {
        case P::FxHyper: return makeHyper();       case P::FxDist: return makeDistortion();
        case P::FxFlanger: return makeFlanger();   case P::FxPhaser: return makePhaser();
        case P::FxChorus: return makeChorus();     case P::FxDelay: return makeDelay();
        case P::FxComp: return makeCompressor();   case P::FxReverb: return makeReverb();
        case P::FxEq: return makeEq();             case P::FxFilter: return makeFxFilter();
        case P::FxCrush: return makeCrusher();     case P::FxTrem: return makeTremolo();
        case P::FxShift: return makeShifter();     case P::FxDisp: return makeDisperser();
        case P::FxMouth: return makeMouth();       case P::FxGrind: return makeGrinder();
        default: return makeUtility();
    }
}

FxChain::FxChain() { for (int i = 0; i < P::kNumFx; ++i) { units[(size_t) i] = makeFx(i); current[(size_t) i] = i; } }
void FxChain::prepare(double s) { sr = s; for (auto& u : units) u->prepare(s); used.fill(true); reset(); }
void FxChain::reset() { for (size_t i = 0; i < units.size(); ++i) if (used[i]) units[i]->reset(); used.fill(false); fade.fill(0); dip = 1; started = false; }

double FxChain::memory(const float* vals, const Transport& t) const {
    double s = 0;
    for (int u = 0; u < P::kNumFx; ++u) if (vals[P::fx(u, P::FxOn)] >= 0.5f) {
        s += units[(size_t) u]->memory(vals + P::fx(u, 0), t);
        if (P::fxKind(u) == P::FxDist && vals[P::fx(u, P::DistKeep)] > 20.f) s += 0.4;       // its steep filter rings on
    }
    return s;
}

void FxChain::setSound(int version) { for (auto& u : units) u->setSound(version); }

void FxChain::process(float* L, float* R, int n, const float* vals, const std::array<int, P::kNumFx>& order, const Transport& t, Probe* probe, float* loudest) {
    const float step = (float) (1.0 / (0.008 * sr));
    if (! started) { current = order; for (int u = 0; u < P::kNumFx; ++u) fade[(size_t) u] = vals[P::fx(u, P::FxOn)] >= 0.5f ? 1.f : 0.f; started = true; }

    const float dipStart = dip;
    if (current != order) { dip = std::max(0.f, dip - step * (float) n); }
    else dip = std::min(1.f, dip + step * (float) n);

    for (const int u : current) {
        auto& f = fade[(size_t) u];
        const bool on = vals[P::fx(u, P::FxOn)] >= 0.5f;
        if (! on && f <= 0.f) continue;
        const float target = std::clamp(f + (on ? step : -step) * (float) n, 0.f, 1.f);
        float dL[kCtl], dR[kCtl];
        const bool blending = f < 1.f || target < 1.f;
        if (blending) { std::copy(L, L + n, dL); std::copy(R, R + n, dR); }
        if (P::fxKind(u) == P::FxDist) units[(size_t) u]->setKeep(vals[P::fx(u, P::DistKeep)]);
        units[(size_t) u]->process(L, R, n, vals + P::fx(u, 0), t); used[(size_t) u] = true;
        if (blending) {
            const float inc = (target - f) / (float) n;
            float g = f;
            for (int i = 0; i < n; ++i) { g += inc; L[i] = dL[i] + (L[i] - dL[i]) * g; R[i] = dR[i] + (R[i] - dR[i]) * g; }
        }
        f = target;
        if (probe != nullptr) probe->write(TapFx + u, L, R, n);
        if (loudest != nullptr) for (int i = 0; i < n; ++i) *loudest = std::max({ *loudest, std::abs(L[i]), std::abs(R[i]) });
        if (f <= 0.f) { units[(size_t) u]->reset(); used[(size_t) u] = false; }
    }
    if (dipStart < 1.f || dip < 1.f) {
        const float inc = (dip - dipStart) / (float) n;
        float g = dipStart;
        for (int i = 0; i < n; ++i) { g += inc; L[i] *= g; R[i] *= g; }
        if (dip <= 0.f) current = order;
    }
}

} // namespace ichor
