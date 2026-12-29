// What Lifeline remembers: the sound from a key press to silence and everything that moved it, on one time axis, in bounded memory.
#pragma once
#include "Watch.h"
#include "dsp/Modulators.h"
#include <set>

namespace ui::viz {

// One stretch of sound: a note, a chord or a phrase, from its first key to silence. All times are seconds from its left edge.
struct Life {
    static constexpr int kColumns = 2048;                 // when they run out, neighbours are merged and each lasts twice as long
    struct Sound {
        float left = 0, right = 0;                        // RMS of the output
        float dry = 0;                                    // RMS of what the voices hand to the effects
        float tone = 0;                                   // the lowest tone in it, Hz
        std::array<uint8_t, kBands> bands {};             // half dB steps above kSilence
        float level() const { return std::sqrt((left * left + right * right) * 0.5f); }
    };
    struct Pull { std::array<float, ichor::kNumModSlots> lo, hi; };        // range of what every matrix slot adds within the column
    struct Start { double at = 0; std::vector<int> keys; float velocity = 0; bool legato = false; };       // keys pressed together
    struct Stage { double at = 0; int stage = 0; int start = 0; };         // Envelope::Stage of the newest note; start: which of `starts` it belongs to

    uint32_t id = 0;
    double from = 0;                                      // engine time of the left edge
    double dt = 0.001;                                    // length of a column
    std::vector<Sound> sound; std::vector<Probe::Frame> frames; std::vector<Pull> pulls;
    std::vector<Start> starts; std::vector<Stage> stages;
    double keyUp = -1, voicesEnd = -1;                    // last key (or pedal) up; last voice gone. -1: not yet
    double heard = 0;                                     // the last moment that could be heard
    double length = 0;                                    // recorded so far
    bool open = false;                                    // still being recorded
    bool turned = false;                                  // carries on where the page before it was full
    float loudest = 0, gain = 1;                          // loudest column; output over dry while the voices are loud
    double span = 2;                                      // what the time axis shows

    bool exists() const { return id != 0; }
    int column(double t) const { return juce::jlimit(0, juce::jmax(0, (int) sound.size() - 1), (int) (t / dt)); }
    Watch::Frames upTo(double t, double seconds) const;   // recorded frames that end at t
    void clearSlot(int slot);                             // as if this matrix slot had never done anything
};

class Recorder {
public:
    Recorder(Ctx& c, Watch& w) : ctx(c), watch(w) {}
    static constexpr float kQuiet = 0.00025f;             // -72 dB: silence
    static constexpr double kTogether = 0.03;             // keys pressed within this time are one chord
    static constexpr double kPhrase = 0.6;                // a key pressed sooner than this after the one before continues the phrase

    void update();                                        // once per frame, after the Watch
    void forget();                                        // another sound: nothing that was recorded describes it
    void pause();                                         // recording stops, what is there stays

    Life now, before;
    double settled = 0;                                   // everything up to here (seconds from the left edge) will not change any more
    bool keepBefore = false;                              // someone is studying `before`: a new life replaces only `now`
    double firstSpan = 2;                                 // the axis a new life starts with
    double pixels = 850;                                  // width of the axis, for deciding when notes get too narrow
private:
    void event(const Probe::Event&);
    void frame(const Probe::Frame&, bool again = false);   // again: seen before, on the page that is now full
    void listen();
    void begin(double at, bool turned);
    void reach(double t);                                 // makes room, halving the resolution if necessary
    void halve();
    void room();                                          // a longer axis, or the next page
    const Bands& spectrum(int64_t k);
    double seconds(uint64_t at) const { return watch.seconds(at); }

    Ctx& ctx; Watch& watch;
    std::set<uint32_t> held, voices;                      // serials of the notes whose key is down, and of those that sound
    double lastOn = -1e9, lastUp = -1e9, lastFrame = 0, rate = 0, clock = 0; uint32_t lead = 0, ids = 0; int leadStage = -1, lowest = 60, framed = 0;     // framed: columns that have seen a frame
    bool asleep = false;                                  // silent although a key is down: nothing is recorded until something can be heard
    struct Spectrum { int64_t at = -1; Bands bands; };
    static constexpr double kHop = 0.004; std::vector<Spectrum> spectra { 128 };
    std::vector<float> l, r, dl, dr; std::vector<double> sumL, sumR, sumDry;
};

} // namespace ui::viz
