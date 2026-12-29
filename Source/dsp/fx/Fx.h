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
};

// Each factory lives in the .cpp of the worker that owns it.
std::unique_ptr<FxUnit> makeHyper();      // Hyper.cpp    } modulation group
std::unique_ptr<FxUnit> makeFlanger();    // Flanger.cpp
std::unique_ptr<FxUnit> makePhaser();     // Phaser.cpp
std::unique_ptr<FxUnit> makeChorus();     // Chorus.cpp
std::unique_ptr<FxUnit> makeTremolo();    // Tremolo.cpp
std::unique_ptr<FxUnit> makeShifter();    // Shifter.cpp
std::unique_ptr<FxUnit> makeDisperser();  // Disperser.cpp
std::unique_ptr<FxUnit> makeDistortion(); // Distortion.cpp } drive / dynamics / tone group
std::unique_ptr<FxUnit> makeCrusher();    // Crusher.cpp
std::unique_ptr<FxUnit> makeCompressor(); // Compressor.cpp
std::unique_ptr<FxUnit> makeEq();         // Eq.cpp
std::unique_ptr<FxUnit> makeFxFilter();   // FxFilter.cpp (wraps StereoFilter)
std::unique_ptr<FxUnit> makeUtility();    // Utility.cpp
std::unique_ptr<FxUnit> makeDelay();      // Delay.cpp      } time / space group
std::unique_ptr<FxUnit> makeReverb();     // Reverb.cpp

std::unique_ptr<FxUnit> makeFx(int unit); // FxChain.cpp

// EQ curve for the UI. p points at &values[P::fx(P::FxEq, 0)].
float eqMagnitudeDb(const float* p, float hz, double sampleRate);

} // namespace ichor
