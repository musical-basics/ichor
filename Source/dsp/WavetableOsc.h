// One wavetable oscillator voice (A, B or C): unison, two serial warp slots, FM/AM/RM.
// Does NOT include its filter (Voice runs a StereoFilter after it).
#pragma once
#include "Wavetable.h"

namespace ichor {

// Mono modulator buses, kCtl samples each, unity level (independent of the source's LEVEL knob).
// Never null. Silent when the source is off. A bus may hold the previous sub-block's audio (self-FM, cycles).
struct FmBuses { const float* osc[kNumOsc]; const float* sub; const float* noise; };

class WavetableOsc {
public:
    void prepare(double sampleRate);
    // p points at the voice's PLAIN values for this oscillator: p[P::OscLevel] etc.
    void noteOn(const float* p, uint32_t seed);
    // hz: fundamental incl. glide/bend/master tune; this class applies its own octave/semi/fine/detune.
    // Overwrites outL/outR (level + pan applied) and mono (unity level, pre-pan). 1 <= n <= kCtl.
    // Parameter changes between calls are ramped so nothing zippers or clicks.
    void render(const float* p, float hz, const FmBuses& fm, const Wavetable& table,
                float* outL, float* outR, float* mono, int n);
    float displayPhase() const;

private:
    double sr = 44100;
    // implementer adds state
};

} // namespace ichor
