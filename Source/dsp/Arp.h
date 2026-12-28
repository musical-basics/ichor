#pragma once
#include "Common.h"

namespace ichor {

// Fixed-capacity event list for the audio thread.
struct EventList {
    static constexpr int kCap = 1024;
    std::array<NoteEvent, kCap> e; int n = 0;
    void clear() { n = 0; }
    bool push(const NoteEvent& x) { if (n >= kCap) return false; e[(size_t) n++] = x; return true; }
};

// Sample-accurate arpeggiator / step sequencer in front of the voice engine.
// When off it passes every event through untouched. Non-note events always pass through.
class Arpeggiator {
public:
    void prepare(double sampleRate);
    void reset();
    // p points at &values[P::arp(0)]. in is sorted by offset; out must be sorted by offset with, at equal
    // offsets, Offs before Ons. Every On is eventually matched by an Off, including across: turning the arp
    // on/off mid-note, latch changes, mode/rate changes, transport start/stop/loop jumps, AllOff.
    // The step clock locks to host ppq while playing, otherwise runs from the first key press.
    void process(const EventList& in, int numSamples, const float* p, const std::array<ArpStep, kArpSteps>& steps,
                 const Transport& t, EventList& out);
    int currentStep() const { return step; }     // pattern step for the UI, -1 when idle
private:
    double sr = 44100; int step = -1;
};

} // namespace ichor
