// One wavetable oscillator voice (A, B or C): unison, two serial warp slots, FM/AM/RM.
// Does NOT include its filter (Voice runs a StereoFilter after it).
#pragma once
#include "Wavetable.h"

namespace ichor {

// Mono modulator buses, kCtl samples each, unity level (independent of the source's LEVEL knob).
// Never null. Silent when the source is off. A bus may hold the previous sub-block's audio (self-FM, cycles).
struct FmBuses { const float* osc[kNumOsc]; const float* sub; const float* noise; };

// Last samples of an FM slot's modulator
struct FmHistory { std::array<float, 6> x {}; bool valid = false; };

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
    template <class T> using PerVoice = std::array<T, kMaxUnison>;
    static constexpr int kRows = Wavetable::kMips + 2;      // two silent rows above the last mip

    void layoutUnison(const float* p);
    void cacheFrames(const Wavetable& t, int frame);

    double sr = 44100;

    // Voices are ordered from the centre of the detune spread outwards. Phase and increment are 0.32 fixed point.
    alignas(16) PerVoice<uint32_t> phase {}, inc {};
    alignas(16) PerVoice<float> gainL {}, gainR {}, gainM {};       // where the last call's ramps ended
    PerVoice<float> ratio {}, panL {}, panR {}, unity {};           // layout for the current unison settings
    std::array<float, 6> layoutKey {};
    int voices = 0, sounding = 0;
    bool fresh = true;                                              // next render snaps pitch instead of ramping

    float semis = 0, semisRatio = 1;
    float pos = 0;
    std::array<int, 2> mode {};
    std::array<float, 2> amount {};
    std::array<FmHistory, 2> fmPast {};

    const Wavetable* lastTable = nullptr;
    const float* tableData = nullptr;
    int tableFrames = 0, cachedFrame = -1;
    std::array<std::array<const float*, 2>, kRows> frames {};
    alignas(16) std::array<float, kRows> sizes {};

    std::array<float, 3> last {}, residual {};                      // L, R, mono
    int residualLeft = 0, residualLength = 1;
};

} // namespace ichor
