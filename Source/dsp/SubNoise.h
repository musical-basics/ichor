#pragma once
#include "Common.h"

namespace ichor {

// Band-limited sub oscillator. p points at &values[P::sub(0)].
class SubOsc {
public:
    void prepare(double sampleRate);
    void noteOn(const float* p);
    // Overwrites outL/outR (level + pan) and mono (unity level). 1 <= n <= kCtl. No clicks on parameter change.
    void render(const float* p, float hz, float* outL, float* outR, float* mono, int n);
private:
    double sr = 44100;
};

// 12 synthesised noise colours (noiseNames()). p points at &values[P::noise(0)].
class NoiseOsc {
public:
    void prepare(double sampleRate);
    void noteOn(const float* p, uint32_t seed);
    // TONE: 0 dark .. 0.5 neutral .. 1 bright. KEY: how much note pitch shifts the colour/rate. WIDTH: 0 mono .. 1 decorrelated.
    void render(const float* p, float hz, float* outL, float* outR, float* mono, int n);
private:
    double sr = 44100;
};

} // namespace ichor
