// What moves a parameter, by how much, in plain words and real units. Built on the shares the engine itself reports per
// matrix slot, so a sentence can never claim something the sound doesn't do.
#pragma once
#include "Watch.h"

namespace ui::viz {

// Not a parameter: how loud the note is because of the amp envelope, the velocity and the limiter.
constexpr int kLoudness = -2;

struct Cause {
    int slot = -1;                   // matrix slot; -1 for the fixed connections of kLoudness
    int source = ichor::SrcNone;     // ichor::ModSource; SrcNone: the limiter
    int scaledBy = ichor::SrcNone;
    float now = 0;                   // its share at the moment asked about, normalised units of the parameter (for kLoudness: dB)
    float low = 0, high = 0;         // the range of that share over the window
    float weight = 0;                // what the ranking uses: movement counts fully, a constant share a little less
    bool moving = false;
    juce::String text;               // "LFO 2 moves Osc A position by 30 %, every 1/8 note."
};

class Influence {
public:
    Influence(Ctx& c, const Watch& w) : ctx(c), watch(w) {}
    using Frames = Watch::Frames;

    // Strongest first. The moment is the end of the frames given, the window all of them; by default the last second.
    // For per-voice parameters only the newest note counts. Sources that add nothing are left out unless `idleToo`.
    std::vector<Cause> causes(int param, bool idleToo = false) const { return causes(param, lastSecond(), idleToo); }
    std::vector<Cause> causes(int param, Frames, bool idleToo = false) const;
    // One sentence: the strongest cause, or where the knob is set when nothing moves it.
    juce::String sentence(int param) const { return sentence(param, lastSecond()); }
    juce::String sentence(int param, Frames) const;

    // Everything a source is connected to, "scale by" included, strongest pull first. The amp counts as kLoudness for Env 1.
    std::vector<int> movedBy(int source) const;
    // The sources that reach a parameter, directly, through "scale by", or by moving a route's depth or a macro on the way.
    std::vector<int> sourcesOf(int param) const;
    // 0..1: how strongly a source pulls right now (its share at this instant, relative to a full-range sweep of 0.5).
    float pull(int source, int param) const;

    juce::String rate(int lfo) const;                       // "every 1/8 note", "3.2 times a second", "every 4 seconds"
    float cycle(int lfo) const;                             // the same in seconds
    juce::String source(int src) const;                     // "LFO 2", "Env 1", "WOBBLE (M1)", "the mod wheel"
    static juce::String name(int param);                    // "Osc A position", "the main filter", "the reverb mix"
    juce::String value(int param, float norm) const;        // "1.20 kHz"
    juce::String heard(int param, float norm, Frames) const;                     // the same, but a cutoff as key tracking leaves it
    // Pitch of the note that plays as the filters follow it, bend, tuning and transposition included. 60 while nothing sounds.
    float pitch(Frames) const;
    // How far key tracking moves a filter for the note that plays (1 = not at all). Sentences quote cutoffs as they are heard.
    float keyShift(int param, Frames) const;
    float liveNorm(int param, Frames) const;                // knob plus modulation at the end of the frames
    float liveNorm(int param) const { return liveNorm(param, lastSecond()); }

private:
    Frames lastSecond() const;
    juce::String explain(int param, const Cause&, float base, float others, Frames) const;
    Ctx& ctx; const Watch& watch;
};

} // namespace ui::viz
