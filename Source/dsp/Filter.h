// Stereo multimode filter with all filterNames() types. Used per oscillator, as the
// per-voice main filter, and in the FX rack.
#pragma once
#include "Common.h"

namespace ichor {

struct FilterParams { int type = 0; float cutoff = 20000, res = 0, drive = 0, var = 0, mix = 1; };   // cutoff in Hz, keytracking already applied

class StereoFilter {
public:
    void prepare(double sampleRate);     // may allocate (comb/flange lines). Must handle the lowest 20 Hz comb
    void reset();
    // In place, 1 <= n <= kCtl. Coefficients ramp from the previous call's params; type change must not explode or click badly.
    void process(float* L, float* R, int n, const FilterParams& p);
private:
    double sr = 44100;
};

// Small-signal magnitude in dB for the UI curve (any thread, no state).
float filterMagnitudeDb(const FilterParams& p, float hz, double sampleRate);

} // namespace ichor
