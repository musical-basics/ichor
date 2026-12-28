// Stereo multimode filter with all filterNames() types. Used per oscillator, as the
// per-voice main filter, and in the FX rack. What each knob does per type: docs/FILTERS.md
#pragma once
#include "Common.h"
#include <vector>

namespace ichor {

struct FilterParams { int type = 0; float cutoff = 20000, res = 0, drive = 0, var = 0, mix = 1; };   // cutoff in Hz, keytracking already applied

class StereoFilter {
public:
    void prepare(double sampleRate);     // may allocate (comb/flange lines). Must handle the lowest 20 Hz comb
    void reset();
    // In place, 1 <= n <= kCtl. Coefficients ramp from the previous call's params; type change must not explode or click badly.
    void process(float* L, float* R, int n, const FilterParams& p);
private:
    static constexpr int kCoefs = 32, kState = 32;
    // One running algorithm. Two exist so a type change can crossfade.
    struct Slot {
        int type = 0;
        bool fresh = true;                          // next call snaps coefficients instead of ramping
        FilterParams last;
        alignas(32) std::array<float, kCoefs> cur {}, tgt {};
        alignas(32) std::array<float, kState> st {};
    };
    void start(Slot&, int type);
    void run(Slot&, float* L, float* R, int n, const FilterParams&);
    void runDelay(Slot&, const float* c, const float* d, float* L, float* R, int n);

    double sr = 44100;
    Slot slots[2];
    int active = 0, fadeLeft = 0, fadeLen = 256;
    bool fresh = true;
    float mixCur = 1, preCur = 0, gainCur = 1;
    std::vector<float> line;                        // interleaved stereo, power-of-two frames
    uint32_t mask = 0, writePos = 0, valid = 0;     // valid = frames written since the line was last (logically) cleared
};

// Small-signal magnitude in dB for the UI curve (any thread, no state).
float filterMagnitudeDb(const FilterParams& p, float hz, double sampleRate);

} // namespace ichor
