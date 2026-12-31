// What the visualisations see of the running engine: the sound at every stage and everything that moves it, at control
// rate. Allocated the first time something asks for it and written only while something is watching; it never changes the
// sound. The audio thread writes, any thread may read; a reader that falls too far behind loses the oldest entries.
#pragma once
#include "Common.h"
#include <atomic>
#include <cstring>
#include <type_traits>

namespace ichor {

// Places where the sound is picked up, stereo, summed over all voices. Those up to TapMainOut are in front of the amp
// envelope, at the level a fully open one would give them, so TapFxIn / TapDirect differ from them only by what the amp does.
enum Tap : int {
    TapOsc,                                    // + 0..2: an oscillator as generated, level and pan included
    TapOscOut = TapOsc + kNumOsc,              // + 0..2: after its own filter (the same as TapOsc while that is off)
    TapSub = TapOscOut + kNumOsc, TapNoise, TapStrike,
    TapMainIn, TapMainOut,                     // everything routed to the main filter, before and after it
    TapFxIn,                                   // after the amp: what enters the effect chain
    TapDirect,                                 // after the amp: what goes around the effects
    TapFx,                                     // + unit (P::FxId): after that effect. Silent while the effect is off
    TapOut = TapFx + P::kNumFx,                // the plugin's output, after volume and limiter
    kNumTaps
};
constexpr int tapAfter(int fxUnit) { return TapFx + fxUnit; }

// One writer, any number of readers. T is plain data.
template <class T, int N> class History {
    static_assert(std::is_trivially_copyable_v<T> && sizeof(T) % 4 == 0 && (N & (N - 1)) == 0);
public:
    void push(const T& v) {
        const uint64_t at = written.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);              // a reader that sees any of this also sees the count
        std::array<uint32_t, kWords> raw; std::memcpy(raw.data(), &v, sizeof(T));
        auto* to = words.data() + (size_t) (at & (N - 1)) * kWords;
        for (size_t i = 0; i < kWords; ++i) to[i].store(raw[i], std::memory_order_relaxed);
        written.store(at + 1, std::memory_order_release);
    }
    uint64_t count() const { return written.load(std::memory_order_acquire); }
    bool read(uint64_t i, T& out) const {                                 // false: not written yet, or already overwritten
        const uint64_t w = count();
        if (i >= w || w - i >= (uint64_t) N) return false;
        std::array<uint32_t, kWords> raw;
        const auto* from = words.data() + (size_t) (i & (N - 1)) * kWords;
        for (size_t k = 0; k < kWords; ++k) raw[k] = from[k].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (written.load(std::memory_order_relaxed) - i >= (uint64_t) N) return false;
        std::memcpy(&out, raw.data(), sizeof(T));
        return true;
    }
    static constexpr int size() { return N; }
private:
    static constexpr size_t kWords = sizeof(T) / 4;
    std::array<std::atomic<uint32_t>, kWords * (size_t) N> words {};
    std::atomic<uint64_t> written { 0 };
};

class Probe {
public:
    static constexpr int kAudio = 32768;                                  // samples kept per tap
    static constexpr int kVoices = 8;

    struct VoiceState { uint32_t note = 0; int32_t key = 0, stage = 0; float pitch = 0, gain = 0; };      // note: serial, 0 = unused. stage: of env 1. gain: what the amp does to it

    // One control step (at most 32 samples, about 1500 a second). Modulation is that of the newest note.
    struct Frame {
        uint64_t end = 0;                                                 // sample clock after this step
        uint32_t note = 0;                                                // serial of the note the modulation belongs to; 0 while nothing sounds
        float velocity = 0, bpm = 120, limiter = 1;                       // limiter: its gain, 1 = idle
        int32_t numVoices = 0;                                            // sounding, without those fading out because they were stolen
        std::array<VoiceState, kVoices> voices {};                        // newest first
        // Sources as the matrix reads them. The effects, arp and global parameters follow a set of their own whose envelopes are
        // released when the last key goes up; those are the fx... arrays.
        std::array<float, kNumSources> src {}, fxSrc {};
        std::array<float, kNumModSlots> routed {}, fxRouted {};           // what each matrix slot adds to its destination, normalised units
        std::array<float, kNumLfo> lfoPhase {}, lfoDepth {};              // position in the shape; DELAY / RISE fade
        std::array<int32_t, kNumEnv> envStage {}; std::array<float, kNumEnv> envProgress {};
        int32_t numDest = 0;                                              // every modulated parameter: index, knob position, sum of all routes
        std::array<int32_t, kNumModSlots> dest {}; std::array<float, kNumModSlots> base {}, offset {};
    };
    struct Event {
        enum Type : int32_t { On, Off, End };                             // Off: the key went up and the envelopes release. End: the voice is silent
        uint64_t at = 0; int32_t type = On; uint32_t note = 0; int32_t key = 0; float velocity = 0;
        int32_t legato = 0;                                               // On: taken over by a voice that was already sounding (mono / legato)
        int32_t pad = 0;
    };

    History<Frame, 2048> frames;
    History<Event, 512> events;

    uint64_t clock() const { return position.load(std::memory_order_acquire); }                // samples rendered while watched
    double sampleRate() const { return sr.load(std::memory_order_relaxed); }
    // Copies the n samples that end at `end`. Anything outside what is still kept reads as silence; false if the writer got in the way.
    bool read(int tap, uint64_t end, int n, float* L, float* R) const;

    // ---- audio thread ----
    void start(double sampleRate);                                        // forget what was there before a gap
    void write(int tap, const float* L, const float* R, int n, float gain = 1.f);
    void advance(int n);                                                  // ends a step: taps nobody wrote to are silent
    uint64_t now() const { return position.load(std::memory_order_relaxed); }

private:
    struct Track { std::array<std::atomic<float>, kAudio> l {}, r {}; uint64_t end = 0; bool dirty = false; };
    std::array<Track, kNumTaps> tracks;
    std::atomic<uint64_t> position { 0 }, first { 0 };
    std::atomic<double> sr { 44100 };
};

} // namespace ichor
