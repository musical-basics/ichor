#pragma once
#include "Common.h"

namespace ichor {

// Something that is hit or plucked once and then rings by itself: a string, a tine, a reed. Every partial is a resonator of its own, with its own frequency (stiff strings are
// slightly stretched), its own way of dying away and its own place. A short push from the hammer sets them going, so how hard and how long it touches decides how bright the note
// begins. Where the numbers come from: docs/KEYS.md. p points at &values[P::strike(0)].
class StrikeOsc {
public:
    void prepare(double sampleRate);
    // stillRinging: struck again while it sounds (mono): what is moving goes on.
    void noteOn(const float* p, int key, float hz, uint32_t seed, bool stillRinging = false);
    // damped: the key is up and no pedal holds the note. pedal: the sustain pedal is down, so other strings answer.
    void render(const float* p, float hz, bool damped, bool pedal, float* outL, float* outR, int n);

    // For pictures: how strong every partial of the ringing note is after so many seconds, past the pickup, and how many times the note's pitch it lies.
    struct Line { float ratio = 0, level = 0; };
    int lines(float seconds, std::array<Line, 64>&) const;

    static constexpr int kPartials = 64, kKnocks = 10, kLanes = 8;
    static constexpr int kKnockAt = kPartials * 3, kBank = kKnockAt + 16;       // three strings for every partial, then the knock

private:
    void tune(const float* p, float hz, bool damped);
    float loss(const float* p, float hz) const;                      // of a partial at hz, in nepers a second
    template <bool Turning> void ring(int from, int to, const float* push, float* mid, float* side, float* speed, const float* before, int n);
    float pickup(float x, float speed, float steep, float centre) const;
    template <bool Turning> void answer(float push, float* mid, float* side, const float* before, int n);

    double sr = 44100;
    int type = 0, key = 60, partials = 0, used = 0;
    bool down = true, fresh = true, answering = false;
    float level = 0, panL = 1, panR = 1, tunedHz = 0, tunedDecay = 0, tunedDamp = 0, tunedRelease = 0; bool tunedDown = false;
    Rng rng; uint32_t grains = 1;
    alignas(64) std::array<float, kBank> re {}, im {}, rotC {}, rotS {}, drive {}, wide {};
    alignas(64) std::array<float, kPartials> ansRe {}, ansIm {}, ansC {}, ansS {};
    std::array<float, kBank> ratio {}, slow {};                      // slow: this one's share of the loss
    // The hammer: a push of a certain length, and the noise of the blow
    float pushLen = 1, pushA = 1, pushB = 2, pushGain = 0, noiseGain = 0, noiseFall = 0, grain = 0, reach = 0, aim = 0, struckHz = 1;
    int age = 0;
    // Struck again while it rings (mono): where every partial stands and how the pickup is aimed belongs to the new key, but what still sounds only gets there within some milliseconds.
    alignas(64) std::array<float, kBank> wideWas {}; float reachWas = 0, aimWas = 0; int turn = 0, turnLength = 1;
    std::array<bool, kBank> gone {};                                 // a partial of the note before that the new key does not have
};

} // namespace ichor
