// One complete set of modulators plus the matrix. Every voice owns one; the engine owns
// another that drives the FX and global parameters.
#pragma once
#include "Modulators.h"
#include "Wavetable.h"

namespace ichor {

// Everything in a patch that is not a plain parameter, in audio-thread form.
struct Structure {
    std::array<ModRoute, kNumModSlots> routes {};
    std::array<LfoTable, kNumLfo> lfo {};
    std::array<ArpStep, kArpSteps> arp {};
    std::array<StepLane, kNumStepLanes> steps {};
    std::array<int, P::kNumFx> fxOrder {};
    int sound = kSound;
    std::array<const Wavetable*, kNumOsc> tables {};         // the patch's own; the engine keeps them alive
    uint32_t serial = 0;
};

struct ModContext {
    const float* baseNorm = nullptr;         // smoothed knob positions
    const float* basePlain = nullptr;
    const Structure* st = nullptr;
    std::array<float, kNumLfo> freePhase {};
    float wheel = 0, bend = 0, aftertouch = 0;
    bool pedal = false;                      // the sustain pedal is down
    Transport t;
};

class ModBank {
public:
    void prepare(double sampleRate);
    void noteOn(const ModContext&, int note, float velocity, float random, bool alternate, bool fromZero, bool newHit = true);     // newHit: step patterns take their next step
    void retune(int note) { src[SrcNote] = (float) (note - 60) / 60.f; }
    void noteOff() { for (auto& e : env) e.noteOff(); }
    void kill() { for (auto& e : env) e.kill(); }
    // Advances n samples, then refreshes val[]. ampOut (optional) receives env 1 per sample.
    void process(const ModContext&, float* ampOut, int n);

    alignas(64) std::array<float, kNumParams> val {};     // PLAIN, fully modulated
    std::array<float, kNumSources> src {};
    std::array<Envelope, kNumEnv> env;
    std::array<Lfo, kNumLfo> lfo;
    std::array<StepRunner, kNumStepLanes> steps;

    // Destinations touched in the last evaluation, for the UI rings.
    std::array<int, kNumModSlots> dest {};
    std::array<float, kNumModSlots> offset {};
    int numDest = 0;
    std::array<float, kNumModSlots> routed {};   // what each matrix slot adds, normalised units

private:
    double sr = 44100;
    std::array<float, kNumLfo> lfoDepth {};      // bipolar LFO routes fade in around the centre, not up from -1
    void evaluate(const ModContext&);
};

} // namespace ichor
