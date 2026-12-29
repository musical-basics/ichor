#pragma once
#include "Fx.h"
#include "../Probe.h"

namespace ichor {

class FxChain {
public:
    FxChain();
    void prepare(double sampleRate);
    void reset();
    void startQuiet() { for (auto& u : units) u->startQuiet(); }         // after reset()
    void setSound(int version);          // Patch::sound
    // vals: full PLAIN parameter array
    // probe (optional) receives the sound after every unit that is running, loudest (optional) the largest sample behind any of them.
    void process(float* L, float* R, int n, const float* vals, const std::array<int, P::kNumFx>& order, const Transport&, Probe* probe = nullptr, float* loudest = nullptr);
    double memory(const float* vals, const Transport&) const;            // seconds: once all units have been silent for so long, nothing comes back
private:
    std::array<std::unique_ptr<FxUnit>, P::kNumFx> units;
    std::array<float, P::kNumFx> fade {};
    std::array<bool, P::kNumFx> used {};             // has run since its last reset
    std::array<int, P::kNumFx> current {};
    float dip = 1;                       // chain-wide fade used to hide a reorder
    double sr = 44100;
    bool started = false;
};

} // namespace ichor
