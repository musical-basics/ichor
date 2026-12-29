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
    // From now on CHANCE and Random draw from the number of the step in the song while the host plays, not from a running generator.
    void setRepeatable(bool r) { repeatable = r; }
    bool busy() const { return chordN > 0 || numDown > 0 || soundN > 0; }
    int currentStep() const { return step; }     // pattern step for the UI, -1 when idle
private:
    double sr = 44100; int step = -1;

    struct Config {
        int mode = 0, octaves = 1, length = 16, transpose = 0;
        double gate = 0.6, swing = 0;            // swing: off-beat delay as a fraction of a step, 0..0.5
        float velAmt = 1, chance = 1;
        bool latch = false, pattern = false;
        std::array<ArpStep, kArpSteps> steps {};
    };
    // One entry per sounding output pitch. Times are relative to the start of the current block.
    struct Sound {
        int pitch = 0, key = 0;
        double left = 0;                         // beats until the Off
        int earliest = 0;                        // sample; keeps every note at least one sample long
        bool open = false;                       // no Off scheduled yet: tied, or passed through while the arp is off
    };

    void readConfig(const float* p, const std::array<ArpStep, kArpSteps>& steps);
    void passThrough(const EventList& in, EventList& out);
    void updateClock(const Transport& t, int newTicks, bool first);
    double timeOf(int64_t k) const;              // beats, swing included
    int64_t sampleOf(int64_t k) const;           // offset in the current block
    int64_t firstStepFrom(int s) const;
    double lateLimit(int64_t k, double limit) const;
    void relocate(double lateSamples);
    bool isContinuation(int idx) const;
    int64_t strikesBefore(int64_t k) const;
    void restart(int s, EventList& out);
    void handle(const NoteEvent& e, int s, EventList& out);
    void fire(int s, EventList& out);
    void join(int s, EventList& out);
    int chooseKeys(std::array<uint8_t, 128>& keys, int& octave, int64_t k);
    float drawFor(int64_t k, uint32_t what) const;

    bool addKey(int n, float v);
    void removeFromChord(int n);
    void releaseKey(int n, bool keepInChord);
    void clearKeys();
    void goIdle(int s, EventList& out);

    int findSound(int pitch) const;
    int64_t offAt(const Sound& x) const;
    void endSound(int i, int s, EventList& out);
    void endAll(int s, EventList& out);
    void endDue(int s, EventList& out);
    void startSound(int key, int pitch, float stepVel, double left, bool open, int s, EventList& out);

    Config cfg;
    bool repeatable = false;
    bool active = false;                         // arp was on in the previous block
    // clock
    bool hostClock = false;
    double pos = 0, bps = 120.0 / 60 / 44100;    // beats at block start, beats per sample
    int prevLen = 0, ticks = 12;                 // step length in 1/48 beats
    int64_t nextK = 0, lastStepAt = -(int64_t { 1 } << 60), orderPos = 0;
    // keys: `down` is physical, the chord also holds latched keys
    std::array<bool, 128> down {}, inChord {};
    std::array<float, 128> vel {};
    std::array<uint8_t, 128> chord {};           // press order
    int numDown = 0, chordN = 0;
    // output
    std::array<Sound, 128> sound {};
    int soundN = 0, passLeft = 0;                // passLeft: controller events still to be copied this block
    // last strike, so a strummed chord can join it (Chord mode)
    bool strikeValid = false, strikeOpen = false, tieMuted = false;
    int strikeShift = 0, joinN = 0, lastRandom = -1;
    float strikeVel = 1; double strikeEnd = 0;
    std::array<uint8_t, 128> joining {};
    Rng rng;
};

} // namespace ichor
