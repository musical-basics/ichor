#pragma once
#include "Common.h"

namespace ichor {

// Two cascaded one-poles stepped once per call; the caller ramps from the old value to the new one across the block.
struct SubNoiseSmooth {
    float a = 0, b = 0;
    void snap(float v) { a = b = v; }
    float step(float target, float coef) {
        a += (target - a) * coef;
        b += (a - b) * coef;
        if (std::abs(target - a) < 1e-6f && std::abs(target - b) < 1e-6f) snap(target);
        return b;
    }
};

// Band-limited sub oscillator. p points at &values[P::sub(0)].
class SubOsc {
public:
    void prepare(double sampleRate);
    void noteOn(const float* p);
    // Overwrites outL/outR (level + pan) and mono (unity level). 1 <= n <= kCtl. No clicks on parameter change.
    void render(const float* p, float hz, float* outL, float* outR, float* mono, int n);
private:
    double sr = 44100;

    struct Tables;
    static const Tables& tables();
    void renderShape(int shape, const float* y, float dtMid, bool sweeping, float* out, int n) const;

    void renderPartials(int shape, const float* y, float dtMid, float* out, int n) const;

    const Tables* tab = nullptr;
    std::array<float, kCtl + 1> coef {};      // smoothing coefficient for an n-sample step
    double phase = 0;                         // -0.5..0.5, 0 = rising zero crossing of every shape
    float dt = 0;                             // cycles per sample at the end of the last block
    float transpose = 0, transposeRatio = 1;  // cached 2^transpose
    SubNoiseSmooth gate, gainL, gainR;
    int shape = 0, shapeFrom = 0;
    float fade = 1, fadeStep = 0;             // shape crossfade position, 1 = done
    bool fresh = true;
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

    static constexpr int kPoles = 8;          // one-pole bank per stream; every colour is a weighting of it
    static constexpr int kTicks = 4;          // ringing impulses per stream
    static constexpr int kPartials = 8;       // Metallic, per stream

    struct Rates {                            // everything that depends only on the sample rate
        float sr = 44100, whiteScale = 1, diffGain = 1;
        bool bandLimit = false;
        std::array<float, kPoles> pole {};
struct { float direct = 1, in1[4] {}, in2[4] {}, a1[4] {}, a2[4] {}; } lp;
        float tiltG[2] {};
        std::array<float, kCtl + 1> coef {};
    };

    struct Wander {                           // smooth random curve, -1..1
        float from = 0, to = 0, t = 0, hz = 1;
        void reset(Rng& r, float rate) { from = r.bi(); to = r.bi(); t = r.uni(); hz = rate; }
        float step(Rng& r, float seconds);
    };

    // One generator with all of its state. Two exist so a type change can crossfade.
    struct Slot {
        int type = 0;
        void reset(int newType, uint32_t seed, const Rates&);
        void render(const Rates&, float tone, float octaves, float* x, int n);

    private:
        void white(const Rates&, float* x, int n, bool bandLimit);
        void bank(const Rates&, const float* gains, float direct, float* x, int n);
        void differentiate(const Rates&, float* x, int n);
        void ticks(const Rates&, float shift, float* x, const float* w, int n);
        void fire(const Rates&, int stream, float amp, float hz, float cycles, float burst, float burstSec);
        void wind(const Rates&, float shift, float* x, int n);
        void digital(const Rates&, float rateHz, float* x, int n);
        void metallic(const Rates&, float shift, float* x, int n);
        void tilt(const Rates&, float amount, float gain, float* x, int n);

        std::array<uint32_t, 16> lanes {};
        Rng rng;
        bool primed = false;
        float tiltAmount = 0, shelf[3] {}, weight[3] {};        // weight = shelf * gain at the end of the last block
        float lpState[2][4] {}, tiltState[4] {}, diffX[2] {}, diffY[2] {};
        std::array<float, 2 * kPoles> poles {};
        std::array<float, 2 * kTicks> re {}, im {}, rotC {}, rotS {};
        float burst[2] {}, burstDecay[2] {}, waitBig[2] {}, waitDust[2] {};
        int nextTick[2] {};
        float turn = 0;                                         // Vinyl: position in the revolution
        Wander slow, gust, whistle;
        float svf[4][2] {};
        float holdPhase = 0, held[2] {};
        std::array<float, 2 * kPartials> partial {};
        float swellT = 0, swellHz = 0.12f;
    };

    Rates rates;
    Slot slots[2];
    int active = 0;
    float fade = 1, fadeStep = 0;
    SubNoiseSmooth gate, gainL, gainR, toneS, octS, widthS;
    float keyHz = 0, keyOct = 0;
    float corr = 0, decorr = 1, widthDone = -1;
    uint32_t noteSeed = 1;
    bool fresh = true;
};

} // namespace ichor
