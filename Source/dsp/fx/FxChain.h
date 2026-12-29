#pragma once
#include "Fx.h"
#include "../Probe.h"

namespace ichor {

class FxChain {
public:
    FxChain();
    void prepare(double sampleRate);
    void reset();
    void setSound(int version);          // Patch::sound
    // vals: full PLAIN parameter array
    // probe (optional) receives the sound after every unit that is running.
    void process(float* L, float* R, int n, const float* vals, const std::array<int, P::kNumFx>& order, const Transport&, Probe* probe = nullptr);
private:
    std::array<std::unique_ptr<FxUnit>, P::kNumFx> units;
    std::array<float, P::kNumFx> fade {};
    std::array<int, P::kNumFx> current {};
    float dip = 1;                       // chain-wide fade used to hide a reorder
    double sr = 44100;
    bool started = false;
};

} // namespace ichor
