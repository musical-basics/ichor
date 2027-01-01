// FX rack units. One class per effect, created by makeFx().
#pragma once
#include "../Common.h"
#include <memory>

namespace ichor {

class FxUnit {
public:
    virtual ~FxUnit() = default;
    virtual void prepare(double sampleRate) = 0;     // allocate here only
    virtual void reset() = 0;                        // clear tails/state
    // In place, 1 <= n <= kCtl. p points at &values[P::fx(unit, 0)], PLAIN values, p[P::FxMix] is dry/wet and is handled
    // by the unit. Ramp parameter changes internally: they can be modulated every call.
    // On/off is handled by FxChain (short crossfade; reset() when it goes fully off).
    virtual void process(float* L, float* R, int n, const float* p, const Transport& t) = 0;
    virtual double memory(const float* /*p*/, const Transport&) const { return 0.1; }      // seconds: after a silence of this length nothing comes back
    virtual void startQuiet() {}                     // right after reset(): start as if there had been silence for a long time
    virtual void setKeep(float /*hz*/) {}            // what lies below is left alone, 20 = off (only the distortion, P::DistKeep, which is not in p). Before every process
    virtual void setSound(int /*version*/) {}        // Patch::sound: which corrections apply; before process, on the same thread
};

// Each factory lives in the .cpp of the worker that owns it.
std::unique_ptr<FxUnit> makeHyper();      // Hyper.cpp    } modulation group
std::unique_ptr<FxUnit> makeFlanger();    // Flanger.cpp
std::unique_ptr<FxUnit> makePhaser();     // Phaser.cpp
std::unique_ptr<FxUnit> makeChorus();     // Chorus.cpp
std::unique_ptr<FxUnit> makeTremolo();    // Tremolo.cpp
std::unique_ptr<FxUnit> makeShifter();    // Shifter.cpp
std::unique_ptr<FxUnit> makeDisperser();  // Disperser.cpp
std::unique_ptr<FxUnit> makeMouth();      // Mouth.cpp
std::unique_ptr<FxUnit> makeGrinder();    // Grinder.cpp
std::unique_ptr<FxUnit> makeDistortion(); // Distortion.cpp } drive / dynamics / tone group
std::unique_ptr<FxUnit> makeCrusher();    // Crusher.cpp
std::unique_ptr<FxUnit> makeCompressor(); // Compressor.cpp
std::unique_ptr<FxUnit> makeEq();         // Eq.cpp
std::unique_ptr<FxUnit> makeFxFilter();   // FxFilter.cpp (wraps StereoFilter)
std::unique_ptr<FxUnit> makeUtility();    // Utility.cpp
std::unique_ptr<FxUnit> makeDelay();      // Delay.cpp      } time / space group
std::unique_ptr<FxUnit> makeReverb();     // Reverb.cpp

std::unique_ptr<FxUnit> makeFx(int unit); // FxChain.cpp

// The filter between two stages of the Grinder, as weights of a state-variable filter: m0 in + m1 band + m2 low, damping k. Also for the UI.
struct GrindFilterShape { float k, m0, m1, m2; };
GrindFilterShape grindFilter(int kind, float res);

// EQ curve for the UI. p points at &values[P::fx(P::FxEq, 0)].
class EqCurve {
public:
    EqCurve(const float* p, double sampleRate, int sound = kSound);         // sound: Patch::sound
    float db(float hz) const;                    // MIX included, because a partial dry blend changes the curve
private:
    struct Band { double g, k, m0, m1, m2; };
    Band bands[3]; int count = 0; double sr, mix;
};
inline float eqMagnitudeDb(const float* p, float hz, double sampleRate, int sound = kSound) { return EqCurve(p, sampleRate, sound).db(hz); }

} // namespace ichor
