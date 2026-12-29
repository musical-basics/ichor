// Message-thread side of the engine's probe: collects what is new once per frame and turns taps into spectra.
// All times are seconds on the engine's own sample clock, so pictures are exact however irregularly the UI is drawn.
#pragma once
#include "ui/Context.h"
#include <span>

namespace ui::viz {

using ichor::Probe;

// Spectra: one band per semitone from 20 Hz to about 20 kHz, in dB of a full-scale sine (a tone reads its true level).
constexpr int kBands = 120;
constexpr float kSilence = -120.f;
using Bands = std::array<float, kBands>;
inline float bandHz(float band) { return 20.f * std::exp2(band / 12.f); }
inline float hzBand(float hz) { return 12.f * std::log2(juce::jmax(1.f, hz) / 20.f); }
// 0..1, how strongly to draw a level. Tilted by 3 dB an octave so that a balanced sound looks balanced; the same for all pictures.
inline float glow(float db, float band) { return juce::jlimit(0.f, 1.f, (db + 3.f * (band - 67.7f) / 12.f + 72.f) / 66.f); }

class Watch {
public:
    explicit Watch(Ctx&);
    ~Watch();
    void setActive(bool);                              // the engine only collects while this is on
    bool isActive() const { return active; }
    void update();                                     // once per frame, before anything below is used

    double now() const { return clockNow; }            // end of the newest audio
    double elapsed() const { return step; }            // engine time since the last update; 1/30 while the host is not running
    bool running() const { return alive; }             // audio is being processed
    double sampleRate() const;
    double seconds(uint64_t samples) const { return (double) samples / sampleRate(); }

    // ---- modulation, about 1500 frames a second ----
    const std::vector<Probe::Frame>& fresh() const { return newFrames; }       // since the last update, oldest first
    const std::vector<Probe::Event>& events() const { return newEvents; }
    const Probe::Frame& latest() const { return last; }
    using Frames = std::span<const Probe::Frame>;
    Frames recent() const { const size_t n = juce::jmin(store.size(), kKeep); return { store.data() + (store.size() - n), n }; }      // about two seconds, oldest first
    bool sounding() const { return last.numVoices > 0; }

    // ---- the sound at a tap (ichor::Tap) ----
    // The sound now. Computed when first asked for in a frame; asking again is free.
    const Bands& bands(int tap);
    float level(int tap);                                                       // dB RMS, last 30 ms
    // The same for any moment of the last third of a second or so, e.g. to fill in what happened between two frames.
    void bandsAt(int tap, double time, Bands& out);
    // Amplitude (1 = full-scale sine) per linear bin of 8192 samples; for finding single partials.
    const std::vector<float>& partials(int tap, float& hzPerBin);
    bool audio(int tap, double end, int n, float* L, float* R) const;

    Ctx& ctx;
private:
    struct Cached { uint64_t bandsAt = 0, levelAt = 0, partialsAt = 0; Bands bands; float level = kSilence; std::vector<float> partials; };
    struct Fft; std::unique_ptr<Fft> fft;
    bool active = false, alive = false;
    double clockNow = 0, step = 1.0 / 30;
    uint64_t clock = 0, tick = 1, nextFrame = 0, nextEvent = 0;
    std::vector<Probe::Frame> newFrames; std::vector<Probe::Event> newEvents;
    static constexpr size_t kKeep = 3072; std::vector<Probe::Frame> store;
    Probe::Frame last;
    std::array<Cached, ichor::kNumTaps> cache;
    JUCE_DECLARE_NON_COPYABLE(Watch)
};

} // namespace ui::viz
