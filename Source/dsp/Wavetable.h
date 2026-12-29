// Factory wavetables (all generated from maths, nothing sampled) and their
// band-limited mip levels.
#pragma once
#include "Common.h"
#include <atomic>
#include <complex>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

namespace ichor {

struct Wavetable {
    static constexpr int kFrameSize = 2048;     // samples per cycle at mip 0 of a factory table
    static constexpr int kMips = 11;            // mip m keeps harmonics 1..(1024 >> m)

    int frames = 0;                             // 1..64
    int sizes = 0;                              // which set of mip sizes the data uses

    // Samples in one cycle of mip m (power of two). Implementer's choice, but keep oversampling
    // high enough that interpolation noise stays below about -90 dB.
    int mipSize(int m) const;
    // Pointer to frame f of mip m: mipSize(m) samples followed by guard samples for interpolation
    // (index -1 and mipSize..mipSize+2 are valid and wrap).
    const float* frame(int m, int f) const;
    // Smallest mip whose highest harmonic stays below Nyquist for a phase increment (cycles/sample).
    static int mipFor(float cyclesPerSample);

    // Copies one full-bandwidth cycle interpolated at pos 0..1, for display.
    void display(float pos, float* out, int n) const;

    std::vector<float> data;                    // implementation storage
};

// Process-wide cache shared by all plugin instances. Tables are built on demand.
class WavetableBank {
public:
    static WavetableBank& instance();
    static int count() { return (int) wavetableNames().size(); }

    // Audio thread: wait-free. nullptr if not built yet (also flags it as wanted).
    const Wavetable* get(int index);
    // Any non-audio thread: builds if needed and returns it. Thread-safe.
    const Wavetable* ensure(int index);
    // Non-audio thread: builds everything flagged by get(). Returns number built.
    int buildWanted();

private:
    WavetableBank() = default;
    bool build(size_t index);
    std::array<std::atomic<const Wavetable*>, 128> ready {};
    std::array<std::atomic<bool>, 128> wanted {};
    std::array<std::unique_ptr<Wavetable>, 128> owned;
    std::mutex mutex;
    std::condition_variable builtSignal;
    std::array<bool, 128> building {};         // guarded by mutex
};

// Builds the raw frames for a table: frames x 2048 samples, DC-free, peak normalised to <= 1. Exposed for tests.
std::vector<std::vector<float>> generateWavetable(int index);

// The same for harmonics from elsewhere: frames x n amplitudes, harmonic 1 of the first frame first, each standing for
// Im(c exp(i 2 pi h t)). Frames keep their levels against each other; the table as a whole is as loud as a factory table.
std::unique_ptr<Wavetable> tableFromHarmonics(const std::vector<std::complex<float>>&, int frames);

} // namespace ichor
