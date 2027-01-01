#pragma once
#include "Filter.h"
#include "ModBank.h"
#include "Probe.h"
#include "Strike.h"
#include "SubNoise.h"
#include "WavetableOsc.h"

namespace ichor {

// Copies of a block's signals on their way through the voices, for the probe. Added up, at a fully open amp's level.
struct VoiceTaps {
    alignas(64) float l[TapMainOut + 1][kCtl] {}, r[TapMainOut + 1][kCtl] {};
    bool used[TapMainOut + 1] {};
    void add(int tap, const float* L, const float* R, int n);
};
struct VoiceBuses { float *fxL, *fxR, *dirL, *dirR; VoiceTaps* taps = nullptr; };

class Voice {
public:
    void prepare(double sampleRate);
    void start(const ModContext&, int note, float velocity, float glideFrom, bool glide, uint32_t seed, bool alternate, uint64_t age);
    // Mono/legato note change on a sounding voice. retrigger restarts envelopes from their current level, and the wave of every source whose RESTART is on.
    void change(const ModContext&, int note, float velocity, bool glide, bool retrigger, uint32_t seed, bool alternate);
    void release() { gate = false; pedal = false; mods.noteOff(); }
    void fadeOut() { fading = true; gate = false; }
    void kill();
    void render(const ModContext&, const std::array<const Wavetable*, kNumOsc>& tables, const VoiceBuses&, int n);

    bool active() const { return on; }
    float currentPitch() const { return pitch; }
    float velocity() const { return vel; }
    float gain() const { return mods.env[0].value() * velGain * fadeGain; }     // what the amp does to the sound right now

    int note = 60;
    bool gate = false, pedal = false, fading = false;
    uint64_t age = 0;
    uint32_t serial = 0;                 // set by the engine: which of all notes so far it is playing
    ModBank mods;

private:
    struct Slot { bool on = false, filterOn = false; };
    void runFilter(StereoFilter& f, bool want, bool& was, FilterParams fp, float* L, float* R, int n);

    // RESTART: the wave begins again at its PHASE while the old one, still at its own pitch, goes away in a few milliseconds. Nothing of this runs while the switch is off.
    struct Anew { float t = 1; bool wanted = false; uint32_t seed = 0; bool running() const { return t < 1; } };
    void beginAnew(int source, const float* v);
    void askAnew(const float* v, Rng& r);
    void blendAnew(Anew& a, const float* oldL, const float* oldR, const float* oldMono, float* L, float* R, float* mono, int n) const;

    double sr = 44100;
    bool on = false;
    float vel = 1, fadeGain = 1, velGain = 1;
    float pitch = 60, glideStart = 60, glideT = 1;
    std::array<WavetableOsc, kNumOsc> osc;
    std::array<StereoFilter, kNumOsc> oscFilter;
    std::array<Slot, kNumOsc> slot {};
    SubOsc sub; NoiseOsc noise; StrikeOsc strike; StereoFilter mainFilter;
    bool subOn = false, noiseOn = false, strikeOn = false, mainOn = false;
    alignas(64) std::array<std::array<float, kCtl>, kNumOsc> oscMono {};
    alignas(64) std::array<float, kCtl> subMono {}, noiseMono {};
    std::array<Anew, kNumOsc + 1> again {};                      // A, B, C, sub
    std::array<WavetableOsc, kNumOsc> oldOsc; SubOsc oldSub;     // what goes away
    float lastHz = 0;
    std::array<float, kNumOsc + 1> oldHz {};
};

} // namespace ichor
