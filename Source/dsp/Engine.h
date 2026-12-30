// The complete synth: MIDI in, stereo out. JUCE-free; the plugin and the command
// line tools both drive this class.
#pragma once
#include "Arp.h"
#include "Voice.h"
#include "Probe.h"
#include "fx/FxChain.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace ichor {

class Engine {
public:
    Engine();
    void prepare(double sampleRate);           // not on the audio thread
    void reset();                              // silence everything (audio thread, or while not processing)

    // ---- any thread ----
    void setParamNorm(int index, float value) { base[(size_t) index].store(value, std::memory_order_relaxed); }
    float getParamNorm(int index) const { return base[(size_t) index].load(std::memory_order_relaxed); }

    // ---- message thread ----
    void setStructure(const Patch&);           // routes, LFO shapes, arp steps, FX order
    void loadPatch(const Patch&);              // builds needed tables, sets every parameter + structure, cuts ringing notes

    // ---- audio thread ----
    // The host renders to a file. Every export then starts from the same clean state, on its first block and when the song starts,
    // and waits for wavetables that are not built yet, so that two exports of a song are the same.
    void setOffline(bool);
    void process(float* L, float* R, int numSamples, const EventList& midi, const Transport&);

    // ---- UI telemetry: written by the audio thread, relaxed reads anywhere ----
    struct Telemetry {
        std::array<std::atomic<float>, kNumParams> modOffset {};   // live modulation in normalised units, 0 when unmodulated
        std::array<std::atomic<float>, kNumSources> source {};
        std::array<std::atomic<float>, kNumLfo> lfoPhase {};
        std::array<std::atomic<int>, kNumEnv> envStage {};         // Envelope::Stage
        std::array<std::atomic<float>, kNumEnv> envProgress {};
        std::atomic<float> peakL { 0 }, peakR { 0 }, limiterGain { 1 };
        std::array<std::atomic<int>, kNumStepLanes> laneStep {};   // which step each pattern is on
        std::atomic<int> voices { 0 }, arpStep { -1 }, mouthPlace { 0 };      // mouthPlace: MouthPlace, from | to << 3 | blend * 255 << 6
        static constexpr int kScope = 8192;                        // power of two
        std::array<std::atomic<float>, kScope> scopeL {}, scopeR {};
        std::atomic<uint32_t> scopeWrite { 0 };                    // total samples written
    };
    Telemetry ui;

    // ---- the full picture, for visualisations (message thread) ----
    // Between watch() and unwatch() the audio thread fills probe(). Calls may nest. Nothing is spent on it otherwise.
    void watch();
    void unwatch() { watchers.fetch_sub(1); }
    const Probe* probe() const { return probeOwner.get(); }                 // null until the first watch()

private:
    void renderBlock(float* L, float* R, int n);
    void handle(const NoteEvent&);
    void noteOn(int note, float velocity);
    void noteOff(int note);
    void releaseAll();
    void smoothParams(int n);
    void pullStructure();
    void startOver();
    uint32_t seedFor(int note);
    bool countHit();
    Voice& allocate();
    void publish();
    void observe(Probe&, int n, const VoiceTaps&);
    void noteEvents(Probe&, uint64_t at);

    static constexpr int kPool = kMaxVoices + 12;      // spare voices let stolen notes fade instead of clicking
    double sr = 44100;
    std::array<std::atomic<float>, kNumParams> base {};
    alignas(64) std::array<float, kNumParams> norm {}, plain {};
    std::array<bool, kNumParams> stepped {};
    std::atomic<bool> snap { true }, flush { false };

    // Tables of the patch, built when it is set (message thread, or a host thread that restores a session); freed only after the audio thread has moved on to a newer structure.
    struct OwnTable { std::shared_ptr<const TableData> data; std::shared_ptr<const Wavetable> table; uint32_t lastUsed; };
    std::vector<OwnTable> ownTables; std::mutex structureLock;
    std::atomic<uint32_t> adopted { 0 }; uint32_t structures = 0;

    Structure st, pending;
    std::atomic<bool> hasPending { false };
    std::atomic_flag pendingLock = ATOMIC_FLAG_INIT;

    std::array<Voice, kPool> voices;
    ModBank global;
    std::array<GlobalLfoPhase, kNumLfo> freeLfo;
    std::array<const Wavetable*, kNumOsc> tables {};
    std::array<bool, kNumOsc> lentTable {};            // points into ownTables, which may be freed once a newer structure is in use
    Arpeggiator arp;
    EventList events;
    FxChain fx;
    ModContext ctx;

    struct Held { int note; float vel; };
    std::array<Held, 128> held {}; int numHeld = 0;
    bool sustain = false, alternate = false;
    float lastPitch = 60, bendTarget = 0;
    uint64_t age = 0; uint32_t noteCount = 0, serials = 0;
    // Random numbers. With VARY every note gets a new one from noteCount. Without, and while the song plays, they come from the note's place in it.
    uint32_t noteSeed = 0; uint64_t now = 0, lastDraw = 0; double place = 0; int64_t drawCell = 0; std::array<uint8_t, 128> drawn {};      // drawn: how often each key began in this cell
    // Hits, for the step patterns: counted from the start of every 1, 2, 4 or 8 bars of the song.
    bool anyHit = false; uint64_t lastHit = 0; double hitPlace = 0; std::array<int64_t, kNumRestarts> hitCell {}; std::array<int, kNumRestarts> hits {}; double sinceHit = 0;
    bool offline = false, fresh = true, wasPlaying = false; double hush = 1e9;        // hush: samples since voices or effects were last heard
    struct Hands { float bend = 0, wheel = 0, aftertouch = 0; } hands;      // where the controllers were when the last export began
    int newest = -1;
    float volume = -1, limEnv = 0, lowestGain = 1;
    float dcL = 0, dcR = 0, dcxL = 0, dcxR = 0;

    std::unique_ptr<Probe> probeOwner; std::atomic<Probe*> probePtr { nullptr }; std::atomic<int> watchers { 0 };
    bool watched = false; uint64_t lastFrame = 0;
    struct Seen { uint32_t note = 0; bool held = false; int key = 0; };
    std::array<Seen, kPool> seen {};                                        // the voices as the last note events left them
};

} // namespace ichor
