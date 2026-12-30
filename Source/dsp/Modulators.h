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
    void go(Stage s) { st = s; prog = 0; }
    double sr = 44100; float level = 0; Stage st = Idle;
    double lv = 0;                       // level at full precision; long stages move by less than a float ulp per sample
    double prog = 0;                     // normalised progress of the current stage
    double sus = 0;                      // de-zippered sustain level
    double minRamp = 13.23, invMinRamp = 1 / 13.23;   // shortest ramp in samples
    double susLog = 0;                   // log of the sustain glide coefficient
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
    float depth() const { return fade; } // DELAY/RISE fade of the last output: 2 * out - depth() is the bipolar form
private:
    double sr = 44100; float ph = 0;
    double run = 0;                      // cycles since the restart, wrapped (One-Shot: saturates at 1)
    double delayPos = 0, risePos = 0;    // normalised progress of DELAY and RISE
    double nextFree = -1;                // free phase expected on the next call if this voice keeps running
    float y = 0, fade = 1, coef = 0, coefSmooth = -1;
    int gap = 0, coefGap = -1;           // samples since the last output; what coef was computed for
    bool fresh = true;
};

// Always-running phase for Free mode. When the LFO is synced and the host is playing it locks to
// song position (phase = ppq / beats), otherwise it free-runs.
class GlobalLfoPhase {
public:
    void prepare(double sampleRate);
    float process(const float* p, const Transport& t, int n);
    void restart() { ph = 0; }
private:
    double sr = 44100, ph = 0;
    double lastPpq = -1e300;
};

// Where a step pattern stands. `blend` runs 0..1 while a step that glides is on its way from `before` to `step`.
// Everything follows from the hit, the time since it began and the place in the song, so the same bar gives the same steps every time.
struct StepPlace { int step = 0, before = 0; float blend = 1; };
StepPlace stepPlace(int clock, int length, int division, float glide, int hit, double beatsSinceHit, const Transport&);

// One row of a step pattern. p points at &values[P::step(i,0)]. Output 0..1.
class StepRunner {
public:
    void noteOn(const float* p, const Transport&);       // takes the number of the hit from the transport
    float process(const float* p, const StepLane&, const Transport&, double sampleRate, int n);      // the value at the start of the n samples
    int step() const { return now; }
private:
    int hit = 0, now = 0;
    double beats = 0;
};

} // namespace ichor
