// Shared DSP types. JUCE-free. Audio-thread code: no allocation, locks, I/O, or exceptions.
#pragma once
#include "../core/Patch.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ichor {

constexpr float kPi = 3.14159265358979f, kTwoPi = 6.28318530717959f;

struct Transport {
    double bpm = 120;
    double ppq = 0;          // quarter-note position at the start of the current sub-block
    bool playing = false;
    double loopTo = 1e300, loopLength = 0;       // a host may go back to the start of its loop inside a block: from beat loopTo on, a note's place in the song is loopLength earlier

    // For step patterns, filled in by the engine: which hit this is, counted from 0 for every one of restartNames(), and beats since it began. A chord is one hit.
    std::array<int, kNumRestarts> hits {};
    double sinceHit = 0;
};

struct NoteEvent {
    enum Type : uint8_t { On, Off, AllOff, PitchBend, ModWheel, Aftertouch, Sustain };
    int offset = 0;          // sample offset inside the current host block
    Type type = On;
    int note = 0;            // On/Off
    float value = 0;         // On: velocity 0..1. PitchBend: -1..1. ModWheel/Aftertouch: 0..1. Sustain: 0/1
};

inline float dbToGain(float db) { return std::pow(10.f, db * 0.05f); }
inline float gainToDb(float g)  { return 20.f * std::log10(std::max(g, 1e-9f)); }
inline float noteToHz(float n)  { return 440.f * std::exp2((n - 69.f) / 12.f); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline int   asInt(float v)     { return (int) std::lround(v); }
inline bool  asBool(float v)    { return v >= 0.5f; }

// Hz for a synced division at a tempo
inline float divisionHz(int div, double bpm) { return (float) (std::max(bpm, 1.0) / 60.0 / (double) divisionBeats(div)); }

// Two numbers in, one evenly spread one out: neighbours give unrelated results.
inline uint32_t hash32(uint32_t a, uint32_t b) {
    uint32_t h = a * 0xCC9E2D51u; h = ((h << 15) | (h >> 17)) * 0x1B873593u;
    h ^= b; h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; return h ^ (h >> 16);
}

// Small deterministic RNG (never use rand()/std::random on the audio thread)
struct Rng {
    uint32_t s = 0x9E3779B9u;
    void seed(uint32_t v) { s = v ? v : 1u; }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float) (next() >> 8) * (1.f / 16777216.f); }   // 0..1
    float bi()  { return uni() * 2.f - 1.f; }                            // -1..1
};

} // namespace ichor
