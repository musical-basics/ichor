#pragma once
#include "Common.h"

namespace ichor {

// DAHDSR. p points at &values[P::env(i,0)]; times in seconds, may be modulated while running.
class Envelope {
public:
    enum Stage : uint8_t { Idle, Delay, Attack, Hold, Decay, Sustain, Release };
    void prepare(double sampleRate);
    void noteOn(bool fromZero);          // false: retrigger from the current level (mono/legato/steal, click-free)
    void noteOff();
    void kill();                         // -> Idle, value 0
    // Advances n samples (1..kCtl). Writes the per-sample curve to out if non-null. Returns the value at the end.
    float process(const float* p, float* out, int n);
    float value() const { return level; }
    Stage stage() const { return st; }
    bool active() const { return st != Idle; }
    float stageProgress() const;         // 0..1 within the current stage, for the UI playhead
private:
    double sr = 44100; float level = 0; Stage st = Idle;
};

// p points at &values[P::lfo(i,0)]. Output 0..1.
class Lfo {
public:
    void prepare(double sampleRate);
    void noteOn(const float* p);         // Trigger/One-Shot restart; also restarts DELAY and RISE
    // freePhase: phase 0..1 of the engine's global LFO, used when mode is Free.
    // One-Shot runs once and holds the final value. During DELAY the output is 0; RISE then scales the output up from 0.
    float process(const float* p, const LfoTable& shape, const Transport& t, float freePhase, int n);
    float phase() const { return ph; }   // 0..1 shape read position, for the UI
private:
    double sr = 44100; float ph = 0;
};

// Always-running phase for Free mode. When the LFO is synced and the host is playing it locks to
// song position (phase = ppq / beats), otherwise it free-runs.
class GlobalLfoPhase {
public:
    void prepare(double sampleRate);
    float process(const float* p, const Transport& t, int n);
private:
    double sr = 44100, ph = 0;
};

} // namespace ichor
